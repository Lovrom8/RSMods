#include "../DrawRegistry.hpp"
#include "../IMod.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// Dummy types for unit tests
struct Mesh {
	unsigned int Stride = 0;
	unsigned int PrimCount = 0;
	unsigned int NumVertices = 0;
};

struct ThiccMesh {
	unsigned int Stride = 0;
	unsigned int PrimCount = 0;
	unsigned int NumVertices = 0;
};

using Framework::DrawRegistry;
using Framework::DrawContext;
using Framework::DrawResult;
using Framework::DrawOutcome;
using Framework::DrawPath;
using Framework::IMod;

namespace {
	int g_failures = 0;

	void Check(const std::string& name, bool ok) {
		if (ok) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << "\n";
	}

	class MockMod : public IMod {
		std::string id;
	public:
		explicit MockMod(std::string name) : id(std::move(name)) {}
		std::string_view Id() const override { return id; }
	};
}

int main() {
	std::cout << "DrawRegistry tests\n";

	MockMod modA("ModA");
	MockMod modB("ModB");
	MockMod modC("ModC");
	Mesh dummyMesh;
	ThiccMesh dummyThicc;

	// 1. Priority ordering: lower priority runs first, tie-breaks on owner ID.
	{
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

		Check("snapshot has 3 entries", snap->size() == 3);
		Check("lowest priority (5) runs first", (*snap)[0].ownerId == "ModC" && (*snap)[0].priority == 5);
		Check("tied priority (10) breaks on ownerId asc (ModA)", (*snap)[1].ownerId == "ModA" && (*snap)[1].priority == 10);
		Check("tied priority (10) breaks on ownerId asc (ModB)", (*snap)[2].ownerId == "ModB" && (*snap)[2].priority == 10);
	}

	// 2. Snapshot rebuild: only currently-enabled owners are in snapshot.
	{
		DrawRegistry reg;
		reg.Register(&modA, "a", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modB, "b", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });

		// Only modA enabled
		reg.RebuildActive([&](const IMod* m) { return m == &modA; });
		auto snap1 = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("only enabled mod appears in active snapshot", snap1->size() == 1 && (*snap1)[0].ownerId == "ModA");

		// Now enable modB, disable modA
		reg.RebuildActive([&](const IMod* m) { return m == &modB; });
		auto snap2 = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("rebuild refreshes active entries", snap2->size() == 1 && (*snap2)[0].ownerId == "ModB");

		// All disabled
		reg.RebuildActive([](const IMod*) { return false; });
		auto snap3 = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("disabled all results in empty snapshot", snap3->empty());
	}

	// 3. RemoveMod drops all interceptors owned by that mod.
	{
		DrawRegistry reg;
		reg.Register(&modA, "a1", 1, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modA, "a2", 2, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modB, "b1", 1, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });

		reg.RemoveMod(&modA);
		reg.RebuildActive([](const IMod*) { return true; });
		auto snap = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("RemoveMod drops only target owner's interceptors", snap->size() == 1 && (*snap)[0].ownerId == "ModB");
	}

	// 4. Path routing: Indexed, Primitive, Both.
	{
		DrawRegistry reg;
		reg.Register(&modA, "idxOnly", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modB, "primOnly", 0, DrawPath::Primitive, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modC, "both", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });

		reg.RebuildActive([](const IMod*) { return true; });
		auto snapIdx = reg.ActiveSnapshot(DrawPath::Indexed);
		auto snapPrim = reg.ActiveSnapshot(DrawPath::Primitive);

		Check("Indexed path receives Indexed and Both", snapIdx->size() == 2);
		Check("Primitive path receives Primitive and Both", snapPrim->size() == 2);
	}

	// 5. Execution walk: outcomes Pass, ReplaceTexture, Hide, Show.
	{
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

		MockMod modD("ModD");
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

		Check("execution order stops at terminal outcome (Hide)",
			executionOrder.size() == 3 &&
			executionOrder[0] == "inter1" &&
			executionOrder[1] == "inter2" &&
			executionOrder[2] == "inter3");
		Check("terminal outcome is Hide", finalOutcome == DrawOutcome::Hide);
	}

	// 6. DrawContext StageCRC caching and custom provider injection.
	{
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

		Check("StageCRC returns computed CRC", crc1_first.has_value() && *crc1_first == 0x12345678);
		Check("StageCRC cached on repeated query", crc1_second.has_value() && *crc1_second == 0x12345678);
		Check("StageCRC compute count is 1 for stage 1", crcComputeCount == 2); // stage 1 once, stage 2 once
		Check("StageCRC returns nullopt for non-existent texture", !crc2_first.has_value());
	}

	// 7. Texture regeneration fan-out and lifecycle cleanup.
	{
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
		Check("null device does not invoke callbacks", modARegenCount == 0 && modBRegenCount == 0);

		// Non-null device runs all registered callbacks
		reg.RegenerateAllTextures(dummyDevice);
		Check("RegenerateAllTextures invokes registered callbacks", modARegenCount == 1 && modBRegenCount == 1);
		Check("passed device pointer matches", passedDevice == dummyDevice);

		// Re-registering replaces callback rather than duplicating
		reg.RegisterTextureRegen(&modA, [&](IDirect3DDevice9*) {
			modARegenCount += 10;
		});
		reg.RegenerateAllTextures(dummyDevice);
		Check("re-registration replaces callback without duplication", modARegenCount == 11 && modBRegenCount == 2);

		// RemoveMod unregisters texture regen callbacks for that mod
		reg.RemoveMod(&modA);
		reg.RegenerateAllTextures(dummyDevice);
		Check("RemoveMod unregisters texture regen callbacks for owner", modARegenCount == 11 && modBRegenCount == 3);
	}

	// 8. Deferred texture release lifecycle (RegisterTextureLifecycle, RequestTextureRelease, RunPendingReleases, CancelTextureRelease).
	{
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
		Check("RegisterTextureLifecycle wires regen callback", modARegenCount == 1);

		// No release requested yet -> RunPendingReleases is a no-op
		reg.RunPendingReleases();
		Check("RunPendingReleases without requests does nothing", modAReleaseCount == 0 && modBReleaseCount == 0);

		// Enqueue release for modA idempotently (multiple requests = 1 release invocation)
		reg.RequestTextureRelease(&modA);
		reg.RequestTextureRelease(&modA);
		reg.RequestTextureRelease(&modB);

		// Run pending releases drains both callbacks
		reg.RunPendingReleases();
		Check("RunPendingReleases drains requested releases once (idempotent enqueue)", modAReleaseCount == 1 && modBReleaseCount == 1);

		// Subsequent RunPendingReleases does not invoke again (drained)
		reg.RunPendingReleases();
		Check("RunPendingReleases is cleared after drain", modAReleaseCount == 1 && modBReleaseCount == 1);

		// CancelTextureRelease cancels a pending release before drain
		reg.RequestTextureRelease(&modA);
		reg.CancelTextureRelease(&modA);
		reg.RunPendingReleases();
		Check("CancelTextureRelease removes pending release before drain", modAReleaseCount == 1);

		// RemoveMod keeps an already-queued release (a mod faulting while Active queues it in OnDisabled)
		reg.RequestTextureRelease(&modA);
		reg.RemoveMod(&modA);
		reg.RunPendingReleases();
		Check("RemoveMod still runs a release queued before removal", modAReleaseCount == 2);

		// ...but unregisters the callback, so later requests do nothing
		reg.RequestTextureRelease(&modA);
		reg.RunPendingReleases();
		Check("RemoveMod unregisters the release callback", modAReleaseCount == 2);
	}

	// Path flags: UP draws are opt-in, All covers every path, a combined query has no list of its own.
	{
		DrawRegistry reg;
		reg.Register(&modA, "both", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modB, "up", 0, DrawPath::PrimitiveUP, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modC, "all", 0, DrawPath::All, [](DrawContext&) { return DrawResult{}; });
		reg.RebuildActive([](const IMod*) { return true; });

		Check("Both reaches Indexed and Primitive", reg.ActiveSnapshot(DrawPath::Indexed)->size() == 2
			&& reg.ActiveSnapshot(DrawPath::Primitive)->size() == 2);
		const auto primitiveUp = reg.ActiveSnapshot(DrawPath::PrimitiveUP);
		Check("PrimitiveUP holds only UP and All registrations", primitiveUp->size() == 2
			&& (*primitiveUp)[0].ownerId == "ModB" && (*primitiveUp)[1].ownerId == "ModC");
		const auto indexedUp = reg.ActiveSnapshot(DrawPath::IndexedUP);
		Check("Both does not opt into UP draws", indexedUp->size() == 1 && (*indexedUp)[0].ownerId == "ModC");
		Check("combined path query returns an empty list", reg.ActiveSnapshot(DrawPath::Both)->empty());
	}

	// AfterDraw restores run newest-first when the context ends.
	{
		std::vector<int> order;
		{
			DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
			ctx.AfterDraw([&] { order.push_back(1); });
			ctx.AfterDraw([&] { order.push_back(2); });
			ctx.AfterDraw(nullptr);
			Check("restores wait for the context to end", order.empty());
		}
		Check("restores run in reverse order", order == std::vector<int>{ 2, 1 });
	}

	// Frame callbacks follow enabled state; reset callbacks reach every registered mod; RemoveMod drops both.
	{
		auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
		DrawRegistry reg;
		std::vector<std::string> frames;
		int resetsA = 0, resetsB = 0;

		reg.RegisterFrame(&modB, [&](IDirect3DDevice9*) { frames.push_back("B"); });
		reg.RegisterFrame(&modA, [&](IDirect3DDevice9*) { frames.push_back("A"); });
		reg.RegisterDeviceReset(&modA, [&](IDirect3DDevice9*) { ++resetsA; });
		reg.RegisterDeviceReset(&modB, [&](IDirect3DDevice9*) { ++resetsB; });

		reg.RunFrame(device);
		Check("frame callbacks wait for RebuildActive", frames.empty());

		reg.RebuildActive([](const IMod*) { return true; });
		reg.RunFrame(device);
		Check("frame callbacks run in owner-Id order", frames == std::vector<std::string>{ "A", "B" });

		frames.clear();
		reg.RebuildActive([&](const IMod* m) { return m == &modB; });
		reg.RunFrame(device);
		Check("disabled mod gets no frame callback", frames == std::vector<std::string>{ "B" });

		reg.RunDeviceReset(device);
		Check("reset reaches disabled mods too", resetsA == 1 && resetsB == 1);

		reg.RunFrame(nullptr);
		reg.RunDeviceReset(nullptr);
		Check("null device runs nothing", frames.size() == 1 && resetsA == 1);

		reg.RegisterDeviceReset(&modA, [&](IDirect3DDevice9*) { resetsA += 10; });
		reg.RunDeviceReset(device);
		Check("re-registering replaces the reset callback", resetsA == 11);

		reg.RemoveMod(&modA);
		reg.RemoveMod(&modB);
		reg.RebuildActive([](const IMod*) { return true; });
		frames.clear();
		reg.RunFrame(device);
		reg.RunDeviceReset(device);
		Check("RemoveMod drops frame and reset callbacks", frames.empty() && resetsA == 11 && resetsB == 2);
	}

	// Before-reset callbacks reach every registered mod and survive RemoveMod: the resources they free outlive a fault.
	{
		auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
		DrawRegistry reg;
		int releasesA = 0, releasesB = 0;

		reg.RegisterBeforeReset(&modA, [&](IDirect3DDevice9*) { ++releasesA; });
		reg.RegisterBeforeReset(&modB, [&](IDirect3DDevice9*) { ++releasesB; });
		reg.RebuildActive([&](const IMod* m) { return m == &modB; });
		reg.RunBeforeReset(device);
		Check("before-reset reaches disabled mods too", releasesA == 1 && releasesB == 1);

		reg.RegisterBeforeReset(&modA, [&](IDirect3DDevice9*) { releasesA += 10; });
		reg.RemoveMod(&modA);
		reg.RunBeforeReset(device);
		reg.RunBeforeReset(nullptr);
		Check("before-reset replaced on re-register, kept after RemoveMod", releasesA == 11 && releasesB == 2);
	}

	// Device channels: Always ignores enablement, handlers run in owner-Id order and can rewrite
	// the event, and RemoveMod unpublishes without waiting for a rebuild.
	{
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
		Check("device handlers wait for RebuildActive", calls.empty());

		reg.RebuildActive([](const IMod*) { return true; });
		channel.Dispatch(e);
		Check("device handlers run in owner-Id order", calls == std::vector<std::string>{ "A", "B" });
		Check("device handlers can rewrite the call", e.suppress && e.data == replacement);

		calls.clear();
		reg.RebuildActive([](const IMod*) { return false; });
		channel.Dispatch(e);
		Check("Always handler runs while its mod is disabled", calls == std::vector<std::string>{ "A" });

		calls.clear();
		reg.RemoveMod(&modA);
		channel.Dispatch(e);
		Check("RemoveMod unpublishes device handlers at once", calls.empty());
	}

	// A shader binding handler can swap the shader the game asked for, and the game's own shader stays in the event.
	{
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
		Check("shader binding handler swaps the shader", e.replacement == swapped && e.shader == asked);

		VertexShaderBinding untouched{ nullptr, asked };
		reg.RemoveMod(&modA);
		channel.Dispatch(untouched);
		Check("shader binding keeps the game's shader without a handler", untouched.replacement == nullptr);
	}

	// RemoveMod unpublishes interceptors and frame callbacks at once, like device handlers: a faulted mod
	// must stop drawing before the end-of-tick rebuild.
	{
		auto* device = reinterpret_cast<IDirect3DDevice9*>(static_cast<std::uintptr_t>(0x1000));
		DrawRegistry reg;
		std::vector<std::string> frames;
		reg.Register(&modA, "a", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
		reg.Register(&modB, "b", 0, DrawPath::Both, [](DrawContext&) { return DrawResult{}; });
		reg.RegisterFrame(&modA, [&](IDirect3DDevice9*) { frames.push_back("A"); });
		reg.RegisterFrame(&modB, [&](IDirect3DDevice9*) { frames.push_back("B"); });
		reg.RebuildActive([](const IMod*) { return true; });

		reg.RemoveMod(&modA);
		const auto indexed = reg.ActiveSnapshot(DrawPath::Indexed);
		const auto primitive = reg.ActiveSnapshot(DrawPath::Primitive);
		Check("RemoveMod unpublishes interceptors at once", indexed->size() == 1 && (*indexed)[0].ownerId == "ModB"
			&& primitive->size() == 1 && (*primitive)[0].ownerId == "ModB");
		reg.RunFrame(device);
		Check("RemoveMod unpublishes frame callbacks at once", frames == std::vector<std::string>{ "B" });
	}

	// An empty interceptor is never published (calling it would throw bad_function_call on the render thread).
	{
		DrawRegistry reg;
		reg.Register(&modA, "empty", 0, DrawPath::Indexed, nullptr);
		reg.Register(&modB, "real", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.RebuildActive([](const IMod*) { return true; });
		const auto snap = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("empty interceptor filtered out", snap->size() == 1 && (*snap)[0].ownerId == "ModB");
		Check("published entries carry their owner", (*snap)[0].owner == &modB);
	}

	// A throwing interceptor passes the draw, is unpublished, reported once and kept out until RemoveMod.
	{
		DrawRegistry reg;
		int bCalls = 0;
		reg.Register(&modA, "boom", 0, DrawPath::Indexed, [](DrawContext&) -> DrawResult { throw std::runtime_error("boom"); });
		reg.Register(&modB, "ok", 1, DrawPath::Indexed, [&](DrawContext&) { ++bCalls; return DrawResult{ DrawOutcome::Hide }; });
		reg.RebuildActive([](const IMod*) { return true; });

		DrawContext ctx(nullptr, dummyMesh, dummyThicc, DrawPath::Indexed, false);
		const auto snap = reg.ActiveSnapshot(DrawPath::Indexed);
		std::vector<DrawOutcome> outcomes;
		for (const auto& e : *snap) outcomes.push_back(reg.Intercept(e, ctx).outcome);
		Check("throwing interceptor passes, the next one still runs", outcomes == std::vector<DrawOutcome>{ DrawOutcome::Pass, DrawOutcome::Hide } && bCalls == 1);

		auto after = reg.ActiveSnapshot(DrawPath::Indexed);
		Check("throwing owner unpublished at once", after->size() == 1 && (*after)[0].owner == &modB);

		const auto faults = reg.TakeFaults();
		Check("fault reported with owner and message", faults.size() == 1 && faults[0].owner == &modA
			&& faults[0].where == "draw interceptor" && faults[0].detail == "boom");
		Check("faults are taken once", reg.TakeFaults().empty());

		reg.RebuildActive([](const IMod*) { return true; });
		Check("rebuild keeps a faulted owner out", reg.ActiveSnapshot(DrawPath::Indexed)->size() == 1);

		reg.RemoveMod(&modA);
		reg.Register(&modA, "boom", 0, DrawPath::Indexed, [](DrawContext&) { return DrawResult{}; });
		reg.RebuildActive([](const IMod*) { return true; });
		Check("RemoveMod clears the fault, so a retried mod draws again", reg.ActiveSnapshot(DrawPath::Indexed)->size() == 2);
	}

	// Frame, reset, regen and release callbacks: a throw is caught, the rest still run, the owner is reported.
	{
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
		Check("throwing frame callback dropped, others keep running", framesB == 2);

		bool escaped = false;
		try {
			reg.RunBeforeReset(device);
		}
		catch (...) {
			escaped = true;
		}
		Check("throwing before-reset doesn't escape (Reset still runs) or stop the others", !escaped && beforeResetB == 1);

		reg.RunDeviceReset(device);
		reg.RunDeviceReset(device);
		Check("throwing reset callback skipped once faulted, others run", resetsB == 2);

		const auto faults = reg.TakeFaults();
		Check("each throwing owner reported once", faults.size() == 2 && faults[0].owner == &modA && faults[0].where == "frame callback"
			&& faults[1].owner == &modC && faults[1].where == "device-reset callback");
	}

	// A throwing device handler is dropped and reported; the others and the game's call go ahead.
	{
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
		Check("throwing handler dropped, the next still runs", calls == std::vector<std::string>{ "A", "B", "B" });

		const auto faults = reg.TakeFaults();
		Check("device handler fault reported", faults.size() == 1 && faults[0].owner == &modA
			&& faults[0].where == "VertexShaderConstants handler");

		calls.clear();
		reg.RebuildActive([](const IMod*) { return true; });
		channel.Dispatch(e);
		Check("rebuild keeps a faulted Always handler out", calls == std::vector<std::string>{ "B" });
	}

	// A release orphaned by RemoveMod is cancelled when the retried mod re-enables, so it can't free the
	// textures the retry regenerates.
	{
		DrawRegistry reg;
		int releases = 0;
		reg.RegisterTextureLifecycle(&modA, [](IDirect3DDevice9*) {}, [&] { ++releases; });
		reg.RequestTextureRelease(&modA);
		reg.RemoveMod(&modA);

		reg.RegisterTextureLifecycle(&modA, [](IDirect3DDevice9*) {}, [&] { ++releases; });
		reg.CancelTextureRelease(&modA);
		reg.RunPendingReleases();
		Check("CancelTextureRelease cancels an orphaned release", releases == 0);
	}

	std::cout << (g_failures == 0 ? "ALL DRAWREGISTRY TESTS PASSED\n" : "DRAWREGISTRY TESTS FAILED\n");
	return g_failures == 0 ? 0 : 1;
}
