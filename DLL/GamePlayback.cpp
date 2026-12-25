#include "stdafx.h"
#include "GamePlayback.hpp"

#include <atomic>
#include <bit>
#include <mmreg.h>
#include <string>

#include "Framework/CrashGuard.hpp"
#include "GameState.hpp"
#include "LnpSites.hpp"
#include "MemUtil.hpp"
#include "SeptSites.hpp"
#include "SongSession.hpp"
#include "SongTimer.hpp"

using Framework::PlaybackBlock;
using Framework::SampleFormat;

namespace {
	// The game object that songs play on.
	constexpr AkGameObjectID kSongGameObject = 0x1234;

	// The decoder's output block, filled in by its output function. Only the fields used here are named.
	struct DecoderOutput {
		int16_t* samples; // Interleaved.
		uint32_t channelMask;
		uint32_t unknown08;
		uint16_t maxFrameCount;
		uint16_t frameCount;
		uint32_t unknown10;
		uint32_t unknown14;
		uint32_t positionStart; // Absolute frame of the block in the stream.
		uint32_t unknown1C;
		uint32_t totalFrames;
		uint32_t sampleRate;
	};
	static_assert(offsetof(DecoderOutput, frameCount) == 0x0E);
	static_assert(offsetof(DecoderOutput, positionStart) == 0x18);
	static_assert(offsetof(DecoderOutput, sampleRate) == 0x24);

	using DecoderOutputFunction = void(__fastcall*)(void* decoder, void* unusedEdx, DecoderOutput* output);

	using OutputCallback = int(__cdecl*)(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData);

	// push ebp; mov ebp,esp; push esi; mov esi,[ebp+1Ch], the same on both builds.
	constexpr unsigned int kOutputCallbackStolenBytes = 7;

	// Wwise's output ring, the output callback's userData. Read from the callback's code: it copies slot [+0xAC] of
	// the ring to the device and advances it; Wwise renders into slot [+0xA8].
	constexpr uintptr_t kRingWriteSlot = 0xA8;
	constexpr uintptr_t kRingReadSlot = 0xAC;
	constexpr uintptr_t kRingFormat = 0xBA; // WAVEFORMATEXTENSIBLE

	constexpr uint16_t kWaveFormatPcm = 1;
	constexpr uint16_t kWaveFormatFloat = 3;
	constexpr uint16_t kWaveFormatExtensible = 0xFFFE;

	enum StatusFlag : int {
		kOutputFormatUnsupported = 1 << 0,
		kListenerFaulted = 1 << 1,
	};

	DecoderOutputFunction originalDecoderOutput = nullptr;
	OutputCallback originalOutputCallback = nullptr;

	GamePlayback::Listener installedListener;
	std::atomic<const GamePlayback::Listener*> listener = nullptr;

	std::atomic<uintptr_t> outputRing = 0;
	bool installed = false;

	// MainThread. The event PauseSong paused; empty when it paused none.
	std::string pausedEvent;

	std::atomic<bool> listenerFaulted = false;
	std::atomic<bool> unsupportedFormatReported = false;
	std::atomic<int> pendingStatus = 0;

	// A fault in the listener must not take down an audio thread: the game would wait for audio forever. It is left out
	// from then on instead. The plugins' processors are guarded one by one, in Framework::PlaybackChain.
	template <typename Body>
	void RunListenerUnlessFaulted(const Body& body) {
		if (listenerFaulted.load() || Framework::RanWithoutCrash(body))
			return;

		listenerFaulted.store(true);
		pendingStatus.fetch_or(kListenerFaulted);
	}

	bool IsStereoMusicBlock(const DecoderOutput* output) {
		return output != nullptr
			&& output->samples != nullptr
			&& output->channelMask == AK_SPEAKER_SETUP_STEREO
			&& output->frameCount > 0
			&& output->frameCount <= output->maxFrameCount
			&& output->sampleRate > 0;
	}

