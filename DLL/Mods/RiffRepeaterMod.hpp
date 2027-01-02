#pragma once

#include "../Framework/Framework.hpp"
#include "LoopMute.hpp"
#include "RiffRepeater.hpp"

#include <chrono>
#include <optional>
#include <string>

// Consolidates the Riff Repeater features that used to live in ModManager:
//   - LinearRiffRepeater: patches the RR speed logic to be linear, kept in sync with the setting.
//   - RRSpeedAboveOneHundred: enables >100% time stretch in a song and drops it when leaving to a non-score menu.
// Resolves song audio objects only while the >100% speed option needs them.
class RiffRepeaterMod : public Framework::IMod {
public:
	MOD_ID(RiffRepeaterMod)

	std::vector<std::string_view> ClaimsExclusive() const override { return { "song-speed" }; }

	void OnInitialize(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;     // Linear-speed patch sync (all phases, incl. startup/loading).
	void OnMenuTick(Framework::ModContext& c) override; // Drop >100% time stretch outside the score menus.
	void OnSongTick(Framework::ModContext& c) override; // Log the song id + apply >100% time stretch.
	void OnSongEnter(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;

	bool IsLimited() const override { return !learnASongHooksInstalled_; }

	Framework::SettingDefs Settings() const override;

private:
	void Rewind(const Framework::ModContext& c) const;
	void SetLoopStart(const Framework::KeyEvent& event);
	void SetLoopEnd(const Framework::KeyEvent& event);
	static void ChangeSpeed(const Framework::ModContext& c, const Framework::KeyEvent& event);
	void SyncLinearSpeeds(Framework::ModContext& c);
	void PublishHud(Framework::ModContext& c);
	void UpdateLoopState(Framework::ModContext& c);
	void SyncLoopMute(const Framework::ModContext& c);
	void UpdateSongID();
	void ResetSongLookup();
	void ResetRunState();
	void ClearLoop();
	bool SeekSong(AkTimeMs position, float greyNoteTime) const;

	float loopStart = 0.f;
	float loopEnd = 0.f;
	std::optional<std::chrono::steady_clock::time_point> loopSeekAt;  // Last seek back, until the timer is seen before loopEnd
	LoopMute loopMute_;
	bool linearPatchUnavailable_ = false;
	bool linearPatchFaulted_ = false;
	bool learnASongHooksInstalled_ = false;
	uintptr_t runPlayer_ = 0;
	bool confirmingExit_ = false;
	std::string songKey_;
	std::optional<std::chrono::steady_clock::time_point> lookupStarted_;
	std::chrono::steady_clock::time_point nextLookup_{};
	unsigned int lookupAttempts_ = 0;
	AKRESULT lookupResult_ = AK_IDNotFound;
	bool lookupExhausted_ = false;
};
