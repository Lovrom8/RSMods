#include "Framework/DrawRegistry.hpp"
#include "Framework/IMod.hpp"

#include "Framework/Tests/UnitTests/TestDrawTypes.h"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using Framework::DrawRegistry;
using Framework::DrawContext;
using Framework::DrawResult;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::IMod;
using TestHelpers::NamedMod;

// Every case builds its own DrawRegistry; the mods and meshes below hold nothing but an Id, so the cases
// share them as the old main() did.
namespace {
	NamedMod modA("ModA");
	NamedMod modB("ModB");
	NamedMod modC("ModC");
	Mesh dummyMesh;
	ThiccMesh dummyThicc;
}

// 1. Priority ordering: lower priority runs first, tie-breaks on owner ID.
TEST(DrawRegistry, PriorityOrdering) {
	DrawRegistry reg;
	reg.Register(&modB, "interceptorB", 10, DrawPath::Indexed, [](DrawContext&) {
		return DrawResult{ DrawOutcome::Pass };
	});
	reg.Register(&modA, "interceptorA1", 10, DrawPath::Indexed, [](DrawContext&) {
		return DrawResult{ DrawOutcome::Pass };
	});
	reg.Register(&modC, "interceptorC", 5, DrawPath::Indexed, [](DrawContext&) {
		return DrawResult{ DrawOutcome::Pass };
	});

	reg.RebuildActive([](const IMod*) { return true; });
	auto snap = reg.ActiveSnapshot(DrawPath::Indexed);

	EXPECT_TRUE(snap->size() == 3) << "snapshot has 3 entries";
	EXPECT_TRUE((*snap)[0].ownerId == "ModC" && (*snap)[0].priority == 5) << "lowest priority (5) runs first";
	EXPECT_TRUE((*snap)[1].ownerId == "ModA" && (*snap)[1].priority == 10) << "tied priority (10) breaks on ownerId asc (ModA)";
	EXPECT_TRUE((*snap)[2].ownerId == "ModB" && (*snap)[2].priority == 10) << "tied priority (10) breaks on ownerId asc (ModB)";
}


// 2. Snapshot rebuild: only currently-enabled owners are in snapshot.
TEST(DrawRegistry, SnapshotRebuild) {
	DrawRegistry reg;
	reg.Register(&modA, "a", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modB, "b", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });

	// Only modA enabled
	reg.RebuildActive([&](const IMod* m) { return m == &modA; });
	auto snap1 = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(snap1->size() == 1 && (*snap1)[0].ownerId == "ModA") << "only enabled mod appears in active snapshot";

	// Now enable modB, disable modA
	reg.RebuildActive([&](const IMod* m) { return m == &modB; });
	auto snap2 = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(snap2->size() == 1 && (*snap2)[0].ownerId == "ModB") << "rebuild refreshes active entries";

	// All disabled
	reg.RebuildActive([](const IMod*) { return false; });
	auto snap3 = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(snap3->empty()) << "disabled all results in empty snapshot";
}


// 4. Path routing: Indexed, Primitive, Both.
TEST(DrawRegistry, PathRouting) {
	DrawRegistry reg;
	reg.Register(&modA, "idxOnly", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modB, "primOnly", 0, DrawPath::Primitive, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modC, "both", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });

	reg.RebuildActive([](const IMod*) { return true; });
	auto snapIdx = reg.ActiveSnapshot(DrawPath::Indexed);
	auto snapPrim = reg.ActiveSnapshot(DrawPath::Primitive);

	EXPECT_TRUE(snapIdx->size() == 2) << "Indexed path receives Indexed and Both";
	EXPECT_TRUE(snapPrim->size() == 2) << "Primitive path receives Primitive and Both";
}


