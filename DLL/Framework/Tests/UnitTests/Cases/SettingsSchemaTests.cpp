#include "Framework/SettingsSchema.hpp"
#include "Framework/IMod.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

using Framework::SettingsSchemaRegistry;
using Framework::SettingDef;
using Framework::SettingType;
using Framework::SettingHeading;
using Framework::IMod;

namespace {
	const IMod* Owner(int n) {
		return reinterpret_cast<const IMod*>(static_cast<std::uintptr_t>(0x3000 + n));
	}

	// The manifest names each setting's mod, so dumping needs a real one.
	class DumpMod final : public IMod {
	public:
		MOD_ID(DumpMod)
	};
}

// 1. Basic registration and querying
TEST(SettingsSchema, BasicRegistrationAndQuerying) {
	SettingsSchemaRegistry reg;

	std::vector<SettingDef> decls = {
		SettingDef{
			.key = "AllowRewind",
			.ini = { "Riff Repeater", "AllowRewind" },
			.type = SettingType::Bool,
			.def = "0",
			.label = "Allow rewind",
			.hint = "Enables rewinding in Riff Repeater",
			.category = "Riff Repeater"
		},
		SettingDef{
			.key = "RRSpeed",
			.ini = { "Riff Repeater", "Speed" },
			.type = SettingType::Int,
			.def = "100",
			.label = "Speed",
			.category = "Riff Repeater",
			.min = 1,
			.max = 300,
			.scale = 0.01
		},
		SettingDef{
			.key = "Theme",
			.ini = { "Visuals", "Theme" },
			.type = SettingType::Enum,
			.def = "0",
			.label = "Theme",
			.category = "Visuals",
			.choices = { "Default", "Dark", "Custom" },
			.visibleWhen = SettingDef::VisibleWhen{ "CustomThemeEnabled", "1" }
		}
	};

	std::string dup;
	bool ok = reg.Register(Owner(1), decls, &dup);
	EXPECT_TRUE(ok) << "Register multiple decls returns true";
	EXPECT_TRUE(reg.Size() == 3) << "Registry size is 3";
	EXPECT_TRUE(reg.Has("AllowRewind")) << "Has('AllowRewind')";
	EXPECT_TRUE(reg.Has("RRSpeed")) << "Has('RRSpeed')";
	EXPECT_TRUE(reg.Has("Theme")) << "Has('Theme')";
	EXPECT_TRUE(!reg.Has("NonExistent")) << "!Has('NonExistent')";
	EXPECT_TRUE(reg.OwnerOf("RRSpeed") == Owner(1)) << "OwnerOf('RRSpeed') is its registrant";
	EXPECT_TRUE(reg.OwnerOf("NonExistent") == nullptr) << "OwnerOf('NonExistent') is null";

	const auto* s1 = reg.Find("AllowRewind");
	EXPECT_TRUE(s1 != nullptr) << "Find('AllowRewind') not null";
	if (s1) {
		EXPECT_TRUE(s1->key == "AllowRewind") << "s1 key correct";
		EXPECT_TRUE(s1->ini.section == "Riff Repeater") << "s1 ini section correct";
		EXPECT_TRUE(s1->ini.name == "AllowRewind") << "s1 ini name correct";
		EXPECT_TRUE(s1->type == SettingType::Bool) << "s1 type is Bool";
		EXPECT_TRUE(s1->def == "0") << "s1 default is '0'";
		EXPECT_TRUE(s1->label == "Allow rewind") << "s1 label is 'Allow rewind'";
		EXPECT_TRUE(s1->hint == "Enables rewinding in Riff Repeater") << "s1 hint correct";
	}

	const auto* s2 = reg.Find("RRSpeed");
	EXPECT_TRUE(s2 != nullptr) << "Find('RRSpeed') not null";
	if (s2) {
		EXPECT_TRUE(s2->type == SettingType::Int) << "s2 type is Int";
		EXPECT_TRUE(s2->min.has_value() && *s2->min == 1) << "s2 min is 1";
		EXPECT_TRUE(s2->max.has_value() && *s2->max == 300) << "s2 max is 300";
		EXPECT_TRUE(s2->scale.has_value() && *s2->scale == 0.01) << "s2 scale is 0.01";
	}

	const auto* s3 = reg.Find("Theme");
	EXPECT_TRUE(s3 != nullptr) << "Find('Theme') not null";
	if (s3) {
		EXPECT_TRUE(s3->type == SettingType::Enum) << "s3 type is Enum";
		EXPECT_TRUE(s3->choices.size() == 3) << "s3 choices count is 3";
		EXPECT_TRUE(s3->visibleWhen.has_value()) << "s3 visibleWhen has value";
		if (s3->visibleWhen) {
			EXPECT_TRUE(s3->visibleWhen->key == "CustomThemeEnabled") << "s3 visibleWhen key correct";
			EXPECT_TRUE(s3->visibleWhen->equals == "1") << "s3 visibleWhen equals correct";
		}
	}
}

