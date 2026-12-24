#include "Framework/SettingsStore.hpp"
#include "Framework/KeyNames.hpp"
#include "Framework/ModContext.hpp"
#include "CalibrationSettings.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Framework::IMod;
using Framework::SettingDef;
using Framework::SettingType;
using Framework::SettingValues;
using Settings::When;
using TestHelpers::FakeIni;

namespace {
	const IMod* Owner(int n) { return TestHelpers::FakeOwner(0x4000, n); }


	// The INI the load steps read: the toggle off under its declared name, the in-code name on, speed 120.
	FakeIni LoadedIni() {
		FakeIni ini;
		ini.entries["Toggle Switches|ToggleOnDisk"] = "off";
		ini.entries["Toggle Switches|ToggleKey"] = "on"; // The in-code key isn't what's on disk
		ini.entries["Mod Settings|Speed"] = "120";
		return ini;
	}

	// The store and the schema are the framework's process-wide singletons. The suite starts and ends with
	// both empty, and its steps build on each other's values in the order they are written, as the old
	// test's main() did: run the whole suite, not one step on its own.
	class SettingsStoreSteps : public testing::Test {
	protected:
		static void SetUpTestSuite() {
			Framework::SettingsSchema().Clear();
			SettingValues().LoadDefaults();
		}

		static void TearDownTestSuite() {
			Framework::SettingsSchema().Clear();
			SettingValues().LoadDefaults();
		}

		Framework::SettingsStore& store = SettingValues();
		Framework::ModContext ctx;
	};
}

TEST_F(SettingsStoreSteps, SchemaRegistersAndDefaults) {
	std::vector<SettingDef> decls = {
		SettingDef{ .key = "ToggleKey", .ini = { "Toggle Switches", "ToggleOnDisk" }, .type = SettingType::Bool, .def = "on" },
		SettingDef{ .key = "SpeedKey", .ini = { "Mod Settings", "Speed" }, .type = SettingType::Int, .def = "7" },
		SettingDef{ .key = "WhenKey", .ini = { "Mod Settings", "WhenKey" }, .type = SettingType::Enum, .def = "song" },
		SettingDef{ .key = "BindKey", .ini = { "Keybinds", "BindKey" }, .type = SettingType::Enum, .def = "VK_F9" },
		SettingDef{ .key = Settings::Setting::CustomStringColors, .ini = { "Mod Settings", "CustomStringColors" }, .type = SettingType::Int, .def = "0" },
		CalibrationSettings::ResultsPopup(),
	};
	EXPECT_TRUE(Framework::SettingsSchema().Register(Owner(1), decls)) << "Schema registers";

	// 1. Defaults: what the mods see with no INI at all
	store.LoadDefaults();
	EXPECT_TRUE(store.IsOn("ToggleKey")) << "Default: declared toggle";
	EXPECT_TRUE(ctx.IsOn(CalibrationSettings::kResultsPopup)) << "Default: calibration results popup is shown";
	EXPECT_TRUE(store.Int("SpeedKey") == 7) << "Default: int";
	EXPECT_TRUE(store.WhenOf("WhenKey") == When::Song) << "Default: enum";
}

TEST_F(SettingsStoreSteps, Load) {
	// 2. Load: read from the declared INI location, not the in-code key
	const FakeIni ini = LoadedIni();
	store.Load(ini);
	EXPECT_TRUE(store.IsOff("ToggleKey")) << "Load: the declared name wins";
	EXPECT_TRUE(store.Int("SpeedKey") == 120) << "Load: int";
	EXPECT_TRUE(store.WhenOf("WhenKey") == When::Song) << "Load: missing key keeps its default";
	EXPECT_TRUE(ctx.IsOn(CalibrationSettings::kResultsPopup))
		<< "Load: missing calibration results key keeps popup shown";
	FakeIni popupOff = ini;
	popupOff.entries["Mod Settings|CalibrationShowResults"] = "off";
	store.Load(popupOff);
	EXPECT_TRUE(!ctx.IsOn(CalibrationSettings::kResultsPopup))
		<< "Load: calibration results popup can be hidden";
	store.Load(ini);
}

TEST_F(SettingsStoreSteps, LoadReplacesEverything) {
	// 3. Load replaces everything: a value set at run time doesn't survive it
	const FakeIni ini = LoadedIni();
	store.SetValue("RuntimeOnly", "on");
	store.SetInt("SpeedKey", 5);
	store.Load(ini);
	EXPECT_TRUE(store.Value("RuntimeOnly").empty()) << "Reload: unknown key is gone";
	EXPECT_TRUE(store.Int("SpeedKey") == 120) << "Reload: changed int comes back from the file";
}