// 5. Execution walk: outcomes Pass, ReplaceTexture, Hide, Show.
TEST(DrawRegistry, ExecutionWalk) {
	DrawRegistry reg;
	std::vector<std::string> executionOrder;

	reg.Register(&modA, "inter1", 1, DrawPath::Indexed, [&](DrawContext&) {
		executionOrder.push_back("inter1");
		return DrawResult{ DrawOutcome::ReplaceTexture, 1, nullptr };
	});
	reg.Register(&modB, "inter2", 2, DrawPath::Indexed, [&](DrawContext&) {
		executionOrder.push_back("inter2");
		return DrawResult{ DrawOutcome::Pass };
	});
	reg.Register(&modC, "inter3", 3, DrawPath::Indexed, [&](DrawContext&) {
		executionOrder.push_back("inter3");
		return DrawResult{ DrawOutcome::Hide };
	});

	NamedMod modD("ModD");
	reg.Register(&modD, "inter4", 4, DrawPath::Indexed, [&](DrawContext&) {
		executionOrder.push_back("inter4");
		return DrawResult{ DrawOutcome::Pass };
	});

	reg.RebuildActive([](const IMod*) { return true; });
	auto snap = reg.ActiveSnapshot(DrawPath::Indexed);

	DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
	DrawOutcome finalOutcome = DrawOutcome::Pass;
	for (const auto& e : *snap) {
		DrawResult r = e.fn(ctx);
		if (r.outcome == DrawOutcome::Hide || r.outcome == DrawOutcome::Show) {
			finalOutcome = r.outcome;
			break;
		}
	}

	EXPECT_TRUE(executionOrder.size() == 3 &&
		executionOrder[0] == "inter1" &&
		executionOrder[1] == "inter2" &&
		executionOrder[2] == "inter3") << "execution order stops at terminal outcome (Hide)";
	EXPECT_TRUE(finalOutcome == DrawOutcome::Hide) << "terminal outcome is Hide";
}


// 6. DrawContext StageCRC caching and custom provider injection.
TEST(DrawRegistry, StageCrcCaching) {
	int crcComputeCount = 0;
	auto customCrc = [&](IDirect3DDevice9*, DWORD stage) -> std::optional<DWORD> {
		++crcComputeCount;
		if (stage == 1) return 0x12345678;
		return std::nullopt;
	};

	DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false, customCrc);

	auto crc1_first = ctx.StageCRC(1);
	auto crc1_second = ctx.StageCRC(1);
	auto crc2_first = ctx.StageCRC(2);

	EXPECT_TRUE(crc1_first.has_value() && *crc1_first == 0x12345678) << "StageCRC returns computed CRC";
	EXPECT_TRUE(crc1_second.has_value() && *crc1_second == 0x12345678) << "StageCRC cached on repeated query";
	EXPECT_TRUE(crcComputeCount == 2) << "StageCRC compute count is 1 for stage 1"; // stage 1 once, stage 2 once
	EXPECT_TRUE(!crc2_first.has_value()) << "StageCRC returns nullopt for non-existent texture";
}


// 7. Texture regeneration fan-out and lifecycle cleanup.
TEST(DrawRegistry, TextureRegeneration) {
	DrawRegistry reg;
	int modARegenCount = 0;
	int modBRegenCount = 0;
	IDirect3DDevice9* passedDevice = nullptr;

	reg.RegisterTextureRegen(&modA, [&](IDirect3DDevice9* dev) {
		++modARegenCount;
		passedDevice = dev;
	});

	reg.RegisterTextureRegen(&modB, [&](IDirect3DDevice9*) {
		++modBRegenCount;
	});

	// Fake device pointer for test
	IDirect3DDevice9* dummyDevice = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0xDEADBEEF));

	// Null device is a no-op
	reg.RegenerateAllTextures(nullptr);
	EXPECT_TRUE(modARegenCount == 0 && modBRegenCount == 0) << "null device does not invoke callbacks";

	// Non-null device runs all registered callbacks
	reg.RegenerateAllTextures(dummyDevice);
	EXPECT_TRUE(modARegenCount == 1 && modBRegenCount == 1) << "RegenerateAllTextures invokes registered callbacks";
	EXPECT_TRUE(passedDevice == dummyDevice) << "passed device pointer matches";

	// Re-registering replaces callback rather than duplicating
	reg.RegisterTextureRegen(&modA, [&](IDirect3DDevice9*) {
		modARegenCount += 10;
	});
	reg.RegenerateAllTextures(dummyDevice);
	EXPECT_TRUE(modARegenCount == 11 && modBRegenCount == 2) << "re-registration replaces callback without duplication";

	// RemoveMod unregisters texture regen callbacks for that mod
	reg.RemoveMod(&modA);
	reg.RegenerateAllTextures(dummyDevice);
	EXPECT_TRUE(modARegenCount == 11 && modBRegenCount == 3) << "RemoveMod unregisters texture regen callbacks for owner";
}


