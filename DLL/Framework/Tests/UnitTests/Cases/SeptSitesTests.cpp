// Every September 2022 span must parse, sit inside the fixed image, and keep absolute operands as written.
#include "SeptSites.hpp"
#include "Framework/GameVersion.hpp"

#include <vector>

using namespace SeptSites;

namespace {
	constexpr Span kAll[] = {
		kFrameBudgetLoad,
		kBootCacheTimer, kBootAudioRelease, kBootMenuCleanup, kBootPhaseRead, kBootMountStepRead,
		kVfsOpen, kBootLoftLight, kCameraFrustumSetter,
		kGfxOpenEx, kGfxTell, kGfxLength, kGfxRead, kGfxSeek,
		kStageTransition, kGameModeFlagSetter, kLearnASongFlagClearCall, kLearnASongTransitionCall, kLasToScoreAttackCall,
		kPitchToleranceGetter, kNoteTimingCheck, kTunerToleranceStore,
		kPeakSecondInterval, kBassThresholdConstant, kBassThresholdPrecisionRead,
		kBassThresholdHistoryRead, kBassThresholdCalibrationRead,
		kStaticDataRoot, kStringInterner, kInternedStringRelease, kJsonStringWriter,
		kLockedRewardSongsBranch,
		kLasGameTickSlot, kLasGameTick, kPauseFreezeFlagSetter, kOnsetNote, kMissedBeatStore, kNoteTimingChordRead,
		kLearnASongMasteryCall, kLearnASongMasteryWriter, kLearnASongRestartCall, kLearnASongRestart,
	};
}

TEST(SeptSites, EverySpanParses) {
	std::vector<unsigned char> out;
	for (const Span& span : kAll) {
		const bool parsed = Expand(span.bytes, 0, out);
		EXPECT_TRUE(parsed) << span.bytes;
	}
}

TEST(SeptSites, SitesAreImageAddresses) {
	for (const Span& span : kAll)
		EXPECT_TRUE(span.va >= Framework::GameVersion::kSeptember2022ImageBase) << span.bytes;
}

TEST(SeptSites, OperandsStayAbsolute) {
	std::vector<unsigned char> out;

	EXPECT_TRUE(Expand(kBootMenuCleanup.bytes, 0, out) && out.size() == 18
		&& out[10] == 0x64 && out[11] == 0xF5 && out[12] == 0x35 && out[13] == 0x01)
		<< "the menu cleanup's global load keeps its VA";
	EXPECT_TRUE(Expand(kFrameBudgetLoad.bytes, 0, out) && out.size() == 15
		&& out[2] == 0x28 && out[3] == 0x44 && out[4] == 0x22 && out[5] == 0x01)
		<< "the frame budget load keeps its VA";
}

TEST(SeptSites, LearnASongCallsReachTheListedFunctions) {
	const auto target = [](const Span& call, size_t displacement) {
		std::vector<unsigned char> bytes;
		EXPECT_TRUE(Expand(call.bytes, 0, bytes) && bytes.size() >= displacement + 4);
		uint32_t offset = 0;
		for (size_t i = 0; i < 4; ++i)
			offset |= static_cast<uint32_t>(bytes[displacement + i]) << (i * 8);

		return static_cast<uint32_t>(call.va + displacement + 4 + offset);
	};

	EXPECT_EQ(target(kLearnASongMasteryCall, 2), kLearnASongMasteryWriter.va);
	EXPECT_EQ(target(kLearnASongRestartCall, 5), kLearnASongRestart.va);
}
