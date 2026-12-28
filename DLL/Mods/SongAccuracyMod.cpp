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

	constexpr Framework::HudSlot kPlayer1Slot{ "song-accuracy", { Framework::HudAnchor::TopRight, 10 } };
	constexpr Framework::HudSlot kPlayer2LeftSlot{ "song-accuracy-player2", { Framework::HudAnchor::MiddleLeft, 10 } };
	constexpr Framework::HudSlot kPlayer2RightSlot{ "song-accuracy-player2", { Framework::HudAnchor::MiddleRight, 10 } };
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
	const bool visible = c.IsOn(Setting::DisplayCurrentAccuracy) &&
		GameState::IsInSong() &&
		SongSession::GetSongTime() != 0.f;
	const auto& player2Slot = c.IsOn(kP2Left) ? kPlayer2LeftSlot : kPlayer2RightSlot;

	if (!visible) {
		kPlayer1Slot.Clear(c);
		player2Slot.Clear(c);
		return;
	}

	const bool hasPlayer2 = SongSession::GetCurrentPlayerPointer(1) != 0;
	std::stringstream p1;
	if (hasPlayer2)
		p1 << "P1 ";
	p1 << std::fixed << std::setprecision(2) << ReadAccuracy() << "%";
	kPlayer1Slot.Set(c, p1.str());

	if (!hasPlayer2) {
		player2Slot.Clear(c);
		return;
	}

	std::stringstream p2;
	p2 << "P2 " << std::fixed << std::setprecision(2) << ReadAccuracy(1) << "%";
	player2Slot.Set(c, p2.str());
}

static Framework::ModRegistrar<SongAccuracyMod> _songAccuracyReg;
