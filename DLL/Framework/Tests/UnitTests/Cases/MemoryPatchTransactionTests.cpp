// MemUtil.hpp is a Windows header, so the case exists on Windows only. The transaction itself runs
// against the fake memory below, not the process's own code.
#if defined(_WIN32)

#define NOMINMAX
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "MemUtil.hpp"

namespace {
	using MemUtil::PatchByteState;
	using MemUtil::PatchOutcome;
	using MemUtil::PatchResult;
	using MemUtil::ToPatchResult;
	using MemUtil::Detail::PatchTransactionOperations;
	using MemUtil::Detail::PatchTransactionRegion;
	using MemUtil::Detail::PatchTransactionSite;

	struct Event {
		char operation;
		uintptr_t address;
		unsigned char value;
		uint32_t protection;
	};

	struct FakeMemory {
		static constexpr uintptr_t Base = 0x1000;
		std::array<unsigned char, 64> bytes{};
		std::vector<Event> events;
		unsigned int readCalls = 0;
		unsigned int writeCalls = 0;
		unsigned int protectCalls = 0;
		unsigned int failWriteCall = 0;
		unsigned int failProtectCall = 0;
		bool failRead = false;

		bool Contains(uintptr_t address, size_t length) const noexcept {
			return address >= Base && address - Base <= bytes.size()
				&& length <= bytes.size() - (address - Base);
		}
	};

	bool Read(void* context, uintptr_t address, unsigned char* output, size_t length) noexcept {
		auto& memory = *static_cast<FakeMemory*>(context);
		++memory.readCalls;
		if (memory.failRead || !memory.Contains(address, length))
			return false;
		memcpy(output, memory.bytes.data() + (address - FakeMemory::Base), length);
		return true;
	}

	bool Write(void* context, uintptr_t address, const unsigned char* input, size_t length,
		bool) noexcept {
		auto& memory = *static_cast<FakeMemory*>(context);
		++memory.writeCalls;
		const unsigned char value = length ? input[0] : 0;
		memory.events.push_back({ 'W', address, value, 0 });
		if (memory.writeCalls == memory.failWriteCall || !memory.Contains(address, length))
			return false;
		memcpy(memory.bytes.data() + (address - FakeMemory::Base), input, length);
		return true;
	}

	bool Protect(void* context, uintptr_t address, size_t, uint32_t protection) noexcept {
		auto& memory = *static_cast<FakeMemory*>(context);
		++memory.protectCalls;
		memory.events.push_back({ 'P', address, 0, protection });
		return memory.protectCalls != memory.failProtectCall;
	}

	bool Flush(void* context, uintptr_t address, size_t) noexcept {
		auto& memory = *static_cast<FakeMemory*>(context);
		memory.events.push_back({ 'F', address, 0, 0 });
		return true;
	}

	PatchTransactionOperations Operations(FakeMemory& memory) {
		memory.events.reserve(32);
		return { &memory, Read, Write, Protect, Flush };
	}

	std::array<PatchTransactionSite, 2> Sites(bool gateway = false) {
		static constexpr unsigned char originalA[] = { 1, 2 };
		static constexpr unsigned char replacementA[] = { 11, 12 };
		static constexpr unsigned char originalB[] = { 3, 4 };
		static constexpr unsigned char replacementB[] = { 13, 14 };
		return {{
			{ FakeMemory::Base, originalA, replacementA, false, gateway, false },
			{ FakeMemory::Base + 8, originalB, replacementB, false, false, false }
		}};
	}

	std::array<PatchTransactionRegion, 2> Regions() {
		return {{
			{ FakeMemory::Base, 8, 0x04, FakeMemory::Base, 8, false },
			{ FakeMemory::Base + 8, 8, 0x20, FakeMemory::Base + 8, 8, false }
		}};
	}

	testing::AssertionResult Wrote(const Event& event, uintptr_t address, unsigned char value) {
		if (event.operation == 'W' && event.address == address && event.value == value)
			return testing::AssertionSuccess();
		return testing::AssertionFailure() << "event " << event.operation << " at 0x" << std::hex << event.address
			<< std::dec << " value " << int(event.value) << ", expected W at 0x" << std::hex << address << std::dec
			<< " value " << int(value);
	}

