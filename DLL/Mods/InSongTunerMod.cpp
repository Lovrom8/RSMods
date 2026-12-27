#include "../stdafx.h"
#include "InSongTunerMod.hpp"

#include "../GameReads/TuningPitchReads.hpp"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabledSetting[] = "ShowInSongTuner";
	constexpr char kTag[] = "IN-SONG TUNER";

	// The note detector root global both getters load; the byte checks hold it.
	constexpr std::uint32_t kRootSeptember2022 = 0x0135F57C;
	constexpr std::uint32_t kRootLearnAndPlayRva = 0x00F6057C;
}

SettingDefs InSongTunerMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabledSetting, "Show In-Song Tuner")
			.Hint("While a song plays, shows the note you are playing and how many cents sharp (+) or flat (-) it is, "
				"so bends and intonation are visible.")
			.Heading(Framework::SettingHeading::OnScreenInfo)
	};
}

bool InSongTunerMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabledSetting);
}

void InSongTunerMod::OnEnabled(ModContext&) {
	display_.Reset();
	if (checked_)
		return;

	checked_ = true;
	const bool sites = GameVersion::CheckedSite(kTag, "tuning note", SeptSites::kTuningNote, LnpSites::kTuningNote) != 0
		&& GameVersion::CheckedSite(kTag, "tuning note DSP", SeptSites::kTuningNoteDsp, LnpSites::kTuningNoteDsp) != 0
		&& GameVersion::CheckedSite(kTag, "tuning note analysis", SeptSites::kTuningNoteAnalysis,
			LnpSites::kTuningNoteAnalysis) != 0;
	if (sites) {
		rootGlobal_ = GameVersion::IsLearnAndPlay()
			? static_cast<std::uint32_t>(GameVersion::ModuleBase()) + kRootLearnAndPlayRva
			: kRootSeptember2022;
	}
	if (rootGlobal_)
		LOG_INFO("(" << kTag << ") byte checks passed" << std::endl);
	else
		LOG_WARNING("(" << kTag << ") unavailable: byte checks failed" << std::endl);
}

void InSongTunerMod::OnSongTick(ModContext& c) {
	if (!rootGlobal_) {
		Publish(c, {});
		return;
	}

	c.RequestFastTick();
	const float pitch = TuningPitchReads::ReadTuningNote(MemUtil::LiveMemory(), rootGlobal_);
	Publish(c, display_.Update(static_cast<std::uint32_t>(GetTickCount()), pitch));
}

void InSongTunerMod::OnSongExit(ModContext& c) {
	display_.Reset();
	Publish(c, {});
}

void InSongTunerMod::Publish(ModContext& c, const std::string& text) const {
	Framework::HudText snapshot;
	snapshot.visible = !text.empty();
	snapshot.text = text;
	c.Hud().Set("in-song-tuner", { Framework::HudAnchor::HighwayLeft, 1 }, std::move(snapshot));
}

static Framework::ModRegistrar<InSongTunerMod> _inSongTunerReg;
