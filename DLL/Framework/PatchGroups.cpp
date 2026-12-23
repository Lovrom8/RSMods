#include "PatchGroups.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "IMod.hpp"

namespace Framework {
	namespace {
		using InstructionPatch::CapturedSite;

		constexpr std::uint8_t kCompare = 0xFF;
		constexpr std::uint8_t kSkip = 0x00;
		constexpr std::size_t kOperandSize = 4;

		bool Contains(const GameImage& image, std::uintptr_t address, std::size_t size) {
			return address >= image.base && size <= image.size && address - image.base <= image.size - size;
		}

		bool Overlaps(const CapturedSite& a, const CapturedSite& b) {
			return a.address < b.address + b.original.size() && b.address < a.address + a.original.size();
		}

		bool IsSkipped(std::uint8_t maskByte) {
			return maskByte == kSkip;
		}

		bool Matches(const PatchSite& site, std::span<const std::uint8_t> actual) {
			for (std::size_t i = 0; i < actual.size(); ++i) {
				const bool compared = site.mask.empty() || !IsSkipped(site.mask[i]);
				if (compared && actual[i] != site.expected[i])
					return false;
			}

			return true;
		}

		std::uint32_t OperandAt(std::span<const std::uint8_t> bytes, std::size_t offset) {
			std::uint32_t value = 0;
			for (std::size_t i = 0; i < kOperandSize; ++i)
				value |= static_cast<std::uint32_t>(bytes[offset + i]) << (8 * i);

			return value;
		}

		// Whether every byte the mask skips belongs to an operand that points into the game. An RSMods patch under a
		// skipped operand points it elsewhere, so this keeps such a patch from being overwritten unseen.
		bool SkipsOnlyGameAddresses(std::span<const std::uint8_t> mask, std::span<const std::uint8_t> actual, const GameImage& image) {
			std::size_t offset = 0;
			while (offset < mask.size()) {
				if (mask[offset] == kCompare) {
					++offset;
					continue;
				}

				const auto operand = mask.subspan(offset, std::min(kOperandSize, mask.size() - offset));
				const bool wholeOperand = operand.size() == kOperandSize && std::ranges::all_of(operand, IsSkipped);
				if (!wholeOperand || !Contains(image, OperandAt(actual, offset), 1))
					return false;

				offset += kOperandSize;
			}

			return true;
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

		CapturedSite bytes;
		bytes.address = GameVersion::Resolve({ "", site.address, site.address }, image.build, image.base);
		bytes.original.resize(site.expected.size());
		if (!Contains(image, bytes.address, bytes.original.size()))
			return where + " isn't inside the game's executable";
		if (auto overlap = Overlap(bytes, captured))
			return where + " overlaps " + *overlap;

		if (!access_.read(bytes.address, bytes.original.data(), bytes.original.size()))
			return where + " can't be read";
		if (!Matches(site, bytes.original))
			return where + " doesn't hold the expected bytes";
		if (!site.mask.empty() && std::ranges::all_of(site.mask, IsSkipped))
			return where + " has a mask that compares nothing";
		if (!SkipsOnlyGameAddresses(site.mask, bytes.original, image))
			return where + " has a mask that skips more than addresses inside the game";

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