	testing::AssertionResult Protected(const Event& event, uintptr_t address, uint32_t protection) {
		if (event.operation == 'P' && event.address == address && event.protection == protection)
			return testing::AssertionSuccess();
		return testing::AssertionFailure() << "event " << event.operation << " at 0x" << std::hex << event.address
			<< " protection 0x" << event.protection << ", expected P at 0x" << address << " protection 0x" << protection;
	}

	// Each case starts from fresh fake memory holding the original bytes (1, 2 at Base, 3, 4 at Base + 8), where
	// the old main() reset one shared FakeMemory before each step.
	class MemoryPatchTransaction : public testing::Test {
	protected:
		FakeMemory memory{};
		uintptr_t failureAddress = 0;

		void SetUp() override {
			memory.bytes[0] = 1;
			memory.bytes[1] = 2;
			memory.bytes[8] = 3;
			memory.bytes[9] = 4;
		}

		// Patches both sites, the first one a gateway if asked.
		PatchOutcome Run(bool gateway) {
			PatchTransactionOperations operations = Operations(memory);
			auto sites = Sites(gateway);
			auto regions = Regions();
			return MemUtil::Detail::RunPatchTransaction(sites, regions, operations, false, 0x40, &failureAddress);
		}
	};
}

TEST_F(MemoryPatchTransaction, PatchResultMapping) {
	// Current boot bundles stage at most 24 patch sites.
	static_assert(MemUtil::PreparedPatchSet::MaxSites >= 24);
	EXPECT_TRUE(!MemUtil::Detail::CanReplacePreparedRecord(PatchResult::Installed, false));
	EXPECT_TRUE(!MemUtil::Detail::CanReplacePreparedRecord(PatchResult::RollbackIncomplete, false));
	EXPECT_TRUE(!MemUtil::Detail::CanReplacePreparedRecord(PatchResult::Original, true));
	EXPECT_TRUE(MemUtil::Detail::CanReplacePreparedRecord(PatchResult::Original, false));

	EXPECT_TRUE((ToPatchResult({ PatchByteState::Replacement, true, true, false }) == PatchResult::Installed));
	EXPECT_TRUE((ToPatchResult({ PatchByteState::Replacement, true, false, false }) == PatchResult::Installed));
	EXPECT_TRUE((ToPatchResult({ PatchByteState::Original, true, true, false }) == PatchResult::Original));
	EXPECT_TRUE((ToPatchResult({ PatchByteState::Original, true, false, false }) == PatchResult::RollbackIncomplete));
	EXPECT_TRUE((ToPatchResult({ PatchByteState::Unknown, true, true, false }) == PatchResult::RollbackIncomplete));
}

TEST_F(MemoryPatchTransaction, CaptureOriginalBytes) {
	PatchTransactionOperations operations = Operations(memory);
	const unsigned char expected[] = { 1, 2 };
	std::array<unsigned char, 2> captured{};
	EXPECT_TRUE(MemUtil::Detail::CaptureOriginalBytes(FakeMemory::Base, expected, captured, operations));
	const unsigned char wrong[] = { 9, 2 };
	EXPECT_TRUE(!MemUtil::Detail::CaptureOriginalBytes(FakeMemory::Base, wrong, captured, operations));
	memory.failRead = true;
	EXPECT_TRUE((!MemUtil::Detail::CaptureOriginalBytes(FakeMemory::Base, {}, captured, operations)));
	memory.failRead = false;
	EXPECT_TRUE((!MemUtil::Detail::CaptureOriginalBytes(FakeMemory::Base + 128, {}, captured, operations)));
}

TEST_F(MemoryPatchTransaction, CommitPublishesAndRestoresProtection) {
	const PatchOutcome outcome = Run(true);
	EXPECT_TRUE(outcome.bytes == PatchByteState::Replacement && outcome.instructionCacheFlushed
		&& outcome.protectionRestored && outcome.everPublished);
	EXPECT_TRUE(failureAddress == 0);
	ASSERT_TRUE(memory.events.size() == 8);
	EXPECT_TRUE(Protected(memory.events[0], FakeMemory::Base, 0x40));
	EXPECT_TRUE(Protected(memory.events[1], FakeMemory::Base + 8, 0x40));
	EXPECT_TRUE(Wrote(memory.events[2], FakeMemory::Base, 11));
	EXPECT_TRUE(Wrote(memory.events[4], FakeMemory::Base + 8, 13));
	EXPECT_TRUE(Protected(memory.events[6], FakeMemory::Base + 8, 0x20));
	EXPECT_TRUE(Protected(memory.events[7], FakeMemory::Base, 0x04));
}

