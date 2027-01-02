// Every Learn & Play span must parse, and absolute operands must relocate with the load address.
#include "LnpSites.hpp"

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace LnpSites;

namespace {
	// The little-endian u32 at `at`.
	uint32_t ReadU32(const std::vector<unsigned char>& bytes, size_t at) {
		return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | static_cast<uint32_t>(bytes[at + 3]) << 24;
	}

	// Where the rel32 of the call or jump at `at` in the span lands.
	uint32_t Target(const Span& span, size_t at) {
		std::vector<unsigned char> b;
		Expand(span.bytes, 0, b);
		return span.rva + static_cast<uint32_t>(at) + 5 + ReadU32(b, at + 1);
	}
}

TEST(LnpSites, ExpandSyntax) {
	std::vector<unsigned char> out;

	EXPECT_TRUE(Expand("55 8B EC", 0x1D0000, out) && (out == std::vector<unsigned char>{ 0x55, 0x8B, 0xEC })) << "plain bytes";
	EXPECT_TRUE(Expand("A1 @E5C240 33", 0x1D0000, out)
		&& (out == std::vector<unsigned char>{ 0xA1, 0x40, 0xC2, 0x02, 0x01, 0x33 })) << "operand at the preferred base";
	EXPECT_TRUE(Expand("@E5C240", 0x00A20000, out)
		&& (out == std::vector<unsigned char>{ 0x40, 0xC2, 0x87, 0x01 })) << "operand follows the load address";
	EXPECT_TRUE(!Expand("5", 0, out)) << "half byte rejected";
	EXPECT_TRUE(!Expand("5G", 0, out)) << "bad digit rejected";
	EXPECT_TRUE(!Expand("555", 0, out)) << "run-on byte rejected";
	EXPECT_TRUE(!Expand("@", 0, out)) << "empty operand rejected";
	EXPECT_TRUE(!Expand("@123456789", 0, out)) << "long operand rejected";
	EXPECT_TRUE(!Expand("", 0, out)) << "empty span rejected";
}

TEST(LnpSites, EverySpanParses) {
	std::vector<unsigned char> out;
	const Span all[] = {
		kDirectInputCallbackArgument,
		kUplayDialogCancel, kUplayDialogIdRead, kUplayDialogTickSlot, kUplayDialogTransitionSlot, kUplayDialogCancelSlot,
		kUplayDialogTick, kUplayTransitionBegin, kUplayListTickSlot, kUplayListTransitionSlot, kUplayListCancelSlot,
		kUplayListTick, kUplayConnectSkip, kUplayProfileServiceSlot, kUplayProfileServiceGetter, kUplayDialogCloser,
		kUplayDialogCloserTarget, kUplayWin32Skip, kRdvMetadataEntry, kRdvMetadataNoop, kDlcStorePrefetch,
		kDlcInstalledCheck, kFrameBudgetLoad, kFrameBudgetThirty, kBootLoftLight, kCameraFrustumSetter, kGfxOpenEx, kGfxTell, kGfxLength, kGfxRead, kGfxSeek,
		kBootCacheTimer, kBootAudioRelease, kBootMenuCleanup, kBootPhaseRead, kBootMountStepRead,
		kSongListTickSlot, kSongListTick, kSongListRefreshFlagRead,
		kNonStopPlayTickSlot, kNonStopPlayTick, kScoreAttackTickSlot, kScoreAttackTick,
		kShopGearTickSlot, kShopGearTick, kShopPacksTickSlot, kShopPacksTick, kToneDesignerTickSlot, kToneDesignerTick,
		kVfsTable, kEngineStringDestroy, kMapperReferenceCall, kMapperReferenceTarget, kProfileIdCheck,
		kRrDimCall, kRrDimTarget, kRrDimReturn, kPitchReference, kPitchRoute,
		kSustainHoldQuietCheck, kSustainHoldCalculation, kSustainHold50,
		kGateProfileFloatReader, kGateProfileFloatWriter, kGateInputRtpcs, kGateGuitarClass, kGateRtpcWriter, kGateDetectorChain, kGateDetectorLevel,
		kCalibrationRms, kCalibrationMuteP1, kCalibrationMuteP2,
		kCalibrationBeginInput,
		kCaptureInputList, kCaptureInputActive, kCaptureInputName, kCaptureGainWriter,
		kCaptureEndpointVolume, kCaptureModeRead, kCaptureModeTable, kCaptureRegistry, kCaptureVtable,
		kCalibrationGainRamp, kCalibrationGainPrompt,
		kCalibrationEnableRamp, kCalibrationEnablePrompt, kCalibrationRampTimer,
		kCalibrationPromptTimer, kCalibrationIntensity, kCalibrationFloorSample,
		kCalibrationFloorRTPC, kCalibrationFloorProfile,
		kCalibrationMultiplayerP1RTPC, kCalibrationMultiplayerP1Profile,
		kCalibrationMultiplayerP2RTPC, kCalibrationMultiplayerP2Profile,
		kStageTransition, kGameModeFlagSetter, kLearnASongFlagClearCall, kLearnASongTransitionCall, kLasToScoreAttackCall,
		kPitchToleranceGetter, kNoteTimingCheck, kTunerToleranceStore,
		kPeakSecondInterval, kBassThresholdConstant, kBassThresholdPrecisionRead,
		kBassThresholdHistoryRead, kBassThresholdCalibrationRead,
		kStaticDataRoot, kStringInterner, kInternedStringRelease, kJsonStringWriter,
		kLockedRewardSongsBranch,
		kLasGameTickSlot, kLasGameTick, kPauseFreezeFlagSetter, kOnsetNote, kMissedBeatStore, kNoteTimingChordRead,
		kLearnASongMasteryCall, kLearnASongMasteryWriter, kLearnASongRestartCall, kLearnASongRestart,
	};
	for (const Span& span : all) {
		const bool parsed = Expand(span.bytes, 0x1D0000, out);
		EXPECT_TRUE(parsed) << span.bytes;
	}

	EXPECT_TRUE(Expand(kDirectInputCallbackArgument.bytes, 0x00A30000, out) && out.size() == 20
		&& out[1] == 0x60 && out[2] == 0x0E && out[3] == 0x23 && out[4] == 0x01)
		<< "DirectInput callback operand follows the live LP base";
}

