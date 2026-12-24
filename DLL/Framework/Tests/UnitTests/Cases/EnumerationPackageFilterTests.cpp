#include "Mods/EnumerationPackageFilter.hpp"
#include "Mods/EnumerationBootPriority.hpp"

#include <array>
#include <cstring>
#include <string>
#include <vector>

TEST(EnumerationPackageFilter, FilenameSuffix) {
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"Buckethead.psarc - Shortcut.lnk"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"_m.psarc"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"song.psarc"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"_P.PSARC"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"x_p.psarc"));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"x_p.psarc - Shortcut.lnk"));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"x.psarc.bak"));
}

TEST(EnumerationPackageFilter, HeaderMagic) {
	constexpr std::array<unsigned char, 4> valid{ 'P', 'S', 'A', 'R' };
	constexpr std::array<unsigned char, 4> invalid{ 'N', 'O', 'P', 'E' };
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcMagic(valid.data(), valid.size()));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcMagic(invalid.data(), invalid.size()));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcMagic(valid.data(), 3));

	constexpr std::array<unsigned char, 4> extended{ 'P', 'S', 'X', 'R' };
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcMagic(extended.data(), extended.size()));
}

TEST(EnumerationBootPriority, ClassifiesNonSongManifests) {
	EXPECT_FALSE(EnumerationBootPriority::IsNonSongManifestNames(""));
	EXPECT_FALSE(EnumerationBootPriority::IsNonSongManifestNames(
		"appid.appid\nmanifests/songs_dlc_cherubrock/cherubrock_lead.json\n"));
	EXPECT_FALSE(EnumerationBootPriority::IsNonSongManifestNames(
		"appid.appid\nMANIFESTS\\SONGS\\test_song.json\n"));
	EXPECT_TRUE(EnumerationBootPriority::IsNonSongManifestNames(
		"appid.appid\nassets/ui/inlays/custom_inlay.dds\nmanifests/inlays/custom.json\n"));
	EXPECT_TRUE(EnumerationBootPriority::IsNonSongManifestNames(
		"appid.appid\nmanifests/gears/custom_amp.json\n"));
}

TEST(EnumerationBootPriority, FallbackPathHeuristic) {
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath("dlc\\custom_inlay_p.psarc"));
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath("dlc/MyInlay_p.psarc"));
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath("dlc\\tone_pack_p.psarc"));
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath("dlc\\gearpack_p.psarc"));
	EXPECT_FALSE(EnumerationBootPriority::IsLikelyNonSongPath("dlc\\cherubrock_p.psarc"));
}

// The engine's string entries hold 4-byte pointers.
#if defined(_M_IX86)
TEST(EnumerationBootPriority, PartitionsQueueWithInlineAndHeapStrings) {
	struct FakeEngineString {
		unsigned char bytes[EnumerationBootPriority::kEngineStringSize]{};
	};
	std::vector<std::string> heapStorage = {
		"dlc\\very_long_song_name_one_p.psarc",
		"dlc\\very_long_custom_inlay_pack_p.psarc",
		"dlc\\very_long_song_name_two_p.psarc",
	};
	std::vector<FakeEngineString> queue(5);
	auto initHeap = [](FakeEngineString& dst, const std::string& src) {
		const char* data = src.data();
		const char* finish = data + src.size();
		const char* end = finish;
		std::memcpy(dst.bytes, &data, sizeof(data));
		std::memcpy(dst.bytes + 0x10, &finish, sizeof(finish));
		std::memcpy(dst.bytes + 0x14, &end, sizeof(end));
	};
	auto initInline = [](FakeEngineString& dst, std::string_view src) {
		std::memcpy(dst.bytes, src.data(), src.size());
		const uintptr_t base = reinterpret_cast<uintptr_t>(dst.bytes);
		const uintptr_t finish = base + src.size();
		const uintptr_t end = base + 0x10;
		std::memcpy(dst.bytes + 0x10, &finish, sizeof(finish));
		std::memcpy(dst.bytes + 0x14, &end, sizeof(end));
	};
	auto readString = [](const FakeEngineString& entry) -> std::string_view {
		const uintptr_t base = reinterpret_cast<uintptr_t>(entry.bytes);
		uintptr_t finish = 0, end = 0;
		std::memcpy(&finish, entry.bytes + 0x10, sizeof(finish));
		std::memcpy(&end, entry.bytes + 0x14, sizeof(end));
		if (end == base + 0x10)
			return std::string_view(reinterpret_cast<const char*>(entry.bytes), finish - base);
		const char* data = nullptr;
		std::memcpy(&data, entry.bytes, sizeof(data));
		return std::string_view(data, reinterpret_cast<const char*>(finish) - data);
	};

	initHeap(queue[0], heapStorage[0]);
	initInline(queue[1], "inlay_p.psarc");
	initHeap(queue[2], heapStorage[1]);
	initInline(queue[3], "a_p.psarc");
	initHeap(queue[4], heapStorage[2]);

	const unsigned int moved = EnumerationBootPriority::PartitionEngineStringQueue(
		reinterpret_cast<unsigned char*>(queue.data()),
		static_cast<unsigned int>(queue.size()),
		[&](unsigned int idx) {
			return EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[idx]));
		});

	EXPECT_EQ(moved, 2u);
	// Priority entries must be at the back [3, 5) because the engine consumes from the back.
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[3])));
	EXPECT_TRUE(EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[4])));
	EXPECT_FALSE(EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[0])));
	EXPECT_FALSE(EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[1])));
	EXPECT_FALSE(EnumerationBootPriority::IsLikelyNonSongPath(readString(queue[2])));
}

#endif

TEST(EnumerationBootPriority, GateHoldsAndReleasesCleanly) {
	// Case 1: no scan open -> never holds.
	EnumerationBootPriority::BootPriorityGate gate;
	EXPECT_FALSE(gate.IsPending());

	// Case 2: scan requested, then starts with 0 priority packages -> releases immediately.
	gate.OnPreScanTick(true);
	EXPECT_TRUE(gate.IsPending());
	gate.OnBootScanStart(500, 0);
	EXPECT_FALSE(gate.IsPending());

	// Case 3: scan with 2 priority packages out of 500 -> held until 498 remaining and no active loads.
	EnumerationBootPriority::BootPriorityGate priorityGate;
	priorityGate.OnPreScanTick(true);
	priorityGate.OnBootScanStart(500, 2);
	EXPECT_TRUE(priorityGate.IsPending());
	priorityGate.OnBootScanProgress(499, false);
	EXPECT_TRUE(priorityGate.IsPending());
	priorityGate.OnBootScanProgress(498, true);
	EXPECT_TRUE(priorityGate.IsPending());
	priorityGate.OnBootScanProgress(498, false);
	EXPECT_FALSE(priorityGate.IsPending());

	// Case 4: empty DLC folder (request clears before Start) -> releases cleanly.
	EnumerationBootPriority::BootPriorityGate emptyGate;
	emptyGate.OnPreScanTick(true);
	EXPECT_TRUE(emptyGate.IsPending());
	emptyGate.OnPreScanTick(false);
	EXPECT_FALSE(emptyGate.IsPending());

	// Case 5: DrainFailed / Finish always releases.
	EnumerationBootPriority::BootPriorityGate failGate;
	failGate.OnBootScanStart(100, 3);
	EXPECT_TRUE(failGate.IsPending());
	failGate.OnBootScanEnd();
	EXPECT_FALSE(failGate.IsPending());
}
