#include "../stdafx.h"
#include "MetronomeAudioHook.hpp"

#include <atomic>
#include <cmath>

#include "../GamePlayback.hpp"
#include "MetronomeSongClock.hpp"

using Metronome::ClickMixer;
using Metronome::OutputBuffer;
using Metronome::SongClock;

namespace {
	constexpr float kNoChartTime = -1e9f;
	constexpr double kChartTimeToleranceSeconds = 1.0; // The timer is read every 250 ms; the audio runs on meanwhile.

	ClickMixer* mixer = nullptr;
	SongClock songClock;
	std::atomic<float> chartTime = kNoChartTime;

	bool AgreesWithChartTime(const GamePlayback::DecodedBlock& block) {
		const double blockSeconds = static_cast<double>(block.positionStart) / block.sampleRate;
		return std::abs(blockSeconds - chartTime.load()) <= kChartTimeToleranceSeconds;
	}

	// Wwise's render thread. Tags the ring slot being rendered with the song position.
	void OnDecoded(const GamePlayback::DecodedBlock& block) {
		if (!mixer->IsSongStream(block.totalFrames, block.sampleRate) || !AgreesWithChartTime(block)) return;

		if (block.ringSlot)
			songClock.TagSlot(*block.ringSlot, block.positionStart, block.sampleRate);
	}

	// The device's audio thread, once per buffer. The clock counts every buffer, one that can't be mixed into included.
	void OnOutput(const GamePlayback::OutputBlock& block) {
		const Metronome::ClockReading clock = songClock.Read(block.ringSlot, block.frameCount, block.sampleRate);
		if (!block.format) return;

		mixer->MixInto(OutputBuffer{ block.samples, *block.format, block.channels, block.frameCount, block.sampleRate }, clock);
	}
}

void Metronome::AudioHook::Install(ClickMixer& clickMixer) {
	mixer = &clickMixer;
	GamePlayback::Listen({ &OnDecoded, &OnOutput });
	GamePlayback::Install();
}

bool Metronome::AudioHook::IsHooked() {
	return GamePlayback::IsHooked();
}

void Metronome::AudioHook::SetChartTime(float seconds) {
	chartTime.store(seconds);
}

void Metronome::AudioHook::ClearChartTime() {
	chartTime.store(kNoChartTime);
}