	void RunPluginsOnMusic(const void* decoder, const DecoderOutput& output) {
		PlaybackBlock block;
		block.sampleRate = output.sampleRate;
		block.channelCount = 2;
		block.frames = output.frameCount;
		block.stream = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(decoder));
		block.position = output.positionStart;
		block.length = output.totalFrames;
		block.channelMask = output.channelMask;
		Framework::Playback().ProcessMusic(output.samples, SampleFormat::Int16, block);
	}

	void TellListenerDecoded(const DecoderOutput& output) {
		const GamePlayback::Listener* current = listener.load();
		if (!current)
			return;

		GamePlayback::DecodedBlock block{ output.positionStart, output.totalFrames, output.sampleRate, std::nullopt };
		uint32_t slot = 0;
		if (MemUtil::TryRead(outputRing.load() + kRingWriteSlot, slot))
			block.ringSlot = slot;
		current->decoded(block);
	}

	// Wwise's render thread: no locks, allocations or logging.
	void __fastcall DecoderOutputHook(void* decoder, void* unusedEdx, DecoderOutput* output) {
		originalDecoderOutput(decoder, unusedEdx, output);

		if (!IsStereoMusicBlock(output))
			return;

		RunPluginsOnMusic(decoder, *output);
		RunListenerUnlessFaulted([&] { TellListenerDecoded(*output); });
	}

	std::optional<SampleFormat> SampleFormatOf(const WAVEFORMATEXTENSIBLE& format) {
		uint16_t tag = format.Format.wFormatTag;
		if (tag == kWaveFormatExtensible)
			tag = static_cast<uint16_t>(format.SubFormat.Data1);

		const uint16_t bits = format.Format.wBitsPerSample;
		if (tag == kWaveFormatFloat && bits == 32) return SampleFormat::Float32;
		if (tag == kWaveFormatPcm && bits == 16) return SampleFormat::Int16;
		if (tag == kWaveFormatPcm && bits == 32) return SampleFormat::Int32;
		return std::nullopt;
	}

	// 0 when the format doesn't say, or names another number of speakers than it has channels.
	uint32_t ChannelMaskOf(const WAVEFORMATEXTENSIBLE& format) {
		constexpr uint32_t kStereo = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
		const bool saysSo = format.Format.wFormatTag == kWaveFormatExtensible;
		if (!saysSo)
			return format.Format.nChannels == 2 ? kStereo : 0;

		const bool complete = std::popcount(format.dwChannelMask) == format.Format.nChannels;
		return complete ? format.dwChannelMask : 0;
	}

	GamePlayback::OutputBlock DescribeOutput(uintptr_t ring, void* output, unsigned long frameCount, uint32_t playedSlot) {
		const auto* format = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(ring + kRingFormat);

		GamePlayback::OutputBlock block;
		block.samples = output;
		block.channels = format->Format.nChannels;
		block.frameCount = frameCount;
		block.sampleRate = format->Format.nSamplesPerSec;
		block.channelMask = ChannelMaskOf(*format);
		block.ringSlot = playedSlot;
		if (block.channels != 0)
			block.format = SampleFormatOf(*format);

		if (!block.format && !unsupportedFormatReported.exchange(true))
			pendingStatus.fetch_or(kOutputFormatUnsupported);
		return block;
	}

	void RunPluginsOnMix(const GamePlayback::OutputBlock& output) {
		if (!output.format)
			return;

		PlaybackBlock block;
		block.sampleRate = output.sampleRate;
		block.channelCount = output.channels;
		block.frames = output.frameCount;
		block.channelMask = output.channelMask;
		Framework::Playback().ProcessMix(output.samples, *output.format, block);
	}

	// The device's audio thread, once per buffer: the original copies the next rendered slot into `output`. The
	// metronome comes last, so a plugin that changes the music's volume leaves the clicks alone.
	int __cdecl OutputCallbackHook(const void* input, void* output, unsigned long frameCount,
		const void* timeInfo, unsigned long statusFlags, void* userData) {
		const uintptr_t ring = reinterpret_cast<uintptr_t>(userData);
		uint32_t playedSlot = 0;
		const bool slotKnown = MemUtil::TryRead(ring + kRingReadSlot, playedSlot);

		const int result = originalOutputCallback(input, output, frameCount, timeInfo, statusFlags, userData);

		outputRing.store(ring);
		if (output == nullptr || !slotKnown)
			return result;

		RunPluginsOnMix(DescribeOutput(ring, output, frameCount, playedSlot));
		RunListenerUnlessFaulted([&] {
			if (const GamePlayback::Listener* current = listener.load())
				current->output(DescribeOutput(ring, output, frameCount, playedSlot));
		});
		return result;
	}

	bool HookOutputCallback(uintptr_t callback) {
		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		MemUtil::TrampHook(reinterpret_cast<PBYTE>(callback), reinterpret_cast<PBYTE>(&OutputCallbackHook),
			kOutputCallbackStolenBytes, &result, reinterpret_cast<uintptr_t*>(&originalOutputCallback));
		return result == MemUtil::PatchResult::Installed;
	}

	// The slot is a pointer, so a decoder that is running meanwhile calls either the game's function or the hook.
	bool HookDecoderOutput(uintptr_t slot) {
		originalDecoderOutput = *reinterpret_cast<DecoderOutputFunction*>(slot);
		return MemUtil::SetStaticValue(slot, &DecoderOutputHook, sizeof(void*));
	}

	bool Place() {
		const uintptr_t callback = GameVersion::CheckedSite("PLAYBACK", "output callback",
			SeptSites::kOutputCallback, LnpSites::kOutputCallback);
		const uintptr_t decoderSlot = GameVersion::CheckedSite("PLAYBACK", "music decoder's output",
			SeptSites::kMusicDecoderOutputSlot, LnpSites::kMusicDecoderOutputSlot);

		const bool hooked = callback && decoderSlot && HookOutputCallback(callback) && HookDecoderOutput(decoderSlot);
		if (hooked)
			LOG_INFO("(PLAYBACK) Hooked the music decoder and the output callback" << std::endl);
		else
			LOG_ERROR("(PLAYBACK) Couldn't hook the game's playback; the metronome is silent and plugins can't process it" << std::endl);
		return hooked;
	}

	// The event that plays the current song, empty before the first one.
	std::string SongEvent() {
		const std::string key = GameState::GetSongKey();
		return key.empty() ? key : "Play_" + key;
	}

	bool Accepted(AKRESULT result) {
		return result == AK_Success || result == AK_PartialSuccess;
	}

	bool SeekTo(float seconds) {
		const std::string event = SongEvent();
		if (event.empty())
			return false;

		const auto position = static_cast<AkTimeMs>(seconds * 1000.0f);
		const bool sought = Accepted(Wwise::SoundEngine::SeekOnEvent(event.c_str(), kSongGameObject, position, false));
		if (sought)
			SongTimer::SetGreyNoteTimer(seconds);
		return sought;
	}
}

