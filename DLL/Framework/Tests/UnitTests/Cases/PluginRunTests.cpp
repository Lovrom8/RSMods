// The record of what a plugin is doing, which tells the next start that the game stopped under it: what counts as a
// crash, and that the host marks every call into a plugin. PluginLoaderTests ends a process under a real plugin.

#include "Framework/Framework.hpp"
#include "Framework/PluginHost.hpp"
#include "Framework/PluginRun.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"
#include "Plugin/include/RSModsCommands.h"
#include "Plugin/include/RSModsImGui.h"
#include "Plugin/include/RSModsMods.h"
#include "Plugin/include/RSModsNotes.h"

#include <chrono>
#include <map>
#include <string>
#include <vector>

using namespace Framework;

namespace {
	const std::string kBuild(64, 'a');
	const std::string kOtherBuild(64, 'b');

	constexpr unsigned int kKey = 0x75;

	PluginRun g_run{};

	// What the record said inside each of the plugin's functions.
	std::map<std::string, PluginStage> g_stageIn;

	bool g_failTick = false;

	RSResult NoteMainThread(const char* function) {
		g_stageIn[function] = g_run.mainThread.load();
		return RSOk;
	}

	RSResult RSCALL OnNote(void*, RSCtx, const RSNoteJudged*) { return NoteMainThread("note"); }
	RSResult RSCALL OnKey(void*, RSCtx, const RSKeyEvent*) { return NoteMainThread("key"); }

	int32_t RSCALL KeyApplies(void*, RSCtx, const RSKeyEvent*) {
		NoteMainThread("predicate");
		return 1;
	}

	RSResult RSCALL Draw(void*) {
		g_stageIn["draw"] = g_run.renderThread.load();
		g_stageIn["MainThread while drawing"] = g_run.mainThread.load();
		return RSOk;
	}

	RSResult RSCALL AddFonts(void*) {
		g_stageIn["fonts"] = g_run.renderThread.load();
		return RSOk;
	}

	const RSCommandsV1* g_commands = nullptr;
	const RSImGuiV1* g_imgui = nullptr;
	const RSNotesV1* g_notes = nullptr;

	RSResult RSCALL OnInitialize(void*, RSCtx ctx) {
		NoteMainThread("onInitialize");

		RSKeyBinding key{};
		key.structSize = sizeof(key);
		key.name = RS_STR("key");
		key.virtualKey = kKey;
		key.action = &OnKey;
		key.predicate = &KeyApplies;

		RSMenuDesc overlay{};
		overlay.structSize = sizeof(overlay);
		overlay.id = RS_STR("overlay");
		overlay.draw = &Draw;

		const bool added = g_commands->bindKey(ctx, &key) == RSOk
			&& g_imgui->registerOverlay(ctx, &overlay) == RSOk
			&& g_imgui->registerFonts(ctx, &AddFonts, nullptr) == RSOk
			&& g_notes->addListener(ctx, &OnNote, nullptr) == RSOk;
		return added ? RSOk : RSErr;
	}

	int32_t RSCALL IsEnabled(void*, RSCtx) {
		NoteMainThread("isEnabled");
		return 1;
	}

	RSResult RSCALL OnEnabled(void*, RSCtx) { return NoteMainThread("onEnabled"); }

	RSResult RSCALL OnTick(void*, RSCtx) {
		NoteMainThread("onTick");
		return g_failTick ? RSErr : RSOk;
	}

	int32_t RSCALL RecordedPluginMain(const RSHost* host) {
		const auto* mods = reinterpret_cast<const RSModsV1*>(host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION));
		g_commands = reinterpret_cast<const RSCommandsV1*>(host->getInterface(RS_STR(RS_COMMANDS_INTERFACE), RS_COMMANDS_VERSION));
		g_imgui = reinterpret_cast<const RSImGuiV1*>(host->getInterface(RS_STR(RS_IMGUI_INTERFACE), RS_IMGUI_VERSION));
		g_notes = reinterpret_cast<const RSNotesV1*>(host->getInterface(RS_STR(RS_NOTES_INTERFACE), RS_NOTES_VERSION));

		RSModDesc desc{};
		desc.structSize = sizeof(desc);
		desc.id = RS_STR("RecordedMod");
		desc.isEnabled = &IsEnabled;
		desc.onInitialize = &OnInitialize;
		desc.onEnabled = &OnEnabled;
		desc.onTick = &OnTick;
		return g_imgui && mods->registerMod(&desc, nullptr) ? 1 : 0;
	}

	// The run of `kBuild` that a process leaves behind.
	void LeaveBehind(PluginRun& run, PluginStage mainThread, PluginStage renderThread = PluginStage::None) {
		StartRun(run, kBuild);
		run.mainThread.store(mainThread);
		run.renderThread.store(renderThread);
	}
}