TEST(LnpSites, OperandsRelocate) {
	std::vector<unsigned char> out;
	for (const uint32_t base : { 0x001D0000u, 0x00710000u }) {
		EXPECT_TRUE(Expand(kCaptureModeTable.bytes, base, out) && (out == std::vector<unsigned char>{
			0x39, 0x0C, 0xB5, static_cast<unsigned char>((base + 0xF587B0u) & 0xff),
			static_cast<unsigned char>(((base + 0xF587B0u) >> 8) & 0xff),
			static_cast<unsigned char>(((base + 0xF587B0u) >> 16) & 0xff),
			static_cast<unsigned char>(((base + 0xF587B0u) >> 24) & 0xff) })) << "capture table relocates";
		EXPECT_TRUE(Expand(kCaptureRegistry.bytes, base, out) && out.size() == 10
			&& out[4] == static_cast<unsigned char>(base + 0xF8C2D8u)
			&& out[5] == static_cast<unsigned char>((base + 0xF8C2D8u) >> 8)
			&& out[6] == static_cast<unsigned char>((base + 0xF8C2D8u) >> 16)
			&& out[7] == static_cast<unsigned char>((base + 0xF8C2D8u) >> 24)) << "registry relocates";
		EXPECT_TRUE(Expand(kGateRtpcWriter.bytes, base, out) && out.size() == 16
			&& out[8] == static_cast<unsigned char>(base + 0xF58654u)
			&& out[11] == static_cast<unsigned char>((base + 0xF58654u) >> 24)) << "gate RTPC writer relocates";
		EXPECT_TRUE(Expand(kGateInputRtpcs.bytes, base, out) && out.size() == 23
			&& ReadU32(out, 7) == base + 0xE5C240u) << "input RTPC updater cookie relocates";
		EXPECT_TRUE(Expand(kGateProfileFloatWriter.bytes, base, out) && out.size() == 25
			&& ReadU32(out, 10) == base + 0xF614CCu) << "profile writer options global relocates";
		EXPECT_TRUE(Expand(kGateDetectorChain.bytes, base, out) && out.size() == 31
			&& out[1] == static_cast<unsigned char>(base + 0xF6057Cu)
			&& out[17] == static_cast<unsigned char>(base + 0xF6057Cu)) << "gate detector chain relocates both roots";
		EXPECT_TRUE(Expand(kCaptureVtable.bytes, base, out) && out.size() == 6
			&& out[2] == static_cast<unsigned char>(base + 0xE22FC0u)
			&& out[3] == static_cast<unsigned char>((base + 0xE22FC0u) >> 8)
			&& out[4] == static_cast<unsigned char>((base + 0xE22FC0u) >> 16)
			&& out[5] == static_cast<unsigned char>((base + 0xE22FC0u) >> 24)) << "vtable relocates";
		EXPECT_TRUE(Expand(kSustainHoldQuietCheck.bytes, base, out) && out.size() == 6
			&& out[0] == 0xDC && out[1] == 0x1D) << "sustain sites compare a double before patching";
		const auto expected = out;
		EXPECT_TRUE(Expand(kSustainHoldCalculation.bytes, base, out) && out == expected) << "both sustain sites use the same constant";
	}
}

// The table's eight pointers are the natives, in order.
TEST(LnpSites, VfsTable) {
	std::vector<unsigned char> out;
	EXPECT_TRUE(Expand(kVfsTable.bytes, 0, out) && out.size() == 32) << "VFS table size";
	for (int i = 0; i < 8 && out.size() == 32; ++i) {
		EXPECT_TRUE(ReadU32(out, i * 4) == kVfsNatives[i]) << "VFS table entry is its native";
	}
}

