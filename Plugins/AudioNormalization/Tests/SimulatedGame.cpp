#include "SimulatedGame.hpp"

#include "Framework/CommandRouter.hpp"
#include "Framework/HudRegistry.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/MainThreadInbox.hpp"
#include "Framework/ModRegistry.hpp"
#include "Framework/PlaybackChain.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/SettingsStore.hpp"
#include "Lib/ImGUI/imgui.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>

extern "C" int32_t RSCALL RSModsPluginMain(const RSHost* host);

namespace {
	thread_local bool t_audioCode = false;
	int g_audioAllocations = 0;

	// The sound of everything here: at 997 Hz the K-weighting cancels BS.1770's offset, so a stereo tone's loudness in
	// LUFS is its amplitude in dBFS.
	constexpr double kToneHz = 997.0;
	constexpr double kTwoPi = 6.283185307179586;

	// The game's buffers: 10 ms, with a few on their way to the device.
	constexpr std::uint32_t kBlockFrames = 480;
	constexpr std::size_t kRingBlocks = 5;

	constexpr double kSlowTickSeconds = 0.25;
	constexpr double kFastTickSeconds = 0.033;

	double Amplitude(double lufs) {
		return lufs < -90.0 ? 0.0 : std::pow(10.0, lufs / 20.0);
	}

	double Loudness(std::span<const float> samples) {
		double sum = 0.0;
		for (const float sample : samples)
			sum += static_cast<double>(sample) * sample;

		return sum > 0.0 ? 10.0 * std::log10(2.0 * sum / static_cast<double>(samples.size())) : -120.0;
	}

	bool Install() {
		return true;
	}

	bool PauseSong(bool paused) {
		SimulatedGame::Get().paused = paused;
		return true;
	}

	bool RestartSong() {
		SimulatedGame& game = SimulatedGame::Get();
		++game.restarts;
		game.Seek(game.songDecoder, 0.0);
		return true;
	}

	void* ImGuiContextForPlugins() {
		return ImGui::GetCurrentContext();
	}

	void ImGuiAllocators(void** allocate, void** release, void** user) {
		ImGuiMemAllocFunc allocateFunction = nullptr;
		ImGuiMemFreeFunc releaseFunction = nullptr;
		ImGui::GetAllocatorFunctions(&allocateFunction, &releaseFunction, user);
		*allocate = reinterpret_cast<void*>(allocateFunction);
		*release = reinterpret_cast<void*>(releaseFunction);
	}

	TestHelpers::FakeIni Ini(const std::map<std::string, std::string>& settings) {
		TestHelpers::FakeIni ini;
		for (const auto& [name, value] : settings)
			ini.entries["Plugin.AudioNormalization|AudioNormalization" + name] = value;

		return ini;
	}

	struct AudioCode {
		AudioCode() { t_audioCode = true; }
		~AudioCode() { t_audioCode = false; }
	};
}

void* operator new(std::size_t size) {
	if (t_audioCode)
		++g_audioAllocations;
	if (void* memory = std::malloc(size > 0 ? size : 1))
		return memory;

	throw std::bad_alloc();
}

