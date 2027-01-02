#include "../stdafx.h"
#include "ExtendedRangeMod.hpp"
#include "Midi.hpp"
#include "ExtendedRangeMode.hpp"
#include "../ExtendedRangePolicy.hpp"
#include "../D3D/D3D.hpp"
#include "../D3D/D3DHelper.hpp"
#include "../D3D/D3DHooks.hpp"
#include "DrawMeshTags.hpp"

#include "../SongSession.hpp"
#ifdef _DEBUG
#include "../GameReads/ExtendedRangeReads.hpp"
#include "../StringState.h"
#include <tuple>
#include <sstream>
#endif

using Framework::SettingDefs;
using Framework::SettingDef;
using Framework::Toggle;
using Framework::Numeric;
using Framework::String;
using Framework::ModContext;
using Framework::DrawContext;
using Framework::DrawResult;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Settings::StringColorMode;
using Settings::NoteColorMode;
namespace Setting = Settings::Setting;

namespace {
	// Everything ERMode::RegenerateTextures reads from the settings, flattened so a change is one comparison.
	std::vector<float> TextureInputs() {
		std::vector<float> inputs = {
			Settings::IsOn(Setting::ExtendedRangeEnabled) ? 1.0f : 0.0f,
			static_cast<float>(Settings::GetStringColorMode()),
			Settings::IsOn(Setting::SeparateNoteColors) ? 1.0f : 0.0f,
			Settings::IsOn(Setting::UseExactColors) ? 1.0f : 0.0f,
			static_cast<float>(Settings::GetNoteColorMode()),
			Settings::IsOn(Setting::RainbowNotesEnabled) ? 1.0f : 0.0f,
		};

		for (const bool cb : { false, true }) {
			for (const auto& c : Settings::GetStringColors(cb)) inputs.insert(inputs.end(), { c.r, c.g, c.b });
			for (const auto& c : Settings::GetNoteColors(cb)) inputs.insert(inputs.end(), { c.r, c.g, c.b });
		}

		return inputs;
	}

	// The lowest string's offset from E, in semitones: -2 is D, -12 an octave down.
	std::vector<SettingDef::ValueLabel> ThresholdLabels() {
		return {
			{ -2, "D" },
			{ -3, "C#" },
			{ -4, "C" },
			{ -5, "B" },
			{ -6, "A#" },
			{ -7, "A" },
			{ -8, "G#" },
			{ -9, "G" },
			{ -10, "F#" },
			{ -11, "F" },
			{ -12, "Octave Down" },
		};
	}
}

