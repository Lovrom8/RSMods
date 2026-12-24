#include "../stdafx.h"
#include "GuitarInputMod.hpp"

#include <array>
#include <atomic>
#include <optional>
#include <set>

#include "../Framework/GuitarFeed.hpp"
#include "../GameReads/CaptureReads.hpp"
#include "../LnpSites.hpp"
#include "../MemUtil.hpp"
#include "../SeptSites.hpp"

using Framework::GuitarFeed;
using Framework::ModContext;

namespace {
	// What PortAudio calls for each packet of a capture stream. `input` is mono in the format of the game's input object,
	// which is the userData.
	using CaptureCallback = int(__cdecl*)(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData);

	// push ebp; mov ebp,esp; push ecx; push ebx, the same on both builds.
	constexpr unsigned int kCaptureCallbackStolenBytes = 5;

	// The address operand of mov ecx,[eax*4+modes], in the checked bytes of kCaptureInputMode.
	constexpr uintptr_t kInputModesOperand = 15;

	CaptureCallback originalCaptureCallback = nullptr;
	Framework::GameAddress inputModes = 0;

	std::atomic<bool> faulted = false;

	// The last input whose packets passed unprocessed because of what it is, for MainThread to report.
	std::atomic<Framework::GameAddress> inputLeftAlone = 0;

	GuitarFeed& Feed() {
		static GuitarFeed feed(Framework::AudioInput());
		return feed;
	}

	Framework::GameAddress Address(const void* pointer) {
		return static_cast<Framework::GameAddress>(reinterpret_cast<uintptr_t>(pointer));
	}

	bool RunChain(const void* input, unsigned long frameCount, const void* userData,
		std::span<float, GuitarFeed::kMaxFrames> edited) {
		if (!input)
			return false;

		const auto guitar = CaptureReads::Read(MemUtil::LiveMemory(), Address(userData), inputModes);
		if (!guitar) {
			inputLeftAlone.store(Address(userData));
			return false;
		}

		const std::span<const float> packet(static_cast<const float*>(input), frameCount);
		return Feed().Process(guitar->player, guitar->sampleRate, packet, edited);
	}

	// A plugin that crashes here must not take down the audio thread. The guitar is left alone from then on.
	bool RunChainUnlessFaulted(const void* input, unsigned long frameCount, const void* userData,
		std::span<float, GuitarFeed::kMaxFrames> edited) {
		if (faulted.load())
			return false;

		__try {
			return RunChain(input, frameCount, userData, edited);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			faulted.store(true);
			return false;
		}
	}

	// The input's capture thread: no locks, allocations or logging. The game gets a changed packet as a copy, since the
	// packet itself may lie in the audio driver's memory.
	int __cdecl CaptureCallbackHook(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData) {
		std::array<float, GuitarFeed::kMaxFrames> edited;
		const bool changed = RunChainUnlessFaulted(input, frameCount, userData, edited);

		return originalCaptureCallback(changed ? edited.data() : input, output, frameCount, timeInfo, statusFlags, userData);
	}

	bool HookCaptureCallback(uintptr_t callback) {
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		MemUtil::TrampHook(reinterpret_cast<PBYTE>(callback), reinterpret_cast<PBYTE>(&CaptureCallbackHook),
			kCaptureCallbackStolenBytes, &result, reinterpret_cast<uintptr_t*>(&originalCaptureCallback));
		return result == MemUtil::PatchResult::Installed;
	}

	bool Place() {
		const uintptr_t callback = GameVersion::CheckedSite("GUITAR INPUT", "capture callback",
			SeptSites::kCaptureCallback, LnpSites::kCaptureCallback);
		const uintptr_t inputMode = GameVersion::CheckedSite("GUITAR INPUT", "input mode",
			SeptSites::kCaptureInputMode, LnpSites::kCaptureInputMode);
		const bool found = callback && inputMode && MemUtil::TryRead(inputMode + kInputModesOperand, inputModes);

		// Their first calls set up statics, which takes a lock; do that here instead of in the hook.
		MemUtil::LiveMemory();
		Feed();

		const bool hooked = found && HookCaptureCallback(callback);
		if (hooked)
			LOG_INFO("(GUITAR INPUT) Hooked the capture callback" << std::endl);
		else
			LOG_ERROR("(GUITAR INPUT) Couldn't hook the capture callback; plugins can't process the guitar" << std::endl);
		return hooked;
	}

	void ReportInputLeftAlone() {
		// Two such inputs take turns here, and each is worth one line.
		static std::set<Framework::GameAddress> reported;
		const Framework::GameAddress input = inputLeftAlone.load();
		if (input == 0 || !reported.insert(input).second)
			return;

		const auto record = MemUtil::LiveMemory().Read<CaptureReads::InputRecord>(input);
		const auto modes = MemUtil::LiveMemory().Read<CaptureReads::InputModes>(inputModes);
		if (!record || !modes || record->id >= modes->size())
			return;

		const auto& format = record->format;
		LOG_INFO("(GUITAR INPUT) Input " << record->id << " isn't a player's guitar in mono float and is left alone: mode "
			<< (*modes)[record->id] << ", " << format.Format.nChannels << " channel(s), " << format.Format.wBitsPerSample
			<< " bits, type " << format.SubFormat.Data1 << ", " << format.Format.nSamplesPerSec << " Hz" << std::endl);
	}

	void ReportFault() {
		static bool reported = false;
		if (!reported)
			LOG_ERROR("(GUITAR INPUT) A plugin crashed while it processed the guitar; no plugin gets it any more" << std::endl);
		reported = true;
	}
}

bool GuitarInputMod::IsEnabled(const ModContext&) const {
	return !Framework::AudioInput().Empty();
}

void GuitarInputMod::OnEnabled(ModContext&) {
	static const bool placed = Place();
	(void)placed;
}

void GuitarInputMod::OnDisabled(ModContext&) {
	// After a crash the chain still counts the packet it was in, and closing an input would wait for that forever.
	if (!faulted.load())
		Feed().Stop();
}

void GuitarInputMod::OnTick(ModContext&) {
	if (faulted.load()) {
		ReportFault();
		return;
	}

	Feed().Tick(GuitarFeed::Clock::now());
	ReportInputLeftAlone();
}

static Framework::ModRegistrar<GuitarInputMod> _guitarInputModReg;