bool GamePlayback::Install() {
	static const bool placed = Place();
	installed = placed;
	return installed;
}

void GamePlayback::Listen(const Listener& newListener) {
	installedListener = newListener;
	listener.store(&installedListener);
}

bool GamePlayback::IsHooked() {
	return installed;
}

// The song's event changes as soon as a song list plays another preview, so resuming goes to the one that was paused.
bool GamePlayback::PauseSong(bool paused) {
	const std::string event = paused || pausedEvent.empty() ? SongEvent() : pausedEvent;
	if (event.empty())
		return false;

	const AkActionOnEventType action = paused ? AkActionOnEventType_Pause : AkActionOnEventType_Resume;
	const bool accepted = Accepted(Wwise::SoundEngine::ExecuteActionOnEvent(event.c_str(), action, kSongGameObject));
	if (!paused)
		pausedEvent.clear();
	else if (accepted)
		pausedEvent = event;
	return accepted;
}

bool GamePlayback::RestartSong() {
	return SeekTo(0.0f);
}

std::optional<float> GamePlayback::SongTime() {
	float seconds = 0.0f;
	if (!SongSession::TryGetSongTime(seconds))
		return std::nullopt;

	return seconds;
}

bool GamePlayback::SeekSong(float seconds) {
	return GameState::Menus::IsInLASPlayingModes() && SeekTo(seconds);
}

void GamePlayback::LogStatus() {
	const int status = pendingStatus.exchange(0);
	if (status == 0) return;

	if (status & kOutputFormatUnsupported) LOG_ERROR("(Playback) The game's output format isn't supported; the metronome is silent and plugins can't process the mix" << std::endl);
	if (status & kListenerFaulted) LOG_ERROR("(Playback) Mixing the metronome's clicks failed and was switched off; the game's audio is unaffected" << std::endl);
}
