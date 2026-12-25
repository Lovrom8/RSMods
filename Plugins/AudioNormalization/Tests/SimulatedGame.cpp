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
#include "Lib/ImGUI/imgui_internal.h"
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

	// How many rendered blocks are on their way to the device.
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
		return SimulatedGame::Get().playbackHooked;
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
	PluginHost::ProvideImGui({ IMGUI_VERSION_NUM, &ImGuiContextForPlugins, &ImGuiAllocators, nullptr,
		sizeof(ImGuiContext), sizeof(ImDrawVert), sizeof(ImDrawIdx) });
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
	decoders_.push_back(Decoder{ number, track, static_cast<std::uint32_t>(fromSeconds * format_.musicRate), {}, 0.0 });
	return number;
}

void SimulatedGame::Stop(std::uint32_t decoder) {
	std::erase_if(decoders_, [&](const Decoder& candidate) { return candidate.number == decoder; });
}

void SimulatedGame::Seek(std::uint32_t decoder, double seconds) {
	for (Decoder& candidate : decoders_) {
		if (candidate.number == decoder)
			candidate.position = static_cast<std::uint32_t>(seconds * format_.musicRate);
	}
}

void SimulatedGame::Use(const Format& newFormat) {
	format_ = newFormat;
	ring_.clear();
	heard_.clear();
}

void SimulatedGame::Run(double seconds) {
	const double blockSeconds = static_cast<double>(format_.deviceFrames) / format_.deviceRate;
	const auto blocks = static_cast<std::uint64_t>(std::lround(seconds / blockSeconds));
	for (std::uint64_t block = 0; block < blocks; ++block) {
		untilTick_ -= blockSeconds;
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

std::uint32_t SimulatedGame::Length(const Decoder& decoder) const {
	return static_cast<std::uint32_t>(decoder.track.seconds * format_.musicRate);
}

// Decodes the next block, 16-bit as Vorbis comes out in the game. A track's last one is shorter.
void SimulatedGame::Decode(Decoder& decoder) {
	const std::uint32_t frames = std::min(format_.musicFrames, Length(decoder) - decoder.position);
	std::vector<std::int16_t> samples(2 * static_cast<std::size_t>(frames));
	for (std::uint32_t i = 0; i < frames; ++i) {
		const std::uint32_t position = decoder.position + i;
		const double level = Amplitude(decoder.track.lufs(static_cast<double>(position) / format_.musicRate));
		const double tone = level * std::sin(kTwoPi * kToneHz * position / format_.musicRate);
		samples[2 * i] = samples[2 * i + 1] = static_cast<std::int16_t>(std::lround(tone * 32767.0));
	}

	const Framework::PlaybackBlock block{ format_.musicRate, 2, frames, decoder.number, decoder.position, Length(decoder) };
	{
		const AudioCode audio;
		Framework::Playback().ProcessMusic(samples.data(), Framework::SampleFormat::Int16, block);
	}

	for (std::uint32_t i = 0; i < frames; ++i)
		decoder.decoded.push_back(static_cast<float>(samples[2 * i]) / 32768.0f);
	decoder.position += frames;
}

// Mixes the track in, resampled when the device runs at another rate.
void SimulatedGame::AddMusic(Decoder& decoder, std::vector<float>& mix) {
	const auto gain = static_cast<float>(std::pow(10.0, decoder.track.mixerDb / 20.0));
	const double step = static_cast<double>(format_.musicRate) / format_.deviceRate;
	for (float& sample : mix) {
		while (decoder.decoded.size() < 2 && decoder.position < Length(decoder))
			Decode(decoder);
		if (decoder.decoded.empty())
			return;

		const float now = decoder.decoded.front();
		const float next = decoder.decoded.size() > 1 ? decoder.decoded[1] : now;
		sample += gain * (now + (next - now) * static_cast<float>(decoder.between));

		for (decoder.between += step; decoder.between >= 1.0 && !decoder.decoded.empty(); decoder.between -= 1.0)
			decoder.decoded.pop_front();
	}
}

void SimulatedGame::AddGuitar(std::vector<float>& mix) {
	const double guitar = Amplitude(guitarLufs);
	for (float& sample : mix)
		sample += static_cast<float>(guitar * std::sin(kTwoPi * 1337.0 * static_cast<double>(frame_++) / format_.deviceRate));
}

void SimulatedGame::RenderBlock() {
	std::vector<float> mix(format_.deviceFrames, 0.0f);
	for (Decoder& decoder : decoders_) {
		const bool holds = paused && decoder.number == songDecoder;
		if (!holds)
			AddMusic(decoder, mix);
	}
	std::erase_if(decoders_, [this](const Decoder& decoder) {
		return decoder.position >= Length(decoder) && decoder.decoded.empty();
	});
	AddGuitar(mix);

	ring_.push_back(std::move(mix));
	if (ring_.size() >= kRingBlocks)
		PlayOldest();
}

// The device takes the block that has waited longest, the music on its first two channels.
void SimulatedGame::PlayOldest() {
	const std::vector<float> mix = std::move(ring_.front());
	ring_.pop_front();

	const std::uint32_t channels = format_.deviceChannels;
	std::vector<float> played(mix.size() * channels, 0.0f);
	for (std::size_t frame = 0; frame < mix.size(); ++frame) {
		for (std::uint32_t channel = 0; channel < std::min(channels, 2u); ++channel)
			played[frame * channels + channel] = mix[frame];
	}

	const Framework::PlaybackBlock block{ format_.deviceRate, channels, format_.deviceFrames, 0, 0, 0 };
	{
		const AudioCode audio;
		Framework::Playback().ProcessMix(played.data(), Framework::SampleFormat::Float32, block);
	}
	audioAllocations = g_audioAllocations;

	for (std::size_t frame = 0; frame < mix.size(); ++frame)
		heard_.push_back(played[frame * channels]);
}

Framework::ModStatusKind SimulatedGame::Status() const {
	return Framework::Registry().StatusSnapshot().at(0).kind;
}

void SimulatedGame::Press(std::string_view key) {
	const unsigned int virtualKey = Framework::VirtualKeyFromName(std::string(key));
	Framework::Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(virtualKey, Framework::KeyEdge::Down));
	Framework::Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(virtualKey, Framework::KeyEdge::Up));
	Tick();
}

std::span<const float> SimulatedGame::Last(double seconds) const {
	const auto samples = static_cast<std::size_t>(seconds * format_.deviceRate);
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
	const std::size_t stretch = format_.deviceRate / 20;

	double biggest = 0.0;
	for (std::size_t start = stretch; start + stretch <= samples.size(); start += stretch) {
		const double before = Loudness(samples.subspan(start - stretch, stretch));
		const double after = Loudness(samples.subspan(start, stretch));
		biggest = std::max(biggest, std::abs(after - before));
	}

	return biggest;
}

double SimulatedGame::Click(double seconds) const {
	const std::span<const float> samples = Last(seconds);
	const double turn = 2.0 * std::cos(kTwoPi * kToneHz / format_.deviceRate);

	double biggest = 0.0;
	for (std::size_t i = 2; i < samples.size(); ++i) {
		const double expected = turn * samples[i - 1] - samples[i - 2];
		biggest = std::max(biggest, std::abs(samples[i] - expected));
	}

	return biggest;
}

std::string SimulatedGame::OnScreen() const {
	std::string lines;
	for (const Framework::HudElement& element : Framework::Hud().SnapshotVisible())
		lines += element.snapshot.text + "\n";

	return lines;
}
