#include "stdafx.h"
#include "GamePlayback.hpp"

#include <atomic>
#include <mmreg.h>
#include <string>

#include "GameState.hpp"
#include "MemUtil.hpp"
#include "Offsets.hpp"
#include "SongSession.hpp"
#include "SongTimer.hpp"

using Framework::PlaybackBlock;
using Framework::SampleFormat;

namespace {
	constexpr AkUInt32 kAudiokineticCompanyId = 0;
	constexpr AkUInt32 kVorbisCodecId = 4;
	constexpr int kDecoderOutputVtableSlot = 10;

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

	constexpr unsigned char kOutputCallbackPrologue[] = { 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15 };

	// The callback's code up to its copy, with the import and jump addresses masked. Finds it in game versions whose
	// address isn't known (Learn & Play). The ring offsets stay literal: a differently laid out ring doesn't match.
	constexpr unsigned char kOutputCallbackSignature[] = {
		0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x1C, 0x57, 0x8D, 0x7E, 0x10, 0x57, 0xFF, 0x15, 0x00, 0x00, 0x00, 0x00, // EnterCriticalSection
		0x8B, 0x86, 0xAC, 0x00, 0x00, 0x00,       // read slot
		0x80, 0x7C, 0xC6, 0x2C, 0x00, 0x74, 0x00, // slot ready?
		0x8B, 0x44, 0xC6, 0x28, 0x85, 0xC0, 0x74, 0x00,
		0x8B, 0x4D, 0x0C, 0x85, 0xC9, 0x74, 0x00,
		0x0F, 0xB7, 0x96, 0xC6, 0x00, 0x00, 0x00, // block align
		0x0F, 0xAF, 0x15,
	};
	constexpr char kOutputCallbackMask[] = "xxxxxxxxxxxxxx????xxxxxxxxxxxx?xxxxxxx?xxxxxx?xxxxxxxxxx";
	static_assert(sizeof(kOutputCallbackMask) - 1 == sizeof(kOutputCallbackSignature));

	// Wwise's output ring, the output callback's userData. Read from the callback's code: it copies slot [+0xAC] of
	// the ring to the device and advances it; Wwise renders into slot [+0xA8].
	constexpr uintptr_t kRingWriteSlot = 0xA8;
	constexpr uintptr_t kRingReadSlot = 0xAC;
	constexpr uintptr_t kRingFormat = 0xBA; // WAVEFORMATEXTENSIBLE

	constexpr uint16_t kWaveFormatPcm = 1;
	constexpr uint16_t kWaveFormatFloat = 3;
	constexpr uint16_t kWaveFormatExtensible = 0xFFFE;

	enum StatusFlag : int {
		kCodecHookInstalled = 1 << 0,
		kFactoryHooked = 1 << 1,
		kFactoryHookFailed = 1 << 2,
		kDecoderHooked = 1 << 3,
		kDecoderHookFailed = 1 << 4,
		kOutputHookInstalled = 1 << 5,
		kOutputHookFailed = 1 << 6,
		kOutputFormatUnsupported = 1 << 7,
		kPluginsFaulted = 1 << 8,
		kListenerFaulted = 1 << 9,
		kOutputFoundBySignature = 1 << 10,
	};

	tRegisterCodec originalRegisterCodec = nullptr;
	AkCreateFileSourceCallback* originalFileFactory = nullptr;
	DecoderOutputFunction originalDecoderOutput = nullptr;
	OutputCallback originalOutputCallback = nullptr;

	GamePlayback::Listener installedListener;
	std::atomic<const GamePlayback::Listener*> listener = nullptr;

	std::atomic<bool> factoryHookAttempted = false;
	std::atomic<bool> decoderHookAttempted = false;
	std::atomic<bool> decoderHooked = false;
	std::atomic<uintptr_t> outputRing = 0;
	std::atomic<bool> pluginsFaulted = false;
	std::atomic<bool> listenerFaulted = false;
	std::atomic<bool> unsupportedFormatReported = false;
	std::atomic<int> pendingStatus = 0;

