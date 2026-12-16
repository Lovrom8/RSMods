// The C++ SDK against a fake host: what it registers, the settings JSON it writes and how it stops a mod's
// exceptions at the ABI boundary. The steps share one fake host and the mods registered in the first, so they run
// in order: run the whole suite, not one step.

#include "Plugin/include/RSModsSdk.hpp"
#include "Plugin/Tests/AbiLayout.h"
#include "Framework/IMod.hpp"
#include "Framework/SettingsSchema.hpp"

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::SettingHeading;
using nlohmann::ordered_json;

namespace {
	std::string_view View(RSStr text) {
		return { text.ptr, text.len };
	}

	// What the SDK handed the host for one mod, copied because the strings are only borrowed.
	struct RegisteredMod {
		std::string id;
		int priority = 0;
		std::vector<std::string> claims;
		std::string settingsJson;
		RSModDesc desc{};
		void* self = nullptr;
	};

	// The host side of the ABI, recording what the SDK does with it.
	struct FakeHost {
		bool offerMods = true;
		std::uint32_t hudStructSize = sizeof(RSHudV1);
		std::string stringValue = std::string(200, 'x');
		std::vector<RegisteredMod> registered;
		std::vector<std::string> log;
	};

	FakeHost g_host;

	RSMod RSCALL RegisterMod(const RSModDesc* desc, void* self) {
		RegisteredMod mod{ std::string(View(desc->id)), desc->priority, {}, std::string(View(desc->settingsJson)), *desc, self };
		for (std::uint32_t i = 0; i < desc->claimCount; ++i)
			mod.claims.emplace_back(View(desc->claims[i]));

		g_host.registered.push_back(std::move(mod));
		if (View(desc->id) == "RefusedMod")
			return nullptr;

		return reinterpret_cast<RSMod>(g_host.registered.size());
	}

	void RSCALL Log(RSMod, RSStr message) {
		g_host.log.emplace_back(View(message));
	}

	RSGamePhase RSCALL Phase(RSCtx) {
		return RSPhaseMenu;
	}

	void RSCALL RequestFastTick(RSCtx) {
	}

	int32_t RSCALL IsOn(RSCtx, RSStr key) {
		return View(key) == "PluginToggle" ? 1 : 0;
	}

	int32_t RSCALL GetInt(RSCtx, RSStr key) {
		return View(key) == "PluginNumber" ? 42 : 0;
	}

	// Like snprintf: copies what fits and returns the full length.
	uint32_t RSCALL GetString(RSCtx, RSStr, char* buf, uint32_t cap) {
		const std::string& value = g_host.stringValue;
		const std::size_t copied = value.size() < cap ? value.size() : cap;
		value.copy(buf, copied);
		return static_cast<uint32_t>(value.size());
	}

	void RSCALL SetHud(RSCtx, RSStr, const RSHudText*) {
	}

	const RSModsV1 kMods{ { sizeof(RSModsV1), RS_MODS_VERSION }, &RegisterMod, &Log, &Phase, &RequestFastTick };
	const RSSettingsV1 kSettings{ { sizeof(RSSettingsV1), RS_SETTINGS_VERSION }, &IsOn, &GetInt, &GetString };
	RSHudV1 g_hud{ { sizeof(RSHudV1), RS_HUD_VERSION }, &SetHud };

	const RSInterfaceHeader* RSCALL GetInterface(RSStr name, uint32_t version) {
		const std::string_view interfaceName = View(name);
		const bool wantsMods = interfaceName == RS_MODS_INTERFACE && version == RS_MODS_VERSION;
		const bool wantsSettings = interfaceName == RS_SETTINGS_INTERFACE && version == RS_SETTINGS_VERSION;
		const bool wantsHud = interfaceName == RS_HUD_INTERFACE && version == RS_HUD_VERSION;

		if (wantsMods && g_host.offerMods)
			return &kMods.hdr;
		if (wantsSettings)
			return &kSettings.hdr;
		if (wantsHud) {
			g_hud.hdr.structSize = g_host.hudStructSize;
			return &g_hud.hdr;
		}

		return nullptr;
	}

	const RSHost kHost{ sizeof(RSHost), RS_STR("RSMods test host"), &GetInterface };

	// Stands in for the host's context, which the SDK only passes through.
	RSCtx FakeContext() {
		return reinterpret_cast<RSCtx>(static_cast<std::uintptr_t>(0x1234));
	}

	class PluginTestMod final : public RSModsSdk::Mod {
	public:
		bool throwOnTick = false;
		bool throwInIsEnabled = false;
		int ticks = 0;
		bool toggleSeen = false;
		int numberSeen = 0;
		std::string valueSeen;

