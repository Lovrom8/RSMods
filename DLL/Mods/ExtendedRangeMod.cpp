#include "../stdafx.h"
#include "ExtendedRangeMod.hpp"
#include "Midi.hpp"
#include "ExtendedRangeMode.hpp"
#include "../ExtendedRangePolicy.hpp"
#include "../D3D/D3D.hpp"
#include "../D3D/D3DHelper.hpp"
#include "../D3D/D3DHooks.hpp"
#include "DrawMeshTags.hpp"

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
			return context.IsOn(Setting::RainbowStringsEnabled);
		},
		"Rainbow Strings");

	c.Commands().BindSetting(
		Setting::Key::ToggleExtendedRange,
		KeyEdge::Up,
		Availability::Active,
		[](ModContext&, const KeyEvent&) {
			ERMode::UseERExclusivelyInThisSong = !ERMode::UseERExclusivelyInThisSong;
			GameState::ToggleCB(ERMode::UseERExclusivelyInThisSong);
		},
		{},
		"Toggle Extended Range");

	// Priority 20: Extended Range / Custom Colors note head, stems, and tail coloring.
	c.Draw().Register("ExtendedRangeNotes", 20, DrawPath::Both, [](DrawContext& ctx) -> DrawResult {
		// Lesson screens draw the same note geometry outside a song.
		const bool lesson = ERMode::UseCustomColorsInLesson.load(std::memory_order_relaxed);
		if (!lesson && !ctx.inSong) return { DrawOutcome::Pass };
		if (!lesson && (!ERMode::AttemptedERInThisSong || !ERMode::UseEROrColorsInThisSong)) return { DrawOutcome::Pass };

		LPDIRECT3DTEXTURE9 tex = NoteTextureForDraw();
		if (!tex) return { DrawOutcome::Pass };

		if (ctx.path == DrawPath::Primitive) {
			if (DrawMesh::IsNoteTail(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, tex };
			}
			return { DrawOutcome::Pass };
		}

		// DrawPath::Indexed
		if (DrawMesh::IsNoteHead(ctx)) {
			// The game's note color ramp is still bound here. Use Exact Colors rebuilds the textures from it,
			// which replaces tex, so pick it again.
			if (ERMode::CaptureNoteColorRamp(ctx.device) && Settings::IsOn(Setting::UseExactColors)) {
				ERMode::GenerateStringTextures(ctx.device);
				ERMode::GenerateNoteTextures(ctx.device);
				tex = NoteTextureForDraw();
				if (!tex)
					return { DrawOutcome::Pass };
			}

			return { DrawOutcome::ReplaceTexture, 1, tex };
		}

		// Note stems, bends, slides, and accents
		if (DrawMesh::IsNoteStemOrAccent(ctx)) {
			// If RainbowNotes is active, let RainbowNotes (Priority 10) own stems
			if (ERMode::RainbowNotesEnabled.load(std::memory_order_relaxed) && ERMode::customNoteColorH.load(std::memory_order_relaxed) > 0) {
				return { DrawOutcome::Pass };
			}

			if (DrawMesh::IsNoteStemCrc(ctx)) {
				return { DrawOutcome::ReplaceTexture, 1, tex };
			}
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
	s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
	D3DHooks::RecreateTextures = true;
	c.Draw().RequestTextureRelease();
}

void ExtendedRangeMod::OnShutdown(ModContext& c) {
	s_active = false;
	ERMode::UseCustomColorsInLesson.store(false, std::memory_order_relaxed);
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

// Edge: this mod became active in a song.
void ExtendedRangeMod::OnSongEnter(ModContext& c) {
	// Tuner detection must not bleed into the song.
	ERMode::AttemptedERInTuner = false;
	ERMode::UseERInTuner = false;
	tunerSettleUntil.reset();
	failedSongReads = 0;
	failedTunerReads = 0;

	if (ERMode::AttemptedERInThisSong) {
		UpdateNoteTexture(c);
		return;
	}

	// Arm the tuning-settle wait; OnSongTick runs the detection once it expires.
	songSettleUntil = SettleDeadline(c);
}

void ExtendedRangeMod::OnSongTick(ModContext& c) {
	if (songSettleUntil) {
		// The tuner and calibration screens have no song tuning to read; settle again once a song is up.
		if (GameState::Menus::IsInSongModeWithoutSong()) {
			songSettleUntil = SettleDeadline(c);
			return;
		}

		if (Clock::now() < *songSettleUntil) return; // Still settling - leave the strings alone.

		bool resolved = false;
		const bool useER = SongTuning::IsExtendedRangeSong(&resolved);
		const auto outcome = ExtendedRangePolicy::DecideDetection(resolved, resolved ? 0 : ++failedSongReads);
		if (outcome == ExtendedRangePolicy::DetectionOutcome::Retry) {
			songSettleUntil = Clock::now() + DetectionRetryTime;
			return;
		}
		songSettleUntil.reset();
		if (!resolved)
			LOG_INFO("(ER) Song tuning or reference pitch unreadable after " << failedSongReads << " reads; Extended Range off for this song" << std::endl);
		failedSongReads = 0;

		ERMode::UseERExclusivelyInThisSong = useER;
		ERMode::UseEROrColorsInThisSong =
			(c.IsOn(Setting::ExtendedRangeEnabled) && ERMode::UseERExclusivelyInThisSong) ||
			c.ColorMode() == StringColorMode::Custom ||
			(c.IsOn(Setting::SeparateNoteColors) && c.NoteColorMode() != NoteColorMode::Default);
		ERMode::AttemptedERInThisSong = true;
		if (resolved)
			LOG_INFO("(ER) Song detection resolved: extendedRange=" << useER << std::endl);
	}

	GameState::ToggleCB(ERMode::UseERExclusivelyInThisSong);
	UpdateNoteTexture(c);
	ApplyColors();
}

void ExtendedRangeMod::OnMenuTick(ModContext& c) {
	// Lessons use the menu lifecycle, but draw the same note geometry as songs.
	const bool lessonColors = GameState::Menus::IsInLessonModes()
		&& (c.ColorMode() == StringColorMode::Custom
			|| (c.IsOn(Setting::SeparateNoteColors) && c.NoteColorMode() != NoteColorMode::Default));
	if (ERMode::UseCustomColorsInLesson.exchange(lessonColors, std::memory_order_relaxed) != lessonColors) {
		LOG_INFO("(ER) Lesson custom note colours=" << lessonColors << std::endl);
		UpdateNoteTexture(c);
	}

	if (GameState::Menus::IsInPreSongTuner()) {
		// The tuner names its tuning straight away, so it is polled rather than waited on. Until it is decided
		// the strings are left alone; after that it keeps being read, and a different settled answer replaces it.
		if (!tunerSettleUntil) tunerSettleUntil = Clock::now();

		if (Clock::now() >= *tunerSettleUntil) {
			bool resolved = false;
			const bool useER = SongTuning::IsExtendedRangeTuner(&resolved, true);
			const bool settled = tunerReading.Feed(resolved, useER);

			if (ERMode::AttemptedERInTuner) {
				if (settled && useER != ERMode::UseERInTuner) {
					ERMode::UseERInTuner = useER;
					LOG_INFO("(ER) Tuner detection changed: extendedRange=" << useER << std::endl);
				}
				tunerSettleUntil = Clock::now() + TunerRecheckTime;
			}
			else if (settled) {
				failedTunerReads = 0;
				ERMode::UseERInTuner = useER;
				ERMode::AttemptedERInTuner = true;
				LOG_INFO("(ER) Tuner detection resolved: extendedRange=" << useER << std::endl);
				SongTuning::IsExtendedRangeTuner(nullptr); // Once, for the log: why it is or isn't Extended Range.
				tunerSettleUntil = Clock::now() + TunerRecheckTime;
			}
			else if (resolved) {
				tunerSettleUntil = Clock::now() + TunerPollTime; // Confirm it on the next poll.
			}
			else if (ExtendedRangePolicy::DecideDetection(false, ++failedTunerReads) == ExtendedRangePolicy::DetectionOutcome::GiveUp) {
				LOG_INFO("(ER) Tuner unreadable after " << failedTunerReads << " reads; Extended Range off for this tuner" << std::endl);
				failedTunerReads = 0;
				ERMode::UseERInTuner = false;
				ERMode::AttemptedERInTuner = true;
				tunerSettleUntil = Clock::now() + TunerRecheckTime;
			}
			else {
				tunerSettleUntil = Clock::now() + DetectionRetryTime;
			}
		}

		if (!ERMode::AttemptedERInTuner) return; // Not decided yet - leave the strings alone.
	}
	else if (GameState::currentMenu != "SelectionListDialog") {
		ERMode::AttemptedERInTuner = false;
		ERMode::UseERInTuner = false;
		tunerSettleUntil.reset();
		tunerReading.Reset();
		failedTunerReads = 0;
	}

	ApplyColors();
}

// Edge: this mod stopped being active in a song. Formerly the ER block of
// CleanupSongSpecificStates.
void ExtendedRangeMod::OnSongExit(ModContext&) {
	songSettleUntil.reset(); // The player may have backed out mid-settle.
	s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);

	if (ERMode::AttemptedERInThisSong) {
		ERMode::UseERExclusivelyInThisSong = false;
		ERMode::UseEROrColorsInThisSong = false;
		ERMode::AttemptedERInThisSong = false;
	}
}

void ExtendedRangeMod::OnSettingsChanged(ModContext& c) {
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
	if (!lesson && (!GameState::IsInSong() || !ERMode::AttemptedERInThisSong || !ERMode::UseEROrColorsInThisSong)) {
		s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
		return;
	}

	switch (c.NoteColorMode()) {
		case NoteColorMode::SameAsStrings:
			s_noteTexture.store(NoteTexture::StringColors, std::memory_order_relaxed);
			break;
		case NoteColorMode::Custom:
			if (c.IsOn(Setting::SeparateNoteColors))
				s_noteTexture.store(NoteTexture::NoteColors, std::memory_order_relaxed);
			else
				s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
			break;
		default:
			s_noteTexture.store(NoteTexture::None, std::memory_order_relaxed);
			break;
	}
}

// Render thread only: the textures are swapped and freed there, between draws.
LPDIRECT3DTEXTURE9 ExtendedRangeMod::NoteTextureForDraw() noexcept {
	switch (s_noteTexture.load(std::memory_order_relaxed)) {
		case NoteTexture::StringColors: return ERMode::customStringColorTexture;
		case NoteTexture::NoteColors:   return ERMode::customNoteColorTexture;
		default:                        return nullptr;
	}
}

// Always-on string coloring. Runs at the END of each phase tick so the flag updates above are visible to
// Toggle7StringMode in the same frame.
// DoRainbow() launches the rainbow animation on its own thread (it must not block MainThread, which
// also drains keybind commands, otherwise the effect could never be toggled back off).
void ExtendedRangeMod::ApplyColors() {
	// The string table is selected before it is written, including on screens with no note draws.
	const bool ownsScheme = Settings::IsOn(Setting::ExtendedRangeEnabled)
		|| Settings::GetStringColorMode() != StringColorMode::Default
		|| Settings::IsOn(Setting::SeparateNoteColors);
	const auto choice = ExtendedRangePolicy::ChooseScheme(ownsScheme,
		ERMode::AttemptedERInThisSong, ERMode::UseERExclusivelyInThisSong,
		ERMode::AttemptedERInTuner, ERMode::UseERInTuner,
		ERMode::UseCustomColorsInLesson.load(std::memory_order_relaxed));
	if (choice != ExtendedRangePolicy::SchemeChoice::Untouched)
		GameState::ToggleCB(choice == ExtendedRangePolicy::SchemeChoice::Extended);

	if (ERMode::IsRainbowEnabled() || ERMode::IsRainbowNotesEnabled())
		ERMode::DoRainbow();
	else
		ERMode::Toggle7StringMode();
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