	// A fault here must not take down an audio thread: the game would wait for audio forever. Whoever faulted is left
	// out from then on instead.
	template <typename Body>
	void RunUnlessFaulted(std::atomic<bool>& faulted, StatusFlag flag, const Body& body) {
		if (faulted.load())
			return;

		__try {
			body();
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			faulted.store(true);
			pendingStatus.fetch_or(flag);
		}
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

		RunUnlessFaulted(pluginsFaulted, kPluginsFaulted, [&] { RunPluginsOnMusic(decoder, *output); });
		RunUnlessFaulted(listenerFaulted, kListenerFaulted, [&] { TellListenerDecoded(*output); });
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

	GamePlayback::OutputBlock DescribeOutput(uintptr_t ring, void* output, unsigned long frameCount, uint32_t playedSlot) {
		const auto* format = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(ring + kRingFormat);

		GamePlayback::OutputBlock block;
		block.samples = output;
		block.channels = format->Format.nChannels;
		block.frameCount = frameCount;
		block.sampleRate = format->Format.nSamplesPerSec;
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

		RunUnlessFaulted(pluginsFaulted, kPluginsFaulted, [&] {
			RunPluginsOnMix(DescribeOutput(ring, output, frameCount, playedSlot));
		});
		RunUnlessFaulted(listenerFaulted, kListenerFaulted, [&] {
			if (const GamePlayback::Listener* current = listener.load())
				current->output(DescribeOutput(ring, output, frameCount, playedSlot));
		});
		return result;
	}

	uintptr_t FindOutputCallback() {
		const uintptr_t known = Offsets::func_wwiseOutputCallback.Get();
		if (known != 0 && MemUtil::MatchesBytes(known, kOutputCallbackPrologue)) return known;

		const uintptr_t found = MemUtil::FindPattern<uintptr_t>(MemUtil::GetTextSectionAddress(), MemUtil::GetTextSectionLength(),
			const_cast<PBYTE>(kOutputCallbackSignature), kOutputCallbackMask);
		if (found != 0) pendingStatus.fetch_or(kOutputFoundBySignature);
		return found;
	}

	void HookOutputCallback() {
		const uintptr_t target = FindOutputCallback();
		if (target == 0) {
			pendingStatus.fetch_or(kOutputHookFailed);
			return;
		}

		originalOutputCallback = reinterpret_cast<OutputCallback>(DetourFunction(
			reinterpret_cast<PBYTE>(target), reinterpret_cast<PBYTE>(OutputCallbackHook)));
		pendingStatus.fetch_or(originalOutputCallback != nullptr ? kOutputHookInstalled : kOutputHookFailed);
	}

	// Every Vorbis file decoder shares one vtable, so hooking the first decoder's output covers them all.
	void HookDecoderOutput(IAkSoftwareCodec* decoder) {
		if (decoder == nullptr || decoderHookAttempted.exchange(true)) return;

		auto* vtable = *reinterpret_cast<uintptr_t**>(decoder);
		if (vtable == nullptr || MemUtil::IsBadReadPtr(vtable)) {
			pendingStatus.fetch_or(kDecoderHookFailed);
			return;
		}

		originalDecoderOutput = reinterpret_cast<DecoderOutputFunction>(DetourFunction(
			reinterpret_cast<PBYTE>(vtable[kDecoderOutputVtableSlot]), reinterpret_cast<PBYTE>(DecoderOutputHook)));
		decoderHooked.store(originalDecoderOutput != nullptr);
		pendingStatus.fetch_or(originalDecoderOutput != nullptr ? kDecoderHooked : kDecoderHookFailed);
	}

	IAkSoftwareCodec* __cdecl FileFactoryHook(void* context) {
		IAkSoftwareCodec* decoder = originalFileFactory(context);
		HookDecoderOutput(decoder);
		return decoder;
	}

	// The file factory makes decoders for streamed music; the bank factory, for menu sound effects.
	void HookFileFactory(AkCreateFileSourceCallback* fileFactory, AkCreateBankSourceCallback* bankFactory) {
		if (factoryHookAttempted.exchange(true)) return;

		if (fileFactory == nullptr || fileFactory == bankFactory) {
			pendingStatus.fetch_or(kFactoryHookFailed);
			return;
		}

		originalFileFactory = reinterpret_cast<AkCreateFileSourceCallback*>(DetourFunction(
			reinterpret_cast<PBYTE>(fileFactory), reinterpret_cast<PBYTE>(FileFactoryHook)));
		pendingStatus.fetch_or(originalFileFactory != nullptr ? kFactoryHooked : kFactoryHookFailed);
	}

	AKRESULT __cdecl RegisterCodecHook(AkUInt32 companyId, AkUInt32 codecId,
		AkCreateFileSourceCallback fileFactory, AkCreateBankSourceCallback bankFactory) {
		if (companyId == kAudiokineticCompanyId && codecId == kVorbisCodecId)
			HookFileFactory(fileFactory, bankFactory);

		return originalRegisterCodec(companyId, codecId, fileFactory, bankFactory);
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
	if (originalRegisterCodec != nullptr) return originalOutputCallback != nullptr;

	const uintptr_t registerCodec = Wwise::Exports::func_Wwise_Sound_RegisterCodec.Get();
	if (registerCodec == 0 || MemUtil::IsBadReadPtr(reinterpret_cast<void*>(registerCodec))) {
		LOG_ERROR("(Playback) Couldn't find Wwise's RegisterCodec; the metronome is silent and plugins can't process music" << std::endl);
		return false;
	}

	originalRegisterCodec = reinterpret_cast<tRegisterCodec>(DetourFunction(
		reinterpret_cast<PBYTE>(registerCodec), reinterpret_cast<PBYTE>(RegisterCodecHook)));
	if (originalRegisterCodec == nullptr) {
		LOG_ERROR("(Playback) Couldn't hook Wwise's RegisterCodec; the metronome is silent and plugins can't process music" << std::endl);
		return false;
	}

	pendingStatus.fetch_or(kCodecHookInstalled);
	HookOutputCallback();
	return originalOutputCallback != nullptr;
}

void GamePlayback::Listen(const Listener& newListener) {
	installedListener = newListener;
	listener.store(&installedListener);
}

bool GamePlayback::IsHooked() {
	return decoderHooked.load() && originalOutputCallback != nullptr;
}

bool GamePlayback::PauseSong(bool paused) {
	const std::string event = SongEvent();
	if (event.empty())
		return false;

	const AkActionOnEventType action = paused ? AkActionOnEventType_Pause : AkActionOnEventType_Resume;
	return Accepted(Wwise::SoundEngine::ExecuteActionOnEvent(event.c_str(), action, kSongGameObject));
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

	if (status & kCodecHookInstalled) LOG_INFO("(Playback) Waiting for Wwise to register its Vorbis codec" << std::endl);
	if (status & kFactoryHooked) LOG_INFO("(Playback) Hooked the Vorbis file-source factory" << std::endl);
	if (status & kFactoryHookFailed) LOG_ERROR("(Playback) Couldn't hook the Vorbis file-source factory" << std::endl);
	if (status & kDecoderHooked) LOG_INFO("(Playback) Hooked the Vorbis decoder output" << std::endl);
	if (status & kDecoderHookFailed) LOG_ERROR("(Playback) Couldn't hook the Vorbis decoder output" << std::endl);
	if (status & kOutputHookInstalled)
		LOG_INFO("(Playback) Hooked Wwise's output callback" << (status & kOutputFoundBySignature ? ", found by its signature" : "") << std::endl);
	if (status & kOutputHookFailed) LOG_ERROR("(Playback) Couldn't find Wwise's output callback in this game version; the metronome is silent and plugins can't process the mix" << std::endl);
	if (status & kOutputFormatUnsupported) LOG_ERROR("(Playback) The game's output format isn't supported; the metronome is silent and plugins can't process the mix" << std::endl);
	if (status & kPluginsFaulted) LOG_ERROR("(Playback) A plugin's audio processing crashed, so all plugins' was switched off; the game's audio is unaffected" << std::endl);
	if (status & kListenerFaulted) LOG_ERROR("(Playback) Mixing the metronome's clicks failed and was switched off; the game's audio is unaffected" << std::endl);
}
