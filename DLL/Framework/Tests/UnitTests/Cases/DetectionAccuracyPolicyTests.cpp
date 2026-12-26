#include "DetectionAccuracyPolicy.hpp"
#include "LnpSites.hpp"
#include "SeptSites.hpp"

#include <array>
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

TEST(DetectionAccuracyPolicy, BassThresholdIsAFloat) {
	EXPECT_EQ(ClampBassThreshold(33), 33) << "the game's own limit";
	EXPECT_EQ(ClampBassThreshold(32), 33) << "never lowered below the game's limit";
	EXPECT_EQ(ClampBassThreshold(56), 56);
	EXPECT_EQ(ClampBassThreshold(65), 64);

	// 33.0f is 0x42040000 and 56.0f is 0x42600000.
	EXPECT_EQ(BassThresholdBytes(33), (std::array<std::uint8_t, 4>{ 0x00, 0x00, 0x04, 0x42 })) << "the game's own bytes";
	EXPECT_EQ(BassThresholdBytes(56), (std::array<std::uint8_t, 4>{ 0x00, 0x00, 0x60, 0x42 }));
	EXPECT_EQ(BassThresholdBytes(64), (std::array<std::uint8_t, 4>{ 0x00, 0x00, 0x80, 0x42 }));
	EXPECT_EQ(BassThresholdBytes(0), BassThresholdBytes(33)) << "an out of range value is clamped first";

	std::vector<unsigned char> september;
	std::vector<unsigned char> learnAndPlay;
	ASSERT_TRUE(SiteText::Expand(SeptSites::kBassThresholdConstant.bytes, 0, september));
	ASSERT_TRUE(SiteText::Expand(LnpSites::kBassThresholdConstant.bytes, 0x1D0000, learnAndPlay));
	const auto stock = BassThresholdBytes(kStockBassThreshold);
	EXPECT_EQ(september, std::vector<unsigned char>(stock.begin(), stock.end())) << "the span is the stock constant";
	EXPECT_EQ(learnAndPlay, september);
}

TEST(DetectionAccuracyPolicy, BassThresholdReadersPointAtTheConstant) {
	const SeptSites::Span september[] = { SeptSites::kBassThresholdPrecisionRead, SeptSites::kBassThresholdHistoryRead,
		SeptSites::kBassThresholdCalibrationRead };
	const LnpSites::Span learnAndPlay[] = { LnpSites::kBassThresholdPrecisionRead, LnpSites::kBassThresholdHistoryRead,
		LnpSites::kBassThresholdCalibrationRead };

	for (const SeptSites::Span& span : september) {
		std::vector<unsigned char> out;
		ASSERT_TRUE(SiteText::Expand(span.bytes, 0, out));
		ASSERT_GE(out.size(), 6u);
		const std::uint32_t operand = out[2] | out[3] << 8 | out[4] << 16 | static_cast<std::uint32_t>(out[5]) << 24;
		EXPECT_EQ(out[0], 0xD9) << "fld dword ptr [abs32]";
		EXPECT_EQ(out[1], 0x05);
		EXPECT_EQ(operand, SeptSites::kBassThresholdConstant.va);
	}
	for (const LnpSites::Span& span : learnAndPlay) {
		std::vector<unsigned char> out;
		ASSERT_TRUE(SiteText::Expand(span.bytes, 0x00A20000, out));
		ASSERT_GE(out.size(), 6u);
		const std::uint32_t operand = out[2] | out[3] << 8 | out[4] << 16 | static_cast<std::uint32_t>(out[5]) << 24;
		EXPECT_EQ(operand, 0x00A20000u + LnpSites::kBassThresholdConstant.rva) << "follows the live base";
	}
}