// 8. Deferred texture release lifecycle (RegisterTextureLifecycle, RequestTextureRelease, RunPendingReleases, CancelTextureRelease).
TEST(DrawRegistry, DeferredTextureRelease) {
	DrawRegistry reg;
	int modARegenCount = 0;
	int modAReleaseCount = 0;
	int modBReleaseCount = 0;

	reg.RegisterTextureLifecycle(
		&modA,
		[&](IDirect3DDevice9*) { ++modARegenCount; },
		[&]() { ++modAReleaseCount; }
	);

	reg.RegisterTextureLifecycle(
		&modB,
		nullptr,
		[&]() { ++modBReleaseCount; }
	);

	// Non-null device runs registered regen callback
	IDirect3DDevice9* dummyDevice = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0xDEADBEEF));
	reg.RegenerateAllTextures(dummyDevice);
	EXPECT_TRUE(modARegenCount == 1) << "RegisterTextureLifecycle wires regen callback";

	// No release requested yet -> RunPendingReleases is a no-op
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 0 && modBReleaseCount == 0) << "RunPendingReleases without requests does nothing";

	// Enqueue release for modA idempotently (multiple requests = 1 release invocation)
	reg.RequestTextureRelease(&modA);
	reg.RequestTextureRelease(&modA);
	reg.RequestTextureRelease(&modB);

	// Run pending releases drains both callbacks
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 1 && modBReleaseCount == 1) << "RunPendingReleases drains requested releases once (idempotent enqueue)";

	// Subsequent RunPendingReleases does not invoke again (drained)
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 1 && modBReleaseCount == 1) << "RunPendingReleases is cleared after drain";

	// CancelTextureRelease cancels a pending release before drain
	reg.RequestTextureRelease(&modA);
	reg.CancelTextureRelease(&modA);
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 1) << "CancelTextureRelease removes pending release before drain";

	// RemoveMod keeps an already-queued release (a mod faulting while Active queues it in OnDisabled)
	reg.RequestTextureRelease(&modA);
	reg.RemoveMod(&modA);
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 2) << "RemoveMod still runs a release queued before removal";

	// ...but unregisters the callback, so later requests do nothing
	reg.RequestTextureRelease(&modA);
	reg.RunPendingReleases();
	EXPECT_TRUE(modAReleaseCount == 2) << "RemoveMod unregisters the release callback";
}


// Path flags: UP draws are opt-in, All covers every path, a combined query has no list of its own.
TEST(DrawRegistry, PathFlags) {
	DrawRegistry reg;
	reg.Register(&modA, "both", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modB, "up", 0, DrawPath::PrimitiveUP, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modC, "all", 0, DrawPath::All, [](DrawContext&) { return DrawResult{}; });
	reg.RebuildActive([](const IMod*) { return true; });

	EXPECT_TRUE(reg.ActiveSnapshot(DrawPath::Indexed)->size() == 2
		&& reg.ActiveSnapshot(DrawPath::Primitive)->size() == 2) << "Both reaches Indexed and Primitive";
	const auto primitiveUp = reg.ActiveSnapshot(DrawPath::PrimitiveUP);
	EXPECT_TRUE(primitiveUp->size() == 2
		&& (*primitiveUp)[0].ownerId == "ModB" && (*primitiveUp)[1].ownerId == "ModC") << "PrimitiveUP holds only UP and All registrations";
	const auto indexedUp = reg.ActiveSnapshot(DrawPath::IndexedUP);
	EXPECT_TRUE(indexedUp->size() == 1 && (*indexedUp)[0].ownerId == "ModC") << "Both does not opt into UP draws";
	EXPECT_TRUE(reg.ActiveSnapshot(DrawPath::Both)->empty()) << "combined path query returns an empty list";
}


// AfterDraw restores run newest-first when the context ends.
TEST(DrawRegistry, AfterDrawRestores) {
	std::vector<int> order;
	{
		DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
		ctx.AfterDraw([&] { order.push_back(1); });
		ctx.AfterDraw([&] { order.push_back(2); });
		ctx.AfterDraw(nullptr);
		EXPECT_TRUE(order.empty()) << "restores wait for the context to end";
	}
	EXPECT_TRUE((order == std::vector<int>{ 2, 1 })) << "restores run in reverse order";
}


