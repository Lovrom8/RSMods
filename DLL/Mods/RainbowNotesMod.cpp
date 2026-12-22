#include "../stdafx.h"
#include "RainbowNotesMod.hpp"
#include "ExtendedRangeMode.hpp"
#include "../ExtendedRangePolicy.hpp"
#include "../SongSession.hpp"
#include "../D3D/D3D.hpp"
#include "../D3D/D3DHelper.hpp"
#include "../D3D/D3DHooks.hpp"
#include "DrawMeshTags.hpp"

using Framework::ModContext;
using Framework::DrawContext;
using Framework::DrawResult;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::SettingDefs;
using Framework::SettingDef;
namespace Setting = Settings::Setting;

SettingDefs RainbowNotesMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::RainbowNotesEnabled, "RainbowNotes", "Rainbow Notes")
			.Hint("Experimental.\nHow Pro are you? This makes all the notes constantly cycle through colors.")
			.Heading(Framework::SettingHeading::Colors),
		Framework::KeyBind(Setting::Key::RainbowNotes, "Rainbow Notes", "N"),
	};
}

bool RainbowNotesMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::RainbowNotesEnabled) || ERMode::IsRainbowNotesEnabled();
}


void RainbowNotesMod::OnInitialize(ModContext& c) {
	c.Commands().BindSetting(
		Setting::Key::RainbowNotes,
		KeyEdge::Up,
		Availability::Active,
		[](ModContext&, const KeyEvent&) {
			ERMode::ToggleRainbowNotes();
			D3DHooks::RecreateTextures = true;
		},
		// Also while cycling, so switching the setting off mid-cycle can't leave the key unable to stop it.
		[](const ModContext& context, const KeyEvent&) {
			return context.IsOn(Setting::RainbowNotesEnabled) || ERMode::IsRainbowNotesEnabled();
		},
		"Rainbow Notes");

	// Unified Rainbow Notes interceptor (top of note cluster: Rainbow > Twitch > Custom/ER).
	c.Draw().Register("RainbowNotes", DrawMesh::kPriorityRainbowNotes, DrawPath::Both, [](DrawContext& ctx) -> DrawResult {
		if (!ERMode::RainbowNotesEnabled.load(std::memory_order_relaxed)) return { DrawOutcome::Pass };

		ERMode::RefreshGameRamps(ctx.device);

		int h = ERMode::customNoteColorH.load(std::memory_order_relaxed);
		if (h < 0) return { DrawOutcome::Pass };
		const int count = static_cast<int>(ERMode::rainbowTextures.size());
		if (count <= 0) return { DrawOutcome::Pass };
		if (h >= count) h %= count;
		if (!ERMode::rainbowTextures[h]) return { DrawOutcome::Pass };

		const bool inLesson = ERMode::inLesson.load(std::memory_order_relaxed);
		const bool inSession = ERMode::inSessionMode.load(std::memory_order_relaxed);
		const bool liveSession = ExtendedRangePolicy::IsLiveSession(
			SongSession::GetChart(0), SongSession::GetChart(1), inLesson, inSession);
		if (ERMode::ClassifyStage1Texture(D3DHooks::stage1Texture) != ExtendedRangePolicy::RampKind::NotRamp) {
			if (liveSession)
				return { DrawOutcome::ReplaceTexture, 1, ERMode::rainbowTextures[h] };
			return { DrawOutcome::Pass };
		}

		if (!ctx.inSong && !inLesson && !inSession) return { DrawOutcome::Pass };

		if (ctx.path == DrawPath::Primitive) {
			if (DrawMesh::IsNoteTail(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, ERMode::rainbowTextures[h] };
			}
		}
		else { // Indexed
			if (DrawMesh::IsNoteHead(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, ERMode::rainbowTextures[h] };
			}
			if (DrawMesh::IsNoteStemOrAccent(ctx) && DrawMesh::IsNoteStemCrc(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, ERMode::rainbowTextures[h] };
			}
		}

		return { DrawOutcome::Pass };
	});
}

void RainbowNotesMod::OnSettingsChanged(ModContext& c) {
	if (!c.IsOn(Setting::RainbowNotesEnabled) && ERMode::IsRainbowNotesEnabled()) {
		ERMode::SetRainbowNotes(false);
	}
}

void RainbowNotesMod::OnDisabled(ModContext&) {
	if (ERMode::IsRainbowNotesEnabled()) {
		ERMode::SetRainbowNotes(false);
	}
}

static Framework::ModRegistrar<RainbowNotesMod> _rainbowNotesReg;