SettingDefs ExtendedRangeMod::Settings() const {
	return {
		Toggle(Setting::ExtendedRangeEnabled, "ExtendedRange", "Extended Range")
			.Hint("Alters the string and note colors to make it easier to play a 5-string bass or 7-string guitar.")
			.Heading(Framework::SettingHeading::Tuning),
		Toggle(Setting::ExtendedRangeDropTuning, "ExtendedRangeDropTuning", "Extended Range Drop Tuning")
			.Hint("By default we require a song to be in standard to trigger Extended Range.\nTurn this on if you want drop tunings to also trigger Extended Range.\n(Ex: if you drop to B but are playing Drop B, this will trigger Extended Range Mode.)")
			.WithVisibleWhen(Setting::ExtendedRangeEnabled),
		Toggle(Setting::ExtendedRangeFixBassTuning, "ExtendedRangeFixBassTuning", "Fix Bass Tuning")
			.Hint("Corrects bass tuning detection while Extended Range is active.")
			.WithVisibleWhen(Setting::ExtendedRangeEnabled),
		Numeric(Setting::ExtendedRangeMode, "Extended Range Mode Threshold")
			.Hint("Extended Range is enabled when the lowest string is tuned to the note defined here.\nSee Custom Colors - Colorblind mode for the colors used while in ER mode.")
			.Ini("Mod Settings", "ExtendedRangeModeAt")
			.Default("-5")
			.Range(-12, -2)
			.ValueLabels(ThresholdLabels())
			.WithVisibleWhen(Setting::ExtendedRangeEnabled),
		Numeric(Setting::CustomStringColors, "Custom String Colors")
			.Hint("Lets you define the string / note colors you want.\nSaves a normal set and a colorblind set.")
			.Ini("Toggle Switches", "CustomStringColors")
			.Default("0")
			.Range(0, 2)
			.EditedBy("Colors"),
		Toggle(Setting::SeparateNoteColors, "SeparateNoteColors", "Separate Note Colors")
			.Hint("Use a separate set of colors for notes, distinct from the string colors.")
			.EditedBy("Colors"),
		Toggle(Setting::UseExactColors, "UseExactColors", "Use Exact Colors")
			.Hint("Shade custom string and note colors the way the game shades its own, instead of the lighter look.")
			.EditedBy("Colors"),
		Numeric(Setting::SeparateNoteColorsMode, "Separate Note Colors Mode")
			.Hint("Which note color palette to use (normal or colorblind).")
			.Ini("Mod Settings", "SeparateNoteColorsMode")
			.Default("0")
			.Range(0, 2)
			.WithVisibleWhen(Setting::SeparateNoteColors)
			.EditedBy("Colors"),
		Toggle(Setting::RainbowStringsEnabled, "RainbowStrings", "Rainbow Strings")
			.Hint("Experimental.\nHow Pro are you? This makes the player's guitar strings constantly cycle through colors.")
			.Heading(Framework::SettingHeading::Colors),
		SettingDef{
			"StringColorsCustomEditor",
			{ "String Colors", "CustomEditor" },
			Framework::SettingType::String,
			"",
			"String & Note Color Editor",
			"Open the custom string and note color palette editor",
		}.WithEditor("StringColors")
			.Heading(Framework::SettingHeading::Colors)
			.EntryTitle("Custom Colors"),
		Framework::KeyBind(Setting::Key::RainbowStrings, "Rainbow Strings", "V").ListedUnder(Setting::RainbowStringsEnabled),
		Framework::KeyBind(Setting::Key::ToggleExtendedRange, "Toggle Extended Range", "E"),
	};
}

