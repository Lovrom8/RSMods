#include "Framework/SettingsManifest.hpp"
#include "Framework/SettingsStore.hpp"
#include "Framework/IMod.hpp"

#include "../TestPaths.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using Framework::IMod;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::SettingHeading;
using Framework::SettingsManifest;
using Framework::SettingsSchemaRegistry;
using Framework::SettingType;

namespace {
	// Another host's mod: only its Id() matches the Windows one.
	class NamedMod final : public IMod {
	public:
		explicit NamedMod(std::string id) : id(std::move(id)) {}
		std::string_view Id() const override { return id; }

	private:
		std::string id;
	};

	std::string Dump(const SettingDefs& settings, std::string_view modId) {
		NamedMod mod{ std::string(modId) };
		SettingsSchemaRegistry schema;
		schema.Register(&mod, settings);
		return schema.DumpManifestJson();
	}

	// Registers every mod, in the manifest's order, the way a host would.
	std::string DumpAll(const SettingsManifest& manifest) {
		std::vector<std::unique_ptr<NamedMod>> mods;
		SettingsSchemaRegistry schema;
		for (const std::string& id : manifest.Mods()) {
			mods.push_back(std::make_unique<NamedMod>(id));
			schema.Register(mods.back().get(), manifest.ForMod(id));
		}
		return schema.DumpManifestJson();
	}

	std::string Normalized(std::string text) {
		std::erase(text, '\r');
		while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
			text.pop_back();
		return text;
	}

	template <typename Fn>
	bool Throws(Fn fn) {
		try {
			fn();
		}
		catch (const std::exception&) {
			return true;
		}
		return false;
	}

	struct NoIni {
		const char* GetValue(const char*, const char*, const char* def) const { return def; }
		long GetLongValue(const char*, const char*, long def) const { return def; }
	};

	// The other cases use their own SettingsSchemaRegistry; the defaults case goes through the process-wide
	// schema and values, so it starts and ends with both empty. (A fixture can't share the suite name
	// SettingsManifest, which is the class under test.)
	class SettingsManifestGlobals : public testing::Test {
	protected:
		void SetUp() override {
			Framework::SettingsSchema().Clear();
			Framework::SettingValues().LoadDefaults();
		}

		void TearDown() override {
			Framework::SettingsSchema().Clear();
			Framework::SettingValues().LoadDefaults();
		}
	};
}

// 1. Every field a declaration can have survives a round trip
TEST(SettingsManifest, RoundTripKeepsEveryField) {
	SettingDefs declared = {
		Framework::Toggle("Parent", "Parent setting").Heading(SettingHeading::Audio).EntryTitle("The Entry").Hint("A hint").MigratesFrom("Old", "Parent"),
		SettingDef::Numeric("Speed", "Mod Settings", "SpeedOnDisk", "Speed", "5").Range(0, 10).Scale(0.5).WithVisibleWhen("Parent"),
		SettingDef::Numeric("Pedal", "Pedal").ValueLabels({ { 0, "None" }, { 2, "Second" }, { -1, "Below" } }),
		SettingDef::Enum("Choice", "Choice").Choices({ "one", "two" }, "two").ListedUnder("Parent"),
		Framework::String("Font", "Font").ChoicesSource("SystemFonts").WithEditor("FontEditor"),
		Framework::String("Owned", "Owned").EditedBy("FontEditor"),
		Framework::KeyBind("Bind", "Bind", "VK_F9"),
	};

	const std::string dumped = Dump(declared, "SomeMod");
	const SettingDefs read = SettingsManifest(dumped).ForMod("SomeMod");
	EXPECT_TRUE(read.size() == declared.size()) << "Same number of settings";
	EXPECT_TRUE(Dump(read, "SomeMod") == dumped) << "The dump is unchanged";

	const auto find = [&](std::string_view key) {
		return std::ranges::find_if(read, [&](const SettingDef& d) { return d.key == key; });
	};
	EXPECT_TRUE(find("Speed")->ini.section == "Mod Settings" && find("Speed")->ini.name == "SpeedOnDisk") << "INI location";
	EXPECT_TRUE(find("Speed")->type == SettingType::Int && find("Speed")->def == "5") << "Type and default";
	EXPECT_TRUE(find("Speed")->min == 0 && find("Speed")->max == 10) << "Range";
	EXPECT_TRUE(find("Speed")->scale == 0.5) << "Scale";
	EXPECT_TRUE(find("Speed")->visibleWhen && find("Speed")->visibleWhen->key == "Parent") << "visibleWhen";
	EXPECT_TRUE(find("Speed")->listedUnder.empty()) << "visibleWhen isn't taken for listedUnder";
	EXPECT_TRUE(find("Choice")->choices.size() == 2 && find("Choice")->def == "two") << "Choices and default";
	EXPECT_TRUE((find("Pedal")->valueLabels == std::vector<SettingDef::ValueLabel>{ { 0, "None" }, { 2, "Second" }, { -1, "Below" } })) << "Value labels in order";
	EXPECT_TRUE(find("Speed")->valueLabels.empty()) << "No value labels unless declared";
	EXPECT_TRUE(find("Choice")->listedUnder == "Parent") << "listedUnder comes back";
	EXPECT_TRUE(find("Parent")->heading == SettingHeading::Audio) << "Heading";
	EXPECT_TRUE(find("Parent")->migratesFrom && find("Parent")->migratesFrom->section == "Old" && find("Parent")->migratesFrom->name == "Parent") << "Migration location";
	EXPECT_TRUE(find("Parent")->entryTitle == "The Entry") << "Entry title";
	EXPECT_TRUE(find("Font")->entryTitle.empty()) << "A title that's the label stays implicit";
	EXPECT_TRUE(find("Bind")->type == SettingType::Key) << "A key bind stays a key bind";
}