TEST(PluginRun, AStageLeftBehindIsACrash) {
	PluginRun run{};
	LeaveBehind(run, PluginStage::Loading);
	EXPECT_EQ(StageOfCrash(run, kBuild), PluginStage::Loading);

	LeaveBehind(run, PluginStage::None, PluginStage::Drawing);
	EXPECT_EQ(StageOfCrash(run, kBuild), PluginStage::Drawing);
}

TEST(PluginRun, EverythingElseIsNot) {
	PluginRun run{};
	EXPECT_EQ(StageOfCrash(run, kBuild), std::nullopt) << "a new, empty file";

	LeaveBehind(run, PluginStage::None);
	EXPECT_EQ(StageOfCrash(run, kBuild), std::nullopt) << "the plugin wasn't running";

	LeaveBehind(run, PluginStage::Running);
	EXPECT_EQ(StageOfCrash(run, kOtherBuild), std::nullopt) << "another build was";

	run.closed.store(1);
	EXPECT_EQ(StageOfCrash(run, kBuild), std::nullopt) << "the game was closing";

	LeaveBehind(run, PluginStage::Running);
	run.format[7] = '2';
	EXPECT_EQ(StageOfCrash(run, kBuild), std::nullopt) << "a layout this RSMods doesn't know";
}

TEST(PluginRun, AStartForgetsTheLastRun) {
	PluginRun run{};
	LeaveBehind(run, PluginStage::Running, PluginStage::Drawing);
	run.closed.store(1);

	StartRun(run, kBuild);

	EXPECT_EQ(StageOfCrash(run, kBuild), std::nullopt);
	run.mainThread.store(PluginStage::Starting);
	EXPECT_EQ(StageOfCrash(run, kBuild), PluginStage::Starting) << "and the new one counts";
}

TEST(PluginRun, AScopeGivesBackTheStageItFound) {
	PluginRun run{};
	{
		const PluginRunScope outer(&run, PluginStage::Starting);
		{
			const PluginRunScope inner(&run, PluginStage::Running);
			const PluginRunScope drawing(&run, PluginStage::Drawing);
			EXPECT_EQ(run.mainThread.load(), PluginStage::Running);
			EXPECT_EQ(run.renderThread.load(), PluginStage::Drawing);
		}
		EXPECT_EQ(run.mainThread.load(), PluginStage::Starting);
		EXPECT_EQ(run.renderThread.load(), PluginStage::None);
	}
	EXPECT_EQ(run.mainThread.load(), PluginStage::None);

	const PluginRunScope unrecorded(nullptr, PluginStage::Running);
}

// The host marks each call into a plugin, and nothing stays marked after it, a failed call included.
TEST(PluginRunIsolated, TheHostMarksEveryCall) {
	PluginHost::ProvideImGui({ .versionNum = 1, .context = [] { return static_cast<void*>(&g_run); } });
	PluginHost::ProvideNotes({ [] { return true; } });
	Registry().InstantiatePending();
	ASSERT_TRUE(PluginHost::RunPluginMain(&RecordedPluginMain, "Recorded", "RSMods test host", {}, &g_run));
	SettingValues().LoadDefaults();
	Registry().DispatchInitialize();

	const RSNoteJudged note{ .structSize = sizeof(RSNoteJudged) };
	PluginHost::PublishNotes({ &note, 1 });
	for (const FontLoad& load : Menus().TakePendingFonts())
		load.fn();
	Registry().Tick(GamePhase::Menu);
	ASSERT_EQ(Menus().GetEntries().size(), 1u) << "the overlay of a mod that is Active";
	Menus().GetEntries().front().drawFn();
	Inbox().PostKeyEvent(TestHelpers::MakeKeyEvent(kKey, KeyEdge::Down));
	Inbox().WaitUntil(std::chrono::steady_clock::now());
	Registry().DispatchCommands(GamePhase::Menu, true);
	g_failTick = true;
	Registry().Tick(GamePhase::Menu);

	const std::map<std::string, PluginStage> expected = {
		{ "onInitialize", PluginStage::Starting }, { "onEnabled", PluginStage::Starting },
		{ "isEnabled", PluginStage::Running }, { "onTick", PluginStage::Running }, { "note", PluginStage::Running },
		{ "key", PluginStage::Running }, { "predicate", PluginStage::Running },
		{ "fonts", PluginStage::Drawing }, { "draw", PluginStage::Drawing }, { "MainThread while drawing", PluginStage::None },
	};
	EXPECT_EQ(g_stageIn, expected);
	EXPECT_EQ(g_run.mainThread.load(), PluginStage::None) << "the failed tick faulted the mod, but the game went on";
	EXPECT_EQ(g_run.renderThread.load(), PluginStage::None);

	Registry().Shutdown();
}