void ExtendedRangeMod::OnInitialize(ModContext& c) {
	c.Commands().BindSetting(
		Setting::Key::RainbowStrings,
		KeyEdge::Up,
		Availability::Active,
		[](ModContext&, const KeyEvent&) {
			ERMode::ToggleRainbowMode();
			if (!ERMode::RainbowEnabled) ERMode::ResetAllStrings();
		},
		[](const ModContext& context, const KeyEvent&) {
			return context.IsOn(Setting::RainbowStringsEnabled) || ERMode::IsRainbowEnabled();
		},
		"Rainbow Strings");

	c.Commands().BindSetting(
		Setting::Key::ToggleExtendedRange,
		KeyEdge::Up,
		Availability::Active,
		[this](ModContext& context, const KeyEvent&) {
			auto& player = players[0];
			const bool current = player.manualOverride.value_or(
				player.AttemptedERInThisSong ? player.UseERExclusivelyInThisSong
				: (player.AttemptedERInTuner ? player.UseERInTuner : false));
			const bool next = !current;
			player.manualOverride = next;
			if (multiplayer)
				players[1].manualOverride = next;
			if (ERMode::inLesson.load(std::memory_order_relaxed)) {
				const bool lessonColors = context.ColorMode() == StringColorMode::Custom
					|| (context.ColorMode() == StringColorMode::Zag && next)
					|| (context.IsOn(Setting::SeparateNoteColors) && context.NoteColorMode() != NoteColorMode::Default);
				ERMode::UseCustomColorsInLesson.store(lessonColors, std::memory_order_relaxed);
			}
			UpdateNoteTexture(context);
			ApplyColors(true);
		},
		{},
		"Toggle Extended Range");

	// Priority 20 (bottom of note cluster): Extended Range / Custom Colors note heads, stems, and tails.
	c.Draw().Register("ExtendedRangeNotes", DrawMesh::kPriorityExtendedRangeNotes, DrawPath::Both, [](DrawContext& ctx) -> DrawResult {
		ERMode::RefreshGameRamps(ctx.device);

		LPDIRECT3DTEXTURE9 tex = NoteTextureForDraw();
		if (!tex) return { DrawOutcome::Pass };

		const bool inLesson = ERMode::inLesson.load(std::memory_order_relaxed);
		const bool inSession = ERMode::inSessionMode.load(std::memory_order_relaxed);
		const bool liveSession = ExtendedRangePolicy::IsLiveSession(
			SongSession::GetChart(0), SongSession::GetChart(1), inLesson, inSession);
		const auto rampKind = ERMode::ClassifyStage1Texture(D3DHooks::stage1Texture);
		if (rampKind != ExtendedRangePolicy::RampKind::NotRamp) {
			if (!liveSession) return { DrawOutcome::Pass };
			return { DrawOutcome::ReplaceTexture, 1, tex };
		}

		// Fallback when the engine's texture list is unavailable or stage 1 is not a discovered ramp.
		const bool lesson = ERMode::UseCustomColorsInLesson.load(std::memory_order_relaxed);
		if (!lesson && !inSession && !ctx.inSong) return { DrawOutcome::Pass };

		if (ctx.path == DrawPath::Primitive) {
			if (DrawMesh::IsNoteTail(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, tex };
			}
			return { DrawOutcome::Pass };
		}

		// DrawPath::Indexed
		if (DrawMesh::IsNoteHead(ctx)) {
			// The game's note color ramp is still bound here. Exact colors rebuilds the textures from it,
			// which replaces tex, so pick it again.
			if (DrawMesh::IsPrimaryNoteHead(ctx) && !DrawMesh::IsNoteStemCrc(ctx)
				&& ERMode::CaptureNoteColorRamp(ctx.device)) {
				ERMode::GenerateStringTextures(ctx.device);
				ERMode::GenerateNoteTextures(ctx.device);
				tex = NoteTextureForDraw();
				if (!tex)
					return { DrawOutcome::Pass };
			}

			return { DrawOutcome::ReplaceTexture, 1, tex };
		}

		// Note stems, bends, slides, and accents
		if (DrawMesh::IsNoteStemOrAccent(ctx) && DrawMesh::IsNoteStemCrc(ctx)) {
			return { DrawOutcome::ReplaceTexture, 1, tex };
		}

		return { DrawOutcome::Pass };
	});

	c.Draw().RegisterTextureLifecycle(&ExtendedRangeMod::RegenerateTextures, &ExtendedRangeMod::ReleaseTextures);

	// Built on MainThread, where ApplyColors reads them; OnSettingsChanged keeps them current.
	ERMode::SetCustomColors();
}

void ExtendedRangeMod::OnEnabled(ModContext& c) {
	s_active = true;
	c.Draw().CancelTextureRelease();
	textureInputs = TextureInputs();
	D3DHooks::RecreateTextures = true;
}

void ExtendedRangeMod::OnDisabled(ModContext& c) {
	s_active = false;
	GameState::RestoreCB();
	ERMode::inLesson = false;
	ERMode::inSessionMode = false;
	ERMode::UseCustomColorsInLesson = false;
	s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
	D3DHooks::RecreateTextures = true;
	c.Draw().RequestTextureRelease();
}

void ExtendedRangeMod::OnShutdown(ModContext& c) {
	s_active = false;
	GameState::RestoreCB();
	ERMode::inLesson = false;
	ERMode::inSessionMode = false;
	ERMode::UseCustomColorsInLesson = false;
	s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
	c.Draw().RequestTextureRelease(); // The game still renders while it closes; free them on its thread.
	ERMode::StopRainbowThread();
}

void ExtendedRangeMod::RegenerateTextures(IDirect3DDevice9* pDevice) {
	if (!pDevice) return;

	if (!s_active) {
		ReleaseTextures();
		return;
	}

	ERMode::RegenerateTextures(pDevice);
}

