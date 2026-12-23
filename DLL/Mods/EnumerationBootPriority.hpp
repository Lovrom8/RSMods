#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

namespace EnumerationBootPriority {
	constexpr unsigned int kEngineStringSize = 0x18;

	inline char ToLowerAscii(char c) {
		return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
	}

	inline bool StartsWithPathPrefixInsensitive(std::string_view text, std::string_view prefix) {
		if (text.size() < prefix.size())
			return false;
		for (size_t i = 0; i < prefix.size(); ++i) {
			char a = ToLowerAscii(text[i]);
			if (a == '\\') a = '/';
			const char b = ToLowerAscii(prefix[i]);
			if (a != b)
				return false;
		}
		return true;
	}

	inline bool ContainsInsensitive(std::string_view text, std::string_view needle) {
		if (needle.empty() || text.size() < needle.size())
			return false;
		for (size_t i = 0; i + needle.size() <= text.size(); ++i) {
			bool match = true;
			for (size_t j = 0; j < needle.size(); ++j) {
				if (ToLowerAscii(text[i + j]) != ToLowerAscii(needle[j])) {
					match = false;
					break;
				}
			}
			if (match)
				return true;
		}
		return false;
	}

	// Returns true when the newline-separated PSARC entry list is non-empty and
	// contains no song manifest (e.g., custom inlays, gear packs, tone packs).
	inline bool IsNonSongManifestNames(std::string_view names) {
		bool hasEntry = false;
		while (!names.empty()) {
			const size_t newline = names.find('\n');
			std::string_view line = names.substr(0, newline);
			if (!line.empty() && line.back() == '\r')
				line.remove_suffix(1);
			if (!line.empty()) {
				hasEntry = true;
				if (StartsWithPathPrefixInsensitive(line, "manifests/songs_dlc_")
					|| StartsWithPathPrefixInsensitive(line, "manifests/songs/"))
					return false;
			}
			if (newline == std::string_view::npos)
				break;
			names.remove_prefix(newline + 1);
		}
		return hasEntry;
	}

	// Filename fallback for uncached packages on a cold boot or newly added archives.
	inline bool IsLikelyNonSongPath(std::string_view path) {
		const size_t sep = path.find_last_of("\\/");
		const std::string_view file = (sep == std::string_view::npos) ? path : path.substr(sep + 1);
		return ContainsInsensitive(file, "inlay")
			|| ContainsInsensitive(file, "gearpack")
			|| ContainsInsensitive(file, "gear_pack")
			|| ContainsInsensitive(file, "tonepack")
			|| ContainsInsensitive(file, "tone_pack");
	}

	// Swap two 0x18-byte engine strings in place, fixing up inline SSO pointers
	// (+0x10 finish, +0x14 storage end == entry + 0x10).
	inline void SwapEngineStringEntry(unsigned char* a, unsigned char* b) {
		if (a == b)
			return;
		const auto addrA = reinterpret_cast<uintptr_t>(a);
		const auto addrB = reinterpret_cast<uintptr_t>(b);
		uintptr_t finishA = 0, endA = 0, finishB = 0, endB = 0;
		std::memcpy(&finishA, a + 0x10, sizeof(finishA));
		std::memcpy(&endA, a + 0x14, sizeof(endA));
		std::memcpy(&finishB, b + 0x10, sizeof(finishB));
		std::memcpy(&endB, b + 0x14, sizeof(endB));
		const bool inlineA = (endA == addrA + 0x10);
		const bool inlineB = (endB == addrB + 0x10);
		const uintptr_t lenA = inlineA && finishA >= addrA ? (finishA - addrA) : 0;
		const uintptr_t lenB = inlineB && finishB >= addrB ? (finishB - addrB) : 0;

		unsigned char temp[kEngineStringSize]{};
		std::memcpy(temp, a, kEngineStringSize);
		std::memcpy(a, b, kEngineStringSize);
		std::memcpy(b, temp, kEngineStringSize);

		if (inlineB) {
			const uintptr_t newFinish = addrA + lenB;
			const uintptr_t newEnd = addrA + 0x10;
			std::memcpy(a + 0x10, &newFinish, sizeof(newFinish));
			std::memcpy(a + 0x14, &newEnd, sizeof(newEnd));
		}
		if (inlineA) {
			const uintptr_t newFinish = addrB + lenA;
			const uintptr_t newEnd = addrB + 0x10;
			std::memcpy(b + 0x10, &newFinish, sizeof(newFinish));
			std::memcpy(b + 0x14, &newEnd, sizeof(newEnd));
		}
	}

	// Move priority entries to the back of the queue [count - priorityCount, count)
	// because the engine consumes queued packages from the back.
	template <typename Predicate>
	inline unsigned int PartitionEngineStringQueue(unsigned char* begin, unsigned int count, Predicate isPriority) {
		if (!begin || count == 0)
			return 0;
		unsigned int writeBack = count;
		for (unsigned int i = count; i > 0; --i) {
			const unsigned int idx = i - 1;
			if (isPriority(idx)) {
				--writeBack;
				if (idx != writeBack) {
					SwapEngineStringEntry(
						begin + static_cast<size_t>(idx) * kEngineStringSize,
						begin + static_cast<size_t>(writeBack) * kEngineStringSize);
				}
			}
		}
		return count - writeBack;
	}

	// Tracks whether boot scan 1 still has prioritized non-song packages pending install/load.
	struct BootPriorityGate {
		bool pending = false;
		bool closed = false;
		bool scanStarted = false;
		unsigned int targetRemaining = 0;

		bool IsPending() const {
			return pending && !closed;
		}

		// Called on DLC service tick before scan 1 starts.
		void OnPreScanTick(bool scanRequestedOrInstalling) {
			if (closed || scanStarted)
				return;
			pending = scanRequestedOrInstalling;
		}

		// Called when boot scan 1 starts with queueAtStart entries and priorityCount moved to the back.
		void OnBootScanStart(unsigned int queueAtStart, unsigned int priorityCount) {
			if (closed)
				return;
			scanStarted = true;
			if (priorityCount == 0 || priorityCount > queueAtStart) {
				pending = false;
				closed = true;
				targetRemaining = 0;
				return;
			}
			targetRemaining = queueAtStart - priorityCount;
			pending = true;
		}

		// Called during boot scan 1 after draining installs/loads.
		void OnBootScanProgress(unsigned int remaining, bool loadsActive) {
			if (closed || !scanStarted)
				return;
			if (remaining <= targetRemaining && !loadsActive) {
				pending = false;
				closed = true;
			}
		}

		// Called when boot scan 1 finishes or on DrainFailed().
		void OnBootScanEnd() {
			pending = false;
			closed = true;
		}
	};
}