		std::string_view Id() const override { return "PluginTestMod"; }
		int Priority() const override { return 5; }
		std::vector<std::string_view> ClaimsExclusive() const override { return { "tuning-controller" }; }

		SettingDefs Settings() const override {
			return {
				Framework::Toggle("PluginToggle", "Plugin toggle")
					.Ini("Plugin.PluginTestMod", "Toggle")
					.Heading(SettingHeading::Tuning)
					.EntryTitle("Plugin test"),
				Framework::Numeric("PluginNumber", "Plugin number")
					.Ini("Plugin.PluginTestMod", "Number")
					.Range(0, 100),
				Framework::KeyBind("PluginKey", "Plugin key", "VK_F7")
					.ListedUnder("PluginToggle"),
			};
		}

		bool IsEnabled(const RSModsSdk::Context&) const override {
			if (throwInIsEnabled)
				throw std::runtime_error("enabled check");
			return true;
		}

		void OnTick(RSModsSdk::Context& ctx) override {
			if (throwOnTick)
				throw std::runtime_error("boom");

			++ticks;
			toggleSeen = ctx.IsOn("PluginToggle");
			numberSeen = ctx.Int("PluginNumber");
			valueSeen = ctx.Value("PluginString");
		}

		void OnSongEnter(RSModsSdk::Context&) override {
			throw 7;
		}
	};

	class ThrowingSettingsMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "ThrowingSettingsMod"; }
		SettingDefs Settings() const override { throw std::runtime_error("bad settings"); }
	};

	class RefusedMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "RefusedMod"; }
	};

	// The manifest names each setting's mod, so dumping needs a real one.
	class ManifestOwner final : public Framework::IMod {
	public:
		MOD_ID(ManifestOwner)
	};

	const RegisteredMod* FindRegistered(std::string_view id) {
		for (const RegisteredMod& mod : g_host.registered) {
			if (mod.id == id)
				return &mod;
		}
		return nullptr;
	}

	bool LogContains(std::string_view text) {
		for (const std::string& line : g_host.log) {
			if (line.find(text) != std::string::npos)
				return true;
		}
		return false;
	}

	RSResult CallHook(const RegisteredMod& mod, RSHookFn hook) {
		return hook(mod.self, FakeContext());
	}

	// Every field the manifest writes for a setting, other than the four the registry derives, must match the
	// plugin's declaration: both come from the same writer.
	bool MatchesManifest(const ordered_json& declarations, const SettingDefs& settings) {
		Framework::SettingsSchemaRegistry registry;
		ManifestOwner owner;
		registry.Register(&owner, settings);
		const ordered_json manifest = ordered_json::parse(registry.DumpManifestJson());

		const char* derived[] = { "mod", "entry", "heading", "entryTitle" };
		for (std::size_t i = 0; i < manifest.size(); ++i) {
			ordered_json written = manifest[i];
			for (const char* field : derived)
				written.erase(field);

			for (const auto& [field, value] : written.items()) {
				if (declarations[i].value(field, ordered_json()) != value)
					return false;
			}
		}
		return true;
	}

	// What the host parses must write out as the same declaration, so no field is lost on the way in.
	bool ReadsBackUnchanged(const ordered_json& declarations) {
		for (const ordered_json& declaration : declarations) {
			const SettingDef read = Framework::SettingFromDeclaration(nlohmann::json::parse(declaration.dump()));
			if (Framework::DeclarationJson(read) != declaration)
				return false;
		}
		return true;
	}

	PluginTestMod g_testMod;
	ThrowingSettingsMod g_throwingMod;
	RefusedMod g_refusedMod;
}

// 1. Start registers every mod and keeps going past one that throws or is refused.
TEST(PluginSdk, StartRegistersEveryMod) {
	const bool started = RSModsSdk::Start(&kHost, { &g_throwingMod, &g_testMod, &g_refusedMod });

	EXPECT_TRUE(started) << "Start succeeds with rsmods.mods offered";
	EXPECT_NE(FindRegistered("PluginTestMod"), nullptr) << "the mod is registered";
	EXPECT_NE(FindRegistered("RefusedMod"), nullptr) << "a refused mod doesn't stop the others";
	EXPECT_EQ(FindRegistered("ThrowingSettingsMod"), nullptr) << "a mod whose Settings() throws isn't registered";
	EXPECT_TRUE(LogContains("Registering a mod threw: bad settings")) << "its exception is logged";
}

