#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "GameVersion.hpp"
#include "InstructionPatch.hpp"

namespace Framework {
	// The running game's executable in memory.
	struct GameImage {
		GameVersion::Build build = GameVersion::Build::Unknown;
		std::uintptr_t base = 0;
		std::uint32_t size = 0;
	};

	// False when any of the bytes can't be read.
	using ReadGame = bool (*)(std::uintptr_t address, void* destination, std::size_t size);

	bool Overlaps(const InstructionPatch::CapturedSite& a, const InstructionPatch::CapturedSite& b);

	// The places in the game's code that mods outside the DLL hold, to replace their bytes or to hook them, and the checks
	// a place passes first. Refusals are worded to follow "the site at 0x1234". MainThread only, but for
	// Build, Locate and Contains: they read only what Provide set, which is before any plugin runs.
	class GameSites {
	public:
		// Until then the game is unknown.
		void Provide(const GameImage& image, ReadGame read);
		[[nodiscard]] GameVersion::Build Build() const { return image_.build; }

		// Why a group with this many sites for the running build can't go in whatever they hold, or nullopt.
		[[nodiscard]] std::optional<std::string> GroupRefusal(std::size_t siteCount) const;

		// Where an address as authors write it is in this run: a virtual address on the fixed-base build, an RVA on a
		// relocated one.
		[[nodiscard]] std::uintptr_t Locate(std::uint32_t address) const;
		[[nodiscard]] bool Contains(std::uintptr_t address, std::size_t size) const;
		// The other way round: how authors write this address, or 0 outside the game's executable.
		[[nodiscard]] std::uint32_t AsWritten(std::uintptr_t address) const;

		// Fills in where the site is and, from `expected`, the bytes it should hold: hex, with an address inside the game
		// as @ and its RVA; see LnpSites::Expand. Returns why it can't, or nullopt.
		std::optional<std::string> Resolve(std::uint32_t address, std::string_view expected,
			InstructionPatch::CapturedSite& site) const;

		// Returns why the site isn't free or doesn't hold its bytes, or nullopt.
		[[nodiscard]] std::optional<std::string> Check(const InstructionPatch::CapturedSite& site) const;

		// `holder` is who a later site is told it overlaps. Taking a site again renames its holder.
		void Take(const InstructionPatch::CapturedSite& site, std::string holder);
		void Release(const InstructionPatch::CapturedSite& site);

	private:
		struct Taken {
			InstructionPatch::CapturedSite site;
			std::string holder;
		};

		GameImage image_;
		ReadGame read_ = nullptr;
		std::vector<Taken> taken_;
	};
}
