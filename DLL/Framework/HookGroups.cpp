#include "HookGroups.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "IMod.hpp"
#include "TrampolinePolicy.hpp"

namespace Framework {
	namespace {
		using InstructionPatch::CapturedSite;

		// Far more than any function of the game takes.
		constexpr std::uint32_t kMaxArgumentBytes = 256;

		bool Inside(std::uintptr_t address, const CapturedSite& site) {
			return address >= site.address && address - site.address < site.original.size();
		}

		std::string HolderName(const IMod& owner, std::string_view name) {
			return std::format("{}'s hook {}", owner.Id(), name);
		}
	}

	std::optional<std::string> HookGroups::Place(const IMod& owner, std::string_view name, std::span<const HookSite> sites) {
		if (auto refusal = Refusal(owner, name, sites.size()))
			return refusal;

		std::vector<Candidate> candidates;
		for (const HookSite& site : sites) {
			if (auto refusal = Examine(site, candidates))
				return std::format("the site at 0x{:X} {}", site.address, *refusal);
		}
		if (auto refusal = WriteNew(std::format("{} {}", owner.Id(), name), candidates))
			return refusal;

		// The callbacks come last, so none of a group that is refused has run.
		Group group{ &owner, std::string(name), {} };
		for (Candidate& candidate : candidates) {
			gameSites_.Take(candidate.site, HolderName(owner, name));
			group.held.push_back(Bind(candidate));
		}

		groups_.push_back(std::move(group));
		return std::nullopt;
	}

	bool HookGroups::Remove(const IMod& owner, std::string_view name) {
		const std::size_t index = IndexOf(owner, name);
		if (index == groups_.size())
			return false;

		removed_.push_back(RemoveAt(index));
		return true;
	}

	void HookGroups::RemoveAll(const IMod& owner) {
		for (std::size_t i = groups_.size(); i > 0; --i) {
			if (groups_[i - 1].owner == &owner)
				RemoveAt(i - 1);
		}

		std::erase_if(removed_, [&](const Group& group) { return group.owner == &owner; });
	}

	std::optional<std::string> HookGroups::TakeFailure(const IMod& owner) {
		for (const std::vector<Group>* groups : { &groups_, &removed_ }) {
			for (const Group& group : *groups) {
				if (group.owner != &owner)
					continue;
				if (auto failure = FailureIn(group))
					return failure;
			}
		}

		return std::nullopt;
	}

	std::optional<std::string> HookGroups::FailureIn(const Group& group) {
		for (const Held& held : group.held) {
			if (!held.binding->failed.exchange(false, std::memory_order_acquire))
				continue;

			const std::uint32_t code = held.binding->exceptionCode.load();
			const std::string how = code ? std::format("crashed (0x{:X})", code) : "reported a failure";
			return std::format("hook {} at 0x{:X} {}", group.name, held.address, how);
		}

		return std::nullopt;
	}

	// Why the group can't be placed whatever its sites hold, or nullopt.
	std::optional<std::string> HookGroups::Refusal(const IMod& owner, std::string_view name, std::size_t siteCount) const {
		if (auto refusal = gameSites_.GroupRefusal(siteCount))
			return refusal;
		if (!write_)
			return "RSMods can't hook the game here";
		if (IndexOf(owner, name) < groups_.size())
			return "the mod already has a hook group with that name";

		return std::nullopt;
	}

	// Checks one site against the running game and adds it to `candidates`. Returns why it can't be hooked, or nullopt.
	std::optional<std::string> HookGroups::Examine(const HookSite& wanted, std::vector<Candidate>& candidates) {
		Candidate candidate{ &wanted };
		CapturedSite& site = candidate.site;
		if (auto refusal = gameSites_.Resolve(wanted.address, wanted.expected, site))
			return refusal;
		if (!Trampoline::SpanLengthAllowed(site.original.size()))
			return std::format("needs 5 to {} bytes and has {}", Trampoline::kMaxSpan, site.original.size());
		if (wanted.argumentBytes % 4 != 0 || wanted.argumentBytes > kMaxArgumentBytes)
			return std::format("can't have {} bytes of arguments", wanted.argumentBytes);
		if (auto refusal = ResolveExits(wanted, site, candidate.exits))
			return refusal;

		if (std::ranges::any_of(candidates, [&](const Candidate& other) { return Overlaps(site, other.site); }))
			return "overlaps another site of its group";
		candidate.location = FreeLocation(site);
		if (!candidate.location) {
			if (auto refusal = gameSites_.Check(site))
				return refusal;
		}

		candidates.push_back(std::move(candidate));
		return std::nullopt;
	}