void ExtendedRangeMod::ReleaseTextures() {
	ERMode::ReleaseTextures();
}

void ExtendedRangeMod::BeginSong(const ModContext& c, unsigned index, bool carryTuner) {
	auto& player = players[index];
	if (player.manualOverride) GameState::RestoreCB(index);

	const bool hadTuner = carryTuner && player.AttemptedERInTuner;
	const bool tunerER = player.UseERInTuner;
	player = {};
	player.AttemptedERInTuner = hadTuner;
	player.UseERInTuner = tunerER;
	player.songChart = SongSession::GetChart(index);
	const bool readyNow = SkipTuningSettle(c)
		|| (!c.IsOn(Setting::AutoTuneForSong) && SongTuning::GetCurrentTuning(false, index).has_value());
	player.songSettleUntil = readyNow ? Clock::now() : SettleDeadline(c);
#ifdef _DEBUG
	LOG_INFO("(ER) Song reset P" << index + 1 << " chart=" << player.songChart
		<< " carryTuner=" << hadTuner << " tunerER=" << tunerER << " readyNow=" << readyNow << std::endl);
#endif
}

void ExtendedRangeMod::OnSongEnter(ModContext& c) {
	ERMode::inLesson = false;
	ERMode::inSessionMode = false;
	ERMode::UseCustomColorsInLesson = false;
	multiplayer = GameState::IsMultiplayer();
	if (players[0].songChart == 0 || players[0].songChart != SongSession::GetChart(0))
		BeginSong(c, 0, true);
	if (multiplayer) {
		if (players[1].songChart == 0 || players[1].songChart != SongSession::GetChart(1))
			BeginSong(c, 1, true);
	}
	else {
		players[1] = {};
		GameState::RestoreCB(1);
	}
	UpdateNoteTexture(c);
}

void ExtendedRangeMod::PollSong(ModContext& c, unsigned index) {
	auto& player = players[index];
	if (ExtendedRangePolicy::NewChart(player.songChart, SongSession::GetChart(index))) {
		if (player.AttemptedERInThisSong) GameState::RestoreCB(index);
		BeginSong(c, index);
	}

	if (!player.songSettleUntil) return;
	c.RequestFastTick();
	if (GameState::Menus::IsInSongModeWithoutSong()) {
		player.songReading = {};
		player.songSettleUntil = SettleDeadline(c);
		return;
	}
	const auto now = Clock::now();
	if (now < *player.songSettleUntil) return;

	bool resolved = false;
	const bool useER = SongTuning::IsExtendedRangeSong(&resolved, index);
	const bool settled = player.songReading.Feed(resolved, useER);
	if (resolved && !settled) {
		player.songSettleUntil = now + TunerPollTime;
		return;
	}
	const auto outcome = ExtendedRangePolicy::DecideDetection(resolved, resolved ? 0 : ++player.failedSongReads);
	if (outcome == ExtendedRangePolicy::DetectionOutcome::Retry) {
		player.songSettleUntil = now + DetectionRetryTime;
		return;
	}

	player.songSettleUntil.reset();
	player.UseERExclusivelyInThisSong = useER;
	player.AttemptedERInThisSong = true;
	LOG_INFO("(ER) Song detection " << (resolved ? "resolved" : "unreadable") << " P" << index + 1
		<< " extendedRange=" << useER << std::endl);
}

void ExtendedRangeMod::OnSongTick(ModContext& c) {
	if (!multiplayer && GameState::IsMultiplayer()) {
		multiplayer = true;
		BeginSong(c, 1);
	}

	PollSong(c, 0);
	if (multiplayer) PollSong(c, 1);
	UpdateNoteTexture(c);
	ApplyColors();
}