// 2. Duplicate key rejection (same batch and cross-owner)
TEST(SettingsSchema, DuplicateKeyRejection) {
	SettingsSchemaRegistry reg;

	std::vector<SettingDef> batch1 = {
		SettingDef{ .key = "ToggleLoft", .ini = { "Mod Settings", "ToggleLoft" }, .type = SettingType::Bool, .def = "0", .label = "Toggle Loft" }
	};
	EXPECT_TRUE(reg.Register(Owner(1), batch1)) << "First registration succeeds";

	std::vector<SettingDef> batchDup = {
		SettingDef{ .key = "ToggleLoft", .ini = { "Other", "ToggleLoft" }, .type = SettingType::Bool, .def = "1", .label = "Duplicate Key" }
	};
	std::string dupKey;
	bool okDup = reg.Register(Owner(2), batchDup, &dupKey);
	EXPECT_TRUE(!okDup) << "Duplicate registration across owners rejected";
	EXPECT_TRUE(dupKey == "ToggleLoft") << "Duplicate key reported as 'ToggleLoft'";
	EXPECT_TRUE(reg.Size() == 1) << "Registry size stayed 1";

	// Intra-batch collision
	std::vector<SettingDef> batchIntra = {
		SettingDef{ .key = "A", .ini = { "S", "A" }, .type = SettingType::Bool, .def = "0", .label = "A" },
		SettingDef{ .key = "A", .ini = { "S", "A2" }, .type = SettingType::Bool, .def = "1", .label = "A dup" }
	};
	std::string intraDupKey;
	bool okIntra = reg.Register(Owner(3), batchIntra, &intraDupKey);
	EXPECT_TRUE(!okIntra) << "Duplicate key within single batch rejected";
	EXPECT_TRUE(intraDupKey == "A") << "Intra-batch duplicate key reported as 'A'";
}

// 3. RemoveMod preserves other owners
TEST(SettingsSchema, RemoveModPreservesOtherOwners) {
	SettingsSchemaRegistry reg;
	reg.Register(Owner(1), {
		SettingDef{ .key = "Mod1_A", .ini = { "S", "A" }, .type = SettingType::Bool, .def = "0", .label = "A" },
		SettingDef{ .key = "Mod1_B", .ini = { "S", "B" }, .type = SettingType::Bool, .def = "0", .label = "B" }
	});
	reg.Register(Owner(2), {
		SettingDef{ .key = "Mod2_C", .ini = { "S", "C" }, .type = SettingType::Bool, .def = "0", .label = "C" }
	});

	EXPECT_TRUE(reg.Size() == 3) << "Initial size is 3";
	reg.RemoveMod(Owner(1));
	EXPECT_TRUE(reg.Size() == 1) << "Size after RemoveMod(Owner(1)) is 1";
	EXPECT_TRUE(!reg.Has("Mod1_A")) << "!Has('Mod1_A')";
	EXPECT_TRUE(!reg.Has("Mod1_B")) << "!Has('Mod1_B')";
	EXPECT_TRUE(reg.Has("Mod2_C")) << "Has('Mod2_C')";

	// Re-registering keys of removed mod is now allowed
	EXPECT_TRUE(reg.Register(Owner(3), {
		SettingDef{ .key = "Mod1_A", .ini = { "S", "A" }, .type = SettingType::Bool, .def = "1", .label = "A new" }
	})) << "Re-registering Mod1_A succeeds after removal";
}

