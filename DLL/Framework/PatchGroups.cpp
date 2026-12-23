#include "PatchGroups.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "../LnpSites.hpp"
#include "IMod.hpp"

namespace Framework {
	namespace {
		using InstructionPatch::CapturedSite;

		bool Contains(const GameImage& image, std::uintptr_t address, std::size_t size) {
			return address >= image.base && size <= image.size && address - image.base <= image.size - size;
		}

		bool Overlaps(const CapturedSite& a, const CapturedSite& b) {
			return a.address < b.address + b.original.size() && b.address < a.address + a.original.size();
		}

		// The site's bytes in this run of the game: its addresses follow the image. Nullopt when the text can't be read.
		std::optional<std::vector<std::uint8_t>> ExpectedBytes(const PatchSite& site, const GameImage& image) {
			std::vector<std::uint8_t> bytes;
			if (!LnpSites::Expand(std::string(site.expected).c_str(), static_cast<std::uint32_t>(image.base), bytes))
				return std::nullopt;

			return bytes;
		}

		bool ChangesNothing(const std::vector<CapturedSite>& sites) {
			return std::ranges::all_of(sites, [](const CapturedSite& site) {
				return site.original == site.replacement;
			});
		}
	}

	void PatchGroups::Provide(const PatchAccess& access) {
		access_ = access;
	}

	std::optional<std::string> PatchGroups::Apply(const IMod& owner, std::string_view name, std::span<const PatchSite> sites) {
		if (auto refusal = Refusal(owner, name, sites.size()))
			return refusal;

		CapturedSites captured;
		for (const PatchSite& site : sites) {
			if (auto refusal = Capture(site, captured))
				return refusal;
		}
		if (ChangesNothing(captured))
			return "its replacement bytes are the game's own";

		// On record before the write, so a group that reaches the game always has an owner to revert it.
		auto transaction = access_.open(std::format("{} {}", owner.Id(), name), captured);
		Group& group = groups_.emplace_back(Group{ &owner, std::string(name), std::move(captured), std::move(transaction) });

		const PatchState state = group.transaction->Commit();
		if (state == PatchState::Original) {
			groups_.pop_back();
			return "the write failed, and the game's bytes are as they were";
		}
		if (state == PatchState::Unresolved) {
			group.unresolved = true;
			return "the write failed, and the game's bytes couldn't be confirmed as put back";
		}

		return std::nullopt;
	}

	bool PatchGroups::Revert(const IMod& owner, std::string_view name) {
		const std::size_t index = IndexOf(owner, name);
		return index < groups_.size() && RevertAt(index);
	}

	bool PatchGroups::RevertAll(const IMod& owner) {
		bool reverted = true;
		for (std::size_t i = groups_.size(); i > 0; --i) {
			if (groups_[i - 1].owner == &owner)
				reverted = RevertAt(i - 1) && reverted;
		}

		return reverted;
	}

	// Why the group can't be applied whatever its sites hold, or nullopt.
	std::optional<std::string> PatchGroups::Refusal(const IMod& owner, std::string_view name, std::size_t siteCount) const {
		if (Build() == GameVersion::Build::Unknown || !access_.read || !access_.open)
			return "this isn't a game build RSMods knows";
		if (siteCount == 0)
			return std::format("it has no sites for this game build ({})", GameVersion::BuildName(Build()));
		if (IndexOf(owner, name) < groups_.size())
			return "the mod already has a group with that name";

		return std::nullopt;
	}

	// Checks one site against the running game and adds it to `captured`. Returns why it can't be patched, or nullopt.
	std::optional<std::string> PatchGroups::Capture(const PatchSite& site, CapturedSites& captured) const {
		const GameImage& image = access_.image;
		const std::string where = std::format("the site at 0x{:X}", site.address);

		const auto expected = ExpectedBytes(site, image);
		if (!expected)
			return where + " has expected bytes that aren't hex bytes or @ addresses";
		if (site.replacement.size() != expected->size())
			return std::format("{} expects {} bytes and replaces {}", where, expected->size(), site.replacement.size());

		CapturedSite bytes;
		bytes.address = GameVersion::Resolve({ "", site.address, site.address }, image.build, image.base);
		bytes.original.resize(expected->size());
		if (!Contains(image, bytes.address, bytes.original.size()))
			return where + " isn't inside the game's executable";
		if (auto overlap = Overlap(bytes, captured))
			return where + " overlaps " + *overlap;

		if (!access_.read(bytes.address, bytes.original.data(), bytes.original.size()))
			return where + " can't be read";
		if (bytes.original != *expected)
			return where + " doesn't hold the expected bytes";

		bytes.replacement.assign(site.replacement.begin(), site.replacement.end());
		captured.push_back(std::move(bytes));
		return std::nullopt;
	}

	// What the site overlaps, or nullopt.
	std::optional<std::string> PatchGroups::Overlap(const CapturedSite& site, const CapturedSites& sameGroup) const {
		const auto overlapsSite = [&](const CapturedSite& other) { return Overlaps(site, other); };
		if (std::ranges::any_of(sameGroup, overlapsSite))
			return "another site of its group";

		for (const Group& group : groups_) {
			if (std::ranges::any_of(group.sites, overlapsSite))
				return std::format("{}'s patch {}", group.owner->Id(), group.name);
		}

		return std::nullopt;
	}

	std::size_t PatchGroups::IndexOf(const IMod& owner, std::string_view name) const {
		const auto found = std::ranges::find_if(groups_, [&](const Group& group) {
			return group.owner == &owner && group.name == name;
		});
		return static_cast<std::size_t>(found - groups_.begin());
	}

	bool PatchGroups::RevertAt(std::size_t index) {
		Group& group = groups_[index];
		if (group.unresolved)
			return false;

		if (group.transaction->Restore() != PatchState::Original) {
			group.unresolved = true;
			return false;
		}

		groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(index));
		return true;
	}
}