TEST_F(SettingsStoreSteps, UnsetValues) {
	// 4. Unset values
	EXPECT_TRUE(!store.IsOn("Nope")) << "Unset is not on";
	EXPECT_TRUE(!store.IsOff("Nope")) << "Unset is not off";
	EXPECT_TRUE(store.Value("Nope").empty()) << "Unset value is empty";
	EXPECT_TRUE(store.Int("Nope") == 0) << "Unset int is 0";
	EXPECT_TRUE(store.WhenOf("Nope") == When::Unknown) << "Unset When is Unknown";
}

TEST_F(SettingsStoreSteps, IntFromString) {
	// 5. Int also reads a number kept as a string, and nothing else
	store.SetValue("StringNumber", "42");
	store.SetValue("StringWord", "abc");
	EXPECT_TRUE(store.Int("StringNumber") == 42) << "Int: number in a string";
	EXPECT_TRUE(store.Int("StringWord") == 0) << "Int: word in a string is 0";
}

TEST_F(SettingsStoreSteps, FlipToggle) {
	// 6. FlipToggle
	store.SetValue("Flip", "on");
	store.FlipToggle("Flip");
	EXPECT_TRUE(store.IsOff("Flip")) << "Flip: on -> off";
	store.FlipToggle("Flip");
	EXPECT_TRUE(store.IsOn("Flip")) << "Flip: off -> on";
	store.FlipToggle("FlipUnset");
	EXPECT_TRUE(store.IsOn("FlipUnset")) << "Flip: unset -> on";
}

TEST_F(SettingsStoreSteps, EveryWhenValue) {
	// 7. Every When value
	const std::vector<std::pair<std::string, When>> whens = {
		{ "manual", When::Manual }, { "startup", When::Startup }, { "song", When::Song },
		{ "tuner", When::Tuner }, { "automatic", When::Automatic }, { "Song", When::Unknown }, { "", When::Unknown },
	};
	for (const auto& [text, when] : whens) {
		store.SetValue("WhenKey", text);
		EXPECT_TRUE(store.WhenOf("WhenKey") == when) << "When: '" + text + "'";
	}
}

TEST_F(SettingsStoreSteps, ColorModes) {
	// 8. Color modes stay 1:1, out-of-range included
	store.SetInt(Settings::Setting::CustomStringColors, 2);
	EXPECT_TRUE(store.ColorMode() == Settings::StringColorMode::Custom) << "ColorMode: Custom";
	store.SetInt(Settings::Setting::CustomStringColors, 9);
	EXPECT_TRUE(static_cast<int>(store.ColorMode()) == 9) << "ColorMode: out of range stays out of range";
}

TEST_F(SettingsStoreSteps, ModContextReadsTheStore) {
	// 9. What mods read goes through the same store
	store.SetValue("CtxToggle", "on");
	store.SetInt("CtxInt", 3);
	store.SetValue("CtxWhen", "tuner");
	EXPECT_TRUE(ctx.IsOn("CtxToggle")) << "ModContext: IsOn";
	EXPECT_TRUE(ctx.Value("CtxToggle") == "on") << "ModContext: Value";
	EXPECT_TRUE(ctx.Int("CtxInt") == 3) << "ModContext: Int";
	EXPECT_TRUE(ctx.When("CtxWhen") == When::Tuner) << "ModContext: When";
}

TEST_F(SettingsStoreSteps, KeyNames) {
	// 10. Key names
	using Framework::VirtualKeyFromName;
	EXPECT_TRUE(VirtualKeyFromName("A") == 0x41) << "Key: letter";
	EXPECT_TRUE(VirtualKeyFromName("0") == 0x30) << "Key: digit";
	EXPECT_TRUE(VirtualKeyFromName("VK_F9") == 0x78) << "Key: VK name";
	EXPECT_TRUE(VirtualKeyFromName("VK_NOPE") == 0) << "Key: unknown is 0";
	EXPECT_TRUE(VirtualKeyFromName("") == 0) << "Key: empty is 0";

	using Framework::NameFromVirtualKey;
	EXPECT_TRUE(NameFromVirtualKey(0x41) == "A") << "Key name: letter";
	EXPECT_TRUE(NameFromVirtualKey(0x2D) == "VK_INSERT") << "Key name: VK name";
	EXPECT_TRUE(NameFromVirtualKey(0x07).empty()) << "Key name: unknown is empty";
	EXPECT_TRUE(NameFromVirtualKey(0x15) == "VK_HANGUEL") << "Key name: several names give the first";

	bool namesReadBack = true;
	for (unsigned int code = 0; code < 0x100; ++code) {
		const auto name = NameFromVirtualKey(code);
		if (!name.empty() && VirtualKeyFromName(name) != code)
			namesReadBack = false;
	}
	EXPECT_TRUE(namesReadBack) << "Key name: every name reads back as its code";
}

