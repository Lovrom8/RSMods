#include "../stdafx.h"
#include "../SongSession.hpp"
#include "SongAccuracyMod.hpp"
#include "../NoteData.h"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
namespace Setting = Settings::Setting;

namespace {
	constexpr char kP2Left[] = "SongAccuracyP2Left";
}

SettingDefs SongAccuracyMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::DisplayCurrentAccuracy, "DisplayCurrentAccuracy", "Display Current Accuracy")
			.Hint("Shows your current note-hit accuracy percentage on screen while playing.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Toggle(kP2Left, "Player 2 Accuracy on Left Side")
			.Default("off")
			.Hint("Places Player 2's accuracy readout on the left side of the screen instead of the right.")
			.Heading(Framework::SettingHeading::OnScreenInfo)
			.WithVisibleWhen(Setting::DisplayCurrentAccuracy)
	};
}

bool SongAccuracyMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::DisplayCurrentAccuracy);
}

float SongAccuracyMod::ReadAccuracy(unsigned playerIndex) {
	if (!GameState::Menus::IsInLearnASongModes() && !GameState::Menus::IsInScoreAttackModes())
		return 0.f;

	// Head-to-Head and Duet use Score Attack players behind the split-screen menu.
	const auto player = SongSession::GetCurrentPlayerPointer(playerIndex);
	const bool scoreAttack = SongSession::IsScoreAttackPlayer(player);
	const auto address = SongSession::GetNoteDataForPlayer(player, scoreAttack);
	if (scoreAttack) {
		ScoreAttackNoteData data;
		return MemUtil::TryRead(address, data) ? data.getAccuracy() : 0.f;
	}

	LearnASongNoteData data;
	return MemUtil::TryRead(address, data) ? data.getAccuracy() : 0.f;
}

void SongAccuracyMod::OnSongTick(ModContext& c) {
	Publish(c);
}

void SongAccuracyMod::OnMenuTick(ModContext& c) {
	Publish(c);
}

void SongAccuracyMod::Publish(ModContext& c) const {
	Framework::HudText snapshot;
	snapshot.visible = c.IsOn(Setting::DisplayCurrentAccuracy) &&
		GameState::IsInSong() &&
		SongSession::GetSongTime() != 0.f;
	bool hasPlayer2 = false;

	if (snapshot.visible) {
		hasPlayer2 = SongSession::GetCurrentPlayerPointer(1) != 0;
		const float accuracy = ReadAccuracy();
		std::stringstream ss;
		if (hasPlayer2)
			ss << "P1 ";
		ss << std::fixed << std::setprecision(2) << accuracy << "%";
		snapshot.text = ss.str();
	}

	Framework::HudText player2Snapshot;
	player2Snapshot.visible = snapshot.visible && hasPlayer2;
	if (player2Snapshot.visible) {
		std::stringstream ss;
		ss << "P2 " << std::fixed << std::setprecision(2) << ReadAccuracy(1) << "%";
		player2Snapshot.text = ss.str();
	}

	const auto player2Anchor = c.IsOn(kP2Left)
		? Framework::HudAnchor::MiddleLeft
		: Framework::HudAnchor::MiddleRight;

	c.Hud().Set("song-accuracy", { Framework::HudAnchor::TopRight, 10 }, std::move(snapshot));
	c.Hud().Set("song-accuracy-player2", { player2Anchor, 10 }, std::move(player2Snapshot));
}

static Framework::ModRegistrar<SongAccuracyMod> _songAccuracyReg;
