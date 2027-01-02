#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../Framework/GameMemory.hpp"
#include "../ExtendedRangePolicy.hpp"

namespace ExtendedRangeReads {
	// Per-player table selector and stock colour pointers in the six-column colour manager.
	inline int ModeOf(const Framework::GameMemory& memory, Framework::GameAddress manager, unsigned player) {
		if (manager < Framework::kLowestGameObject || player >= 2) return -1;

		const auto mode = memory.Read<uint32_t>(manager + ExtendedRangePolicy::ModeOffset(player));
		return mode && *mode < 2 ? static_cast<int>(*mode) : -1;
	}

	inline Framework::GameAddress StockColor(const Framework::GameMemory& memory,
		Framework::GameAddress manager, int mode, unsigned stringnum, int state) {
		if (mode < 0 || mode >= 2 || stringnum >= 6) return 0;

		const unsigned column = mode * 0xA8u + stringnum;
		return memory.ReadPointer(manager, state + column * 4).value_or(0);
	}

	// Layout of the engine's global texture list (Sept 2022 and Learn & Play).
	struct TextureListAddresses {
		Framework::GameAddress listHead = 0;
		Framework::GameAddress vtSource54 = 0;
		Framework::GameAddress vtSource50 = 0;
		Framework::GameAddress vtRendData = 0;
	};

	struct DiscoveredRamp {
		Framework::GameAddress obj = 0;
		Framework::GameAddress rd = 0;
		Framework::GameAddress d3d = 0;
		ExtendedRangePolicy::RampKind kind = ExtendedRangePolicy::RampKind::NotRamp;
	};

	namespace TextureNodeLayout {
		inline constexpr uint32_t kRendData = 0x2C;
		inline constexpr uint32_t kNext = 0x34;
		inline constexpr uint32_t kFile = 0x3C;
		inline constexpr uint32_t kPlatFile = 0x40;
		inline constexpr uint32_t kRdOwner = 0x10;
		inline constexpr uint32_t kRdWidth = 0x14;
		inline constexpr uint32_t kRdHeight = 0x18;
		inline constexpr uint32_t kRdD3d = 0x64;
		inline constexpr unsigned kMaxNodes = 8192;
		inline constexpr size_t kPathMax = 120;
	}

	// Bounded walk of the engine's texture list under the caller's list lock.
	// Populates `out` with validated 256x128 note/additive/embedded ramp D3D9 textures.
	inline bool WalkTextureRamps(const Framework::GameMemory& memory,
		const TextureListAddresses& addrs, std::vector<DiscoveredRamp>& out) {
		out.clear();
		if (!addrs.listHead || !addrs.vtSource54 || !addrs.vtSource50 || !addrs.vtRendData)
			return false;

		const auto head = memory.Read<uint32_t>(addrs.listHead);
		if (!head) return false;

		constexpr size_t kSeenSlots = 2 * TextureNodeLayout::kMaxNodes;
		std::vector<uint32_t> seen(kSeenSlots, 0u);
		const size_t seenMask = kSeenSlots - 1;

		auto seenBefore = [&](uint32_t node) {
			for (size_t i = (node * 2654435761u) & seenMask, k = 0; k < kSeenSlots; i = (i + 1) & seenMask, ++k) {
				if (seen[i] == node) return true;
				if (seen[i] == 0) {
					seen[i] = node;
					return false;
				}
			}
			return true;
		};

		auto readPath = [&](Framework::GameAddress ptrAddr, char buf[TextureNodeLayout::kPathMax]) {
			buf[0] = '\0';
			const auto p = memory.Read<uint32_t>(ptrAddr);
			if (!p || *p < Framework::kLowestGameObject) return false;
			for (size_t i = 0; i < TextureNodeLayout::kPathMax; ++i) {
				const auto ch = memory.Read<char>(static_cast<Framework::GameAddress>(*p) + i);
				if (!ch) {
					buf[0] = '\0';
					return false;
				}
				buf[i] = *ch;
				if (*ch == '\0') return true;
			}
			buf[0] = '\0';
			return false;
		};

		uint32_t node = *head;
		unsigned visited = 0;
		while (node && visited < TextureNodeLayout::kMaxNodes) {
			if (seenBefore(node)) break;
			const auto vt = memory.Read<uint32_t>(node);
			if (!vt) break;
			++visited;

			if (*vt == addrs.vtSource54 || *vt == addrs.vtSource50) {
				char file[TextureNodeLayout::kPathMax];
				char plat[TextureNodeLayout::kPathMax];
				const bool hasFile = readPath(node + TextureNodeLayout::kFile, file);
				const bool hasPlat = readPath(node + TextureNodeLayout::kPlatFile, plat);

				auto kind = ExtendedRangePolicy::RampKind::NotRamp;
				if (hasFile) kind = ExtendedRangePolicy::ClassifyRampFilename(file);
				if (kind == ExtendedRangePolicy::RampKind::NotRamp && hasPlat)
					kind = ExtendedRangePolicy::ClassifyRampFilename(plat);

				const bool embeddedCandidate = kind == ExtendedRangePolicy::RampKind::NotRamp
					&& *vt == addrs.vtSource50 && !(hasFile && file[0]) && !(hasPlat && plat[0]);

				if (kind != ExtendedRangePolicy::RampKind::NotRamp || embeddedCandidate) {
					const auto rendData = memory.Read<uint32_t>(node + TextureNodeLayout::kRendData);
					if (rendData && *rendData >= Framework::kLowestGameObject) {
						const auto rdVt = memory.Read<uint32_t>(*rendData);
						const auto owner = memory.Read<uint32_t>(*rendData + TextureNodeLayout::kRdOwner);
						const auto w = memory.Read<uint32_t>(*rendData + TextureNodeLayout::kRdWidth);
						const auto h = memory.Read<uint32_t>(*rendData + TextureNodeLayout::kRdHeight);
						const auto d3d = memory.Read<uint32_t>(*rendData + TextureNodeLayout::kRdD3d);
						if (rdVt && *rdVt == addrs.vtRendData
							&& owner && *owner == node
							&& w && *w == 256 && h && *h == 128
							&& d3d && *d3d >= Framework::kLowestGameObject) {
							out.push_back({
								node,
								*rendData,
								*d3d,
								embeddedCandidate ? ExtendedRangePolicy::RampKind::EmbeddedRamp : kind
							});
						}
					}
				}
			}

			const auto next = memory.Read<uint32_t>(node + TextureNodeLayout::kNext);
			if (!next) break;
			node = *next;
		}

		return true;
	}
}
