#include "../stdafx.h"
#include "InSongTunerMod.hpp"

#include <cmath>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabledSetting[] = "ShowInSongTuner";
	constexpr char kTag[] = "IN-SONG TUNER";

	// The note detector root global both getters load; the byte checks hold it.
	constexpr std::uint32_t kRootSeptember2022 = 0x0135F57C;
	constexpr std::uint32_t kRootLearnAndPlayRva = 0x00F6057C;

	// Player 1's NoteDetection::GetTuningNote, read instead of called: root +0x10 is the detector, its +0x4 DSP
	// holds the tuning pitch at +0xD98, and the pitch counts only while its +0x8 analysis DSP has peak +0xD94 at
	// least 10 and level +0xCE8 at least -70 dB. Returns -1.0, as the game does, when there is no pitch.
	float ReadTuningNote(std::uint32_t rootGlobal) {
		std::uint32_t root = 0, detector = 0, dsp = 0, analysis = 0, analysisDsp = 0;
		if (!MemUtil::TryRead(rootGlobal, root) || !root
			|| !MemUtil::TryRead(root + 0x10, detector) || !detector
			|| !MemUtil::TryRead(detector + 0x4, dsp) || !dsp
			|| !MemUtil::TryRead(detector + 0x8, analysis) || !analysis
			|| !MemUtil::TryRead(analysis + 0x4, analysisDsp))
			return -1.0f;

		if (analysisDsp) {
			float peak = 0.0f, level = 0.0f;
			if (!MemUtil::TryRead(analysisDsp + 0xD94, peak) || !MemUtil::TryRead(analysisDsp + 0xCE8, level)
				|| !(peak >= 10.0f) || !(level >= -70.0f))
				return -1.0f;
		}

		float midi = -1.0f;
		return MemUtil::TryRead(dsp + 0xD98, midi) && std::isfinite(midi) ? midi : -1.0f;
	}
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
	Publish(c, display_.Update(static_cast<std::uint32_t>(GetTickCount()), ReadTuningNote(rootGlobal_)));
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
