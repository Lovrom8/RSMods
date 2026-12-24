// Runs the real plugin loader on a plugins folder laid out as a player's would be: one plugin switched on, one
// switched off, one without the export, one switched on with no DLL, one that needs an interface this host lacks,
// and a folder whose name isn't an id. The DLLs come from Plugins\LoaderTestPlugin.vcxproj and Plugins\LoaderTestHelper.vcxproj, built into TestPlugins\ beside
// this executable.
//
// The loader registers into the framework's process-wide singletons and pins what it loads, so the suite runs in a
// process of its own ("Isolated"). Its steps share one loaded plugin and run in order: run the whole suite, not one
// step.
#if defined(_WIN32)

#define NOMINMAX
#include <Windows.h>

#include "PluginLoader.hpp"
#include "Framework/Framework.hpp"
#include "Framework/SettingsStore.hpp"
#include "Lib/Json/json.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <filesystem>
#include <fstream>
#include <string_view>

namespace fs = std::filesystem;
using namespace Framework;

namespace {
	fs::path ModulePath(HMODULE module) {
		wchar_t path[MAX_PATH * 2]{};
		GetModuleFileNameW(module, path, MAX_PATH * 2);
		return path;
	}

	fs::path BuiltPlugins() {
		return ModulePath(nullptr).parent_path() / "TestPlugins";
	}

	void Place(const fs::path& built, const fs::path& plugins, std::string_view folder, const wchar_t* source,
		const wchar_t* target) {
		const fs::path destination = plugins / folder;
		fs::create_directories(destination);
		fs::copy_file(built / source, destination / target, fs::copy_options::overwrite_existing);
	}

	fs::path LayOutPlugins(const fs::path& built, const fs::path& scratch) {
		const fs::path plugins = scratch / "RSMods" / "Plugins";

		Place(built, plugins, "LoaderTestPlugin", L"LoaderTestPlugin.dll", L"LoaderTestPlugin.dll");
		Place(built, plugins, "LoaderTestPlugin", L"LoaderTestHelper.dll", L"LoaderTestHelper.dll");
		Place(built, plugins, "SwitchedOff", L"LoaderTestHelper.dll", L"SwitchedOff.dll");
		Place(built, plugins, "NoExport", L"LoaderTestHelper.dll", L"NoExport.dll");
		Place(built, plugins, "Not an id", L"LoaderTestHelper.dll", L"Not an id.dll");
		fs::create_directories(plugins / "Missing");

		// The same plugin under another id, but needing an interface no host has yet.
		Place(built, plugins, "NeedsNewer", L"LoaderTestPlugin.dll", L"NeedsNewer.dll");
		Place(built, plugins, "NeedsNewer", L"LoaderTestHelper.dll", L"LoaderTestHelper.dll");
		std::ofstream(plugins / "NeedsNewer" / "NeedsNewer.requires.json")
			<< R"([{ "interface": "rsmods.mods", "version": 1 }, { "interface": "rsmods.game", "version": 2 }])";
		std::ofstream(plugins / "LoaderTestPlugin" / "LoaderTestPlugin.requires.json")
			<< R"([{ "interface": "rsmods.mods", "version": 1, "size": 28 }])";

		// And one needing a function no host's rsmods.mods v1 has yet.
		Place(built, plugins, "NeedsLarger", L"LoaderTestPlugin.dll", L"NeedsLarger.dll");
		Place(built, plugins, "NeedsLarger", L"LoaderTestHelper.dll", L"LoaderTestHelper.dll");
		std::ofstream(plugins / "NeedsLarger" / "NeedsLarger.requires.json")
			<< R"([{ "interface": "rsmods.mods", "version": 1, "size": 4096 }])";

		std::ofstream ini(scratch / "RSMods.ini");
		ini << "[Plugins]\nLoaderTestPlugin = on\nSwitchedOff = off\nNoExport = on\nMissing = on\nNot an id = on\n"
			<< "NeedsNewer = on\nNeedsLarger = on\n";
		return plugins;
	}

	bool StatusListed(std::string_view id) {
		for (const ModStatus& status : Registry().StatusSnapshot()) {
			if (status.id == id)
				return true;
		}
		return false;
	}

	// Two releases are more than the loader's one reference, so the module survives only if it is pinned.
	bool SurvivesFreeLibrary(const wchar_t* name) {
		const HMODULE module = GetModuleHandleW(name);
		if (!module)
			return false;

		FreeLibrary(module);
		FreeLibrary(module);
		return GetModuleHandleW(name) == module;
	}

	// A loaded plugin stays pinned, so the scratch folder can't be deleted until the process exits; it is named per
	// process and left in the temp folder.
	const fs::path& Scratch() {
		static const fs::path scratch = fs::temp_directory_path()
			/ ("RSModsPluginLoader" + std::to_string(TestHelpers::ProcessId()));
		return scratch;
	}

	class PluginLoaderIsolated : public testing::Test {
	protected:
		static void TearDownTestSuite() {
			Registry().Shutdown();
		}
	};
}

// 1. Loading, in dllmain.cpp's order.
TEST_F(PluginLoaderIsolated, Loading) {
	ASSERT_TRUE(fs::exists(BuiltPlugins() / "LoaderTestPlugin.dll")) << "the test plugins are built beside UnitTests.exe";
	std::error_code ignored;
	fs::remove_all(Scratch(), ignored);
	const fs::path plugins = LayOutPlugins(BuiltPlugins(), Scratch());

	Registry().InstantiatePending();
	const int loaded = PluginLoader::LoadEnabled(plugins, Scratch() / "RSMods.ini", "RSMods test host");
	EXPECT_EQ(loaded, 1) << "only the plugin that is switched on and exports RSModsPluginMain loads";
	EXPECT_TRUE(SettingsSchema().Has("LoaderTestEnabled")) << "its settings reach the schema";
}