void ExtendedRangeMod::PollTuner(ModContext& c, unsigned index) {
	auto& player = players[index];
	if (!player.AttemptedERInTuner) c.RequestFastTick();
	const auto now = Clock::now();
	if (player.tunerSettleUntil && now < *player.tunerSettleUntil) return;

	bool resolved = false;
	const bool useER = SongTuning::IsExtendedRangeTuner(&resolved, true, index);
	const bool settled = player.tunerReading.Feed(resolved, useER);
	player.tunerSettleUntil = now + TunerRecheckTime;
	if (settled) {
		if (player.AttemptedERInTuner && player.UseERInTuner == useER) return;
		LOG_INFO("(ER) Tuner detection " << (player.AttemptedERInTuner ? "changed" : "resolved")
			<< " P" << index + 1 << " extendedRange=" << useER << std::endl);
		SongTuning::IsExtendedRangeTuner(nullptr, false, index);
	}
	else if (player.AttemptedERInTuner) return;
	else if (resolved) {
		player.tunerSettleUntil = now + TunerPollTime;
		return;
	}
	else if (ExtendedRangePolicy::DecideDetection(false, ++player.failedTunerReads) == ExtendedRangePolicy::DetectionOutcome::Retry) {
		player.tunerSettleUntil = now + DetectionRetryTime;
		return;
	}
	else {
		LOG_INFO("(ER) Tuner unreadable P" << index + 1 << std::endl);
	}

	player.UseERInTuner = useER;
	player.AttemptedERInTuner = true;
}

void ExtendedRangeMod::OnMenuTick(ModContext& c) {
	// Lessons use the menu lifecycle, but draw the same note geometry as songs.
	const bool wasLesson = ERMode::inLesson.load(std::memory_order_relaxed);
	const bool hasPlayer = SongSession::GetCurrentPlayerPointer(0) != 0;
	const bool lesson = ExtendedRangePolicy::KeepLessonActive(GameState::currentMenu, wasLesson, hasPlayer);
	if (ERMode::inLesson.exchange(lesson) && !lesson) {
		players[0].manualOverride.reset();
		GameState::RestoreCB();
	}

	const bool sessionMode = GameState::Menus::IsInSessionModes();
	const bool prevSessionMode = ERMode::inSessionMode.exchange(sessionMode, std::memory_order_relaxed);
	if (prevSessionMode != sessionMode) {
		if (sessionMode) {
			if (!GameState::Menus::IsInMultiplayerTunerMenus() && !GameState::IsMultiplayer()) {
				multiplayer = false;
				players[1] = {};
				GameState::RestoreCB(1);
			}
		}
		else {
			players[0].manualOverride.reset();
			players[1].manualOverride.reset();
			GameState::RestoreCB();
		}
		UpdateNoteTexture(c);
	}

	const bool lessonColors = lesson
		&& (c.ColorMode() == StringColorMode::Custom
			|| (c.ColorMode() == StringColorMode::Zag && players[0].manualOverride.value_or(false))
			|| (c.IsOn(Setting::SeparateNoteColors) && c.NoteColorMode() != NoteColorMode::Default));
	if (ERMode::UseCustomColorsInLesson.exchange(lessonColors, std::memory_order_relaxed) != lessonColors) {
		LOG_INFO("(ER) Lesson custom note colours=" << lessonColors << std::endl);
		UpdateNoteTexture(c);
	}

	if (GameState::Menus::IsInPreSongTuner()) {
		const bool split = GameState::Menus::IsInMultiplayerTunerMenus();
		if (split != multiplayer) {
			GameState::RestoreCB();
			players[0] = {};
			players[1] = {};
			multiplayer = split;
		}
		PollTuner(c, 0);
		if (multiplayer) PollTuner(c, 1);
	}
	else if (players[0].tunerSettleUntil) {
		const bool keepTuner = GameState::currentMenu == "SelectionListDialog"
			|| GameState::Menus::IsInCalibrationMenus()
			|| GameState::currentMenu == "GETuner";
		if (!keepTuner) {
			GameState::RestoreCB();
			players[0] = {};
			players[1] = {};
			multiplayer = false;
		}
	}

	ApplyColors();
}

