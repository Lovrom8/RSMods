#include "DetectionAccuracyPolicy.hpp"
#include "LnpSites.hpp"
#include "SeptSites.hpp"

#include <cstdint>
#include <vector>

using namespace DetectionAccuracyPolicy;

TEST(DetectionAccuracyPolicy, PeakIndexByteIsTheGamesInBothBuilds) {
	std::vector<unsigned char> september;
	std::vector<unsigned char> learnAndPlay;
	ASSERT_TRUE(SiteText::Expand(SeptSites::kPeakSecondInterval.bytes, 0, september));
	ASSERT_TRUE(SiteText::Expand(LnpSites::kPeakSecondInterval.bytes, 0x1D0000, learnAndPlay));
	ASSERT_EQ(september.size(), learnAndPlay.size());
	ASSERT_GT(september.size(), kPeakIndexOffset);

	// fld dword ptr [eax+esi*4+disp8]: D9 44 B0 disp8, so the byte before the index is the SIB byte.
	EXPECT_EQ(september[kPeakIndexOffset - 3], 0xD9) << "fld";
	EXPECT_EQ(september[kPeakIndexOffset - 1], 0xB0) << "eax+esi*4";
	EXPECT_EQ(september[kPeakIndexOffset], kPeakIndexStock);
	EXPECT_EQ(learnAndPlay[kPeakIndexOffset], kPeakIndexStock);
	EXPECT_NE(kPeakIndexFixed, kPeakIndexStock);
	EXPECT_EQ(static_cast<std::int8_t>(kPeakIndexStock), -4) << "the entry for lag L-1";
	EXPECT_EQ(static_cast<std::int8_t>(kPeakIndexFixed), 0) << "the entry for lag L";
}

TEST(DetectionAccuracyPolicy, PeakSpanOperandsFollowTheirBuild) {
	std::vector<unsigned char> september;
	std::vector<unsigned char> learnAndPlay;
	ASSERT_TRUE(SiteText::Expand(SeptSites::kPeakSecondInterval.bytes, 0, september));
	ASSERT_TRUE(SiteText::Expand(LnpSites::kPeakSecondInterval.bytes, 0x00A20000, learnAndPlay));

	// The 0.01 constant operand sits after DC 0D at offset 14.
	EXPECT_EQ(september[16], 0x30);
	EXPECT_EQ(september[17], 0x44);
	EXPECT_EQ(september[18], 0x22);
	EXPECT_EQ(september[19], 0x01);
	EXPECT_EQ(learnAndPlay[16], static_cast<unsigned char>(0x00A20000 + 0xE25CC8));
	EXPECT_EQ(learnAndPlay[19], static_cast<unsigned char>((0x00A20000 + 0xE25CC8) >> 24));
}