void operator delete(void* memory) noexcept {
	std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept {
	std::free(memory);
}

SimulatedGame::Track SimulatedGame::Steady(double seconds, double lufs, double mixerDb) {
	return Track{ seconds, [lufs](double) { return lufs; }, mixerDb };
}

SimulatedGame& SimulatedGame::Get() {
	static SimulatedGame game;
	return game;
}

void SimulatedGame::Boot(const std::filesystem::path& folder, const std::map<std::string, std::string>& settings) {
	using namespace Framework;
	settings_ = settings;

	Registry().InstantiatePending();
	PluginHost::ProvideImGui({ IMGUI_VERSION_NUM, &ImGuiContextForPlugins, &ImGuiAllocators });
	PluginHost::ProvidePlayback({ &Install, &PauseSong, &RestartSong });
	PluginHost::RunPluginMain(&RSModsPluginMain, "AudioNormalization", "Simulated game", folder.string());

	SettingValues().LoadDefaults();
	Commands().SetKeyResolver([](std::string_view setting) {
		return VirtualKeyFromName(SettingValues().Value(setting));
	});
	SettingValues().Load(Ini(settings_));
	Registry().DispatchInitialize();
}

void SimulatedGame::Change(const std::string& setting, const std::string& value) {
	settings_[setting] = value;
	Framework::Registry().EnqueueSettingsUpdate([this] { Framework::SettingValues().Load(Ini(settings_)); });
}

void SimulatedGame::Shutdown() {
	Framework::Registry().Shutdown();
}

std::uint32_t SimulatedGame::Play(const Track& track, double fromSeconds) {
	const std::uint32_t number = nextDecoder_++;
	decoders_.push_back(Decoder{ number, track, static_cast<std::uint32_t>(fromSeconds * kSampleRate) });
	return number;
}

void SimulatedGame::Stop(std::uint32_t decoder) {
	std::erase_if(decoders_, [&](const Decoder& candidate) { return candidate.number == decoder; });
}

void SimulatedGame::Seek(std::uint32_t decoder, double seconds) {
	for (Decoder& candidate : decoders_) {
		if (candidate.number == decoder)
			candidate.position = static_cast<std::uint32_t>(seconds * kSampleRate);
	}
}

void SimulatedGame::Run(double seconds) {
	const auto blocks = static_cast<std::uint64_t>(std::lround(seconds * kSampleRate / kBlockFrames));
	for (std::uint64_t block = 0; block < blocks; ++block) {
		untilTick_ -= static_cast<double>(kBlockFrames) / kSampleRate;
		if (untilTick_ <= 0.0)
			Tick();

		RenderBlock();
	}
}

void SimulatedGame::Tick() {
	using namespace Framework;
	const RSGameMode mode = phase == GamePhase::Song ? RSModeLearnASong : RSModeOther;
	PluginHost::PublishGame(PluginHost::GameReading{ mode, false, false, songKey }, std::nullopt);

	Inbox().WaitUntil(std::chrono::steady_clock::now());
	Registry().DispatchCommands(phase, true);
	const bool fast = Registry().Tick(phase);
	untilTick_ = fast ? kFastTickSeconds : kSlowTickSeconds;
}

// Decodes a block of `decoder`'s music, 16-bit as Vorbis comes out in the game, and mixes it in.
void SimulatedGame::AddMusic(Decoder& decoder, std::vector<float>& mix) {
	const auto length = static_cast<std::uint32_t>(decoder.track.seconds * kSampleRate);
	std::array<std::int16_t, 2 * kBlockFrames> samples{};
	for (std::uint32_t i = 0; i < kBlockFrames; ++i) {
		const std::uint32_t position = decoder.position + i;
		const double level = Amplitude(decoder.track.lufs(static_cast<double>(position) / kSampleRate));
		const double tone = level * std::sin(kTwoPi * kToneHz * position / kSampleRate);
		samples[2 * i] = samples[2 * i + 1] = static_cast<std::int16_t>(std::lround(tone * 32767.0));
	}

	const Framework::PlaybackBlock block{ kSampleRate, 2, kBlockFrames, decoder.number, decoder.position, length };
	{
		const AudioCode audio;
		Framework::Playback().ProcessMusic(samples.data(), Framework::SampleFormat::Int16, block);
	}

	const auto gain = static_cast<float>(std::pow(10.0, decoder.track.mixerDb / 20.0) / 32768.0);
	for (std::size_t i = 0; i < samples.size(); ++i)
		mix[i] += gain * static_cast<float>(samples[i]);
	decoder.position += kBlockFrames;
}

void SimulatedGame::RenderBlock() {
	std::vector<float> mix(2 * kBlockFrames, 0.0f);
	for (Decoder& decoder : decoders_) {
		const bool holds = paused && decoder.number == songDecoder;
		if (!holds)
			AddMusic(decoder, mix);
	}
	std::erase_if(decoders_, [](const Decoder& decoder) {
		return decoder.position >= static_cast<std::uint32_t>(decoder.track.seconds * kSampleRate);
	});

	const double guitar = Amplitude(guitarLufs);
	for (std::uint32_t i = 0; i < kBlockFrames; ++i, ++frame_) {
		const auto tone = static_cast<float>(guitar * std::sin(kTwoPi * 1337.0 * static_cast<double>(frame_) / kSampleRate));
		mix[2 * i] += tone;
		mix[2 * i + 1] += tone;
	}

	ring_.push_back(std::move(mix));
	if (ring_.size() < kRingBlocks)
		return;

	std::vector<float> played = std::move(ring_.front());
	ring_.pop_front();
	{
		const AudioCode audio;
		const Framework::PlaybackBlock block{ kSampleRate, 2, kBlockFrames, 0, 0, 0 };
		Framework::Playback().ProcessMix(played.data(), Framework::SampleFormat::Float32, block);
	}
	audioAllocations = g_audioAllocations;
	heard_.insert(heard_.end(), played.begin(), played.end());
}

void SimulatedGame::Press(std::string_view key) {
	const unsigned int virtualKey = Framework::VirtualKeyFromName(std::string(key));
	Framework::Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(virtualKey, Framework::KeyEdge::Down));
	Framework::Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(virtualKey, Framework::KeyEdge::Up));
	Tick();
}

std::span<const float> SimulatedGame::Last(double seconds) const {
	const std::size_t samples = 2 * static_cast<std::size_t>(seconds * kSampleRate);
	return std::span(heard_).last(std::min(samples, heard_.size()));
}

double SimulatedGame::Heard(double seconds) const {
	return Loudness(Last(seconds));
}

double SimulatedGame::Peak(double seconds) const {
	double peak = 0.0;
	for (const float sample : Last(seconds))
		peak = std::max(peak, std::abs(static_cast<double>(sample)));

	return peak;
}

double SimulatedGame::BiggestStep(double seconds) const {
	const std::span<const float> samples = Last(seconds);
	const std::size_t stretch = 2 * kSampleRate / 20;

	double biggest = 0.0;
	for (std::size_t start = stretch; start + stretch <= samples.size(); start += stretch) {
		const double before = Loudness(samples.subspan(start - stretch, stretch));
		const double after = Loudness(samples.subspan(start, stretch));
		biggest = std::max(biggest, std::abs(after - before));
	}

	return biggest;
}

std::string SimulatedGame::OnScreen() const {
	std::string lines;
	for (const Framework::HudElement& element : Framework::Hud().SnapshotVisible())
		lines += element.snapshot.text + "\n";

	return lines;
}