void ExtendedRangeMod::OnSongExit(ModContext&) {
	if (SongSession::GetChart(0) != 0 || SongSession::GetChart(1) != 0) return;
	s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
	players[0] = {};
	players[1] = {};
	multiplayer = false;
	GameState::RestoreCB();
}

void ExtendedRangeMod::OnSettingsChanged(ModContext& c) {
	if (!c.IsOn(Setting::RainbowStringsEnabled) && ERMode::IsRainbowEnabled()) {
		ERMode::RainbowEnabled.store(false);
		ERMode::ResetAllStrings();
	}

	if (!c.IsOn(Setting::ExtendedRangeEnabled) && c.ColorMode() == StringColorMode::Default) {
		players[0].manualOverride.reset();
		players[1].manualOverride.reset();
		GameState::RestoreCB();
	}

	ERMode::SetCustomColors(); // String colours only change through a settings update; ApplyColors reads them here.
	UpdateNoteTexture(c);

	// Regenerate only when what the textures are built from changed (an in-game colour or toggle edit);
	// a regen rebuilds every mod's textures, including the 180 rainbow ones.
	auto inputs = TextureInputs();
	if (s_active && inputs != textureInputs) {
		textureInputs = std::move(inputs);
		D3DHooks::RecreateTextures = true;
	}
}

void ExtendedRangeMod::UpdateNoteTexture(const ModContext& c) {
	const bool lesson = ERMode::UseCustomColorsInLesson.load(std::memory_order_relaxed);
	const bool sessionMode = ERMode::inSessionMode.load(std::memory_order_relaxed);
	const bool liveSong = GameState::IsInSong()
		|| SongSession::GetChart(0) != 0 || SongSession::GetChart(1) != 0;
	const bool separate = c.IsOn(Setting::SeparateNoteColors);
	const bool settled = players[0].AttemptedERInThisSong || players[1].AttemptedERInThisSong
		|| players[0].AttemptedERInTuner || players[1].AttemptedERInTuner
		|| players[0].manualOverride.has_value() || players[1].manualOverride.has_value()
		|| sessionMode;
	const bool useColors = ExtendedRangePolicy::UseSongColors(settled,
		c.ColorMode() == StringColorMode::Zag, c.ColorMode() == StringColorMode::Custom,
		separate && c.NoteColorMode() == NoteColorMode::Custom);
	if (!lesson && !sessionMode && (!liveSong || !useColors)) {
		s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
		return;
	}
	if (sessionMode && !useColors) {
		s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
		return;
	}

	switch (separate ? c.NoteColorMode() : NoteColorMode::SameAsStrings) {
		case NoteColorMode::SameAsStrings:
			s_noteTexture.store(NoteTexture::StringColors, std::memory_order_relaxed);
			break;
		case NoteColorMode::Custom:
			s_noteTexture.store(NoteTexture::NoteColors, std::memory_order_relaxed);
			break;
		default:
			s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
			break;
	}
}

// Render thread only: the textures are swapped and freed there, between draws.
LPDIRECT3DTEXTURE9 ExtendedRangeMod::NoteTextureForDraw() noexcept {
	const size_t variant = static_cast<size_t>(s_rampVariant.load(std::memory_order_relaxed));
	switch (s_noteTexture.load(std::memory_order_relaxed)) {
		case NoteTexture::StringColors: return ERMode::customStringColorTextures[variant];
		case NoteTexture::NoteColors:   return ERMode::customNoteColorTextures[variant];
		default:                        return nullptr;
	}
}

