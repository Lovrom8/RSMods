#pragma once

#include <array>
#include <atomic>
#include <cfloat>
#include <cstdint>
#include <vector>

#include "../Framework/Framework.hpp"

/// <summary>
/// White dots under the phrase skyline, one at each missed note's place in the song.
///
/// The game keeps running totals of notes hit and missed, not a per-note record, so each frame the
/// mod compares the missed total with the last frame's and puts a dot at the song time of every new
/// miss. Where the skyline sits on screen comes from the game's own skyline draws, so the dots follow
/// it through resolution and ultrawide changes and disappear with it.
///
/// Everything except the setting and the log hand-off runs on the render thread.
/// </summary>
class MissedNoteDotsMod final : public Framework::IMod {
public:
	MOD_ID(MissedNoteDotsMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnInitialize(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;

	struct PhraseIteration {
		int32_t phraseId;
		float start;
		float next;
		int32_t difficulty[3];
	};

	struct Bounds {
		float left = FLT_MAX;
		float right = -FLT_MAX;
		float top = FLT_MAX;
		float bottom = -FLT_MAX;

		bool Valid() const { return right > left && bottom > top; }
		void Add(float x, float y);
	};

	// One phrase bar's horizontal extent on screen.
	struct Slot {
		float left;
		float right;
	};

private:
	Framework::DrawResult OnDraw(Framework::DrawContext& ctx);
	void MeasureDraw(Framework::DrawContext& ctx, int part);
	void OnFrame();
	void CloseFrameBounds();
	void AddSlot(float left, float right);
	void MatchSlotsToPhrases();
	float TimeToX(float time) const;
	void FollowSong();
	void TrackMisses();
	void DrawDots() const;

	// Render thread -> MainThread log lines. Single producer, single consumer, fixed slots: the
	// render thread formats into a slot and never allocates or locks.
	void Log(const char* format, ...);
	void FlushLog();

	static constexpr size_t kLogSlots = 64;
	static constexpr size_t kLogLength = 512;
	std::array<std::array<char, kLogLength>, kLogSlots> logSlots_{};
	std::atomic<size_t> logWritten_{ 0 };
	std::atomic<size_t> logRead_{ 0 };

	// Song.
	uintptr_t songObject_ = 0;
	float songLength_ = 0.f;
	float timeStart_ = 0.f;
	std::vector<PhraseIteration> iterations_;

	// Misses.
	std::vector<float> dots_;
	int32_t lastMissed_ = -1;
	int32_t lastHit_ = -1;

	// Skyline geometry: the phrase bars and the section line.
	static constexpr size_t kMaxSlots = 512;
	std::array<Bounds, 2> frameBounds_{};
	std::array<Slot, kMaxSlots> frameSlots_{};
	size_t frameSlotCount_ = 0;
	Bounds skyline_{};
	std::array<Slot, kMaxSlots> slots_{};
	size_t slotCount_ = 0;
	float dotsTop_ = 0.f;

	// Phrase bar i shows phrase iteration firstMatched_ + i, when the bars could be matched to them.
	bool slotsMatched_ = false;
	size_t firstMatched_ = 0;

	bool measuringThisFrame_ = true;
	bool skylineDrawnThisFrame_ = false;
	int framesSinceSkyline_ = 1000;
	unsigned int frameNumber_ = 0;
	unsigned int lastMeasuredFrame_ = 0;
};