// 2. Where its dependency came from, and what else stayed out.
TEST_F(PluginLoaderIsolated, WhatLoaded) {
	const fs::path plugins = Scratch() / "RSMods" / "Plugins";
	const HMODULE helper = GetModuleHandleW(L"LoaderTestHelper.dll");
	EXPECT_TRUE(helper && fs::equivalent(ModulePath(helper).parent_path(), plugins / "LoaderTestPlugin"))
		<< "its dependency resolves from the plugin's folder";
	EXPECT_EQ(GetModuleHandleW(L"SwitchedOff.dll"), nullptr) << "a plugin switched off isn't loaded";
	EXPECT_EQ(GetModuleHandleW(L"Not an id.dll"), nullptr) << "a folder whose name isn't an id is skipped";
	EXPECT_EQ(GetModuleHandleW(L"NeedsNewer.dll"), nullptr) << "a plugin needing an interface this host lacks isn't loaded";
	EXPECT_EQ(GetModuleHandleW(L"NeedsLarger.dll"), nullptr) << "nor is one needing more of an interface than it has";
	EXPECT_TRUE(SurvivesFreeLibrary(L"LoaderTestPlugin.dll")) << "a loaded plugin is pinned";
}

TEST_F(PluginLoaderIsolated, AnAddressNamesItsModule) {
	const HMODULE plugin = GetModuleHandleW(L"LoaderTestPlugin.dll");
	ASSERT_NE(plugin, nullptr);
	EXPECT_EQ(PluginLoader::ModuleNameAt(reinterpret_cast<const void*>(GetProcAddress(plugin, RS_PLUGIN_MAIN_NAME))),
		"LoaderTestPlugin.dll");

	const int onTheStack = 0;
	EXPECT_EQ(PluginLoader::ModuleNameAt(&onTheStack), "") << "an address in no module";
}

// What DumpPluginManifest writes beside a plugin.
TEST(PluginLoader, RequiresJsonNamesASizeOnlyWhenOneWasAskedFor) {
	const std::string text = PluginLoader::RequiresJson({ { "rsmods.mods", 1 }, { "rsmods.hud", 1, 16 } });

	const nlohmann::json expected = nlohmann::json::parse(
		R"([{ "interface": "rsmods.mods", "version": 1 }, { "interface": "rsmods.hud", "version": 1, "size": 16 }])");
	EXPECT_EQ(nlohmann::json::parse(text), expected);
}

// Ends a process while the loader runs a plugin in it, and starts again: the record of the run has to outlive the first
// process, and keep the plugin out of the second until it is gone.
TEST(PluginCrashIsolated, APluginTheGameStoppedUnderIsLeftOut) {
	// The process that dies is a second copy of this one, which finds the folder through the environment.
	constexpr char kFolderVariable[] = "RSMODS_TEST_CRASH_FOLDER";
	char inherited[MAX_PATH]{};
	const bool isCopy = GetEnvironmentVariableA(kFolderVariable, inherited, MAX_PATH) != 0;
	const fs::path scratch = isCopy ? fs::path(inherited)
		: fs::temp_directory_path() / ("RSModsPluginCrash" + std::to_string(TestHelpers::ProcessId()));
	const fs::path plugins = scratch / "Plugins";
	const fs::path ini = scratch / "RSMods.ini";
	if (!isCopy) {
		Place(BuiltPlugins(), plugins, "LoaderTestPlugin", L"LoaderTestPlugin.dll", L"LoaderTestPlugin.dll");
		Place(BuiltPlugins(), plugins, "LoaderTestPlugin", L"LoaderTestHelper.dll", L"LoaderTestHelper.dll");
		std::ofstream(ini) << "[Plugins]\nLoaderTestPlugin = on\n";
		SetEnvironmentVariableA(kFolderVariable, scratch.string().c_str());
	}

	EXPECT_EXIT({
		SetEnvironmentVariableA("RSMODS_TEST_DIE", "1");
		PluginLoader::LoadEnabled(plugins, ini, "RSMods test host");
	}, testing::ExitedWithCode(3), "") << "the plugin ends the process while it loads";

	EXPECT_EQ(PluginLoader::LoadEnabled(plugins, ini, "RSMods test host"), 0) << "the next start leaves it out";
	EXPECT_EQ(PluginLoader::LoadEnabled(plugins, ini, "RSMods test host"), 0) << "and so does the one after";
	EXPECT_EQ(GetModuleHandleW(L"LoaderTestPlugin.dll"), nullptr) << "without loading any of it";

	const fs::path record = plugins / "LoaderTestPlugin.run";
	EXPECT_TRUE(fs::remove(record)) << "the record isn't held open for a plugin left out";
	EXPECT_EQ(PluginLoader::LoadEnabled(plugins, ini, "RSMods test host"), 1) << "without the record it gets another try";

	std::ofstream asTheConfigurator(record, std::ios::in | std::ios::out | std::ios::binary);
	EXPECT_FALSE(asTheConfigurator.is_open()) << "while it is loaded nobody else can write the record";
}

// 3. Startup goes on, and the plugin's mod is driven like any other.
TEST_F(PluginLoaderIsolated, Startup) {
	SettingValues().LoadDefaults();
	Registry().DispatchInitialize();
	EXPECT_TRUE(StatusListed("LoaderTestMod")) << "its mod is registered";
}

#endif
