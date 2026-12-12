#include "stdafx.h"
#include "FrameProfiler.hpp"

#ifdef _DEBUG

#include "GameFolderPath.hpp"

#include <Psapi.h>
#include <deque>

namespace FrameProfiler {
	namespace {
		// Stack words scanned per sample for return addresses, and how many of those are kept.
		constexpr size_t kStackWords = 96;
		constexpr size_t kMaxReturns = 8;
		// Samples kept for one frame: 8 seconds at 1 ms.
		constexpr size_t kMaxFrameSamples = 8192;
		constexpr size_t kFrameRing = 1 << 16;
		constexpr size_t kDipsKept = 300;
		// A dip is longer than this and than kDipFactor times the recent average frame.
		constexpr double kDipMinimumMs = 12.0;
		constexpr double kDipFactor = 2.0;
		constexpr ULONGLONG kReportIntervalMs = 10000;

		struct RawSample {
			uintptr_t eip;
			uint32_t stack[kStackWords];
		};

		struct Dip {
			double secondsIn;
			double ms;
			size_t samples;
			std::vector<std::pair<size_t, uintptr_t>> top;
		};

		using Histogram = std::map<uintptr_t, size_t>;

		// Written by the render thread at each EndScene, read by the sampler.
		std::atomic<bool> started = false;
		std::atomic<uint32_t> frameNumber = 0;
		std::unique_ptr<std::atomic<int64_t>[]> frameStart;

		// Set once before the sampler starts.
		HANDLE target = nullptr;
		LARGE_INTEGER frequency{};
		int64_t startTime = 0;
		uintptr_t gameBase = 0;
		uintptr_t gameEnd = 0;

		// Sampler thread only. pending is allocated once, before the first sample.
		std::vector<RawSample> pending;
		size_t pendingCount = 0;
		uint32_t pendingFrame = 0;
		Histogram allEips;
		Histogram dipEips;
		Histogram dipInclusive;
		Histogram dipCallers;
		std::deque<Dip> dips;
		size_t totalSamples = 0;
		size_t dipSamples = 0;
		size_t framesSeen = 0;
		size_t dipCount = 0;
		double averageMs = 0;
		double totalFrameMs = 0;

		// module+0xRVA, plus the absolute address for the game's own code.
		std::string Describe(uintptr_t address) {
			std::ostringstream out;
			HMODULE module = nullptr;
			const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
			if (!GetModuleHandleExA(flags, reinterpret_cast<LPCSTR>(address), &module)) {
				out << "0x" << std::hex << address;
				return out.str();
			}

			char name[MAX_PATH] = "?";
			GetModuleFileNameA(module, name, MAX_PATH);
			const char* file = strrchr(name, '\\');
			const uintptr_t moduleBase = reinterpret_cast<uintptr_t>(module);
			out << (file ? file + 1 : name) << "+0x" << std::hex << (address - moduleBase);
			if (moduleBase == gameBase)
				out << " (0x" << std::hex << address << ")";

			return out.str();
		}

