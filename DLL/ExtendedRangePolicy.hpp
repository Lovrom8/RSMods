#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include "StringState.h"

// Extended Range detection retries and colour-scheme choice, with no game calls, so both are testable.
namespace ExtendedRangePolicy {
	constexpr int Lowest(const std::array<unsigned char, 6>& strings, bool paddedBass) noexcept {
		const unsigned count = paddedBass ? 4u : 6u;
		int lowest = 24;
		for (unsigned i = 0; i < count; ++i) {
			const int offset = static_cast<signed char>(strings[i]);
			if (offset < lowest) lowest = offset;
		}
		return lowest;
	}

	struct TuningSummary {
		int lowest = 0;
		bool dropTuning = false;
		bool bass4 = false;
	};

	// True when the top two strings look like unconfigured bass padding (0 or +12).
	constexpr bool HasBassPadding(const std::array<unsigned char, 6>& strings) noexcept {
		return (strings[4] == 0 || strings[4] == 12)
			&& (strings[5] == 0 || strings[5] == 12);
	}

	constexpr bool IsDropTuning(const std::array<unsigned char, 6>& strings, bool bass4) noexcept {
		const int negateDrop = static_cast<signed char>(strings[0]) + 2;
		const unsigned count = bass4 ? 4u : 6u;
		for (unsigned i = 1; i < count; ++i) {
			if (static_cast<signed char>(strings[i]) != negateDrop)
				return false;
		}
		return true;
	}

	constexpr TuningSummary SummarizeTuning(const std::array<unsigned char, 6>& strings,
		bool onBassPath, bool fixBassTuning) noexcept {
		const bool bass4 = onBassPath || (fixBassTuning && HasBassPadding(strings));
		return { Lowest(strings, bass4), IsDropTuning(strings, bass4), bass4 };
	}

	// Nonstop Play can replace a chart without leaving gameplay.
	constexpr bool NewChart(unsigned previous, unsigned current) noexcept {
		return current != 0 && current != previous;
	}

	// Low B precedes the standard strings on both guitar and bass.
	constexpr unsigned ColorSlot(unsigned lane, bool extended) noexcept {
		return extended ? (lane == 0 ? 6u : lane - 1) : lane;
	}

	constexpr bool UseStringForPeg(bool tuner, int mode, int state) noexcept {
		const bool peg = state == PegsTuning || state == PegsInTune || state == PegsNotInTune;
		return tuner && mode == 1 && peg;
	}

	// The pre-song tuner, lessons, and session mode can use the colour manager before a song player exists.
	constexpr bool CanSelectScheme(bool hasPlayer, bool preSongTuner, bool lesson = false, bool sessionMode = false) noexcept {
		return hasPlayer || preSongTuner || lesson || sessionMode;
	}

	// The game keeps two shared colour tables and one table selector per player.
	constexpr unsigned ModeOffset(unsigned player) noexcept {
		return 0x348u + 4u * player;
	}

	// extended means the Zag ramp is configured. The game's UV selects its half on each draw.
	constexpr bool UseSongColors(bool settled, bool extended, bool customStrings, bool separateNotes) noexcept {
		return settled && (extended || customStrings || separateNotes);
	}

	// Unreadable tuning is retried about once a second, then the song or tuner is decided as not Extended Range.
	inline constexpr unsigned kMaxFailedReads = 10;

	enum class DetectionOutcome { Accept, Retry, GiveUp };

	// failedReads counts the unresolved reads so far, this one included. Resolved reads always accept.
	inline DetectionOutcome DecideDetection(bool resolved, unsigned failedReads) {
		if (resolved) return DetectionOutcome::Accept;
		return failedReads < kMaxFailedReads ? DetectionOutcome::Retry : DetectionOutcome::GiveUp;
	}

	// A chart with a reference pitch this low (A220) sounds an octave under its written tuning, as low bass charts do.
	inline constexpr int kOctaveDownReference = 260;

	// Is a tuning low enough for Extended Range? lowest and threshold are semitones from E standard. A drop tuning
	// counts from the threshold when the player allows it, otherwise only once its other five strings are that low too.
	inline bool IsLowEnough(int lowest, bool dropTuning, int threshold, bool allowDropTunings) {
		const bool wholeTuningCounts = !dropTuning || allowDropTunings;
		return lowest <= (wholeTuningCounts ? threshold : threshold - 2);
	}

	// Extended Range or not, or nullopt when that depends on a reference pitch that could not be read. The reference
	// only ever lowers a tuning, so one that is already low enough needs no reference. The game has none in
	// Disconnected mode.
	inline std::optional<bool> DecideTuning(int lowest, bool dropTuning, int threshold, bool allowDropTunings,
		std::optional<int> reference) {
		if (IsLowEnough(lowest, dropTuning, threshold, allowDropTunings)) return true;
		if (!reference) return std::nullopt;

		return *reference <= kOctaveDownReference
			&& IsLowEnough(lowest - 12, dropTuning, threshold, allowDropTunings);
	}

	// The tuner is read every poll instead of after a fixed wait. One read can catch the tuner mid-update, so an
	// answer counts once two resolved reads in a row agree; an unresolved read starts over.
	struct StableReading {
		bool hasCandidate = false;
		bool candidate = false;

		// True when value is settled: the previous read was resolved and gave the same answer.
		bool Feed(bool resolved, bool value) {
			if (!resolved) {
				hasCandidate = false;
				return false;
			}

			const bool settled = hasCandidate && candidate == value;
			hasCandidate = true;
			candidate = value;
			return settled;
		}

		void Reset() { hasCandidate = false; }
	};

	// What the custom-colour scheme should be before the string table is written.
	enum class SchemeChoice { Untouched, Extended, Default };

