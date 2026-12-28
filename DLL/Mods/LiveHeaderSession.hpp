#pragma once

#include "LiveHeaderEdits.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Which loose song headers are applied, and what to write when one is added, edited or deleted. The game's database
// is reached through a Writer, so the whole flow runs without it.
namespace LiveHeaderEdits {
	// Where the packaged header a loose file overrides has been looked up.
	enum class Baseline { Pending, Found, Missing };

	struct FileState {
		Entries desired;
		// The packaged strings of the same header; set once baseline is Found.
		std::shared_ptr<const Entries> original;
		Baseline baseline = Baseline::Pending;
		// Why the file could not be read or is not a song header; empty when it parsed.
		std::string problem;
	};

	// The loose headers present now, by MemberName.
	using Files = std::map<std::string, FileState>;

	class Session {
	public:
		// Retry: the song is not in the database yet. Failed: the game's code faulted or refused a write.
		enum class Write { Done, Retry, Failed };
		using Writer = std::function<Write(const Entries&)>;

		struct Note {
			bool problem;
			std::string text;
		};

		struct Outcome {
			std::vector<Note> notes;
			// Strings changed, so an open song list is stale.
			bool listChanged = false;
			// Run Apply again soon: a write is waiting for its song, or a deleted file freed a field.
			bool again = false;
			// The session wrote nothing more and never will.
			bool failed = false;
		};

		Outcome Apply(const Files& files, const Writer& write) {
			Outcome outcome;
			if (failed_) {
				outcome.failed = true;
				return outcome;
			}

			for (const auto& [member, file] : files) {
				ApplyFile(member, file, write, outcome);
				if (failed_)
					break;
			}

			if (!failed_)
				RestoreDeleted(files, write, outcome);

			ForgetDeletedWarnings(files);
			outcome.failed = failed_;
			return outcome;
		}

	private:
		struct Tracked {
			Entries applied;
			std::shared_ptr<const Entries> original;
		};

		void ApplyFile(const std::string& member, const FileState& file, const Writer& write, Outcome& outcome) {
			if (file.baseline == Baseline::Pending)
				return;

			if (!file.problem.empty()) {
				Warn(member, file.problem, outcome);
				return;
			}

			const bool packaged = file.baseline == Baseline::Found && file.original;
			if (!packaged) {
				Warn(member, "no installed song has a header with this name; only an override of an installed header works", outcome);
				return;
			}

			const std::string shared = SharedWithOtherFile(member, file.desired);
			if (!shared.empty()) {
				Warn(member, "field is already edited by another file: " + shared, outcome);
				return;
			}

			const Entries none;
			const auto tracked = tracked_.find(member);
			const Entries& previous = tracked == tracked_.end() ? none : tracked->second.applied;
			const Reconciled plan = Reconcile(*file.original, previous, file.desired);
			if (!plan.refusal.empty()) {
				Warn(member, plan.refusal, outcome);
				return;
			}

			Commit(member, file, plan.changes, write, outcome);
		}

		void Commit(const std::string& member, const FileState& file, const Entries& changes, const Writer& write,
			Outcome& outcome) {
			const Write result = changes.empty() ? Write::Done : write(changes);
			if (result == Write::Retry) {
				outcome.again = true;
				Warn(member, "waiting for the song to be loaded", outcome);
				return;
			}

			if (result == Write::Failed) {
				Fail(member, outcome);
				return;
			}

			tracked_[member] = { file.desired, file.original };
			warned_.erase(member);
			if (changes.empty())
				return;

			outcome.listChanged = true;
			outcome.notes.push_back({ false, member + ": " + std::to_string(CountFields(changes)) + " string(s) applied" });
		}

		// A file that is gone gives its strings back, once the write goes through.
		void RestoreDeleted(const Files& files, const Writer& write, Outcome& outcome) {
			for (auto it = tracked_.begin(); it != tracked_.end();) {
				if (files.contains(it->first)) {
					++it;
					continue;
				}

				if (!Restore(it->first, it->second, write, outcome)) {
					if (failed_)
						return;

					++it;
					continue;
				}

				it = tracked_.erase(it);
			}
		}

		bool Restore(const std::string& member, const Tracked& tracked, const Writer& write, Outcome& outcome) {
			const Reconciled plan = Reconcile(*tracked.original, tracked.applied, {});
			const Write result = plan.changes.empty() ? Write::Done : write(plan.changes);
			if (result == Write::Retry) {
				outcome.again = true;
				return false;
			}

			if (result == Write::Failed) {
				Fail(member, outcome);
				return false;
			}

			warned_.erase(member);
			outcome.listChanged = true;
			outcome.again = true;
			outcome.notes.push_back({ false, member + ": packaged strings restored after the file was deleted" });
			return true;
		}

		void ForgetDeletedWarnings(const Files& files) {
			for (auto it = warned_.begin(); it != warned_.end();)
				it = files.contains(it->first) ? std::next(it) : warned_.erase(it);
		}

		std::string SharedWithOtherFile(const std::string& member, const Entries& desired) const {
			for (const auto& [other, tracked] : tracked_) {
				if (other == member)
					continue;

				const std::string field = SharedField(desired, tracked.applied);
				if (!field.empty())
					return field + " (" + other + ")";
			}

			return {};
		}

		static size_t CountFields(const Entries& entries) {
			size_t count = 0;
			for (const auto& entry : entries)
				count += entry.second.size();

			return count;
		}

		void Fail(const std::string& member, Outcome& outcome) {
			failed_ = true;
			outcome.notes.push_back({ true, member + ": the game refused a write; live header edits are off" });
		}

		// Each problem is reported once until the file changes its mind.
		void Warn(const std::string& member, const std::string& text, Outcome& outcome) {
			std::string& last = warned_[member];
			if (last == text)
				return;

			last = text;
			outcome.notes.push_back({ true, member + ": " + text });
		}

		std::map<std::string, Tracked> tracked_;
		std::map<std::string, std::string> warned_;
		bool failed_ = false;
	};

	// Decides whether the game thread should apply a watcher generation or pending retry.
	struct ApplyGate {
		std::atomic<bool> enabled{ false };
		bool failed = false;
		std::uint32_t seenGeneration = 0;
		bool again = false;
		std::chrono::steady_clock::time_point againAt{};

		void Enable() {
			again = false;
			againAt = {};
			enabled.store(true, std::memory_order_release);
		}

		void Disable() {
			enabled.store(false, std::memory_order_release);
			again = false;
			againAt = {};
		}

		bool ShouldApply(std::uint32_t generation, std::chrono::steady_clock::time_point now) const {
			if (!enabled.load(std::memory_order_acquire) || failed)
				return false;

			const bool newFiles = generation != seenGeneration;
			const bool retryDue = again && now >= againAt;
			return newFiles || retryDue;
		}

		void Record(const Session::Outcome& outcome, std::chrono::steady_clock::time_point now,
			std::chrono::steady_clock::duration retryPeriod) {
			again = outcome.again;
			againAt = now + retryPeriod;
			failed = outcome.failed;
		}
	};
}
