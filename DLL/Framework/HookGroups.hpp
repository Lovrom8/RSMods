#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "GameSites.hpp"
#include "HookPoint.hpp"
#include "InstructionPatch.hpp"

namespace Framework {
	class IMod;

	// A place to put a jump at, and the point the jump leads to.
	struct NewHook {
		InstructionPatch::CapturedSite site;
		HookPoint* point = nullptr;
	};

	enum class HookWrite {
		Placed,
		// The instructions at a site can't be moved. Nothing was written, and no point can be reached.
		Unmovable,
		// The game's bytes are its own again, but a thread may have come through in between.
		RolledBack,
		// Neither could be confirmed.
		Unresolved,
	};

	// The DLL's side: puts a jump at every site or at none, for as long as the game runs, and sets each point's
	// `original` before the game can reach it. `description` names the group in the log.
	using WriteHooks = HookWrite (*)(const std::string& description, std::span<const NewHook> hooks);

	// A site as described for the running build, see GameSites. Everything but `user` is borrowed for the call.
	struct HookSite {
		std::uint32_t address = 0;
		std::string_view expected;
		RSHookCallback callback = nullptr;
		void* user = nullptr;
		std::uint32_t argumentBytes = 0;
		std::span<const std::uint32_t> exits;
	};

	// The places in the game's code that run callbacks of mods outside the DLL, in groups each owned by one mod. A jump
	// that has gone in stays: letting go of a group only takes its callbacks away, so switching a mod off and on writes to
	// code the game may be running only once. MainThread only. Must never be destroyed, since the game's threads read its
	// points and callbacks until it exits.
	class HookGroups {
	public:
		explicit HookGroups(GameSites& sites) : gameSites_(sites) {}

		// Until then every group is refused.
		void Provide(WriteHooks write) { write_ = write; }

		// Hooks every site or none. Returns why the group was refused, or nullopt once its callbacks run.
		std::optional<std::string> Place(const IMod& owner, std::string_view name, std::span<const HookSite> sites);

		// No callback of the group starts after it. False when the owner has no such group.
		bool Remove(const IMod& owner, std::string_view name);
		void RemoveAll(const IMod& owner);

		// Which of the owner's hooks failed and how, once for each failure. Also tells of one that Remove took away since,
		// but not of any before RemoveAll. Nullopt when none has.
		std::optional<std::string> TakeFailure(const IMod& owner);

	private:
		struct Location {
			InstructionPatch::CapturedSite site;
			HookPoint point;
		};

		// A site that passed its checks, not hooked yet.
		struct Candidate {
			const HookSite* wanted = nullptr;
			InstructionPatch::CapturedSite site;
			std::vector<std::uint32_t> exits;
			// Where a jump is in the game already, held by no group. Null for a new one.
			Location* location = nullptr;
		};

		struct Held {
			Location* location = nullptr;
			HookBinding* binding = nullptr;
			// As the author wrote it.
			std::uint32_t address = 0;
		};

		struct Group {
			const IMod* owner = nullptr;
			std::string name;
			std::vector<Held> held;
		};

		static std::optional<std::string> FailureIn(const Group& group);
		[[nodiscard]] std::optional<std::string> Refusal(const IMod& owner, std::string_view name, std::size_t siteCount) const;
		std::optional<std::string> Examine(const HookSite& wanted, std::vector<Candidate>& candidates);
		std::optional<std::string> ResolveExits(const HookSite& wanted, const InstructionPatch::CapturedSite& site,
			std::vector<std::uint32_t>& exits) const;
		std::optional<std::string> WriteNew(const std::string& description, std::vector<Candidate>& candidates);
		Held Bind(Candidate& candidate);

		Location* FreeLocation(const InstructionPatch::CapturedSite& site);
		[[nodiscard]] bool IsHeld(const Location& location) const;
		std::size_t IndexOf(const IMod& owner, std::string_view name) const;
		Group RemoveAt(std::size_t index);

		GameSites& gameSites_;
		WriteHooks write_ = nullptr;
		std::vector<Group> groups_;
		// Removed by name. A failure of theirs may be untold, or still to come from a call that was running.
		std::vector<Group> removed_;
		// Every jump in the game.
		std::vector<std::unique_ptr<Location>> locations_;
		// Points that a thread may have reached though their jumps aren't confirmed to be in the game.
		std::vector<std::unique_ptr<Location>> abandoned_;
		std::deque<HookBinding> bindings_;
	};
}