// DrawOriginal issues the call through the hooks' issuer, as made or changed.
TEST(DrawRegistry, DrawOriginal) {
	static std::vector<Framework::DrawCall> issued;
	const auto record = [](IDirect3DDevice9*, DrawPath path, const Framework::DrawCall& call) -> long {
		if (path == DrawPath::Indexed)
			issued.push_back(call);
		return 0;
	};
	DrawContext ctx(reinterpret_cast<IDirect3DDevice9*>(0x1000), dummyMesh, dummyThicc, DrawPath::Indexed, true);
	ctx.call.startIndex = 30;
	ctx.call.primitiveCount = 10;
	EXPECT_LT(ctx.DrawOriginal(), 0) << "nothing issues draws yet";

	DrawContext::SetOriginalDraw(record);
	Framework::DrawCall range = ctx.call;
	range.startIndex = 36;
	range.primitiveCount = 4;
	EXPECT_TRUE(ctx.DrawOriginal() == 0 && ctx.DrawOriginal(range) == 0);
	ASSERT_EQ(issued.size(), 2u);
	EXPECT_TRUE(issued[0].startIndex == 30 && issued[0].primitiveCount == 10);
	EXPECT_TRUE(issued[1].startIndex == 36 && issued[1].primitiveCount == 4);
	EXPECT_EQ(ctx.call.startIndex, 30u) << "the context's own call is unchanged";

	const DrawContext noDevice(nullptr, dummyMesh, dummyThicc);
	EXPECT_LT(noDevice.DrawOriginal(), 0);
	DrawContext::SetOriginalDraw(nullptr);
}

// Frame callbacks follow enabled state; reset callbacks reach every registered mod; RemoveMod drops both.
TEST(DrawRegistry, FrameAndResetCallbacks) {
	auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
	DrawRegistry reg;
	std::vector<std::string> frames;
	int resetsA = 0, resetsB = 0;

	reg.RegisterFrame(&modB, [&](IDirect3DDevice9*) { frames.push_back("B"); });
	reg.RegisterFrame(&modA, [&](IDirect3DDevice9*) { frames.push_back("A"); });
	reg.RegisterDeviceReset(&modA, [&](IDirect3DDevice9*) { ++resetsA; });
	reg.RegisterDeviceReset(&modB, [&](IDirect3DDevice9*) { ++resetsB; });

	reg.RunFrame(device);
	EXPECT_TRUE(frames.empty()) << "frame callbacks wait for RebuildActive";

	reg.RebuildActive([](const IMod*) { return true; });
	reg.RunFrame(device);
	EXPECT_TRUE((frames == std::vector<std::string>{ "A", "B" })) << "frame callbacks run in owner-Id order";

	frames.clear();
	reg.RebuildActive([&](const IMod* m) { return m == &modB; });
	reg.RunFrame(device);
	EXPECT_TRUE(frames == std::vector<std::string>{ "B" }) << "disabled mod gets no frame callback";

	reg.RunDeviceReset(device);
	EXPECT_TRUE(resetsA == 1 && resetsB == 1) << "reset reaches disabled mods too";

	reg.RunFrame(nullptr);
	reg.RunDeviceReset(nullptr);
	EXPECT_TRUE(frames.size() == 1 && resetsA == 1) << "null device runs nothing";

	reg.RegisterDeviceReset(&modA, [&](IDirect3DDevice9*) { resetsA += 10; });
	reg.RunDeviceReset(device);
	EXPECT_TRUE(resetsA == 11) << "re-registering replaces the reset callback";

	reg.RemoveMod(&modA);
	reg.RemoveMod(&modB);
	reg.RebuildActive([](const IMod*) { return true; });
	frames.clear();
	reg.RunFrame(device);
	reg.RunDeviceReset(device);
	EXPECT_TRUE(frames.empty() && resetsA == 11 && resetsB == 2) << "RemoveMod drops frame and reset callbacks";
}


// Before-reset callbacks reach every registered mod and survive RemoveMod: the resources they free outlive a fault.
TEST(DrawRegistry, BeforeResetCallbacks) {
	auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
	DrawRegistry reg;
	int releasesA = 0, releasesB = 0;

	reg.RegisterBeforeReset(&modA, [&](IDirect3DDevice9*) { ++releasesA; });
	reg.RegisterBeforeReset(&modB, [&](IDirect3DDevice9*) { ++releasesB; });
	reg.RebuildActive([&](const IMod* m) { return m == &modB; });
	reg.RunBeforeReset(device);
	EXPECT_TRUE(releasesA == 1 && releasesB == 1) << "before-reset reaches disabled mods too";

	reg.RegisterBeforeReset(&modA, [&](IDirect3DDevice9*) { releasesA += 10; });
	reg.RemoveMod(&modA);
	reg.RunBeforeReset(device);
	reg.RunBeforeReset(nullptr);
	EXPECT_TRUE(releasesA == 11 && releasesB == 2) << "before-reset replaced on re-register, kept after RemoveMod";
}