// 4. JSON Manifest serialization
TEST(SettingsSchema, JsonManifestSerialization) {
	SettingsSchemaRegistry reg;
	const DumpMod dumpMod;
	reg.Register(&dumpMod, {
		SettingDef{
			.key = "AllowRewind",
			.ini = { "Riff Repeater", "AllowRewind" },
			.type = SettingType::Bool,
			.def = "0",
			.label = "Allow rewind",
			.hint = "Tooltip test",
			.category = "Riff Repeater",
			.min = std::nullopt,
			.max = std::nullopt,
			.scale = std::nullopt,
			.choices = {},
			.choicesSource = {},
			.visibleWhen = std::nullopt,
			.editor = {}
		},
		SettingDef{
			.key = "CustomEditorField",
			.ini = { "GuitarSpeak", "Notes" },
			.type = SettingType::String,
			.def = "",
			.label = "Guitar Speak",
			.editor = "GuitarSpeak",
			.editedBy = "GuitarSpeak"
		}
	});

	std::string jsonStr = reg.DumpManifestJson();
	EXPECT_TRUE(!jsonStr.empty()) << "DumpManifestJson returns non-empty string";

	// Parse output with nlohmann::json to verify it is valid JSON
	nlohmann::json parsed = nlohmann::json::parse(jsonStr, nullptr, false);
	EXPECT_TRUE(!parsed.is_discarded()) << "DumpManifestJson produced valid JSON";
	EXPECT_TRUE(parsed.is_array() && parsed.size() == 2) << "Parsed JSON is array of size 2";

	if (parsed.is_array() && parsed.size() == 2) {
		const auto& item0 = parsed[0];
		EXPECT_TRUE(item0["key"] == "AllowRewind") << "item0 key == 'AllowRewind'";
		EXPECT_TRUE(item0["ini"]["section"] == "Riff Repeater") << "item0 ini.section == 'Riff Repeater'";
		EXPECT_TRUE(item0["ini"]["name"] == "AllowRewind") << "item0 ini.name == 'AllowRewind'";
		EXPECT_TRUE(item0["type"] == "Bool") << "item0 type == 'Bool'";
		EXPECT_TRUE(item0["default"] == "0") << "item0 default == '0'";
		EXPECT_TRUE(item0["label"] == "Allow rewind") << "item0 label == 'Allow rewind'";
		EXPECT_TRUE(item0["hint"] == "Tooltip test") << "item0 hint == 'Tooltip test'";
		EXPECT_TRUE(item0["min"].is_null()) << "item0 min is null";
		EXPECT_TRUE(item0["max"].is_null()) << "item0 max is null";
		EXPECT_TRUE(item0["choices"].is_array() && item0["choices"].empty()) << "item0 choices is empty array";
		EXPECT_TRUE(item0["editor"].is_null()) << "item0 editor is null";
		EXPECT_TRUE(item0["editedBy"].is_null()) << "item0 editedBy is null";
		EXPECT_TRUE(!item0.contains("valueLabels")) << "item0 has no valueLabels";
		EXPECT_TRUE(item0["mod"] == "DumpMod") << "item0 mod == 'DumpMod'";
		EXPECT_TRUE(item0["entry"] == "AllowRewind") << "item0 starts its own entry";
		EXPECT_TRUE(item0["heading"].is_null()) << "item0 heading is null";
		EXPECT_TRUE(item0["entryTitle"] == "Allow rewind") << "item0 entryTitle defaults to its label";

		const auto& item1 = parsed[1];
		EXPECT_TRUE(item1["key"] == "CustomEditorField") << "item1 key == 'CustomEditorField'";
		EXPECT_TRUE(item1["editor"] == "GuitarSpeak") << "item1 editor == 'GuitarSpeak'";
		EXPECT_TRUE(item1["editedBy"] == "GuitarSpeak") << "item1 editedBy == 'GuitarSpeak'";
		EXPECT_TRUE(item1["entry"].is_null() && item1["entryTitle"].is_null()) << "item1 is in no entry (a bespoke editor owns it)";
	}
}