// 2. The real manifest, byte for byte
TEST(SettingsManifest, RealManifestByteForByte) {
	const auto path = TestPaths::RepoRoot() / "mods.manifest.json";
	std::ifstream file(path, std::ios::binary);
	EXPECT_TRUE(file.good()) << "mods.manifest.json is there";
	const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

	const SettingsManifest manifest(text);
	EXPECT_TRUE(!manifest.Mods().empty()) << "It has mods";
	EXPECT_TRUE(Normalized(DumpAll(manifest)) == Normalized(text)) << "mods.manifest.json round-trips unchanged";

	SettingDefs all;
	for (const std::string& id : manifest.Mods())
		all.insert(all.end(), manifest.ForMod(id).begin(), manifest.ForMod(id).end());
	EXPECT_TRUE(manifest.Conflicts(all).empty()) << "mods.manifest.json has no conflicts with itself";
}

// 3. A mod takes only its own settings
TEST(SettingsManifest, ModTakesOnlyItsOwnSettings) {
	NamedMod a{ "ModA" };
	NamedMod b{ "ModB" };
	SettingsSchemaRegistry schema;
	schema.Register(&a, { Framework::Toggle("AToggle", "A") });
	schema.Register(&b, { Framework::Toggle("BToggle", "B") });

	const SettingsManifest manifest(schema.DumpManifestJson());
	EXPECT_TRUE((manifest.Mods() == std::vector<std::string>({ "ModA", "ModB" }))) << "Mods in order";
	EXPECT_TRUE(manifest.ForMod("ModB").size() == 1 && manifest.ForMod("ModB")[0].key == "BToggle") << "Only its own";
	EXPECT_TRUE((Throws([&] { (void)manifest.ForMod("Nope"); }))) << "An unknown mod throws";
	EXPECT_TRUE(manifest.Setting("AToggle").label == "A") << "Setting finds a key in any mod";
	EXPECT_TRUE((Throws([&] { (void)manifest.Setting("Nope"); }))) << "An unknown setting throws";

	const SettingDef reworded = manifest.Setting("AToggle").Hint("Differs on this host");
	EXPECT_TRUE(reworded.hint == "Differs on this host") << "A host can reword a setting";
	EXPECT_TRUE(reworded.ini.name == "AToggle") << "Keeping the rest";
	EXPECT_TRUE(manifest.Setting("AToggle").hint.empty()) << "Rewording leaves the manifest as it was";
}

// 3b. A host's own manifest: shared mods from the Windows one, its own, and none of the Windows-only ones
TEST(SettingsManifest, HostManifest) {
	NamedMod shared{ "Shared" };
	NamedMod windowsOnly{ "WindowsOnly" };
	SettingsSchemaRegistry windows;
	windows.Register(&shared, { Framework::Toggle("SharedToggle", "Shared"), Framework::KeyBind("SharedKey", "Key", "A") });
	windows.Register(&windowsOnly, { Framework::Toggle("WindowsToggle", "Windows") });
	const SettingsManifest windowsManifest(windows.DumpManifestJson());

	SettingDefs sharedOnHost = windowsManifest.ForMod("Shared");
	sharedOnHost.push_back(Framework::Toggle("HostExtra", "Host extra"));

	NamedMod hostOnly{ "HostOnly" };
	SettingsSchemaRegistry host;
	host.Register(&shared, sharedOnHost);
	host.Register(&hostOnly, { Framework::Toggle("HostToggle", "Host") });
	const SettingsManifest hostManifest(host.DumpManifestJson());

	EXPECT_TRUE((hostManifest.Mods() == std::vector<std::string>({ "Shared", "HostOnly" }))) << "Its mods, not the Windows-only one";
	EXPECT_TRUE(hostManifest.Setting("SharedKey").def == "A") << "A shared setting comes through";
	EXPECT_TRUE(hostManifest.ForMod("Shared").size() == 3) << "A setting added to a shared mod comes through";
	EXPECT_TRUE(hostManifest.Setting("HostToggle").label == "Host") << "A host-only mod comes through";
}

