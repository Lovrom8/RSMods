#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace ScoreAttackReturnPolicy {
	// STLport stores short strings in the first 16 bytes of the object.
	struct StageName {
		union {
			const char* data;
			char local[16];
		};
		const char* end;
		const char* limit;

		std::string_view View() const noexcept {
			const char* first = limit == local + sizeof(local) ? local : data;
			return { first, static_cast<size_t>(end - first) };
		}
	};

	struct SavedName {
		StageName name;
		char text[80];

		bool Save(std::string_view value) noexcept {
			if (value.empty() || value.size() >= sizeof(text)) return false;

			std::copy(value.begin(), value.end(), text);
			text[value.size()] = 0;
			name.data = text;
			name.end = text + value.size();
			name.limit = text + sizeof(text);
			return true;
		}
	};

	// The game's transition call borrows both names. The caller still owns its original strings.
	struct Transition {
		std::uintptr_t caller;
		void* manager;
		const StageName* id;
	};

	struct Origin {
		SavedName id;
		SavedName alias;
		bool ready;

		void Save(const Transition& transition, std::string_view target) noexcept {
			ready = id.Save(transition.id->View()) && alias.Save(target);
		}

		// The names point into their own buffers, so a plain struct copy would point at the source.
		void CopyFrom(const Origin& other) noexcept {
			ready = other.ready && id.Save(other.id.name.View()) && alias.Save(other.alias.name.View());
		}
	};

	// Trips nest (LAS -> Score Attack -> LAS ...): each level remembers the options screen it started from.
	enum class Mode { Las, ScoreAttack };
	struct Trip {
		Mode from;
		Origin origin;
	};

	enum class Action {
		Pass, SaveLas, SaveScoreAttack, OpenLas, OpenScoreAttack,
		CloseLas, CloseScoreAttack, RedirectLas, RedirectScoreAttack, Leave
	};

	struct Result {
		Action action;
		const Origin* origin = nullptr;
		int flag = 0;
	};

	// Saved names point into their own buffers. Update the caller's stack in place.
	struct State {
		Origin las{};
		Origin scoreAttack{};
		Trip trips[4]{};
		unsigned depth = 0;

		State() = default;
		State(const State&) = delete;
		State& operator=(const State&) = delete;

		void Open(Mode from, const Origin& origin) noexcept {
			if (!origin.ready) return;
			if (depth == std::size(trips)) {
				for (unsigned i = 1; i < depth; ++i) {
					trips[i - 1].from = trips[i].from;
					trips[i - 1].origin.CopyFrom(trips[i].origin);
				}
				--depth;
			}
			trips[depth].from = from;
			trips[depth].origin.CopyFrom(origin);
			++depth;
		}

		Result Route(const Transition& transition, std::string_view target,
			std::uintptr_t lasCaller, std::uintptr_t scoreAttackCaller) noexcept {
			const auto caller = transition.caller;
			Trip* const top = depth ? &trips[depth - 1] : nullptr;

			// A stock switch back to the origin consumes the trip.
			if (caller == lasCaller) {
				const bool back = top && top->from == Mode::ScoreAttack;
				if (back)
					--depth;
				else
					Open(Mode::Las, las);

				scoreAttack.Save(transition, target);
				if (back) return { Action::CloseScoreAttack };
				return { las.ready ? Action::OpenLas : Action::SaveScoreAttack };
			}

			if (caller == scoreAttackCaller) {
				const bool back = top && top->from == Mode::Las;
				if (back)
					--depth;
				else
					Open(Mode::ScoreAttack, scoreAttack);

				las.Save(transition, target);
				if (back) return { Action::CloseLas };
				return { scoreAttack.ready ? Action::OpenScoreAttack : Action::SaveLas };
			}

			const bool saList = target == "scoreattack_songs";
			const bool exit = saList || target == "main";
			if (top && top->from == Mode::Las && exit) {
				las.CopyFrom(top->origin);
				--depth;
				return { Action::RedirectLas, &top->origin, 0 };
			}

			if (top && top->from == Mode::ScoreAttack && (exit || target == "las_songs")) {
				scoreAttack.CopyFrom(top->origin);
				--depth;
				return { Action::RedirectScoreAttack, &top->origin, 1 };
			}

			if (target == "las_options") {
				las.Save(transition, target);
				return { Action::SaveLas };
			}
			if (target == "scoreattack_options") {
				scoreAttack.Save(transition, target);
				return { Action::SaveScoreAttack };
			}
			if (target == "main") {
				las.ready = false;
				scoreAttack.ready = false;
				depth = 0;
				return { Action::Leave };
			}
			return { Action::Pass };
		}
	};
}