// 4b. Entries: the grouping both the GUI's list and the in-game window show
TEST(SettingsSchema, EntriesGroupSettings) {
	SettingsSchemaRegistry reg;
	reg.Register(Owner(1), {
		SettingDef::KeyBind("LoopKey", "Loop", "Y").ListedUnder("Looping"),
		SettingDef::Toggle("Rewind", "Rewind").Heading(SettingHeading::Practice),
		SettingDef::Numeric("RewindBy", "Rewind by").WithVisibleWhen("Rewind"),
		SettingDef::Toggle("Looping", "Looping").Heading(SettingHeading::Practice),
		SettingDef::Numeric("LeadUp", "Lead-up").WithVisibleWhen("Looping"),
		SettingDef::KeyBind("RewindKey", "Rewind", "Z"),
		SettingDef::Numeric("Mapping", "Mapping").WithVisibleWhen("Rewind").EditedBy("Card"),
	});
	reg.Register(Owner(2), {
		SettingDef::String("Font", "Font").Heading(SettingHeading::OnScreenInfo).EntryTitle("On-Screen Text"),
		SettingDef::Numeric("FontSize", "Font size").ListedUnder("Font"),
		SettingDef::Toggle("Wall", "Wall").EditedBy("Card"),
	});
	// Parents that belong to another mod
	reg.Register(Owner(3), {
		SettingDef::Toggle("Speed", "Speed").WithVisibleWhen("Rewind"),
		SettingDef::KeyBind("SpeedKey", "Speed", "R").ListedUnder("Looping"),
	});
	reg.Register(Owner(4), { SettingDef::KeyBind("OrphanKey", "Orphan", "O") });

	using Keys = std::vector<std::string>;
	const auto entries = reg.Entries();
	EXPECT_TRUE(entries.size() == 4) << "Entries: one per setting with no parent, none for bespoke-editor values";
	if (entries.size() == 4) {
		EXPECT_TRUE((entries[0].key == "Rewind" && entries[0].keys == Keys{ "Rewind", "RewindBy", "RewindKey" })) << "Entries: a gated setting joins, a key bind with no parent joins its mod's first entry";
		EXPECT_TRUE((entries[1].key == "Looping" && entries[1].keys == Keys{ "Looping", "LeadUp", "LoopKey" })) << "Entries: a key bind can be listed under a setting declared after it";
		EXPECT_TRUE((entries[2].keys == Keys{ "Font", "FontSize" })) << "Entries: listedUnder joins without a gate";
		EXPECT_TRUE(entries[0].title == "Rewind") << "Entries: title defaults to the label";
		EXPECT_TRUE(entries[2].title == "On-Screen Text") << "Entries: entryTitle overrides it";
		EXPECT_TRUE(entries[1].heading == SettingHeading::Practice && entries[2].owner == Owner(2)) << "Entries: heading and owner are carried";
		EXPECT_TRUE(entries[3].key == "Speed" && !entries[3].heading) << "Entries: a setting gated on another mod's starts its own entry, with no heading";
		EXPECT_TRUE((entries[3].keys == Keys{ "Speed", "SpeedKey" })) << "Entries: a key bind listed under another mod's setting joins its own mod's first entry";
	}
}