// Migration reads every declared setting type without changing the INI.
TEST_F(SettingsStoreSteps, Migration) {
	std::vector<SettingDef> migrating = {
		SettingDef{ .key = "NewToggle", .ini = { "Mod Settings", "NewToggle" }, .type = SettingType::Bool, .def = "on" }
			.MigratesFrom("Toggle Switches", "OldToggle"),
		SettingDef{ .key = "NewInt", .ini = { "Mod Settings", "NewInt" }, .type = SettingType::Int, .def = "7" }
			.MigratesFrom("Old Settings", "OldInt"),
		SettingDef{ .key = "NewEnum", .ini = { "Mod Settings", "NewEnum" }, .type = SettingType::Enum, .def = "song" }
			.MigratesFrom("Old Settings", "OldEnum"),
		SettingDef{ .key = "NewString", .ini = { "Mod Settings", "NewString" }, .type = SettingType::String, .def = "default" }
			.MigratesFrom("Old Settings", "OldString"),
		SettingDef{ .key = "NewColor", .ini = { "Mod Settings", "NewColor" }, .type = SettingType::Color, .def = "ffffff" }
			.MigratesFrom("Old Settings", "OldColor"),
		SettingDef{ .key = "NewKey", .ini = { "Keybinds", "NewKey" }, .type = SettingType::Key, .def = "T" }
			.MigratesFrom("Old Settings", "OldKey"),
	};
	EXPECT_TRUE(Framework::SettingsSchema().Register(Owner(9), migrating)) << "Migration: schema registers";

	const auto checkValues = [&](const FakeIni& source, const std::string& prefix,
		bool toggle, int integer, std::string_view enumeration, std::string_view string,
		std::string_view color, std::string_view key) {
		store.Load(source);
		EXPECT_TRUE(toggle ? store.IsOn("NewToggle") : store.IsOff("NewToggle")) << prefix + "bool";
		EXPECT_TRUE(store.Int("NewInt") == integer) << prefix + "int";
		EXPECT_TRUE(store.Value("NewEnum") == enumeration) << prefix + "enum";
		EXPECT_TRUE(store.Value("NewString") == string) << prefix + "string";
		EXPECT_TRUE(store.Value("NewColor") == color) << prefix + "color";
		EXPECT_TRUE(store.Value("NewKey") == key) << prefix + "key";
	};

	FakeIni legacy;
	legacy.entries["Toggle Switches|OldToggle"] = "off";
	legacy.entries["Old Settings|OldInt"] = "23";
	legacy.entries["Old Settings|OldEnum"] = "startup";
	legacy.entries["Old Settings|OldString"] = "old";
	legacy.entries["Old Settings|OldColor"] = "abc123";
	legacy.entries["Old Settings|OldKey"] = "K";
	const auto original = legacy.entries;
	checkValues(legacy, "Migration legacy: ", false, 23, "startup", "old", "abc123", "K");
	store.SetValue("Unrelated", "on");
	EXPECT_TRUE(legacy.entries == original) << "Migration load and unrelated setting leave INI unchanged";
	EXPECT_TRUE(!legacy.entries.contains("Mod Settings|NewToggle")) << "Migration does not create the new toggle key";

	FakeIni both = legacy;
	both.entries["Mod Settings|NewToggle"] = "on";
	both.entries["Mod Settings|NewInt"] = "31";
	both.entries["Mod Settings|NewEnum"] = "manual";
	both.entries["Mod Settings|NewString"] = "new";
	both.entries["Mod Settings|NewColor"] = "fedcba";
	both.entries["Keybinds|NewKey"] = "J";
	checkValues(both, "Migration current wins: ", true, 31, "manual", "new", "fedcba", "J");

	FakeIni neither;
	checkValues(neither, "Migration defaults: ", true, 7, "song", "default", "ffffff", "T");
}


// Holds, on a store of their own.
namespace {
	using Framework::HoldAnswer;