// 4. A setting listed under one another host doesn't have just starts its own entry
TEST(SettingsManifest, ListedUnderMissingParent) {
	SettingDefs declared = {
		Framework::Toggle("Parent", "Parent"),
		Framework::Toggle("Child", "Child").ListedUnder("Parent"),
	};
	SettingDefs read = SettingsManifest(Dump(declared, "SomeMod")).ForMod("SomeMod");
	read.erase(read.begin());

	NamedMod mod{ "SomeMod" };
	SettingsSchemaRegistry schema;
	EXPECT_TRUE(schema.Register(&mod, read)) << "The rest registers";
	EXPECT_TRUE(schema.Entries().size() == 1 && schema.Entries()[0].key == "Child") << "It starts its own entry";
}

// 5. Defaults reach the values mods read
TEST_F(SettingsManifestGlobals, DefaultsReachTheValues) {
	SettingDefs declared = { SettingDef::Numeric("Speed", "Mod Settings", "SpeedOnDisk", "Speed", "5").Range(0, 10) };
	NamedMod mod{ "SomeMod" };
	Framework::SettingsSchema().Register(&mod, SettingsManifest(Dump(declared, "SomeMod")).ForMod("SomeMod"));
	Framework::SettingValues().Load(NoIni{});
	EXPECT_TRUE(Framework::SettingValues().Int("Speed") == 5) << "A manifest default is what a mod reads";
	Framework::SettingsSchema().Clear();
}

// 6. What a host's declarations may and may not change
TEST(SettingsManifest, WhatHostsMayChange) {
	SettingDefs declared = {
		Framework::Toggle("Toggle", "Toggle").Default("on"),
		SettingDef::Numeric("Speed", "Mod Settings", "SpeedOnDisk", "Speed", "5"),
		Framework::Enum("Choice", "Choice").Choices({ "one", "two" }),
	};
	const SettingsManifest manifest(Dump(declared, "SomeMod"));

	const auto conflictsOf = [&](SettingDef changed) { return manifest.Conflicts({ std::move(changed) }).size(); };

	EXPECT_TRUE(manifest.Conflicts(manifest.ForMod("SomeMod")).empty()) << "Unchanged settings don't conflict";
	EXPECT_TRUE(conflictsOf(manifest.Setting("Speed")) == 0) << "Having only some of them doesn't";
	EXPECT_TRUE(conflictsOf(manifest.Setting("Speed").Hint("Differs here")) == 0) << "Rewording doesn't";
	EXPECT_TRUE(conflictsOf(Framework::Toggle("HostOnly", "Host only")) == 0) << "A setting of its own doesn't";

	EXPECT_TRUE(conflictsOf(manifest.Setting("Speed").Default("6")) == 1) << "Another default does";
	EXPECT_TRUE(conflictsOf(manifest.Setting("Speed").IniName("Elsewhere")) == 1) << "Another INI location does";
	EXPECT_TRUE(conflictsOf(SettingDef::Numeric("Toggle", "Toggle Switches", "Toggle", "Toggle", "on")) == 1) << "Another type does";
	EXPECT_TRUE((conflictsOf(manifest.Setting("Choice").Choices({ "one", "three" })) == 1)) << "Other choices do";
	EXPECT_TRUE(conflictsOf(Framework::Toggle("Other", "Other").Ini("Toggle Switches", "Toggle")) == 1) << "A new key on a taken INI location does";
}

// 7. What isn't a manifest
TEST(SettingsManifest, WhatIsNotAManifest) {
	EXPECT_TRUE((Throws([] { SettingsManifest("[{"); }))) << "Malformed JSON throws";
	EXPECT_TRUE((Throws([] { SettingsManifest("{}"); }))) << "Not an array throws";
	EXPECT_TRUE((Throws([] { SettingsManifest(R"([{"key":"A"}])"); }))) << "A missing field throws";
	EXPECT_TRUE((Throws([] {
		SettingsManifest(R"([{"key":"A","ini":{"section":"S","name":"A"},"type":"Nope","default":"","label":"A"}])");
	}))) << "An unknown type throws";
	EXPECT_TRUE((Throws([] {
		SettingsManifest(R"([{"key":"A","ini":{"section":"S","name":"A"},"type":"Bool","default":"","label":"A","heading":"Nope"}])");
	}))) << "An unknown heading throws";
	EXPECT_TRUE(SettingsManifest("[]").Mods().empty()) << "An empty manifest is fine";
}