// 5. Factory helpers & GetIntDefault
TEST(SettingsSchema, FactoryHelpersAndGetIntDefault) {
	auto t = SettingDef::Toggle("KeyToggle", "IniToggle", "Toggle Label");
	EXPECT_TRUE(t.type == SettingType::Bool) << "Toggle type == Bool";
	EXPECT_TRUE(t.key == "KeyToggle") << "Toggle key == 'KeyToggle'";
	EXPECT_TRUE(t.ini.section == "Toggle Switches") << "Toggle default ini.section == 'Toggle Switches'";
	EXPECT_TRUE(t.category == "Toggle Switches") << "Toggle default category == 'Toggle Switches'";
	EXPECT_TRUE(t.ini.name == "IniToggle") << "Toggle ini.name == 'IniToggle'";
	EXPECT_TRUE(t.def == "off") << "Toggle def == 'off'";
	EXPECT_TRUE(t.label == "Toggle Label") << "Toggle label == 'Toggle Label'";
	EXPECT_TRUE(t.GetIntDefault(0) == 0) << "Toggle GetIntDefault fallback == 0";

	auto tCustom = SettingDef::Toggle("KeyCustom", "IniCustom", "Custom Label", "Custom Section", "Custom Category", "on", "Custom Hint");
	EXPECT_TRUE(tCustom.ini.section == "Custom Section") << "Toggle custom ini.section == 'Custom Section'";
	EXPECT_TRUE(tCustom.category == "Custom Category") << "Toggle custom category == 'Custom Category'";
	EXPECT_TRUE(tCustom.def == "on") << "Toggle custom def == 'on'";
	EXPECT_TRUE(tCustom.hint == "Custom Hint") << "Toggle custom hint == 'Custom Hint'";

	auto n = SettingDef::Numeric("KeyNum", "Mod Settings", "IniNum", "Num Label", "42", 0, 100, 0.5);
	EXPECT_TRUE(n.type == SettingType::Int) << "Numeric type == Int";
	EXPECT_TRUE(n.def == "42") << "Numeric def == '42'";
	EXPECT_TRUE(n.GetIntDefault() == 42) << "Numeric GetIntDefault() == 42";
	EXPECT_TRUE(n.min.has_value() && *n.min == 0) << "Numeric min is 0";
	EXPECT_TRUE(n.max.has_value() && *n.max == 100) << "Numeric max is 100";
	EXPECT_TRUE(n.scale.has_value() && *n.scale == 0.5) << "Numeric scale is 0.5";

	auto e = SettingDef::EnumChoice("KeyEnum", "Mod Settings", "IniEnum", "Enum Label", "1", { "A", "B", "C" });
	EXPECT_TRUE(e.type == SettingType::Enum) << "EnumChoice type == Enum";
	EXPECT_TRUE(e.choices.size() == 3) << "EnumChoice choices count == 3";
	EXPECT_TRUE(e.GetIntDefault() == 1) << "EnumChoice GetIntDefault() == 1";

	auto e2 = SettingDef::EnumChoice("KeyEnum2", "Mod Settings", "IniEnum2", "Enum Label", "song", { "song", "startup" })
		.WithVisibleWhen("KeyToggle", "on");
	EXPECT_TRUE(e2.visibleWhen.has_value() && e2.visibleWhen->key == "KeyToggle") << "WithVisibleWhen sets visibleWhen key";
	EXPECT_TRUE(e2.visibleWhen.has_value() && e2.visibleWhen->equals == "on") << "WithVisibleWhen sets visibleWhen equals";

	// Fluent builders
	auto tf = SettingDef::Toggle("KeyToggleClean", "Clean Toggle Label")
		.IniName("CustomIni")
		.Category("Custom Group")
		.Hint("Toggle Tooltip");
	EXPECT_TRUE(tf.key == "KeyToggleClean") << "tf key correct";
	EXPECT_TRUE(tf.ini.section == "Toggle Switches") << "tf ini.section default";
	EXPECT_TRUE(tf.ini.name == "CustomIni") << "tf ini.name custom";
	EXPECT_TRUE(tf.category == "Custom Group") << "tf category custom";
	EXPECT_TRUE(tf.hint == "Toggle Tooltip") << "tf hint custom";
	EXPECT_TRUE(tf.def == "off") << "tf def default";

	auto ef = SettingDef::Enum("KeyEnumFluent", "Fluent Enum")
		.Ini("Custom Section", "CustomEnumName")
		.Choices({ "opt1", "opt2", "opt3" }, "opt2")
		.WithVisibleWhen("ParentToggle", "on");
	EXPECT_TRUE(ef.type == SettingType::Enum) << "ef type Enum";
	EXPECT_TRUE(ef.ini.section == "Custom Section") << "ef ini.section custom";
	EXPECT_TRUE(ef.ini.name == "CustomEnumName") << "ef ini.name custom";
	EXPECT_TRUE(ef.choices.size() == 3) << "ef choices count 3";
	EXPECT_TRUE(ef.def == "opt2") << "ef def is opt2";
	EXPECT_TRUE(ef.visibleWhen.has_value() && ef.visibleWhen->key == "ParentToggle") << "ef visibleWhen key";
	EXPECT_TRUE(ef.visibleWhen.has_value() && ef.visibleWhen->equals == "on") << "ef visibleWhen equals";

	// Choices without explicit default takes front
	auto efDefaultFront = SettingDef::Enum("KeyFront", "Front Label")
		.Choices({ "first", "second" });
	EXPECT_TRUE(efDefaultFront.def == "first") << "efDefaultFront def is first";

	auto nf = SettingDef::Numeric("KeyNumFluent", "Fluent Num")
		.Range(10, 90)
		.Scale(0.01)
		.Default("50");
	EXPECT_TRUE(nf.type == SettingType::Int) << "nf type Int";
	EXPECT_TRUE(nf.min.has_value() && *nf.min == 10) << "nf min 10";
	EXPECT_TRUE(nf.max.has_value() && *nf.max == 90) << "nf max 90";
	EXPECT_TRUE(nf.scale.has_value() && *nf.scale == 0.01) << "nf scale 0.01";
	EXPECT_TRUE(nf.def == "50") << "nf def 50";
	EXPECT_TRUE(nf.GetIntDefault() == 50) << "nf GetIntDefault 50";

	// Free functions Toggle, Numeric, Enum, String and ChoicesSource / WithEditor
	auto freeToggle = Framework::Toggle("FreeToggle", "Free Toggle");
	EXPECT_TRUE(freeToggle.type == SettingType::Bool) << "freeToggle type Bool";
	EXPECT_TRUE(freeToggle.key == "FreeToggle") << "freeToggle key";

	auto freeString = Framework::String("FreeString", "Free String")
		.ChoicesSource("microphones")
		.WithEditor("CustomEditor");
	EXPECT_TRUE(freeString.type == SettingType::String) << "freeString type String";
	EXPECT_TRUE(freeString.choicesSource == "microphones") << "freeString choicesSource";
	EXPECT_TRUE(freeString.editor == "CustomEditor") << "freeString editor";
}

