#include "Framework/InstructionPatch.hpp"
#include "DisconnectedPolicy.hpp"
#include "LnpSites.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace {
	using namespace Framework::InstructionPatch;
	using Memory = std::map<std::uintptr_t, std::vector<std::uint8_t>>;
	using Bytes3 = std::array<std::uint8_t, 3>;
	using Bytes6 = std::array<std::uint8_t, 6>;
	using Bytes8 = std::array<std::uint8_t, 8>;
	using Build = Framework::GameVersion::Build;

	// The disconnected-mode patch keeps P2's input only in modes 0 and 2, and each build's exit jump lands where
	// the patched instruction's displacement says.
	constexpr bool ResetMaskKeepsOnlyModesZeroAndTwo() {
		for (int mode = 0; mode < 256; ++mode) {
			const bool keep = (mode & DisconnectedPolicy::kResetMask) == 0;
			if (keep != (mode == 0 || mode == 2))
				return false;
		}
		return true;
	}
	static_assert(ResetMaskKeepsOnlyModesZeroAndTwo());
	static_assert(DisconnectedPolicy::kMode.september2022Va + 5 + 0x41 == DisconnectedPolicy::kExit.september2022Va);
	static_assert(DisconnectedPolicy::kMode.learnAndPlayRva + 4 + 0x3E == DisconnectedPolicy::kExit.learnAndPlayRva);

	auto ReadMemory(Memory& memory) {
		return [&memory](std::uintptr_t address, auto& bytes) {
			const auto found = memory.find(address);
			if (found == memory.end() || found->second.size() != bytes.size())
				return false;
			std::copy(found->second.begin(), found->second.end(), bytes.begin());
			return true;
		};
	}

	std::vector<std::uint8_t> Vec(const Bytes3& bytes) { return { bytes.begin(), bytes.end() }; }

	// The fake process memory and the two sites every case starts from.
	class InstructionPatchSites : public testing::Test {
	protected:
		const Bytes3 expected{ 0xE8, 0x10, 0x20 };
		const Bytes3 replacement{ 0x90, 0x90, 0x90 };
		const VersionedPattern<3> exactPattern{ ExactPattern(expected), ExactPattern(expected) };
		Memory memory{
			{ 0x1000, Vec(expected) },
			{ 0x2000, { 0x11, 0x22, 0x33 } },
		};
		decltype(ReadMemory(memory)) read = ReadMemory(memory);

		const Bytes3 secondExpected{ 0x11, 0x22, 0x33 };
		const Bytes3 secondReplacement{ 0x91, 0x92, 0x93 };
		const VersionedPattern<3> secondPattern{ ExactPattern(secondExpected), ExactPattern(secondExpected) };
		const SiteDescriptor<3> firstSite = MakeSite("first", 0x1000, Build::September2022, exactPattern, replacement);
		const SiteDescriptor<3> secondSite = MakeSite("second", 0x2000, Build::September2022, secondPattern, secondReplacement);
	};
}


TEST_F(InstructionPatchSites, ExactSiteCapturesAndRejectsMismatch) {
	const auto exactSite = MakeSite("exact", 0x1000, Build::September2022, exactPattern, replacement);
	auto capturedExact = CaptureSites(read, exactSite);
	ASSERT_TRUE(capturedExact.failure == ValidationFailure::None);
	EXPECT_TRUE(capturedExact.sites[0].original == Vec(expected));

	memory[0x1000][1] ^= 1;
	EXPECT_TRUE(CaptureSites(read, exactSite).failure == ValidationFailure::Mismatch);
}