	class SettingHolds : public testing::Test {
	protected:
		void SetUp() override {
			Framework::SettingsSchema().Clear();
			Framework::SettingsSchema().Register(Owner(1), { SettingDef::Toggle("Looping", "Looping"), SettingDef::Toggle("Lyrics", "Lyrics") });
			ini.entries["Toggle Switches|Looping"] = "on";
			store.Load(ini);
		}

		void TearDown() override { Framework::SettingsSchema().Clear(); }

		bool PlayerHasOn(std::string_view key) const {
			const Framework::PlayersValues own;
			return store.IsOn(key);
		}

		FakeIni ini;
		Framework::SettingsStore store;
	};
}

TEST_F(SettingHolds, AHoldCoversThePlayersValue) {
	EXPECT_FALSE(store.AnyHeld());
	EXPECT_EQ(store.Hold("Looping", false, "PluginA"), HoldAnswer::Held);
	EXPECT_TRUE(store.IsOff("Looping") && store.AnyHeld());
	EXPECT_TRUE(PlayerHasOn("Looping")) << "theirs waits underneath";
	EXPECT_TRUE(store.IsOff("Looping")) << "and only that scope reads it";

	EXPECT_EQ(store.Hold("Looping", false, "PluginA"), HoldAnswer::AlreadyHeld);
	EXPECT_EQ(store.Hold("Looping", true, "PluginA"), HoldAnswer::Held) << "its only holder may change its mind";
	EXPECT_TRUE(store.Release("Looping", "PluginA"));
	EXPECT_FALSE(store.Release("Looping", "PluginA")) << "once";
	EXPECT_TRUE(store.IsOn("Looping") && !store.AnyHeld());
}

TEST_F(SettingHolds, TwoModsShareAHoldOrTheFirstWins) {
	store.Hold("Looping", false, "PluginA");
	EXPECT_EQ(store.Hold("Looping", true, "PluginB"), HoldAnswer::HeldTheOtherWay);
	EXPECT_EQ(store.Hold("Looping", false, "PluginB"), HoldAnswer::AlreadyHeld);
	EXPECT_EQ(store.Hold("Looping", true, "PluginA"), HoldAnswer::HeldTheOtherWay) << "the other one still wants it off";
	store.Hold("Lyrics", true, "PluginA");

	EXPECT_TRUE(store.ReleaseAll("PluginA"));
	EXPECT_TRUE(store.IsOff("Looping")) << "the other one keeps it";
	EXPECT_FALSE(store.IsOn("Lyrics"));
	const auto hold = store.HeldAs("Looping");
	EXPECT_TRUE(hold && hold->holders == std::vector<std::string>{ "PluginB" });
	EXPECT_TRUE(!store.ReleaseAll("PluginA") && store.ReleaseAll("PluginB") && store.IsOn("Looping"));
}

TEST_F(SettingHolds, ThePlayerTakesItBackForTheRun) {
	EXPECT_FALSE(store.TakeBack("Looping")) << "nothing holds it";
	store.Hold("Looping", false, "PluginA");
	EXPECT_TRUE(store.TakeBack("Looping") && store.IsOn("Looping"));
	EXPECT_EQ(store.Hold("Looping", false, "PluginA"), HoldAnswer::TakenBack);
	EXPECT_EQ(store.Hold("Looping", false, "PluginB"), HoldAnswer::TakenBack) << "nor may another";
	EXPECT_EQ(store.Hold("Lyrics", true, "PluginA"), HoldAnswer::Held) << "only that setting";
}

TEST_F(SettingHolds, AChangeToTheSettingTakesItBack) {
	store.Hold("Looping", false, "PluginA");
	store.SetValue("Looping", "on");
	EXPECT_TRUE(store.IsOn("Looping") && !store.AnyHeld());

	store.Hold("Lyrics", true, "PluginA");
	store.FlipToggle("Lyrics");
	EXPECT_TRUE(store.IsOff("Lyrics") && !store.AnyHeld()) << "a flip is from what the player saw";
}

// The configurator has the game reread the whole file whenever anything in it changes.
TEST_F(SettingHolds, AReloadKeepsAHoldUnlessItsSettingChanged) {
	store.Hold("Looping", false, "PluginA");
	ini.entries["Toggle Switches|Lyrics"] = "on";
	store.Load(ini);
	EXPECT_TRUE(store.IsOff("Looping") && store.IsOn("Lyrics"));

	ini.entries["Toggle Switches|Looping"] = "off";
	store.Load(ini);
	EXPECT_EQ(store.Hold("Looping", true, "PluginA"), HoldAnswer::TakenBack) << "the player switched it off";
}
