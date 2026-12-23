#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "GameVersion.hpp"
#include "InstructionPatch.hpp"

namespace Framework {
	class IMod;

	// The running game's executable in memory.
	struct GameImage {
		GameVersion::Build build = GameVersion::Build::Unknown;
		std::uintptr_t base = 0;
		std::uint32_t size = 0;
	};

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

	// The DLL's side: reading the game and writing to it.
	struct PatchAccess {
		GameImage image;
		// False when any of the bytes can't be read.
		bool (*read)(std::uintptr_t address, void* destination, std::size_t size) = nullptr;
		// `description` names the group in the log.
		std::unique_ptr<PatchTransaction> (*open)(std::string description,
			std::vector<InstructionPatch::CapturedSite> sites) = nullptr;
	};

	// A site as described for the running build: a virtual address on the fixed-base build, an RVA on a relocated one.
	// The spans are borrowed for the call, and all but an empty mask have the same length.
	struct PatchSite {
		std::uint32_t address = 0;
		std::span<const std::uint8_t> expected;
		// Empty compares every byte; otherwise 0xFF compares and 0 skips an operand holding an address in the game.
		std::span<const std::uint8_t> mask;
		std::span<const std::uint8_t> replacement;
	};

	// The groups of bytes that mods outside the DLL have replaced in the game, each owned by one mod. MainThread only.
	class PatchGroups {
	public:
		// Until then every group is refused.
		void Provide(const PatchAccess& access);
		[[nodiscard]] GameVersion::Build Build() const { return access_.image.build; }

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
		[[nodiscard]] std::optional<std::string> Overlap(const InstructionPatch::CapturedSite& site, const CapturedSites& sameGroup) const;
		std::size_t IndexOf(const IMod& owner, std::string_view name) const;
		bool RevertAt(std::size_t index);

		PatchAccess access_;
		std::vector<Group> groups_;
	};
}