// 2. The description carries the mod's identity and every hook.
TEST(PluginSdk, DescriptionCarriesIdentityAndHooks) {
	const RegisteredMod* registered = FindRegistered("PluginTestMod");
	ASSERT_NE(registered, nullptr) << "the mod is registered";
	const RegisteredMod& mod = *registered;
	const RSModDesc& desc = mod.desc;
	const bool everyHook = desc.isEnabled && desc.onInitialize && desc.onShutdown && desc.onSettingsChanged
		&& desc.onEnabled && desc.onDisabled && desc.onTick && desc.onMenuTick && desc.onSongEnter
		&& desc.onSongTick && desc.onSongExit;

	EXPECT_EQ(desc.structSize, sizeof(RSModDesc)) << "structSize is the full v1 description";
	EXPECT_EQ(mod.priority, 5) << "priority";
	EXPECT_TRUE((mod.claims == std::vector<std::string>{ "tuning-controller" })) << "claims";
	EXPECT_TRUE(everyHook) << "every hook is set";
}

// 3. The settings JSON is the manifest's form plus the listing hints.
TEST(PluginSdk, SettingsJsonIsTheManifestForm) {
	const RegisteredMod* registered = FindRegistered("PluginTestMod");
	ASSERT_NE(registered, nullptr) << "the mod is registered";
	const ordered_json declarations = ordered_json::parse(registered->settingsJson);
	const bool shape = declarations.is_array() && declarations.size() == 3;

	ASSERT_TRUE(shape) << "one declaration per setting";
	EXPECT_EQ(declarations[0]["ini"]["section"], "Plugin.PluginTestMod") << "the INI location is the plugin's own";
	EXPECT_EQ(declarations[0]["heading"], "Tuning") << "heading is declared";
	EXPECT_EQ(declarations[0]["entryTitle"], "Plugin test") << "entryTitle is declared";
	EXPECT_EQ(declarations[2]["listedUnder"], "PluginToggle") << "listedUnder is declared";
	EXPECT_TRUE(declarations[1]["listedUnder"].is_null()) << "an undeclared hint is null";
	EXPECT_TRUE(MatchesManifest(declarations, g_testMod.Settings())) << "every manifest field matches";
	EXPECT_TRUE(ReadsBackUnchanged(declarations)) << "the host reads each declaration back unchanged";
}

// 4. Hooks reach the mod, and its exceptions stop at the boundary as RSErr.
TEST(PluginSdk, HookExceptionsStopAtTheBoundary) {
	const RegisteredMod* registered = FindRegistered("PluginTestMod");
	ASSERT_NE(registered, nullptr) << "the mod is registered";
	const RegisteredMod& mod = *registered;

	EXPECT_TRUE(CallHook(mod, mod.desc.onTick) == RSOk && g_testMod.ticks == 1) << "a hook that returns is RSOk";
	EXPECT_TRUE(g_testMod.toggleSeen && g_testMod.numberSeen == 42) << "settings reads go through the host";
	EXPECT_EQ(g_testMod.valueSeen, g_host.stringValue) << "a long string value is read whole";
	EXPECT_EQ(CallHook(mod, mod.desc.onMenuTick), RSOk) << "an empty hook is RSOk";

	g_testMod.throwOnTick = true;
	EXPECT_EQ(CallHook(mod, mod.desc.onTick), RSErr) << "a std::exception is RSErr";
	EXPECT_TRUE(LogContains("A hook threw: boom")) << "and is logged";
	EXPECT_EQ(CallHook(mod, mod.desc.onSongEnter), RSErr) << "any other exception is RSErr";

	EXPECT_EQ(mod.desc.isEnabled(mod.self, FakeContext()), 1) << "IsEnabled reaches the mod";
	g_testMod.throwInIsEnabled = true;
	EXPECT_EQ(mod.desc.isEnabled(mod.self, FakeContext()), -1) << "IsEnabled that throws reports a failure";
}

// 5. RS_HAS reads the minor version from the host's table.
TEST(PluginSdk, HasReadsTheMinorVersion) {
	const RSHudV1* fullHud = reinterpret_cast<const RSHudV1*>(GetInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION));
	EXPECT_TRUE(RS_HAS(fullHud, set)) << "a field the host has";

	g_host.hudStructSize = sizeof(RSInterfaceHeader);
	const RSHudV1* olderHud = reinterpret_cast<const RSHudV1*>(GetInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION));
	EXPECT_FALSE(RS_HAS(olderHud, set)) << "a field an older host lacks";
	g_host.hudStructSize = sizeof(RSHudV1);

	const RSHudV1* noHud = nullptr;
	EXPECT_FALSE(RS_HAS(noHud, set)) << "no table at all";
}

// 6. Without rsmods.mods the plugin can't load.
TEST(PluginSdk, StartFailsWithoutMods) {
	g_host.offerMods = false;
	EXPECT_FALSE(RSModsSdk::Start(&kHost, { &g_testMod })) << "Start fails without rsmods.mods";
	g_host.offerMods = true;
}