// Call sites whose rel32 the mods follow land on the mapped targets.
TEST(LnpSites, CallTargets) {
	std::vector<unsigned char> out;

	// The timer's JNZ and its NOP JMP replacement share the same displacement and end address.
	EXPECT_TRUE(Expand(kBootCacheTimer.bytes, 0, out) && out.size() == 15 && out[9] == 0x0F && out[10] == 0x85
		&& Target(kBootCacheTimer, 10) == kBootAudioRelease.rva) << "boot timer skips to the audio release";
	EXPECT_TRUE(Expand(kBootMenuCleanup.bytes, 0x00A20000, out) && out.size() == 18
		&& out[10] == 0x64 && out[11] == 0x05 && out[12] == 0x98 && out[13] == 0x01)
		<< "menu cleanup preloader pointer follows the load address";
	EXPECT_TRUE(Target(kMapperReferenceCall, 0) == kMapperReferenceTarget.rva) << "mapper reference call target";
	EXPECT_TRUE(Target(kUplayDialogCloser, 17) == kUplayDialogCloserTarget.rva) << "dialog hide call target";
	EXPECT_TRUE(Target(kRrDimCall, 0) == kRrDimTarget.rva) << "RR Dim call target";
	EXPECT_TRUE(Target(kPitchRoute, 0x52) == kPitchReference.rva) << "pitch route call target";

	// The Score Attack return mod takes each caller's return address as its span's length.
	EXPECT_TRUE(Expand(kLearnASongFlagClearCall.bytes, 0, out) && out.size() == 26
		&& Target(kLearnASongFlagClearCall, 21) == kGameModeFlagSetter.rva) << "Learn a Song flag clear call target";
	EXPECT_TRUE(Expand(kLearnASongTransitionCall.bytes, 0, out) && out.size() == 33
		&& Target(kLearnASongTransitionCall, 28) == kStageTransition.rva) << "Learn a Song transition call target";
	EXPECT_TRUE(Expand(kLasToScoreAttackCall.bytes, 0, out) && out.size() == 34
		&& Target(kLasToScoreAttackCall, 29) == kStageTransition.rva) << "Score Attack transition call target";
	EXPECT_TRUE(Expand(kSongListTickSlot.bytes, 0x001D0000, out)
		&& (out == std::vector<unsigned char>{ 0x10, 0x13, 0x42, 0x00 })) << "LP song-list slot points to Tick";
	EXPECT_TRUE(Target(kNonStopPlayTick, 4) == kSongListTick.rva) << "Non-Stop Play Tick calls the LAS Tick";
	EXPECT_TRUE(Expand(kNonStopPlayTickSlot.bytes, 0, out) && ReadU32(out, 0) == kNonStopPlayTick.rva)
		<< "Non-Stop Play slot points to its Tick";
	EXPECT_TRUE(Expand(kScoreAttackTickSlot.bytes, 0, out) && ReadU32(out, 0) == kScoreAttackTick.rva)
		<< "Score Attack slot points to its Tick";
	EXPECT_TRUE(Target(kToneDesignerTick, 0x19) == kSongListTick.rva) << "Tone Designer Tick calls the LAS Tick";
	EXPECT_TRUE(Expand(kShopGearTickSlot.bytes, 0, out) && ReadU32(out, 0) == kShopGearTick.rva)
		<< "Shop Gear slot points to its Tick";
	EXPECT_TRUE(Expand(kShopPacksTickSlot.bytes, 0, out) && ReadU32(out, 0) == kShopPacksTick.rva)
		<< "Shop Packs slot points to its Tick";
	EXPECT_TRUE(Expand(kToneDesignerTickSlot.bytes, 0, out) && ReadU32(out, 0) == kToneDesignerTick.rva)
		<< "Tone Designer slot points to its Tick";

	EXPECT_TRUE(Expand(kPitchRoute.bytes, 0, out) && out.size() >= 0x40) << "pitch route span";
	for (size_t at : { size_t(0x2C), size_t(0x3C) }) {
		if (out.size() < at + 4) {
			ADD_FAILURE() << "pitch manager operand present";
			continue;
		}
		EXPECT_TRUE(ReadU32(out, at) == kPitchManagerGlobal) << "pitch manager operand";

	}
}

TEST(LnpSites, LearnASongCallsReachTheListedFunctions) {
	const auto target = [](const Span& call, size_t displacement) {
		std::vector<unsigned char> bytes;
		EXPECT_TRUE(Expand(call.bytes, 0, bytes) && bytes.size() >= displacement + 4);
		uint32_t offset = 0;
		for (size_t i = 0; i < 4; ++i)
			offset |= static_cast<uint32_t>(bytes[displacement + i]) << (i * 8);

		return static_cast<uint32_t>(call.rva + displacement + 4 + offset);
	};

	EXPECT_EQ(target(kLearnASongMasteryCall, 2), kLearnASongMasteryWriter.rva);
	EXPECT_EQ(target(kLearnASongRestartCall, 5), kLearnASongRestart.rva);
}