TEST_F(MemoryPatchTransaction, WriteFailureRollsBack) {
	memory.failWriteCall = 2;
	const PatchOutcome outcome = Run(true);
	EXPECT_TRUE(outcome.bytes == PatchByteState::Original && outcome.instructionCacheFlushed
		&& outcome.protectionRestored && outcome.everPublished);
	EXPECT_TRUE(ToPatchResult(outcome) == PatchResult::Original);
	EXPECT_TRUE(Wrote(memory.events[2], FakeMemory::Base, 11));
	EXPECT_TRUE(Wrote(memory.events[4], FakeMemory::Base + 8, 13));
	EXPECT_TRUE(Wrote(memory.events[5], FakeMemory::Base + 8, 3));
	EXPECT_TRUE(Wrote(memory.events[7], FakeMemory::Base, 1));
}

TEST_F(MemoryPatchTransaction, ProtectFailureWritesNothing) {
	memory.failProtectCall = 2;
	const PatchOutcome outcome = Run(false);
	EXPECT_TRUE(outcome.bytes == PatchByteState::Original && outcome.protectionRestored);
	EXPECT_TRUE(memory.writeCalls == 0);
	ASSERT_TRUE(memory.events.size() == 3);
	EXPECT_TRUE(Protected(memory.events[2], FakeMemory::Base, 0x04));
}

// Unique pattern search covers the whole range, including a match at its very end.
TEST_F(MemoryPatchTransaction, UniquePatternSearch) {

	using MemUtil::Detail::FindPatternOffset;
	using MemUtil::Detail::FindUniquePatternOffset;
	const unsigned char pattern[] = { 0xAA, 0x00, 0xCC };
	const char mask[] = "x?x";
	std::array<unsigned char, 32> text{};
	text[28] = 0xAA;
	text[29] = 0x11;
	text[30] = 0xCC;
	EXPECT_TRUE(FindPatternOffset(text.data(), text.size(), 0, pattern, mask) == 28);
	EXPECT_TRUE(FindUniquePatternOffset(text.data(), text.size(), pattern, mask) == 28);
	text[29] = 0xAA;
	text[31] = 0xCC;
	EXPECT_TRUE(FindPatternOffset(text.data(), text.size(), 0, pattern, mask) == 28);
	EXPECT_TRUE(FindPatternOffset(text.data(), text.size(), 29, pattern, mask) == 29);
	EXPECT_TRUE(FindUniquePatternOffset(text.data(), text.size(), pattern, mask) == text.size());
	text.fill(0);
	text[4] = 0xAA;
	text[6] = 0xCC;
	text[29] = 0xAA;
	text[31] = 0xCC;
	EXPECT_TRUE(FindUniquePatternOffset(text.data(), text.size(), pattern, mask) == text.size());
	text[29] = 0;
	EXPECT_TRUE(FindUniquePatternOffset(text.data(), text.size(), pattern, mask) == 4);
	EXPECT_TRUE(FindUniquePatternOffset(text.data(), 2, pattern, mask) == 2);
	EXPECT_TRUE(FindPatternOffset(text.data(), text.size(), 31, pattern, mask) == text.size());
}

TEST(BytesRequest, BuildsExpectedFields) {
	const std::array<unsigned char, 3> expected = { 0x90, 0x90, 0x90 };
	const std::array<unsigned char, 3> replacement = { 0x31, 0xC0, 0x90 };
	const uintptr_t site = 0x00401234;

	const auto request = MemUtil::BytesRequest(site, expected, replacement);
	EXPECT_EQ(request.address, reinterpret_cast<LPVOID>(site));
	EXPECT_EQ(request.kind, MemUtil::PreparedPatchKind::Bytes);
	EXPECT_EQ(request.expectedBytes.data(), expected.data());
	EXPECT_EQ(request.expectedBytes.size(), expected.size());
	EXPECT_EQ(request.replacementBytes.data(), replacement.data());
	EXPECT_EQ(request.replacementBytes.size(), replacement.size());
	EXPECT_EQ(request.length, replacement.size());
}

#endif
