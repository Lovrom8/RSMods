#include "GameSites.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "../LnpSites.hpp"

namespace Framework {
	using InstructionPatch::CapturedSite;

	bool Overlaps(const CapturedSite& a, const CapturedSite& b) {
		return a.address < b.address + b.original.size() && b.address < a.address + a.original.size();
	}

	void GameSites::Provide(const GameImage& image, ReadGame read) {
		image_ = image;
		read_ = read;
	}

	std::optional<std::string> GameSites::GroupRefusal(std::size_t siteCount) const {
		if (Build() == GameVersion::Build::Unknown || !read_)
			return "this isn't a game build RSMods knows";
		if (siteCount == 0)
			return std::format("it has no sites for this game build ({})", GameVersion::BuildName(Build()));

		return std::nullopt;
	}

	std::uintptr_t GameSites::Locate(std::uint32_t address) const {
		return GameVersion::Resolve({ "", address, address }, image_.build, image_.base);
	}

	bool GameSites::Contains(std::uintptr_t address, std::size_t size) const {
		return address >= image_.base && size <= image_.size && address - image_.base <= image_.size - size;
	}

	std::uint32_t GameSites::AsWritten(std::uintptr_t address) const {
		if (!Contains(address, 1))
			return 0;

		const auto offset = static_cast<std::uint32_t>(address - image_.base);
		const bool writtenAsOffset = Locate(offset) == address;
		return writtenAsOffset ? offset : static_cast<std::uint32_t>(address);
	}

	std::optional<std::string> GameSites::Resolve(std::uint32_t address, std::string_view expected, CapturedSite& site) const {
		if (!LnpSites::Expand(std::string(expected).c_str(), static_cast<std::uint32_t>(image_.base), site.original))
			return "has expected bytes that aren't hex bytes or @ addresses";

		site.address = Locate(address);
		if (!Contains(site.address, site.original.size()))
			return "isn't inside the game's executable";

		return std::nullopt;
	}

	std::optional<std::string> GameSites::Check(const CapturedSite& site) const {
		for (const Taken& taken : taken_) {
			if (Overlaps(site, taken.site))
				return "overlaps " + taken.holder;
		}

		std::vector<std::uint8_t> actual(site.original.size());
		if (!read_(site.address, actual.data(), actual.size()))
			return "can't be read";
		if (actual != site.original)
			return "doesn't hold the expected bytes";

		return std::nullopt;
	}

	void GameSites::Take(const CapturedSite& site, std::string holder) {
		Release(site);
		taken_.push_back({ site, std::move(holder) });
	}

	void GameSites::Release(const CapturedSite& site) {
		std::erase_if(taken_, [&](const Taken& taken) { return taken.site.address == site.address; });
	}
}
