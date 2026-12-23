#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "GameSites.hpp"
#include "InstructionPatch.hpp"

namespace Framework {
	class IMod;

	// Which bytes a group's sites hold after a write.
	enum class PatchState {
		Replaced,
		Original,
		// Neither could be confirmed.
		Unresolved,
	};

	// The sites of one group, written and restored together. The DLL's writes through MemUtil::PreparedPatchSet.
	class PatchTransaction {
	public:
		virtual ~PatchTransaction() = default;

		// Writes every site or none, after checking that each still holds its original bytes.
		virtual PatchState Commit() = 0;
		// After a Commit that didn't leave the original bytes. Refuses when a site holds neither set of bytes.
		virtual PatchState Restore() = 0;
	};

	// The DLL's side. `description` names the group in the log.
	using OpenPatch = std::unique_ptr<PatchTransaction> (*)(std::string description,
		std::vector<InstructionPatch::CapturedSite> sites);

	// A site as described for the running build, see GameSites. Text and span are borrowed for the call.
	struct PatchSite {
		std::uint32_t address = 0;
		std::string_view expected;
		// As many bytes as `expected` stands for.
		std::span<const std::uint8_t> replacement;
	};

	// The groups of bytes that mods outside the DLL have replaced in the game, each owned by one mod. MainThread only.
	class PatchGroups {
	public:
		explicit PatchGroups(GameSites& sites) : gameSites_(sites) {}

		// Until then every group is refused.
		void Provide(OpenPatch open) { open_ = open; }

		// Writes every site or none. Returns why the group was refused, or nullopt once it is in the game.
		std::optional<std::string> Apply(const IMod& owner, std::string_view name, std::span<const PatchSite> sites);

		// Puts back the bytes the group replaced. False when the owner has no such group or they can't be put back.
		bool Revert(const IMod& owner, std::string_view name);

		// Reverts every group of the owner's. False when any of them is still in the game.
		bool RevertAll(const IMod& owner);

	private:
		struct Group {
			const IMod* owner = nullptr;
			std::string name;
			std::vector<InstructionPatch::CapturedSite> sites;
			std::unique_ptr<PatchTransaction> transaction;
			// Left as it is and never written again, but still on record so that nothing else patches its sites.
			bool unresolved = false;
		};

		using CapturedSites = std::vector<InstructionPatch::CapturedSite>;

		[[nodiscard]] std::optional<std::string> Refusal(const IMod& owner, std::string_view name, std::size_t siteCount) const;
		std::optional<std::string> Capture(const PatchSite& site, CapturedSites& captured) const;
		void Forget(std::size_t index);
		std::size_t IndexOf(const IMod& owner, std::string_view name) const;
		bool RevertAt(std::size_t index);

		GameSites& gameSites_;
		OpenPatch open_ = nullptr;
		std::vector<Group> groups_;
	};
}
