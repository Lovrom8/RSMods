#pragma once

#include "../../include/RSModsSdk.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "ProbeReport.hpp"

// The checks that go by what the player does in a song: whether RSMods and the game agree on it. MainThread only.
namespace Probe {
	// The notes RSMods says the player is shown and those the game judges have to be the same.
	class ShownCheck {
	public:
		void Restart() {
			*this = {};
		}

		[[nodiscard]] const std::vector<RSChartNote>& Notes() const { return now_.notes; }

		void Tick(const RSModsSdk::Context& ctx) {
			const auto time = ctx.SongTime();
			if (!time)
				return;

			ReadWhatChanged(ctx, *time);
			NotePassed(*time);
		}

		void OnNote(const RSNoteJudged& note, Report& report) {
			if (now_.number == 0 || judged_.size() == kEnough)
				return;

			judged_.push_back(note);
			shown_ += WasShown(note) ? 1 : 0;
			atHardest_ += Has(hardest_, note) ? 1 : 0;
			if (judged_.size() == kEnough)
				Settle(report);
		}

	private:
		static constexpr std::size_t kEnough = 40;
		// The game judges a note at most this many seconds after its time.
		static constexpr float kJudgedBy = 1.0f;

		RSModsSdk::ShownChart now_;
		RSModsSdk::ShownChart before_;
		float changedAt_ = 0.0f;
		int changes_ = 0;
		std::vector<RSChartNote> hardest_;

		float lastTime_ = 0.0f;
		// The shown notes the song has gone past.
		std::vector<RSChartNote> passed_;
		std::vector<RSNoteJudged> judged_;
		int shown_ = 0;
		int atHardest_ = 0;

		void ReadWhatChanged(const RSModsSdk::Context& ctx, float time) {
			const auto number = ctx.ShownNumber();
			if (!number || *number == now_.number)
				return;

			auto shown = ctx.ReadShown();
			const auto chart = ctx.ReadChart();
			if (!shown || !chart)
				return;

			changes_ += now_.number != 0 ? 1 : 0;
			changedAt_ = time;
			before_ = std::exchange(now_, std::move(*shown));
			hardest_ = chart->notes;
		}

		// A jump back only starts from there again.
		void NotePassed(float time) {
			const float from = std::exchange(lastTime_, time);
			const auto first = std::ranges::upper_bound(now_.notes, from, {}, &RSChartNote::time);
			for (auto note = first; note != now_.notes.end() && note->time <= time; ++note) {
				if (note->counted)
					passed_.push_back(*note);
			}
		}

		static bool Same(const RSChartNote& note, const RSNoteJudged& judged) {
			constexpr float kSameTime = 0.005f;
			if (std::abs(note.time - judged.noteTime) > kSameTime)
				return false;

			return judged.chord >= 0 ? note.chord == judged.chord : note.string == judged.string && note.fret == judged.fret;
		}

		static bool Has(const std::vector<RSChartNote>& notes, const RSNoteJudged& judged) {
			return std::ranges::any_of(notes, [&](const RSChartNote& note) { return Same(note, judged); });
		}

		bool WasShown(const RSNoteJudged& note) const {
			// Judged late, so by the levels from before a change.
			const bool beforeChange = note.noteTime <= changedAt_ && note.noteTime > changedAt_ - kJudgedBy;
			return Has(now_.notes, note) || (beforeChange && Has(before_.notes, note));
		}

		void Settle(Report& report) const {
			const float from = judged_.front().noteTime;
			const float to = judged_.back().noteTime - kJudgedBy;
			int expected = 0;
			int unjudged = 0;
			for (const RSChartNote& note : passed_) {
				if (note.time < from || note.time > to)
					continue;

				const bool wasJudged = std::ranges::any_of(judged_, [&](const RSNoteJudged& judged) { return Same(note, judged); });
				++expected;
				unjudged += wasJudged ? 0 : 1;
			}

			// A change of level around a note may cost one or two.
			const bool everyNoteShown = shown_ == static_cast<int>(judged_.size());
			report.Settle(Check::Shown, everyNoteShown && expected > 0 && unjudged * 10 <= expected, Describe(expected, unjudged));
		}

		std::string Describe(int expected, int unjudged) const {
			const auto [lowest, highest] = std::ranges::minmax(now_.levels);
			return std::to_string(shown_) + " of " + std::to_string(judged_.size()) + " judged notes were shown, "
				+ std::to_string(unjudged) + " of " + std::to_string(expected) + " shown ones not judged; "
				+ std::to_string(atHardest_) + " are in the hardest levels; levels " + std::to_string(lowest) + " to "
				+ std::to_string(highest) + ", " + std::to_string(now_.notes.size()) + " of " + std::to_string(hardest_.size())
				+ " notes, changed " + std::to_string(changes_) + " times";
		}
	};

