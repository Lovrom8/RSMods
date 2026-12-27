#include "../stdafx.h"
#include "LiveHeadersMod.hpp"

#include "../GameFolderPath.hpp"
#include "EnumerationMod.hpp"
#include "LiveHeaderDatabase.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "LiveHeadersEnabled";
	constexpr auto kRetryPeriod = std::chrono::seconds{ 1 };

	// Runs on the render thread, which must not log: MainThread writes these lines out on its tick.
	void QueueNotes(const LiveHeaderEdits::Session::Outcome& outcome) {
		for (const auto& note : outcome.notes)
			Framework::RenderLog().Write("LIVE HEADERS", "%s%s", note.problem ? "warning: " : "", note.text.c_str());
	}
}

SettingDefs LiveHeadersMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Live Song Header Edits")
			.Default("on")
			.Hint("A song header (.hsan) in the game's Data\\manifests folder overrides the installed one. With this on, "
				"changes to its text, such as a song's title, show in the song list without restarting the game, and "
				"deleting the file brings the installed text back.\n"
				"Only the text of songs that are already installed can change. Turning this off stops watching the "
				"folder; titles already changed stay until the game restarts.")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool LiveHeadersMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled) && LiveHeaderDatabase::Available();
}

void LiveHeadersMod::OnInitialize(ModContext& c) {
	c.Draw().RegisterFrame([this](IDirect3DDevice9*) { ApplyOnGameThread(); });
}

void LiveHeadersMod::OnEnabled(ModContext&) {
	watcher_.Start(PathNextToGame(L"Data"));
	LOG_INFO("(LIVE HEADERS) Watching Data\\manifests for song headers" << std::endl);
}

void LiveHeadersMod::OnDisabled(ModContext&) {
	watcher_.Stop();
}

void LiveHeadersMod::OnShutdown(ModContext&) {
	watcher_.Stop();
}

void LiveHeadersMod::OnMenuTick(ModContext&) {
	if (menuNoted_)
		return;

	menuNoted_ = true;
	watcher_.NoteMenuReached();
}

void LiveHeadersMod::ApplyOnGameThread() {
	const std::uint32_t generation = watcher_.Generation();
	const auto now = std::chrono::steady_clock::now();
	const bool newFiles = generation != seenGeneration_;
	const bool retryDue = again_ && now >= againAt_;
	if (failed_ || (!newFiles && !retryDue))
		return;

	seenGeneration_ = generation;
	const auto files = watcher_.Latest();
	if (!files)
		return;

	// The database write has to run on this thread. Apply allocates, but only here: when the watcher published a
	// change or a write is being retried, never on a frame with nothing to do.
	const auto outcome = session_.Apply(*files, LiveHeaderDatabase::Write);
	QueueNotes(outcome);
	if (outcome.listChanged)
		EnumerationMod::RequestSongListRefresh();

	again_ = outcome.again;
	againAt_ = now + kRetryPeriod;
	failed_ = outcome.failed;
}

static Framework::ModRegistrar<LiveHeadersMod> _liveHeadersModReg;