	std::optional<std::string> HookGroups::ResolveExits(const HookSite& wanted, const CapturedSite& site,
		std::vector<std::uint32_t>& exits) const {
		for (std::uint32_t exit : wanted.exits) {
			const std::uintptr_t address = gameSites_.Locate(exit);
			if (!gameSites_.Contains(address, 1))
				return std::format("has an exit at 0x{:X}, outside the game's executable", exit);
			if (Inside(address, site))
				return std::format("has an exit at 0x{:X}, inside the bytes it replaces", exit);

			exits.push_back(static_cast<std::uint32_t>(address));
		}

		return std::nullopt;
	}

	// Puts jumps where none are yet and gives those candidates their location. Returns why it couldn't, or nullopt.
	std::optional<std::string> HookGroups::WriteNew(const std::string& description, std::vector<Candidate>& candidates) {
		std::vector<std::unique_ptr<Location>> added;
		std::vector<NewHook> hooks;
		for (Candidate& candidate : candidates) {
			if (candidate.location)
				continue;

			Location& location = *added.emplace_back(std::make_unique<Location>());
			location.site = candidate.site;
			location.point.after = static_cast<std::uint32_t>(location.site.address + location.site.original.size());
			hooks.push_back({ location.site, &location.point });
			candidate.location = &location;
		}
		if (hooks.empty())
			return std::nullopt;

		const HookWrite result = write_(description, hooks);
		if (result == HookWrite::Unmovable)
			return "one of its sites can't take a jump; the line before this one says which";

		auto& kept = result == HookWrite::Placed ? locations_ : abandoned_;
		std::ranges::move(added, std::back_inserter(kept));
		if (result == HookWrite::RolledBack)
			return "the write failed, and the game's bytes are as they were";
		if (result == HookWrite::Unresolved) {
			for (const NewHook& hook : hooks)
				gameSites_.Take(hook.site, std::format("a hook of {} that couldn't be confirmed", description));
			return "the write failed, and the game's bytes couldn't be confirmed as put back";
		}

		return std::nullopt;
	}

	HookGroups::Held HookGroups::Bind(Candidate& candidate) {
		const HookSite& wanted = *candidate.wanted;
		HookBinding& binding = bindings_.emplace_back();
		binding.callback = wanted.callback;
		binding.user = wanted.user;
		binding.argumentBytes = wanted.argumentBytes;
		binding.exits = std::move(candidate.exits);

		candidate.location->point.binding.store(&binding, std::memory_order_release);
		return { candidate.location, &binding, wanted.address };
	}

	// A jump that is in the game already, over exactly this site, and that no group holds. Null when there is none.
	HookGroups::Location* HookGroups::FreeLocation(const CapturedSite& site) {
		for (const auto& location : locations_) {
			const bool same = location->site.address == site.address && location->site.original == site.original;
			if (same && !IsHeld(*location))
				return location.get();
		}

		return nullptr;
	}

	bool HookGroups::IsHeld(const Location& location) const {
		return std::ranges::any_of(groups_, [&](const Group& group) {
			return std::ranges::any_of(group.held, [&](const Held& held) { return held.location == &location; });
		});
	}

	std::size_t HookGroups::IndexOf(const IMod& owner, std::string_view name) const {
		const auto found = std::ranges::find_if(groups_, [&](const Group& group) {
			return group.owner == &owner && group.name == name;
		});
		return static_cast<std::size_t>(found - groups_.begin());
	}

	HookGroups::Group HookGroups::RemoveAt(std::size_t index) {
		Group group = std::move(groups_[index]);
		groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(index));

		for (const Held& held : group.held)
			held.location->point.binding.store(nullptr);

		return group;
	}
}