	// Song beats tuner, tuner beats lesson; manual override beats all of them.
	inline SchemeChoice ChooseScheme(bool ownsScheme, bool songAttempted, bool songExtended,
		bool tunerAttempted, bool tunerExtended, bool lesson,
		std::optional<bool> manualOverride = std::nullopt) {
		if (manualOverride) return *manualOverride ? SchemeChoice::Extended : SchemeChoice::Default;
		if (!ownsScheme) return SchemeChoice::Untouched;
		if (songAttempted) return songExtended ? SchemeChoice::Extended : SchemeChoice::Default;
		if (tunerAttempted) return tunerExtended ? SchemeChoice::Extended : SchemeChoice::Default;
		if (lesson) return SchemeChoice::Default;
		return SchemeChoice::Untouched;
	}

	// Three ramp variants so single-player, lessons, and same-scheme split-screen update already-spawned
	// sustain tails and chord sustains immediately on scheme switches without waiting for new spawns.
	enum class RampVariant { NormalOnly = 0, ExtendedOnly = 1, Split = 2 };

	constexpr RampVariant SelectRampVariant(bool multiplayer, int p1Target, int p2Target) noexcept {
		if (multiplayer && p1Target >= 0 && p2Target >= 0 && p1Target != p2Target)
			return RampVariant::Split;
		const int active = p1Target >= 0 ? p1Target : p2Target;
		return active == 1 ? RampVariant::ExtendedOnly : RampVariant::NormalOnly;
	}

	// Classification of a Gamebryo NiTexture ramp candidate from the engine's global texture list.
	enum class RampKind { NotRamp, Note, Additive, EmbeddedRamp };

	constexpr bool AsciiIEquals(const char* a, const char* b) noexcept {
		if (!a || !b) return false;
		for (;; ++a, ++b) {
			char x = *a;
			char y = *b;
			if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
			if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
			if (x != y) return false;
			if (!x) return true;
		}
	}

	// Matches note_gradient_map.dds and gradient_map_additive.dds by basename, ASCII case-insensitive.
	constexpr RampKind ClassifyRampFilename(const char* filename) noexcept {
		if (!filename || !filename[0]) return RampKind::NotRamp;
		const char* base = filename;
		for (const char* p = filename; *p; ++p) {
			if (*p == '/' || *p == '\\')
				base = p + 1;
		}
		if (AsciiIEquals(base, "note_gradient_map.dds"))
			return RampKind::Note;
		if (AsciiIEquals(base, "gradient_map_additive.dds"))
			return RampKind::Additive;
		return RampKind::NotRamp;
	}

	// Keep lesson colours alive across pause and overlay menus until the user leaves lessons.
	constexpr bool KeepLessonActive(std::string_view menu, bool wasInLesson, bool hasPlayer) noexcept {
		if (menu == "GuidedExperience_Game" || menu == "GuidedExperience_Pause")
			return true;
		if (!wasInLesson)
			return false;
		if (menu == "MainMenu" || menu == "LessonsMenu" || menu == "LearnASong_SongList"
			|| menu == "NonStopPlay_SongList" || menu == "ScoreAttack_SongList"
			|| menu == "SessionMode_Main" || menu == "Guitarcade_Main" || menu == "MP_Main")
			return false;
		if (hasPlayer || menu == "GETuner" || menu == "PreGame_GETuner"
			|| menu == "GECalibrationMeter" || menu == "SelectionListDialog"
			|| menu == "MixerMenu" || menu == "HelpList" || menu == "SideList"
			|| menu == "Tuner")
			return true;
		return false;
	}

	// True while a song chart, lesson, or session mode is active, even when Pause / Riff Repeater / popup menus are open.
	constexpr bool IsLiveSession(unsigned p1Chart, unsigned p2Chart, bool inLesson, bool inSessionMode = false) noexcept {
		return p1Chart != 0 || p2Chart != 0 || inLesson || inSessionMode;
	}

	// Batch limit for color writes to stay well below MemUtil::PreparedPatchSet::MaxSites (64).
	inline constexpr size_t kColorPatchBatchLimit = 48;

	// RSXR interop: optional dinput8.dll export returning the active string count for a player (0 = stock chart).
	using RsxrPlayerStringCountFn = int(__cdecl*)(int playerIndex);

	// Skip RSMods ER activation when RSXR reports a non-zero string count for the player.
	constexpr bool ShouldSkipExtendedRangeForRsxr(int stringCount) noexcept {
		return stringCount != 0;
	}

	inline bool ShouldSkipExtendedRangeForRsxr(RsxrPlayerStringCountFn fn, int playerIndex) noexcept {
		return fn != nullptr && ShouldSkipExtendedRangeForRsxr(fn(playerIndex));
	}

	// Default low-B colors in 0x00RRGGBB format.
	inline constexpr uint32_t kZagLowBColor = 0x0000C68Eu;     // Zag low-B teal (0, 198, 142)
	inline constexpr uint32_t kDefaultLowBColor = 0x00C12A2Au; // Stock colorblind string 0 ("C12A2A")

	constexpr uint32_t PackRgb24(float r, float g, float b) noexcept {
		auto toByte = [](float value) noexcept -> uint32_t {
			if (value <= 0.0f) return 0u;
			if (value >= 1.0f) return 255u;
			return static_cast<uint32_t>(value * 255.0f + 0.5f);
		};
		return (toByte(r) << 16u) | (toByte(g) << 8u) | toByte(b);
	}

	constexpr uint32_t ResolveLowBColor(bool isZag, bool isCustom, bool hasCustomColor, uint32_t customColorRgb) noexcept {
		if (isZag)
			return kZagLowBColor;
		if (isCustom && hasCustomColor)
			return customColorRgb & 0x00FFFFFFu;
		return kDefaultLowBColor;
	}
}