// Device channels: Always ignores enablement, handlers run in owner-Id order and can rewrite
// the event, and RemoveMod unpublishes without waiting for a rebuild.
TEST(DrawRegistry, DeviceChannels) {
	using Framework::Observe;
	using Framework::DeviceEvent::VertexShaderConstants;
	DrawRegistry reg;
	auto& channel = reg.Device().vertexShaderConstants;
	std::vector<std::string> calls;
	static const float replacement[4] = {};

	channel.Register(&modB, Observe::WhileEnabled, [&](VertexShaderConstants& e) { calls.push_back("B"); e.data = replacement; });
	channel.Register(&modA, Observe::Always, [&](VertexShaderConstants& e) { calls.push_back("A"); e.suppress = true; });

	VertexShaderConstants e{ nullptr, 0, nullptr, 1 };
	channel.Dispatch(e);
	EXPECT_TRUE(calls.empty()) << "device handlers wait for RebuildActive";

	reg.RebuildActive([](const IMod*) { return true; });
	channel.Dispatch(e);
	EXPECT_TRUE((calls == std::vector<std::string>{ "A", "B" })) << "device handlers run in owner-Id order";
	EXPECT_TRUE(e.suppress && e.data == replacement) << "device handlers can rewrite the call";

	calls.clear();
	reg.RebuildActive([](const IMod*) { return false; });
	channel.Dispatch(e);
	EXPECT_TRUE(calls == std::vector<std::string>{ "A" }) << "Always handler runs while its mod is disabled";

	calls.clear();
	reg.RemoveMod(&modA);
	channel.Dispatch(e);
	EXPECT_TRUE(calls.empty()) << "RemoveMod unpublishes device handlers at once";
}


// A shader binding handler can swap the shader the game asked for, and the game's own shader stays in the event.
TEST(DrawRegistry, ShaderBinding) {
	using Framework::Observe;
	using Framework::DeviceEvent::VertexShaderBinding;
	DrawRegistry reg;
	auto& channel = reg.Device().vertexShaderBinding;
	auto* asked = reinterpret_cast<IDirect3DVertexShader9*>(static_cast<std::uintptr_t>(0x2000));
	auto* swapped = reinterpret_cast<IDirect3DVertexShader9*>(static_cast<std::uintptr_t>(0x3000));

	channel.Register(&modA, Observe::WhileEnabled, [&](VertexShaderBinding& e) { e.replacement = swapped; });
	reg.RebuildActive([](const IMod*) { return true; });

	VertexShaderBinding e{ nullptr, asked };
	channel.Dispatch(e);
	EXPECT_TRUE(e.replacement == swapped && e.shader == asked) << "shader binding handler swaps the shader";

	VertexShaderBinding untouched{ nullptr, asked };
	reg.RemoveMod(&modA);
	channel.Dispatch(untouched);
	EXPECT_TRUE(untouched.replacement == nullptr) << "shader binding keeps the game's shader without a handler";
}


