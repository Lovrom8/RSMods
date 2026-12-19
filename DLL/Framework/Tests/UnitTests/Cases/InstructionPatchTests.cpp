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

	enum class EngineResult { Installed, Original, RollbackIncomplete };

	class InjectedEngine {
	public:
		explicit InjectedEngine(Memory& memory) : memory_(memory) {}

		bool Append(const CapturedSite& site) {
			requests_.push_back({ site.address, site.original, site.replacement });
			return true;
		}

		EngineResult Commit() {
			if (attempted_)
				return EngineResult::Original;
			for (const auto& request : requests_) {
				if (memory_[request.address] != request.original)
					return EngineResult::Original;
			}
			for (const auto& request : requests_)
				memory_[request.address] = request.replacement;
			attempted_ = true;
			return EngineResult::Installed;
		}

		EngineResult Rollback() {
			if (!attempted_)
				return EngineResult::Original;
			for (const auto& request : requests_) {
				if (memory_[request.address] != request.replacement)
					return EngineResult::RollbackIncomplete;
			}
			for (const auto& request : requests_)
				memory_[request.address] = request.original;
			return EngineResult::Original;
		}

	private:
		struct Request {
			std::uintptr_t address;
			std::vector<std::uint8_t> original;
			std::vector<std::uint8_t> replacement;
		};
		Memory& memory_;
		std::vector<Request> requests_;
		bool attempted_ = false;
	};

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

TEST(InstructionPatch, DisconnectedPolicyResetMaskAndExits) {
	using namespace DisconnectedPolicy;
	for (int mode = 0; mode < 256; ++mode) {
		const bool keep = (mode & kResetMask) == 0;
		EXPECT_TRUE(keep == (mode == 0 || mode == 2));
	}

	EXPECT_TRUE(kMode.september2022Va + 5 + 0x41 == kExit.september2022Va);
	EXPECT_TRUE(kMode.learnAndPlayRva + 4 + 0x3E == kExit.learnAndPlayRva);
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

TEST_F(InstructionPatchSites, CommitAndRollbackTwoSites) {
	for (int toggle = 0; toggle < 2; ++toggle) {
		const auto captured = CaptureSites(read, firstSite, secondSite);
		EXPECT_TRUE(captured.failure == ValidationFailure::None && captured.sites.size() == 2);

		InjectedEngine engine(memory);
		EXPECT_TRUE(AppendCaptured(captured, [&](const CapturedSite& site) { return engine.Append(site); }));
		EXPECT_TRUE(engine.Commit() == EngineResult::Installed);
		EXPECT_TRUE(memory[0x1000] == Vec(replacement));
		EXPECT_TRUE(memory[0x2000] == Vec(secondReplacement));
		EXPECT_TRUE(engine.Rollback() == EngineResult::Original);
		EXPECT_TRUE(engine.Commit() == EngineResult::Original);
	}
}

TEST_F(InstructionPatchSites, RollbackLeavesChangedSiteAlone) {
	const auto capturedOwned = CaptureSites(read, firstSite, secondSite);
	InjectedEngine owner(memory);
	EXPECT_TRUE(AppendCaptured(capturedOwned, [&](const CapturedSite& site) { return owner.Append(site); }));
	EXPECT_TRUE(owner.Commit() == EngineResult::Installed);

	memory[0x2000][0] = 0xFF;
	const auto changedSecond = memory[0x2000];
	EXPECT_TRUE(owner.Rollback() == EngineResult::RollbackIncomplete);
	EXPECT_TRUE(memory[0x1000] == Vec(replacement));
	EXPECT_TRUE(memory[0x2000] == changedSecond);
}

TEST(InstructionPatch, RelativeJump) {
	std::array<std::uint8_t, 6> jump{};
	EXPECT_TRUE(BuildRelativeJump(0x1000, 0x2000, jump));
	EXPECT_TRUE((jump == Bytes6{ 0xE9, 0xFB, 0x0F, 0x00, 0x00, 0x90 }));

	// Only a 64-bit build can be out of rel32 range.
	if constexpr (sizeof(std::uintptr_t) > sizeof(std::uint32_t))
		EXPECT_TRUE(!BuildRelativeJump(0x1000, 0x90000000, jump));
}