// Always-on string coloring. Runs at the END of each phase tick so the flag updates above are visible to
// Toggle7StringMode in the same frame.
// DoRainbow() launches the rainbow animation on its own thread (it must not block MainThread, which
// also drains keybind commands, otherwise the effect could never be toggled back off).
void ExtendedRangeMod::ApplyColors(bool manual) {
	const bool ownsScheme = Settings::IsOn(Setting::ExtendedRangeEnabled)
		|| Settings::GetStringColorMode() != StringColorMode::Default;
	const bool lesson = ERMode::UseCustomColorsInLesson.load() || ERMode::inLesson.load()
		|| ERMode::inSessionMode.load();
	const unsigned count = multiplayer ? 2u : 1u;
	int target[2] = { -1, -1 };
	for (unsigned i = 0; i < count; ++i) {
		const auto& player = players[i];
		const auto choice = ExtendedRangePolicy::ChooseScheme(ownsScheme || manual,
			player.AttemptedERInThisSong, player.UseERExclusivelyInThisSong,
			player.AttemptedERInTuner, player.UseERInTuner, lesson, player.manualOverride);
		if (choice != ExtendedRangePolicy::SchemeChoice::Untouched)
			target[i] = choice == ExtendedRangePolicy::SchemeChoice::Extended ? 1 : 0;
	}

	s_rampVariant.store(
		ExtendedRangePolicy::SelectRampVariant(multiplayer, target[0], target[1]),
		std::memory_order_relaxed);

	const bool rainbow = ERMode::IsRainbowEnabled();
	const bool preSongTuner = players[0].AttemptedERInTuner || players[1].AttemptedERInTuner;
	const bool published = !rainbow && ERMode::Toggle7StringMode(target[0], target[1], preSongTuner);
	for (unsigned i = 0; i < count; ++i) {
		if (target[i] < 0) continue;
#ifdef _DEBUG
		const auto manager = MemUtil::ReadPtr(Offsets::ptr_stringColor);
		const auto& memory = MemUtil::LiveMemory();
		const int before = ExtendedRangeReads::ModeOf(memory, manager, i);
#endif
		// Fail closed: do not flip the selector if publishing colors failed; retry next tick.
		if (published)
			GameState::ToggleCB(target[i] == 1, i);
#ifdef _DEBUG
		const int after = ExtendedRangeReads::ModeOf(memory, manager, i);
		const bool tuner = players[i].AttemptedERInTuner;
		const bool player = SongSession::GetCurrentPlayerPointer(i) != 0;
		auto state = std::tuple{ lesson, tuner, target[i], published, player, before, after, manager };
		static std::optional<decltype(state)> last[2];
		if (last[i] == state) continue;
		last[i] = state;
		const auto colour = [&](int row) {
			const auto address = ExtendedRangeReads::StockColor(memory, manager, after, 0, row);
			const auto rgb = memory.Read<RSColor>(address);
			if (!rgb) return std::string("unreadable");
			std::ostringstream out;
			out << rgb->r << ',' << rgb->g << ',' << rgb->b;
			return out.str();
		};
		LOG_INFO("(ER) " << (lesson ? "Lesson" : tuner ? "Tuner" : "Song") << " colours P" << i + 1
			<< " target=" << target[i] << " published=" << published << " player=" << player
			<< " selector=" << before << "->" << after << " enabled=" << colour(Enabled)
			<< " glow=" << colour(Glow) << " peg=" << colour(PegsTuning) << std::endl);
#endif
	}
	if (published)
		ERMode::RefreshStandalonePegSets();
	if (rainbow || ERMode::IsRainbowNotesEnabled()) ERMode::DoRainbow();
}

// When the detection may run. Zero-length when the wait is skipped, so it lands on this same tick.
ExtendedRangeMod::Clock::time_point ExtendedRangeMod::SettleDeadline(const ModContext& c) {
	const auto wait = SkipTuningSettle(c) ? std::chrono::milliseconds::zero() : TuningSettleTime;

	return Clock::now() + wait;
}

// Skip the tuning-settle wait once MIDI has auto-tuned in the pre-song tuner: the pedal tuning is
// already applied and the game's tuning numbers are stable. MidiMod owns and latches this flag.
bool ExtendedRangeMod::SkipTuningSettle(const ModContext&) {
	return Midi::appliedTunerAutoTune;
}

static Framework::ModRegistrar<ExtendedRangeMod> _extendedRangeReg;
