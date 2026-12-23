#include "PatchGroups.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "IMod.hpp"

namespace Framework {
	namespace {
		using InstructionPatch::CapturedSite;

		bool ChangesNothing(const std::vector<CapturedSite>& sites) {
			return std::ranges::all_of(sites, [](const CapturedSite& site) {
				return site.original == site.replacement;
			});
		}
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
		auto transaction = open_(std::format("{} {}", owner.Id(), name), captured);
		for (const CapturedSite& site : captured)
			gameSites_.Take(site, std::format("{}'s patch {}", owner.Id(), name));
		Group& group = groups_.emplace_back(Group{ &owner, std::string(name), std::move(captured), std::move(transaction) });

		const PatchState state = group.transaction->Commit();
		if (state == PatchState::Original) {
			Forget(groups_.size() - 1);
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
		if (auto refusal = gameSites_.GroupRefusal(siteCount))
			return refusal;
		if (!open_)
			return "RSMods can't patch the game here";
		if (IndexOf(owner, name) < groups_.size())
			return "the mod already has a group with that name";

		return std::nullopt;
	}

	// Checks one site against the running game and adds it to `captured`. Returns why it can't be patched, or nullopt.
	std::optional<std::string> PatchGroups::Capture(const PatchSite& site, CapturedSites& captured) const {
		const std::string where = std::format("the site at 0x{:X} ", site.address);

		CapturedSite bytes;
		if (auto refusal = gameSites_.Resolve(site.address, site.expected, bytes))
			return where + *refusal;
		if (site.replacement.size() != bytes.original.size())
			return std::format("{}expects {} bytes and replaces {}", where, bytes.original.size(), site.replacement.size());

		if (std::ranges::any_of(captured, [&](const CapturedSite& other) { return Overlaps(bytes, other); }))
			return where + "overlaps another site of its group";
		if (auto refusal = gameSites_.Check(bytes))
			return where + *refusal;

		bytes.replacement.assign(site.replacement.begin(), site.replacement.end());
		captured.push_back(std::move(bytes));
		return std::nullopt;
	}

	// Drops a group whose bytes are the game's own again.
	void PatchGroups::Forget(std::size_t index) {
		for (const CapturedSite& site : groups_[index].sites)
			gameSites_.Release(site);

		groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(index));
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

		Forget(index);
		return true;
	}
}