	// A chord the game counts as hit has to be heard around that moment, and the same one a semitone up not as often.
	class ChordCheck {
	public:
		void Restart() {
			chartNumber_ = 0;
			chords_.clear();
			hits_.clear();
			heard_.clear();
		}

		void OnNote(const RSNoteJudged& note) {
			if (note.hit && note.chord >= 0)
				hits_.push_back({ note.chord, note.hitTime });
		}

		// `shown` is what the player has in front of them.
		void Tick(const RSModsSdk::Context& ctx, const std::vector<RSChartNote>& shown, Report& report) {
			const auto number = ctx.ChartNumber();
			const auto song = ctx.Song();
			const auto now = ctx.SongTime();
			if (!number || !song || !now || !report.IsWaiting(Check::Chord))
				return;
			if (*number != chartNumber_)
				ReadChords(ctx, *number);

			Listen(ctx, *song, shown, *now);
			while (!hits_.empty() && *now > hits_.front().time + kAround) {
				Count(hits_.front(), ctx, *song);
				hits_.pop_front();
			}
			if (counted_ >= kEnough)
				report.Settle(Check::Chord, right_ * 2 > counted_ && wrong_ < right_, Describe());
		}

	private:
		static constexpr int kEnough = 10;
		// Seconds of the song in which a chord counts as the one that was hit.
		static constexpr float kAround = 0.4f;

		struct Hit {
			std::int32_t chord = 0;
			float time = 0.0f;
		};

		struct Heard {
			std::int32_t chord = 0;
			float time = 0.0f;
			bool right = false;
			bool wrong = false;
		};

		std::uint32_t chartNumber_ = 0;
		std::vector<RSChartChord> chords_;
		std::deque<Hit> hits_;
		std::deque<Heard> heard_;
		int counted_ = 0;
		int right_ = 0;
		int wrong_ = 0;

		void ReadChords(const RSModsSdk::Context& ctx, std::uint32_t number) {
			auto chart = ctx.ReadChart();
			if (!chart)
				return;

			chartNumber_ = number;
			chords_ = std::move(chart->chords);
		}

		// The chord's MIDI notes; none for one the chart doesn't have.
		std::vector<std::int32_t> NotesOf(std::int32_t chord, const RSModsSdk::SongInfo& song) const {
			const auto index = static_cast<std::size_t>(chord);
			return index < chords_.size() ? RSModsSdk::ChordNotes(chords_[index], song) : std::vector<std::int32_t>{};
		}

		// Asks about each chord that is about to come or just went by.
		void Listen(const RSModsSdk::Context& ctx, const RSModsSdk::SongInfo& song, const std::vector<RSChartNote>& shown, float now) {
			while (!heard_.empty() && heard_.front().time < now - 4 * kAround)
				heard_.pop_front();

			const auto first = std::ranges::lower_bound(shown, now - kAround, {}, &RSChartNote::time);
			std::vector<std::int32_t> asked;
			for (auto note = first; note != shown.end() && note->time <= now + kAround; ++note) {
				if (note->chord < 0 || std::ranges::find(asked, note->chord) != asked.end())
					continue;

				asked.push_back(note->chord);
				std::vector<std::int32_t> notes = NotesOf(note->chord, song);
				const bool right = ctx.ChordPlayed(notes).value_or(false);
				for (std::int32_t& midi : notes)
					++midi;
				const bool wrong = ctx.ChordPlayed(notes).value_or(false);
				heard_.push_back({ note->chord, now, right, wrong });
			}
		}

		void Count(const Hit& hit, const RSModsSdk::Context& ctx, const RSModsSdk::SongInfo& song) {
			// One note on two strings is no chord.
			const auto near = [&](const Heard& heard) { return heard.chord == hit.chord && std::abs(heard.time - hit.time) <= kAround; };
			if (std::ranges::none_of(heard_, near) || NotesOf(hit.chord, song).size() < RS_CHORD_MIN_NOTES)
				return;

			const bool right = std::ranges::any_of(heard_, [&](const Heard& heard) { return near(heard) && heard.right; });
			const bool wrong = std::ranges::any_of(heard_, [&](const Heard& heard) { return near(heard) && heard.wrong; });
			++counted_;
			right_ += right ? 1 : 0;
			wrong_ += wrong ? 1 : 0;
			if (!right)
				ctx.Log("Chord " + std::string(chords_[static_cast<std::size_t>(hit.chord)].name) + " was hit at " + std::to_string(hit.time) + " s and not heard");
		}

		std::string Describe() const {
			return std::to_string(right_) + " of " + std::to_string(counted_) + " chords the game counted as hit were heard, "
				+ std::to_string(wrong_) + " of them also a semitone up";
		}
	};
}
