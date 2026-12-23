#pragma once

#include <atomic>
#include <chrono>
#include <d3d9.h>
#include <optional>
#include <vector>

#include "../ExtendedRangePolicy.hpp"
#include "../Framework/Framework.hpp"

// It is always enabled: the string-coloring pass runs every menu and song tick
// regardless of the ExtendedRangeEnabled toggle (that toggle only gates the
// in-song ER detection, which happens inside ERMode).
class ExtendedRangeMod : public Framework::IMod {
public:
	MOD_ID(ExtendedRangeMod)

	// No exclusive claim on "string-colors": this mod is always active, so holding it would block every
	// CrowdControl effect that takes it (rainbow strings, inverted strings, remove instrument) forever.
	// Rainbow strings takes priority over the ER colors inside ApplyColors, and those effects still
	// exclude each other through their own claims.

	Framework::SettingDefs Settings() const override;

	void OnInitialize(Framework::ModContext& c) override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnSongEnter(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;

	static void RegenerateTextures(IDirect3DDevice9* pDevice);
	static void ReleaseTextures();

private:
	// Which ERMode texture colours the notes. MainThread picks it; the interceptor looks the texture up at
	// draw time, on the render thread that regenerates and releases it, so it never sees a freed one.
	enum class NoteTexture { None, StringColors, NoteColors };

	static inline std::atomic<bool> s_active = false;
	static inline std::atomic<NoteTexture> s_noteTexture = NoteTexture::None;
	static inline std::atomic<ExtendedRangePolicy::RampVariant> s_rampVariant = ExtendedRangePolicy::RampVariant::Split;
	using Clock = std::chrono::steady_clock;

	// Tuning takes ~1.5s to settle before the game's numbers are trustworthy. This used to be a
	// blocking Sleep, but every hook runs on MainThread, which also drains keybind commands - so
	// blocking here froze every keybind and every other mod's tick for the duration. Instead we arm
	// a deadline and let the detection land on a later maintenance tick, holding off the colour pass
	// until then so nothing is recoloured off half-settled tuning (which is what the Sleep bought).
	static constexpr std::chrono::milliseconds TuningSettleTime{ 1500 };

	// Wait between reads of a tuning that could not be read yet. The number of reads is bounded by
	// ExtendedRangePolicy::kMaxFailedReads.
	static constexpr std::chrono::milliseconds DetectionRetryTime{ 1000 };

	// The pre-song tuner is read this often instead of after TuningSettleTime, so its colours apply in about
	// two polls (see ExtendedRangePolicy::StableReading).
	static constexpr std::chrono::milliseconds TunerPollTime{ 100 };
	// Once decided, the tuner is read again this often while it stays open, in case an early read was wrong.
	static constexpr std::chrono::milliseconds TunerRecheckTime{ 500 };

	struct Player {
		bool AttemptedERInTuner = false;
		bool UseERInTuner = false;
		bool UseERExclusivelyInThisSong = false;
		bool AttemptedERInThisSong = false;
		std::optional<Clock::time_point> songSettleUntil;
		std::optional<Clock::time_point> tunerSettleUntil;
		unsigned songChart = 0;
		unsigned failedSongReads = 0;
		unsigned failedTunerReads = 0;
		std::optional<bool> manualOverride;
		ExtendedRangePolicy::StableReading songReading;
		ExtendedRangePolicy::StableReading tunerReading;
	};
	Player players[2];
	bool multiplayer = false;

	void BeginSong(const Framework::ModContext& c, unsigned index, bool carryTuner = false);
	void PollSong(Framework::ModContext& c, unsigned index);
	void PollTuner(Framework::ModContext& c, unsigned index);
	std::vector<float> textureInputs; // The settings the last regen request was for (MainThread).

	void ApplyColors(bool manual = false);
	void UpdateNoteTexture(const Framework::ModContext& c);
	static LPDIRECT3DTEXTURE9 NoteTextureForDraw() noexcept;
	static Clock::time_point SettleDeadline(const Framework::ModContext& c);
	static bool SkipTuningSettle(const Framework::ModContext& c);
};