		// Whether address follows a call in the game's code, which weeds stale values out of the stack scan.
		bool IsGameReturnAddress(uintptr_t address) {
			if (address < gameBase + 8 || address >= gameEnd)
				return false;

			uint8_t code[7]{};
			if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address - 7), code, sizeof(code), nullptr))
				return false;

			// call rel32, or call r/m32 with 0, 1, 4 or 5 bytes after the ModRM byte.
			const auto indirectCallAt = [&code](int at) {
				return code[at] == 0xFF && (code[at + 1] & 0x38) == 0x10;
			};
			const bool directCall = code[2] == 0xE8;
			const bool indirectCall = indirectCallAt(5) || indirectCallAt(4) || indirectCallAt(1) || indirectCallAt(0);
			return directCall || indirectCall;
		}

		double FrameMs(uint32_t frame) {
			const int64_t begin = frameStart[frame % kFrameRing].load();
			const int64_t end = frameStart[(frame + 1) % kFrameRing].load();
			if (end <= begin)
				return 0;

			return (end - begin) * 1000.0 / frequency.QuadPart;
		}

		double SecondsSinceStart(int64_t time) {
			return (time - startTime) / static_cast<double>(frequency.QuadPart);
		}

		std::vector<std::pair<size_t, uintptr_t>> SortedByCount(const Histogram& counts) {
			std::vector<std::pair<size_t, uintptr_t>> sorted;
			for (const auto& [address, count] : counts)
				sorted.push_back({ count, address });

			std::sort(sorted.rbegin(), sorted.rend());
			return sorted;
		}

		// The game return addresses on a sample's stack, nearest caller first, without repeats.
		std::vector<uintptr_t> GameReturnAddresses(const RawSample& sample) {
			std::vector<uintptr_t> returns;
			for (size_t word = 0; word < kStackWords && returns.size() < kMaxReturns; word++) {
				const uintptr_t value = sample.stack[word];
				const bool seen = std::find(returns.begin(), returns.end(), value) != returns.end();
				if (!seen && IsGameReturnAddress(value))
					returns.push_back(value);
			}

			return returns;
		}

		void CountDipSample(const RawSample& sample, Histogram& frameEips) {
			dipEips[sample.eip]++;
			frameEips[sample.eip]++;
			dipSamples++;

			const std::vector<uintptr_t> returns = GameReturnAddresses(sample);
			if (!returns.empty())
				dipCallers[returns[0]]++;
			for (const uintptr_t address : returns)
				dipInclusive[address]++;
		}

		void RememberDip(double ms, const Histogram& frameEips) {
			Dip entry{ SecondsSinceStart(frameStart[pendingFrame % kFrameRing].load()), ms, pendingCount, SortedByCount(frameEips) };
			if (entry.top.size() > 4)
				entry.top.resize(4);

			dips.push_back(std::move(entry));
			if (dips.size() > kDipsKept)
				dips.pop_front();
			dipCount++;
		}

		// Files the pending samples once the frame they belong to has ended.
		void FinishFrame() {
			const double ms = FrameMs(pendingFrame);
			const bool dip = framesSeen > 60 && ms > kDipMinimumMs && ms > kDipFactor * averageMs;

			Histogram frameEips;
			for (size_t i = 0; i < pendingCount; i++) {
				allEips[pending[i].eip]++;
				totalSamples++;
				if (dip)
					CountDipSample(pending[i], frameEips);
			}

			if (dip)
				RememberDip(ms, frameEips);
			else if (ms > 0)
				averageMs = framesSeen == 0 ? ms : averageMs * 0.97 + ms * 0.03;

			if (ms > 0) {
				framesSeen++;
				totalFrameMs += ms;
			}

			pendingCount = 0;
		}

		void WriteTop(std::ofstream& file, const char* title, const Histogram& counts, size_t total, size_t limit) {
			file << "\n=== " << title << " ===\n";

			const auto sorted = SortedByCount(counts);
			for (size_t i = 0; i < sorted.size() && i < limit; i++) {
				const double share = total ? 100.0 * sorted[i].first / total : 0;
				file << std::setw(8) << sorted[i].first << "  " << std::fixed << std::setprecision(1) << std::setw(5) << share
					<< "%  " << Describe(sorted[i].second) << "\n";
			}
		}

		void WriteSummary(std::ofstream& file) {
			const double seconds = SecondsSinceStart(frameStart[frameNumber.load() % kFrameRing].load());
			const double averageFrameMs = framesSeen ? totalFrameMs / framesSeen : 0;
			const double fps = totalFrameMs > 0 ? 1000.0 * framesSeen / totalFrameMs : 0;

			file << "Frame profile: " << framesSeen << " frames over " << std::fixed << std::setprecision(1) << seconds
				<< "s, average " << averageFrameMs << "ms (" << fps << " fps)\n";
			file << "Dips (frame > " << kDipMinimumMs << "ms and > " << kDipFactor << "x the recent average, now " << averageMs
				<< "ms): " << dipCount << " frames, " << dipSamples << " samples\n";
			file << "Samples are ~1ms each, so a sample count is about the milliseconds spent there.\n";
		}

		void WriteRecentDips(std::ofstream& file) {
			file << "\n=== Recent dips (seconds since start, frame ms, samples, top instructions) ===\n";
			for (auto it = dips.rbegin(); it != dips.rend(); ++it) {
				file << std::fixed << std::setprecision(2) << std::setw(9) << it->secondsIn << "s " << std::setw(8) << it->ms
					<< "ms " << std::setw(5) << it->samples << "  ";
				for (const auto& [count, address] : it->top)
					file << count << "x " << Describe(address) << "   ";
				file << "\n";
			}
		}

		void WriteReport() {
			std::ofstream file(PathNextToGame(L"RSMods_profile_frames.txt"));

			WriteSummary(file);
			WriteTop(file, "Dips: top instructions", dipEips, dipSamples, 150);
			WriteTop(file, "Dips: nearest game caller (first return address on the stack)", dipCallers, dipSamples, 100);
			WriteTop(file, "Dips: on the stack anywhere (inclusive, return addresses)", dipInclusive, dipSamples, 150);
			WriteRecentDips(file);
			WriteTop(file, "All frames: top instructions", allEips, totalSamples, 150);
		}

		// Runs while the render thread is suspended: no allocation, no lock, no logging.
		void TakeSample() {
			CONTEXT context{};
			context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
			if (pendingCount >= kMaxFrameSamples || !GetThreadContext(target, &context))
				return;

			RawSample& sample = pending[pendingCount++];
			sample.eip = context.Eip;
			if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(context.Esp), sample.stack, sizeof(sample.stack), nullptr))
				memset(sample.stack, 0, sizeof(sample.stack));
		}

		void WaitOneMillisecond(HANDLE timer) {
			if (!timer) {
				Sleep(1);
				return;
			}

			LARGE_INTEGER due{};
			due.QuadPart = -10000;
			SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
			WaitForSingleObject(timer, INFINITE);
		}

		DWORD WINAPI SampleLoop(LPVOID) {
			HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
			ULONGLONG lastReport = GetTickCount64();
			pendingFrame = frameNumber.load();

			while (!GameState::GameClosing) {
				const uint32_t frame = frameNumber.load();
				if (frame != pendingFrame) {
					FinishFrame();
					pendingFrame = frame;
				}

				if (SuspendThread(target) != static_cast<DWORD>(-1)) {
					TakeSample();
					ResumeThread(target);
				}

				if (GetTickCount64() - lastReport >= kReportIntervalMs) {
					WriteReport();
					lastReport = GetTickCount64();
				}

				WaitOneMillisecond(timer);
			}

			if (timer)
				CloseHandle(timer);
			return 0;
		}

		bool Enabled() {
			static const bool enabled = std::filesystem::exists(PathNextToGame(L"RSMods_frame_profiling.txt"));
			return enabled;
		}

		void Start() {
			MODULEINFO info{};
			GetModuleInformation(GetCurrentProcess(), GetModuleHandleA(NULL), &info, sizeof(info));
			gameBase = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
			gameEnd = gameBase + info.SizeOfImage;

			QueryPerformanceFrequency(&frequency);
			LARGE_INTEGER now{};
			QueryPerformanceCounter(&now);
			startTime = now.QuadPart;
			frameStart = std::make_unique<std::atomic<int64_t>[]>(kFrameRing);
			frameStart[0].store(startTime);
			pending.resize(kMaxFrameSamples);

			const DWORD access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION;
			target = OpenThread(access, FALSE, GetCurrentThreadId());
			if (!target)
				return;

			HANDLE sampler = CreateThread(nullptr, 0, SampleLoop, nullptr, 0, nullptr);
			if (!sampler)
				return;

			CloseHandle(sampler);
			LOG_INFO("(PROFILER) Frame profiler running, writing RSMods_profile_frames.txt every 10 seconds" << std::endl);
		}
	}

	void OnFrame() {
		if (!Enabled())
			return;

		// The first call only starts the sampler; frame 0 began in Start.
		if (!started.exchange(true)) {
			Start();
			return;
		}

		LARGE_INTEGER now{};
		QueryPerformanceCounter(&now);
		const uint32_t next = frameNumber.load() + 1;
		frameStart[next % kFrameRing].store(now.QuadPart);
		frameNumber.store(next);
	}
}

#endif
