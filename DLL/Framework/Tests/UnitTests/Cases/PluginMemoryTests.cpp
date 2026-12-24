// rsmods.memory with the DLL's own checked read, on memory of this process that goes away as the game's does.
// PluginHostTests covers the interface's rules on a fake game.
//
// It provides the plugin host's side of the process, so the suite runs in one of its own ("Isolated"). The read is the
// MemUtil that MemoryProtectionTests.cpp includes.
#if defined(_WIN32)
#if defined(_M_IX86)

#include "stdafx.h"
#include "MemUtil.hpp"
#include "Framework/PluginHost.hpp"
#include "Plugin/include/RSModsSdk.hpp"

#include <atomic>
#include <cstdint>
#include <thread>

namespace {
	namespace PluginHost = Framework::PluginHost;

	constexpr std::uint32_t kPageSize = 0x1000;
	constexpr std::uint32_t kGlobalOffset = 0x20;
	constexpr std::uint32_t kObjectOffset = 0x10;
	constexpr std::uint32_t kValue = 0x13579BDF;

	const RSMemoryV1* g_memory = nullptr;

	int32_t RSCALL FetchMemory(const RSHost* host) {
		g_memory = reinterpret_cast<const RSMemoryV1*>(host->getInterface(RS_STR(RS_MEMORY_INTERFACE), RS_MEMORY_VERSION));
		return g_memory != nullptr;
	}

	std::uint32_t AddressIn(const void* pointer) {
		return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(pointer));
	}

	// Two pages: the first stands in for the executable and holds a global, which points at an object in the second.
	class PluginMemoryIsolated : public testing::Test {
	protected:
		void SetUp() override {
			pages_ = static_cast<unsigned char*>(VirtualAlloc(nullptr, 2 * kPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
			ASSERT_NE(pages_, nullptr);
			*reinterpret_cast<std::uint32_t*>(pages_ + kGlobalOffset) = AddressIn(ObjectPage());
			PutObject();

			const Framework::GameImage image{ Framework::GameVersion::Build::LearnAndPlayDec2024, AddressIn(pages_), kPageSize };
			PluginHost::ProvidePatching({ image, &MemUtil::TryReadBytes, nullptr, nullptr });
			ASSERT_TRUE(PluginHost::RunPluginMain(&FetchMemory, "MemoryPlugin", "RSMods test host"));
			memory_ = RSModsSdk::MemoryReader(g_memory);
		}

		void TearDown() override {
			VirtualFree(pages_, 0, MEM_RELEASE);
		}

		std::uint32_t Global() const { return AddressIn(pages_ + kGlobalOffset); }
		unsigned char* ObjectPage() const { return pages_ + kPageSize; }

		void PutObject() const {
			*reinterpret_cast<std::uint32_t*>(ObjectPage() + kObjectOffset) = kValue;
		}

		void FreeObject() const {
			VirtualFree(ObjectPage(), kPageSize, MEM_DECOMMIT);
		}

		void AllocateObject() const {
			VirtualAlloc(ObjectPage(), kPageSize, MEM_COMMIT, PAGE_READWRITE);
		}

		unsigned char* pages_ = nullptr;
		RSModsSdk::MemoryReader memory_;
	};
}

TEST_F(PluginMemoryIsolated, AChainReachesALiveObject) {
	const auto global = memory_.Locate(0, kGlobalOffset);
	ASSERT_EQ(global, Global());

	const auto address = memory_.Follow(*global, { kObjectOffset });
	ASSERT_EQ(address, AddressIn(ObjectPage()) + kObjectOffset);
	EXPECT_EQ(memory_.Read<std::uint32_t>(*address), kValue);
}

TEST_F(PluginMemoryIsolated, AFreedObjectFailsTheRead) {
	const std::uint32_t object = AddressIn(ObjectPage());
	FreeObject();

	EXPECT_FALSE(memory_.Read<std::uint32_t>(object + kObjectOffset));
	EXPECT_FALSE(memory_.Follow(Global(), { kObjectOffset, 0 })) << "a chain through it ends there";
	EXPECT_FALSE(memory_.Read<std::uint32_t>(object - 2)) << "and so does a value that runs into it";
}

TEST_F(PluginMemoryIsolated, AnUnreadablePageFailsTheRead) {
	DWORD before = 0;
	ASSERT_TRUE(VirtualProtect(ObjectPage(), kPageSize, PAGE_NOACCESS, &before));

	EXPECT_FALSE(memory_.Read<std::uint32_t>(AddressIn(ObjectPage()) + kObjectOffset));
	EXPECT_FALSE(memory_.Read<std::uint32_t>(0xFFFFFFF0)) << "nor is the end of the address space readable";
}

// A new page is zeroed, so the reader sees the value, a zero or a failed read, never anything else.
TEST_F(PluginMemoryIsolated, AnotherThreadReadsWhileTheObjectComesAndGoes) {
	std::atomic<bool> done{ false };
	std::atomic<int> reads{ 0 };
	std::atomic<int> wrong{ 0 };
	std::thread reader([&] {
		while (!done) {
			const auto address = memory_.Follow(Global(), { kObjectOffset });
			const auto value = address ? memory_.Read<std::uint32_t>(*address) : std::nullopt;
			if (value && *value != kValue && *value != 0)
				++wrong;
			++reads;
		}
	});

	for (int i = 0; i < 2000 || reads < 2000; ++i) {
		FreeObject();
		AllocateObject();
		PutObject();
	}
	done = true;
	reader.join();

	EXPECT_EQ(wrong, 0);
}

#endif
#endif