// RemoveMod unpublishes interceptors and frame callbacks at once, like device handlers: a faulted mod
// must stop drawing before the end-of-tick rebuild.
TEST(DrawRegistry, RemoveModUnpublishesAtOnce) {
	auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
	DrawRegistry reg;
	std::vector<std::string> frames;
	reg.Register(&modA, "a", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modA, "a2", 1, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
	reg.Register(&modB, "b", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
	reg.RegisterFrame(&modA, [&](IDirect3DDevice9*) { frames.push_back("A"); });
	reg.RegisterFrame(&modB, [&](IDirect3DDevice9*) { frames.push_back("B"); });
	reg.RebuildActive([](const IMod*) { return true; });

	reg.RemoveMod(&modA);
	const auto indexed = reg.ActiveSnapshot(DrawPath::Indexed);
	const auto primitive = reg.ActiveSnapshot(DrawPath::Primitive);
	EXPECT_TRUE(indexed->size() == 1 && (*indexed)[0].ownerId == "ModB"
		&& primitive->size() == 1 && (*primitive)[0].ownerId == "ModB") << "RemoveMod unpublishes interceptors at once";
	reg.RunFrame(device);
	EXPECT_TRUE(frames == std::vector<std::string>{ "B" }) << "RemoveMod unpublishes frame callbacks at once";

	reg.RebuildActive([](const IMod*) { return true; });
	const auto rebuilt = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(rebuilt->size() == 1 && (*rebuilt)[0].ownerId == "ModB") << "RemoveMod drops only target owner's interceptors";
}


// An empty interceptor is never published (calling it would throw bad_function_call on the render thread).
TEST(DrawRegistry, EmptyInterceptorFiltered) {
	DrawRegistry reg;
	reg.Register(&modA, "empty", 0, DrawPath::Indexed, nullptr);
	reg.Register(&modB, "real", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
	reg.RebuildActive([](const IMod*) { return true; });
	const auto snap = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(snap->size() == 1 && (*snap)[0].ownerId == "ModB") << "empty interceptor filtered out";
	EXPECT_TRUE((*snap)[0].owner == &modB) << "published entries carry their owner";
}


// The device hooks ask for the snapshot, so a draw an interceptor makes on the device itself finds nobody to ask.
TEST(DrawRegistry, DrawsInsideAnInterceptorAreNotIntercepted) {
	DrawRegistry reg;
	std::vector<std::size_t> seenInside;
	reg.Register(&modA, "draws", 0, DrawPath::All, [&](DrawContext&) {
		for (const DrawPath path : { DrawPath::Indexed, DrawPath::Primitive, DrawPath::IndexedUP, DrawPath::PrimitiveUP })
			seenInside.push_back(reg.ActiveSnapshot(path)->size());
		return DrawResult{ DrawOutcome::Hide };
	});
	reg.Register(&modB, "boom", 1, DrawPath::Indexed, [](DrawContext&) -> DrawResult { throw std::runtime_error("boom"); });
	reg.RebuildActive([](const IMod*) { return true; });

	DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
	const auto active = reg.ActiveSnapshot(DrawPath::Indexed);
	ASSERT_EQ(active->size(), 2u);
	reg.Intercept((*active)[0], ctx);
	EXPECT_EQ(seenInside, (std::vector<std::size_t>{ 0, 0, 0, 0 }));
	EXPECT_EQ(reg.ActiveSnapshot(DrawPath::Indexed)->size(), 2u) << "the game's next draw is intercepted again";

	reg.Intercept((*active)[1], ctx);
	EXPECT_EQ(reg.ActiveSnapshot(DrawPath::Indexed)->size(), 1u) << "and so is the one after an interceptor that threw";
}


// A throwing interceptor passes the draw, is unpublished, reported once and kept out until RemoveMod.
TEST(DrawRegistry, ThrowingInterceptor) {
	DrawRegistry reg;
	int bCalls = 0;
	reg.Register(&modA, "boom", 0, DrawPath::Indexed, [](DrawContext&) -> DrawResult { throw std::runtime_error("boom"); });
	reg.Register(&modB, "ok", 1, DrawPath::Indexed, [&](DrawContext&) { ++bCalls; return DrawResult{ DrawOutcome::Hide }; });
	reg.RebuildActive([](const IMod*) { return true; });

	DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
	const auto snap = reg.ActiveSnapshot(DrawPath::Indexed);
	std::vector<DrawOutcome> outcomes;
	for (const auto& e : *snap) outcomes.push_back(reg.Intercept(e, ctx).outcome);
	EXPECT_TRUE((outcomes == std::vector<DrawOutcome>{ DrawOutcome::Pass, DrawOutcome::Hide } && bCalls == 1)) << "throwing interceptor passes, the next one still runs";

	auto after = reg.ActiveSnapshot(DrawPath::Indexed);
	EXPECT_TRUE(after->size() == 1 && (*after)[0].owner == &modB) << "throwing owner unpublished at once";

	const auto faults = reg.TakeFaults();
	EXPECT_TRUE(faults.size() == 1 && faults[0].owner == &modA
		&& faults[0].where == "draw interceptor" && faults[0].detail == "boom") << "fault reported with owner and message";
	EXPECT_TRUE(reg.TakeFaults().empty()) << "faults are taken once";

	reg.RebuildActive([](const IMod*) { return true; });
	EXPECT_TRUE(reg.ActiveSnapshot(DrawPath::Indexed)->size() == 1) << "rebuild keeps a faulted owner out";

	reg.RemoveMod(&modA);
	reg.Register(&modA, "boom", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
	reg.RebuildActive([](const IMod*) { return true; });
	EXPECT_TRUE(reg.ActiveSnapshot(DrawPath::Indexed)->size() == 2) << "RemoveMod clears the fault, so a retried mod draws again";
}


// Frame, reset, regen and release callbacks: a throw is caught, the rest still run, the owner is reported.
TEST(DrawRegistry, ThrowingCallbacks) {
	auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
	DrawRegistry reg;
	int framesB = 0, beforeResetB = 0, resetsB = 0;
	reg.RegisterFrame(&modA, [](IDirect3DDevice9*) { throw std::runtime_error("frame"); });
	reg.RegisterFrame(&modB, [&](IDirect3DDevice9*) { ++framesB; });
	reg.RegisterBeforeReset(&modA, [](IDirect3DDevice9*) { throw 42; });
	reg.RegisterBeforeReset(&modB, [&](IDirect3DDevice9*) { ++beforeResetB; });
	reg.RegisterDeviceReset(&modC, [](IDirect3DDevice9*) { throw std::runtime_error("reset"); });
	reg.RegisterDeviceReset(&modB, [&](IDirect3DDevice9*) { ++resetsB; });
	reg.RebuildActive([](const IMod*) { return true; });

	reg.RunFrame(device);
	reg.RunFrame(device);
	EXPECT_TRUE(framesB == 2) << "throwing frame callback dropped, others keep running";

	EXPECT_NO_THROW(reg.RunBeforeReset(device)) << "throwing before-reset doesn't escape (Reset still runs)";
	EXPECT_TRUE(beforeResetB == 1) << "throwing before-reset doesn't stop the others";


	reg.RunDeviceReset(device);
	reg.RunDeviceReset(device);
	EXPECT_TRUE(resetsB == 2) << "throwing reset callback skipped once faulted, others run";

	const auto faults = reg.TakeFaults();
	EXPECT_TRUE(faults.size() == 2 && faults[0].owner == &modA && faults[0].where == "frame callback"
		&& faults[1].owner == &modC && faults[1].where == "device-reset callback") << "each throwing owner reported once";
}


// A throwing device handler is dropped and reported; the others and the game's call go ahead.
TEST(DrawRegistry, ThrowingDeviceHandler) {
	using Framework::Observe;
	using Framework::DeviceEvent::VertexShaderConstants;
	DrawRegistry reg;
	auto& channel = reg.Device().vertexShaderConstants;
	std::vector<std::string> calls;

	channel.Register(&modA, Observe::Always, [&](VertexShaderConstants&) { calls.push_back("A"); throw std::runtime_error("handler"); });
	channel.Register(&modB, Observe::Always, [&](VertexShaderConstants&) { calls.push_back("B"); });
	reg.RebuildActive([](const IMod*) { return false; });

	VertexShaderConstants e{ nullptr, 0, nullptr, 1 };
	channel.Dispatch(e);
	channel.Dispatch(e);
	EXPECT_TRUE((calls == std::vector<std::string>{ "A", "B", "B" })) << "throwing handler dropped, the next still runs";

	const auto faults = reg.TakeFaults();
	EXPECT_TRUE(faults.size() == 1 && faults[0].owner == &modA
		&& faults[0].where == "VertexShaderConstants handler") << "device handler fault reported";

	calls.clear();
	reg.RebuildActive([](const IMod*) { return true; });
	channel.Dispatch(e);
	EXPECT_TRUE(calls == std::vector<std::string>{ "B" }) << "rebuild keeps a faulted Always handler out";
}


// A release orphaned by RemoveMod is cancelled when the retried mod re-enables, so it can't free the
// textures the retry regenerates.
TEST(DrawRegistry, OrphanedReleaseCancelled) {
	DrawRegistry reg;
	int releases = 0;
	reg.RegisterTextureLifecycle(&modA, [](IDirect3DDevice9*) {}, [&] { ++releases; });
	reg.RequestTextureRelease(&modA);
	reg.RemoveMod(&modA);

	reg.RegisterTextureLifecycle(&modA, [](IDirect3DDevice9*) {}, [&] { ++releases; });
	reg.CancelTextureRelease(&modA);
	reg.RunPendingReleases();
	EXPECT_TRUE(releases == 0) << "CancelTextureRelease cancels an orphaned release";
}
