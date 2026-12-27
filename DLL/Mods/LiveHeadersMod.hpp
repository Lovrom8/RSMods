#pragma once

#include "../Framework/Framework.hpp"
#include "LiveHeaderSession.hpp"
#include "LiveHeaderWatcher.hpp"

#include <chrono>

// Song header edits show in the song list without restarting the game. A loose .hsan under Data\manifests
// overrides the packaged header of the same name; the strings it changes are written into the live Static.Songs.Headers
// database, deleting the file writes the packaged strings back, and an open song list is asked to refresh.
class LiveHeadersMod : public Framework::IMod {
public:
	MOD_ID(LiveHeadersMod)

	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnInitialize(Framework::ModContext& c) override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;

private:
	// Game thread, once per frame: the database is read by the game's own code on this thread, so it is written here.
	void ApplyOnGameThread();

	LiveHeaderWatcher watcher_;
	LiveHeaderEdits::Session session_;
	bool menuNoted_ = false;
	bool failed_ = false;
	std::uint32_t seenGeneration_ = 0;
	bool again_ = false;
	std::chrono::steady_clock::time_point againAt_{};
};