TEST_F(InstructionPatchSites, LearnAndPlayAbsoluteOperand) {
	std::vector<unsigned char> expanded;
	EXPECT_TRUE(LnpSites::Expand("DD 05 @E25C50", 0x1D0000, expanded));
	EXPECT_TRUE((expanded == std::vector<unsigned char>{ 0xDD, 0x05, 0x50, 0x5C, 0xFF, 0x00 }));

	Bytes6 lpExpected{};
	std::copy(expanded.begin(), expanded.end(), lpExpected.begin());
	const VersionedPattern<6> lpPattern{ UnavailablePattern<6>(), ExactPattern(lpExpected) };
	const auto lpSite = MakeSite("LP absolute operand", 0x3000, Build::LearnAndPlayDec2024,
		lpPattern, lpExpected);
	memory[0x3000] = std::vector<std::uint8_t>(lpExpected.begin(), lpExpected.end());
	EXPECT_TRUE(CaptureSites(read, lpSite).failure == ValidationFailure::None);

	EXPECT_TRUE(LnpSites::Expand("DD 05 @E25C50", 0x1E0000, expanded));
	EXPECT_TRUE(!std::equal(expanded.begin(), expanded.end(), lpExpected.begin()));
}

TEST_F(InstructionPatchSites, MaskedFocusFlag) {
	const Bytes8 focusZero{ 0, 0, 0, 0, 4, 0, 0, 0 };
	const Bytes8 focusOne{ 1, 0, 0, 0, 4, 0, 0, 0 };
	const auto focusMask = MakeBytes(0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF);
	const VersionedPattern<8> focusPattern{
		MaskedPattern(focusZero, focusMask),
		MaskedPattern(focusOne, focusMask),
	};
	const auto focusSite = MakeSite("focus flag", 0x4000, Build::September2022, focusPattern, focusOne);

	memory[0x4000] = std::vector<std::uint8_t>(focusZero.begin(), focusZero.end());
	EXPECT_TRUE(CaptureSites(read, focusSite).failure == ValidationFailure::None);
	memory[0x4000] = std::vector<std::uint8_t>(focusOne.begin(), focusOne.end());
	EXPECT_TRUE(CaptureSites(read, focusSite).failure == ValidationFailure::None);
	memory[0x4000][4] = 3;
	EXPECT_TRUE(CaptureSites(read, focusSite).failure == ValidationFailure::Mismatch);
}

// Committing and rolling back the appended sites is MemUtil's job, covered against real pages by
// MemoryProtectionIsolated.PreparedSetWithoutAllocation and against fake memory by MemoryPatchTransaction.
TEST_F(InstructionPatchSites, AppendCapturedHandsOverEverySite) {
	const auto captured = CaptureSites(read, firstSite, secondSite);
	ASSERT_TRUE(captured.failure == ValidationFailure::None && captured.sites.size() == 2);

	std::vector<std::uintptr_t> appended;
	EXPECT_TRUE(AppendCaptured(captured, [&](const CapturedSite& site) {
		appended.push_back(site.address);
		return true;

	}));
	EXPECT_TRUE((appended == std::vector<std::uintptr_t>{ 0x1000, 0x2000 })) << "every site, in order";
	EXPECT_TRUE(captured.sites[0].original == Vec(expected) && captured.sites[0].replacement == Vec(replacement));
	EXPECT_TRUE(captured.sites[1].original == Vec(secondExpected) && captured.sites[1].replacement == Vec(secondReplacement));

	appended.clear();
	EXPECT_TRUE(!AppendCaptured(captured, [&](const CapturedSite& site) {
		appended.push_back(site.address);
		return false;
	})) << "a refused site fails the append";
	EXPECT_TRUE(appended.size() == 1) << "and stops it";

	memory[0x2000][0] ^= 1;
	const auto mismatched = CaptureSites(read, firstSite, secondSite);
	appended.clear();
	EXPECT_TRUE(!AppendCaptured(mismatched, [&](const CapturedSite& site) {
		appended.push_back(site.address);
		return true;
	})) << "a failed capture appends nothing";
	EXPECT_TRUE(appended.empty());
}


TEST(InstructionPatch, RelativeJump) {
	std::array<std::uint8_t, 6> jump{};
	EXPECT_TRUE(BuildRelativeJump(0x1000, 0x2000, jump));
	EXPECT_TRUE((jump == Bytes6{ 0xE9, 0xFB, 0x0F, 0x00, 0x00, 0x90 }));

	// Only a 64-bit build can be out of rel32 range.
	if constexpr (sizeof(std::uintptr_t) > sizeof(std::uint32_t))
		EXPECT_TRUE(!BuildRelativeJump(0x1000, 0x90000000, jump));
}