// 6. Startup ordering: schema populated before reader pass vs after
TEST(SettingsSchema, StartupOrdering) {
	// Simulated INI storage
	std::map<std::pair<std::string, std::string>, std::string> fakeIni = {
		{ { "Toggle Switches", "GreenScreenWall" }, "on" }
	};

	// Helper mimicking Settings::ReadModSettings schema loop
	auto runSchemaReader = [&](const SettingsSchemaRegistry& schema, std::map<std::string, std::string>& outSettings) {
		for (const auto& decl : schema.GetAll()) {
			std::pair<std::string, std::string> lookup{ std::string(decl.ini.section), std::string(decl.ini.name) };
			auto it = fakeIni.find(lookup);
			if (it != fakeIni.end()) {
				outSettings[std::string(decl.key)] = it->second;
			}
			else {
				outSettings[std::string(decl.key)] = std::string(decl.def);
			}
		}
	};

	// Regressed order: ReadModSettings runs BEFORE schema is registered
	{
		SettingsSchemaRegistry regEmpty;
		std::map<std::string, std::string> modSettings;
		runSchemaReader(regEmpty, modSettings); // runs first
		// Mod registers afterwards
		regEmpty.Register(Owner(1), { SettingDef::Toggle("GreenScreenWallEnabled", "GreenScreenWall", "Wall") });
		EXPECT_TRUE(modSettings.find("GreenScreenWallEnabled") == modSettings.end()) << "Regressed order: setting missing from modSettings on boot";
	}

	// Correct startup order: InstantiatePending/Register runs BEFORE ReadModSettings
	{
		SettingsSchemaRegistry regPopulated;
		regPopulated.Register(Owner(1), { SettingDef::Toggle("GreenScreenWallEnabled", "GreenScreenWall", "Wall") });
		std::map<std::string, std::string> modSettings;
		runSchemaReader(regPopulated, modSettings); // runs after
		EXPECT_TRUE(modSettings.find("GreenScreenWallEnabled") != modSettings.end()) << "Correct order: setting present in modSettings on boot";
		EXPECT_TRUE(modSettings["GreenScreenWallEnabled"] == "on") << "Correct order: setting loaded from INI ('on')";
	}
}
