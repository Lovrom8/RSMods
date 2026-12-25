// The C++ SDK against a fake host: what it registers, the settings JSON it writes and how it stops a mod's
// exceptions at the ABI boundary. The steps share one fake host and the mods registered in the first, so they run
// in order: run the whole suite, not one step.
//
// This file includes RSModsSdkMain.hpp and defines RSModsSdk::PluginMods, so it owns those symbols and the
// RSModsPluginMain export: no other case may include RSModsSdkMain.hpp.

#include "Plugin/include/RSModsSdkMain.hpp"
#include "Plugin/Tests/AbiLayout.h"
#include "Framework/IMod.hpp"
#include "Framework/SettingsSchema.hpp"

#include <cstring>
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
		std::uint32_t modsStructSize = sizeof(RSModsV1);
		std::vector<RSLogLevel> logLevels;
		std::uint32_t settingsStructSize = sizeof(RSSettingsV1);
		bool offerSettings = true;
		RSResult saveResult = RSOk;
		std::string lastSaved;
		RSKeyBinding lastBinding{};
		std::string lastBindingSetting;
		RSHudText lastHud{};
		std::string lastHudId;
		std::string lastHudText;
		RSResult hudResult = RSOk;
		const RSInputProcessor* processorTable = nullptr;
		void* processor = nullptr;
		bool offerGame = true;
		bool inSong = true;
		std::uint32_t detectionStructSize = sizeof(RSDetectionV1);
		bool offerPatch = true;
		RSPatchGroup lastPatch{};
		std::vector<RSPatchSite> lastPatchSites;
		std::string lastPatchName;
		std::string lastRevertedPatch;
		bool offerHooks = true;
		RSHookGroup lastHooks{};
		std::vector<RSHookSite> lastHookSites;
		std::string lastHooksName;
		std::string lastRemovedHooks;
		bool offerNotes = true;
		RSNoteJudgedFn noteListener = nullptr;
		void* noteListenerUser = nullptr;
		bool offerMemory = true;
		std::vector<std::uint32_t> lastOffsets;
		bool offerFeatures = true;
		std::string lastFeature;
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

	void RSCALL LogAt(RSMod, RSLogLevel level, RSStr message) {
		g_host.log.emplace_back(View(message));
		g_host.logLevels.push_back(level);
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

	RSResult RSCALL SaveSetting(RSMod mod, RSStr key, RSStr value) {
		g_host.lastSaved = std::to_string(reinterpret_cast<std::uintptr_t>(mod)) + " " + std::string(View(key)) + "="
			+ std::string(View(value));
		return g_host.saveResult;
	}

	RSResult RSCALL SetHud(RSCtx, RSStr id, const RSHudText* text) {
		g_host.lastHud = *text;
		g_host.lastHudId = std::string(View(id));
		g_host.lastHudText = std::string(View(text->text));
		return g_host.hudResult;
	}

	RSResult RSCALL BindSetting(RSCtx, const RSKeyBinding* binding) {
		g_host.lastBinding = *binding;
		g_host.lastBindingSetting = std::string(View(binding->keySetting));
		return RSOk;
	}

	RSResult RSCALL AddProcessor(RSCtx, const RSInputProcessor* table, void* self, int32_t) {
		g_host.processorTable = table;
		g_host.processor = self;
		return RSOk;
	}

	int32_t RSCALL TapLive(int32_t) {
		return 0;
	}

	RSModsV1 g_mods{ { sizeof(RSModsV1), RS_MODS_VERSION }, &RegisterMod, &Log, &Phase, &RequestFastTick, nullptr, &LogAt };
	RSSettingsV1 g_settings{ { sizeof(RSSettingsV1), RS_SETTINGS_VERSION }, &IsOn, &GetInt, &GetString, &SaveSetting };
	RSHudV1 g_hud{ { sizeof(RSHudV1), RS_HUD_VERSION }, &SetHud };
	const RSCommandsV1 kCommands{ { sizeof(RSCommandsV1), RS_COMMANDS_VERSION }, &BindSetting, nullptr };
	const RSAudioV1 kAudio{ { sizeof(RSAudioV1), RS_AUDIO_VERSION }, &AddProcessor, &TapLive };

	RSResult RSCALL GameState(RSCtx, RSGameState* out) {
		out->mode = RSModeSession;
		out->paused = 0;
		out->multiplayer = 1;
		return RSOk;
	}

	RSResult RSCALL Song(RSCtx, RSSongInfo* out) {
		if (!g_host.inSong)
			return RSErr;

		out->songKey = RS_STR("MySong");
		out->path = RSPathRhythm;
		out->tuning[0] = -2;
		out->tuning[5] = 1;
		out->referenceHz = 440.0f;
		return RSOk;
	}

	RSGameBuild RSCALL GameBuild() {
		return RSBuildLearnAndPlayDec2024;
	}

	const RSGameV1 kGame{ { sizeof(RSGameV1), RS_GAME_VERSION }, &GameState, &Song, &GameBuild };

	RSResult RSCALL SetShift(RSCtx, uint32_t, int32_t) {
		return RSErr;
	}

	RSResult RSCALL AuthoredHz(RSCtx, uint32_t, float*) {
		return RSErr;
	}

	// Only player 1 plays.
	RSResult RSCALL Heard(RSCtx, uint32_t player, RSHeardNote* out) {
		if (player != 0 || out->structSize != sizeof(RSHeardNote))
			return RSErr;

		*out = { sizeof(RSHeardNote), 45, 7, 0.25f };
		return RSOk;
	}

	RSDetectionV1 g_detection{ { sizeof(RSDetectionV1), RS_DETECTION_VERSION }, &SetShift, &AuthoredHz, &Heard };

	RSResult RSCALL ApplyPatch(RSCtx, const RSPatchGroup* group) {
		g_host.lastPatch = *group;
		g_host.lastPatchSites.assign(group->september2022, group->september2022 + group->september2022Count);
		g_host.lastPatchName = std::string(View(group->name));
		return RSOk;
	}

	RSResult RSCALL RevertPatch(RSCtx, RSStr name) {
		g_host.lastRevertedPatch = std::string(View(name));
		return RSOk;
	}

	const RSPatchV1 kPatch{ { sizeof(RSPatchV1), RS_PATCH_VERSION }, &ApplyPatch, &RevertPatch };

	RSResult RSCALL PlaceHooks(RSCtx, const RSHookGroup* group) {
		g_host.lastHooks = *group;
		g_host.lastHookSites.assign(group->september2022, group->september2022 + group->september2022Count);
		g_host.lastHooksName = std::string(View(group->name));
		return RSOk;
	}

	RSResult RSCALL RemoveHooks(RSCtx, RSStr name) {
		g_host.lastRemovedHooks = std::string(View(name));
		return RSOk;
	}

	const RSHooksV1 kHooks{ { sizeof(RSHooksV1), RS_HOOKS_VERSION }, &PlaceHooks, &RemoveHooks };

	RSResult RSCALL AddNoteListener(RSCtx, RSNoteJudgedFn listener, void* user) {
		g_host.noteListener = listener;
		g_host.noteListenerUser = user;
		return RSOk;
	}

	const RSNotesV1 kNotes{ { sizeof(RSNotesV1), RS_NOTES_VERSION }, &AddNoteListener };

	// One readable place: a float at 0x5000, which every chain leads to.
	constexpr std::uint32_t kReadable = 0x5000;

	RSResult RSCALL Locate(uint32_t september2022, uint32_t, uint32_t* out) {
		*out = september2022;
		return september2022 ? RSOk : RSErr;
	}

	RSResult RSCALL ReadMemory(uint32_t address, void* out, uint32_t size) {
		constexpr float kValue = 12.5f;
		if (address != kReadable || size != sizeof(kValue))
			return RSErr;

		std::memcpy(out, &kValue, sizeof(kValue));
		return RSOk;
	}

	RSResult RSCALL FollowPointers(uint32_t base, const uint32_t* offsets, uint32_t offsetCount, uint32_t* out) {
		g_host.lastOffsets.assign(offsets, offsets + offsetCount);
		*out = kReadable;
		return base ? RSOk : RSErr;
	}

	const RSMemoryV1 kMemory{ { sizeof(RSMemoryV1), RS_MEMORY_VERSION }, &Locate, &ReadMemory, &FollowPointers };

	RSResult RSCALL HoldFeature(RSCtx, RSStr key, int32_t on) {
		g_host.lastFeature = std::string(View(key)) + (on ? "=on" : "=off");
		return RSOk;
	}

	RSResult RSCALL ReleaseFeature(RSCtx, RSStr key) {
		g_host.lastFeature = std::string(View(key)) + " released";
		return RSOk;
	}

	const RSFeaturesV1 kFeatures{ { sizeof(RSFeaturesV1), RS_FEATURES_VERSION }, &HoldFeature, &ReleaseFeature };

	const RSInterfaceHeader* RSCALL GetInterface(RSStr name, uint32_t version) {
		const std::string_view interfaceName = View(name);
		const bool wantsMods = interfaceName == RS_MODS_INTERFACE && version == RS_MODS_VERSION;
		const bool wantsSettings = interfaceName == RS_SETTINGS_INTERFACE && version == RS_SETTINGS_VERSION;
		const bool wantsHud = interfaceName == RS_HUD_INTERFACE && version == RS_HUD_VERSION;
		const bool wantsCommands = interfaceName == RS_COMMANDS_INTERFACE && version == RS_COMMANDS_VERSION;
		const bool wantsAudio = interfaceName == RS_AUDIO_INTERFACE && version == RS_AUDIO_VERSION;
		const bool wantsGame = interfaceName == RS_GAME_INTERFACE && version == RS_GAME_VERSION;
		const bool wantsDetection = interfaceName == RS_DETECTION_INTERFACE && version == RS_DETECTION_VERSION;
		const bool wantsPatch = interfaceName == RS_PATCH_INTERFACE && version == RS_PATCH_VERSION;
		const bool wantsHooks = interfaceName == RS_HOOKS_INTERFACE && version == RS_HOOKS_VERSION;
		const bool wantsNotes = interfaceName == RS_NOTES_INTERFACE && version == RS_NOTES_VERSION;
		const bool wantsMemory = interfaceName == RS_MEMORY_INTERFACE && version == RS_MEMORY_VERSION;
		const bool wantsFeatures = interfaceName == RS_FEATURES_INTERFACE && version == RS_FEATURES_VERSION;

		if (wantsMods && g_host.offerMods) {
			g_mods.hdr.structSize = g_host.modsStructSize;
			return &g_mods.hdr;
		}
		if (wantsSettings && g_host.offerSettings) {
			g_settings.hdr.structSize = g_host.settingsStructSize;
			return &g_settings.hdr;
		}
		if (wantsCommands)
			return &kCommands.hdr;
		if (wantsAudio)
			return &kAudio.hdr;
		if (wantsGame && g_host.offerGame)
			return &kGame.hdr;
		if (wantsDetection) {
			g_detection.hdr.structSize = g_host.detectionStructSize;
			return &g_detection.hdr;
		}
		if (wantsPatch && g_host.offerPatch)
			return &kPatch.hdr;
		if (wantsHooks && g_host.offerHooks)
			return &kHooks.hdr;
		if (wantsNotes && g_host.offerNotes)
			return &kNotes.hdr;
		if (wantsMemory && g_host.offerMemory)
			return &kMemory.hdr;
		if (wantsFeatures && g_host.offerFeatures)
			return &kFeatures.hdr;
		if (wantsHud) {
			g_hud.hdr.structSize = g_host.hudStructSize;
			return &g_hud.hdr;
		}

		return nullptr;
	}

	const RSHost kHost{ sizeof(RSHost), RS_STR("RSMods test host"), &GetInterface, &GetInterface, nullptr };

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

	class NeedyMod final : public RSModsSdk::Mod {
	public:
		explicit NeedyMod(std::string_view need) : need_(need) {}
		std::string_view Id() const override { return "NeedyMod"; }
		std::vector<std::string_view> Needs() const override { return { need_ }; }

	private:
		std::string_view need_;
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

	// What a plugin whose mods need nothing gets.
	RSModsSdk::Interfaces FetchInterfaces() {
		std::vector<std::string_view> needs;
		return RSModsSdk::Detail::FetchInterfaces(kHost, needs);
	}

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

	class MainMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "MainMod"; }
	};

	bool g_pluginModsThrows = false;

	PluginTestMod g_testMod;
	ThrowingSettingsMod g_throwingMod;
	RefusedMod g_refusedMod;
}

// What RSModsSdkMain.hpp's export registers.
std::vector<RSModsSdk::Mod*> RSModsSdk::PluginMods() {
	if (g_pluginModsThrows)
		throw std::runtime_error("constructor failed");

	static MainMod mod;
	return { &mod };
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

// 5. The key, HUD and audio wrappers hand the host plain C, and an exception stops at the boundary.
TEST(PluginSdk, WrappersHandTheHostPlainC) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);

	const bool bound = ctx.BindKey("TestKey", [](RSModsSdk::Context&) { throw std::runtime_error("key boom"); },
		{ .edge = RSEdgeUp, .availability = RSAvailInitialized });
	const RSKeyBinding& binding = g_host.lastBinding;
	EXPECT_TRUE(bound && g_host.lastBindingSetting == "TestKey") << "a key binds through its setting";
	EXPECT_TRUE(binding.edge == RSEdgeUp && binding.availability == RSAvailInitialized) << "with its options";
	const RSKeyEvent event{ sizeof(RSKeyEvent), 0x78, RSEdgeUp, 0, 0, 0, 0 };
	EXPECT_EQ(binding.action(binding.user, FakeContext(), &event), RSErr) << "a key action that throws is RSErr";
	EXPECT_TRUE(LogContains("A key action threw: key boom")) << "and is logged";
	EXPECT_EQ(g_host.logLevels.back(), RSLogError) << "as an error";

	bool withControl = false;
	const bool eventBound = ctx.BindKey("TestKey", [&](RSModsSdk::Context&, const RSKeyEvent& pressed) {
		withControl = pressed.control != 0;
	});
	const RSKeyEvent controlEvent{ sizeof(RSKeyEvent), 0x78, RSEdgeDown, 1, 0, 0, 0 };
	const RSKeyBinding eventBinding = g_host.lastBinding;
	EXPECT_TRUE(eventBound && eventBinding.action(eventBinding.user, FakeContext(), &controlEvent) == RSOk && withControl)
		<< "an action can ask how the key was pressed";

	EXPECT_TRUE(ctx.SetHud("line", { .anchor = RSHudTopRight, .text = "hello", .order = 2, .visible = false, .colorArgb = 0xFF00FF00 }));
	const RSHudText& hud = g_host.lastHud;
	const bool fields = hud.structSize == sizeof(RSHudText) && hud.anchor == RSHudTopRight && hud.order == 2
		&& hud.visible == 0 && hud.colorArgb == 0xFF00FF00;
	EXPECT_TRUE(fields && g_host.lastHudId == "line" && g_host.lastHudText == "hello")
		<< "a HUD line reaches the host field by field";
	g_host.hudResult = RSErr;
	EXPECT_FALSE(ctx.SetHud("line", { .text = "hello" })) << "a refused HUD line says so";

	struct Doubler final : RSModsSdk::InputProcessor {
		bool failPrepare = false;
		bool failProcess = false;

		void Prepare(std::uint32_t, const RSCaptureFormat&) override {
			if (failPrepare)
				throw std::runtime_error("no format");
		}

		bool Process(std::uint32_t, float* const* channels, std::uint32_t, std::uint32_t frames, bool active) override {
			if (failProcess)
				throw std::runtime_error("no samples");

			for (std::uint32_t frame = 0; active && frame < frames; ++frame)
				channels[0][frame] *= 2.0f;
			return active;
		}

		std::uint32_t LatencyFrames(std::uint32_t) const noexcept override { return 3; }
	} doubler;

	ASSERT_TRUE(ctx.AddProcessor(doubler) && g_host.processor == &doubler) << "a processor is added";
	const RSInputProcessor& table = *g_host.processorTable;
	const RSCaptureFormat format{ sizeof(RSCaptureFormat), 48000, 1, 4 };
	float samples[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	float* channels[] = { samples };
	EXPECT_EQ(table.prepare(g_host.processor, 0, &format), RSOk) << "its Prepare runs";
	EXPECT_TRUE(table.process(g_host.processor, 0, channels, 1, 4, 1) == RSAudioChanged && samples[3] == 2.0f)
		<< "its Process edits the input";
	EXPECT_EQ(table.process(g_host.processor, 0, channels, 1, 4, 0), RSAudioUnchanged);
	doubler.failProcess = true;
	EXPECT_EQ(table.process(g_host.processor, 0, channels, 1, 4, 1), RSAudioFailed) << "a Process that throws has failed";
	EXPECT_EQ(table.latencyFrames(g_host.processor, 0), 3u) << "its latency is read";
	doubler.failPrepare = true;
	EXPECT_EQ(table.prepare(g_host.processor, 0, &format), RSErr) << "a Prepare that throws is RSErr";

	struct Thrower final : RSModsSdk::PlaybackProcessor {
		bool ProcessMusic(const RSPlaybackBlock&, float* const*) override { throw std::runtime_error("no music"); }
		bool ProcessMix(const RSPlaybackBlock&, float* const*) override { throw 1; }
		std::uint32_t FadeOutMs() const noexcept override { return 250; }
	} thrower;
	const RSPlaybackProcessor playback = RSModsSdk::Detail::PlaybackTable(thrower);
	EXPECT_EQ(playback.fadeOutMs, 250u);
	auto* self = static_cast<RSModsSdk::PlaybackProcessor*>(&thrower);
	const RSPlaybackBlock block{};
	EXPECT_EQ(playback.music(self, &block, channels), RSAudioFailed) << "so has music processing that throws";
	EXPECT_EQ(playback.mix(self, &block, channels), RSAudioFailed) << "whatever it throws";
}

// 6. Has reads the minor version from the host's table.
TEST(PluginSdk, HasReadsTheMinorVersion) {
	const RSHudV1* fullHud = reinterpret_cast<const RSHudV1*>(GetInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION));
	EXPECT_TRUE(RSModsSdk::Has(fullHud, &RSHudV1::set)) << "a field the host has";

	g_host.hudStructSize = sizeof(RSInterfaceHeader);
	const RSHudV1* olderHud = reinterpret_cast<const RSHudV1*>(GetInterface(RS_STR(RS_HUD_INTERFACE), RS_HUD_VERSION));
	EXPECT_FALSE(RSModsSdk::Has(olderHud, &RSHudV1::set)) << "a field an older host lacks";
	g_host.hudStructSize = sizeof(RSHudV1);

	const RSHudV1* noHud = nullptr;
	EXPECT_FALSE(RSModsSdk::Has(noHud, &RSHudV1::set)) << "no table at all";
}

// 7. Without rsmods.mods the plugin can't load.
TEST(PluginSdk, StartFailsWithoutMods) {
	g_host.offerMods = false;
	EXPECT_FALSE(RSModsSdk::Start(&kHost, { &g_testMod })) << "Start fails without rsmods.mods";
	g_host.offerMods = true;
}

TEST(PluginSdk, StartFailsWithoutWhatAModNeeds) {
	NeedyMod offered(RS_HUD_INTERFACE);
	EXPECT_TRUE(RSModsSdk::Start(&kHost, { &offered }));

	g_host.log.clear();
	const std::size_t registered = g_host.registered.size();
	NeedyMod missing(RS_DRAW_INTERFACE);
	EXPECT_FALSE(RSModsSdk::Start(&kHost, { &g_testMod, &missing }));
	EXPECT_EQ(g_host.registered.size(), registered) << "none of its mods is registered";
	EXPECT_TRUE(LogContains("The plugin needs rsmods.draw"));
}

TEST(PluginSdk, AModWithSettingsNeedsThem) {
	g_host.offerSettings = false;
	g_host.log.clear();
	EXPECT_FALSE(RSModsSdk::Start(&kHost, { &g_testMod })) << "one that couldn't read its settings isn't left off in silence";
	EXPECT_TRUE(LogContains("The plugin needs rsmods.settings"));

	NeedyMod without(RS_HUD_INTERFACE);
	EXPECT_TRUE(RSModsSdk::Start(&kHost, { &without }));
	g_host.offerSettings = true;
}

TEST(PluginSdk, AnInterfaceNoModNeedsIsLoggedWhenItIsMissing) {
	g_host.log.clear();
	EXPECT_TRUE(RSModsSdk::Start(&kHost, { &g_testMod })) << "the plugin loads";
	EXPECT_TRUE(LogContains("This RSMods doesn't offer ") && LogContains("rsmods.draw"));
	EXPECT_FALSE(LogContains("rsmods.hud")) << "one it has isn't named";
	EXPECT_FALSE(LogContains("rsmods.imgui")) << "nor is ImGui, which can come later";
}

// 8. RSModsSdkMain.hpp's export registers what PluginMods lists, and refuses to load when it throws.
TEST(PluginSdk, ExportRegistersPluginMods) {
	EXPECT_EQ(RSModsPluginMain(&kHost), 1) << "the export accepts the host";
	EXPECT_TRUE(!g_host.registered.empty() && g_host.registered.back().id == "MainMod") << "and registers PluginMods";

	g_pluginModsThrows = true;
	EXPECT_EQ(RSModsPluginMain(&kHost), 0) << "PluginMods that throws refuses the host";
	g_pluginModsThrows = false;
}

// 9. State and Song copy rsmods.game's readings into C++ values, and are empty when there is nothing to read.
TEST(PluginSdk, StateAndSongCopyTheGameReadings) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);
	const auto state = ctx.State();
	EXPECT_TRUE(state && state->mode == RSModeSession && !state->paused && state->multiplayer) << "the state is read";
	const auto song = ctx.Song();
	const bool songRead = song && song->songKey == "MySong" && song->path == RSPathRhythm;
	EXPECT_TRUE(songRead && song->tuning[0] == -2 && song->tuning[5] == 1 && song->referenceHz == 440.0f) << "the song is read";
	EXPECT_EQ(ctx.Build(), RSBuildLearnAndPlayDec2024) << "the game build is read";

	g_host.inSong = false;
	EXPECT_FALSE(ctx.Song()) << "no song outside one";

	g_host.offerGame = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context olderCtx(FakeContext(), older, nullptr);
	EXPECT_TRUE(!olderCtx.State() && !olderCtx.Song()) << "a host without rsmods.game has neither";
	EXPECT_EQ(olderCtx.Build(), RSBuildUnknown) << "nor a build";
}

TEST(PluginSdk, HeardCopiesWhatAPlayerPlays) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);
	const auto heard = ctx.Heard();
	EXPECT_TRUE(heard && heard->note == 45 && heard->pick == 7 && heard->pickedAgo == 0.25f);
	EXPECT_FALSE(ctx.Heard(1)) << "nobody plays as player 2";

	g_host.detectionStructSize = offsetof(RSDetectionV1, heard);
	const RSModsSdk::Interfaces older = FetchInterfaces();
	EXPECT_FALSE(RSModsSdk::Context(FakeContext(), older, nullptr).Heard()) << "an older host can't say";
	g_host.detectionStructSize = sizeof(RSDetectionV1);
}

TEST(PluginSdk, PatchesReachTheHostWithTheirSites) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);

	const RSModsSdk::PatchGroup group{
		.name = "no-fade",
		.september2022 = {
			{ .address = 0x401000, .expected = "74 10", .replacement = { 0xEB, 0x10 } },
			{ .address = 0x402000, .expected = "68 @E25C50", .replacement = { 0x90, 0x90, 0x90, 0x90, 0x90 } },
		},
	};
	EXPECT_TRUE(ctx.ApplyPatch(group) && g_host.lastPatchName == "no-fade") << "the group reaches the host";
	EXPECT_EQ(g_host.lastPatch.structSize, sizeof(RSPatchGroup));
	EXPECT_EQ(g_host.lastPatch.learnAndPlayDec2024Count, 0u) << "a build left out has no sites";

	const std::vector<RSPatchSite>& sites = g_host.lastPatchSites;
	ASSERT_EQ(sites.size(), 2u);
	EXPECT_TRUE(sites[0].address == 0x401000 && View(sites[0].expected) == "74 10") << "a site as the plugin wrote it";
	EXPECT_TRUE(sites[0].replacementSize == 2 && sites[0].replacement == group.september2022[0].replacement.data())
		<< "pointing at the plugin's bytes";
	EXPECT_TRUE(View(sites[1].expected) == "68 @E25C50" && sites[1].replacementSize == 5) << "the host reads the address";

	EXPECT_TRUE(ctx.RevertPatch("no-fade") && g_host.lastRevertedPatch == "no-fade") << "and so does a revert";
}

TEST(PluginSdk, AHostWithoutPatchesRefusesThem) {
	g_host.offerPatch = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), older, nullptr);

	EXPECT_FALSE(ctx.ApplyPatch({ .name = "no-fade", .september2022 = { { 0x401000, "74", { 0xEB } } } }));
	EXPECT_FALSE(ctx.RevertPatch("no-fade"));
}

namespace {
	// AudioDevices.cpp's hook_changeSampleRate as a plugin would write it: the game compares the device's rate, and the
	// jump after the replaced instruction reads the zero flag.
	class SampleRate {
	public:
		RSHookNext Report(RSHookRegisters& registers) {
			constexpr std::uint32_t kZeroFlag = 0x40;
			registers.eax = rate;
			registers.eflags &= ~kZeroFlag;
			return RSHookSkip;
		}

		RSHookNext Throw(RSHookRegisters&) { throw std::runtime_error("no rate"); }
		RSHookNext Quiet(RSHookRegisters&) noexcept { return RSHookRun; }

		std::uint32_t rate = 96000;
	};

	class DerivedSampleRate final : public RSModsSdk::Mod, public SampleRate {
	public:
		std::string_view Id() const override { return "SampleRate"; }
	};
}

TEST(PluginSdk, HooksReachTheHostWithTheirFunctions) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);

	SampleRate mod;
	const RSModsSdk::HookGroup group{
		.name = "rate",
		.september2022 = {
			{ .address = 0xEC6508, .expected = "B8 80 BB 00 00", .run = RSModsSdk::Hook<&SampleRate::Report>(&mod) },
			{ .address = 0x401000, .expected = "55 8B EC 83 EC 08", .run = RSModsSdk::Hook<&SampleRate::Quiet>(&mod),
				.argumentBytes = 4, .exits = { 0x402000, 0x403000 } },
		},
	};
	EXPECT_TRUE(ctx.PlaceHooks(group) && g_host.lastHooksName == "rate") << "the group reaches the host";
	EXPECT_EQ(g_host.lastHooks.structSize, sizeof(RSHookGroup));
	EXPECT_EQ(g_host.lastHooks.learnAndPlayDec2024Count, 0u) << "a build left out has no sites";

	const std::vector<RSHookSite>& sites = g_host.lastHookSites;
	ASSERT_EQ(sites.size(), 2u);
	EXPECT_TRUE(sites[0].address == 0xEC6508 && View(sites[0].expected) == "B8 80 BB 00 00" && sites[0].exitCount == 0);
	EXPECT_TRUE(sites[1].argumentBytes == 4 && sites[1].exitCount == 2);
	EXPECT_EQ(sites[1].exits, group.september2022[1].exits.data()) << "pointing at the plugin's exits";

	RSHookRegisters registers{ sizeof(registers), 48000, 0, 0, 0, 0, 0, 0, 0x246, 0, 0, nullptr };
	EXPECT_EQ(sites[0].callback(sites[0].user, &registers), RSHookSkip) << "the host's call reaches the member function";
	EXPECT_TRUE(registers.eax == 96000 && registers.eflags == 0x206);

	EXPECT_TRUE(ctx.RemoveHooks("rate") && g_host.lastRemovedHooks == "rate") << "and so does a removal";
}

TEST(PluginSdk, AHookFunctionThatThrowsFails) {
	SampleRate mod;
	const RSModsSdk::HookFunction function = RSModsSdk::Hook<&SampleRate::Throw>(&mod);
	RSHookRegisters registers{};
	EXPECT_EQ(function.callback(function.user, &registers), RSHookFailed);
}

// The function's class isn't the first base, so the pointer the host keeps isn't the mod's own address.
TEST(PluginSdk, AHookFunctionOfABaseGetsItsObject) {
	DerivedSampleRate mod;
	mod.rate = 44100;
	const RSModsSdk::HookFunction function = RSModsSdk::Hook<&DerivedSampleRate::Report>(&mod);
	RSHookRegisters registers{};
	function.callback(function.user, &registers);
	EXPECT_EQ(registers.eax, 44100u);
}

TEST(PluginSdk, AHostWithoutHooksRefusesThem) {
	g_host.offerHooks = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), older, nullptr);

	EXPECT_FALSE(ctx.PlaceHooks({ .name = "rate" }));
	EXPECT_FALSE(ctx.RemoveHooks("rate"));
}

// A line's level and a save reach the host with the mod's handle, and an older host without them is coped with.
TEST(PluginSdk, ANoteListenerGetsNotesAndItsThrowStopsAtTheBoundary) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);
	int chord = 0;
	const bool added = ctx.OnNoteJudged([&chord](RSModsSdk::Context&, const RSNoteJudged& note) {
		chord = note.chord;
		if (!note.hit)
			throw std::runtime_error("missed");
	});
	ASSERT_TRUE(added);

	RSNoteJudged note{};
	note.structSize = sizeof(note);
	note.hit = 1;
	note.chord = 21;
	EXPECT_EQ(g_host.noteListener(g_host.noteListenerUser, FakeContext(), &note), RSOk);
	EXPECT_EQ(chord, 21);

	note.hit = 0;
	EXPECT_EQ(g_host.noteListener(g_host.noteListenerUser, FakeContext(), &note), RSErr);
	EXPECT_TRUE(LogContains("missed")) << "the reason is logged";

	g_host.offerNotes = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context olderCtx(FakeContext(), older, nullptr);
	EXPECT_FALSE(olderCtx.OnNoteJudged([](RSModsSdk::Context&, const RSNoteJudged&) {})) << "a host without rsmods.notes";
	g_host.offerNotes = true;
}

TEST(PluginSdk, LevelsAndSavesNeedAHostThatHasThem) {
	const auto mod = reinterpret_cast<RSMod>(static_cast<std::uintptr_t>(7));
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, mod);

	ctx.Log("plain");
	EXPECT_EQ(g_host.logLevels.back(), RSLogInfo) << "a line without a level is information";
	ctx.Log("careful", RSLogWarning);
	EXPECT_TRUE(g_host.logLevels.back() == RSLogWarning && g_host.log.back() == "careful");

	const RSModsSdk::SettingSaver saver = ctx.Saver();
	EXPECT_TRUE(saver.Save("Tuning", "Eb") && g_host.lastSaved == "7 Tuning=Eb");
	g_host.saveResult = RSErr;
	EXPECT_FALSE(saver.Save("Tuning", "Eb")) << "a refused save says so";
	g_host.saveResult = RSOk;
	EXPECT_FALSE(RSModsSdk::SettingSaver().Save("Tuning", "Eb")) << "one that was never set can't save";

	g_host.modsStructSize = offsetof(RSModsV1, logAt);
	g_host.settingsStructSize = offsetof(RSSettingsV1, save);
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context olderCtx(FakeContext(), older, mod);
	const std::size_t levels = g_host.logLevels.size();
	olderCtx.Log("still there", RSLogError);
	EXPECT_TRUE(g_host.log.back() == "still there" && g_host.logLevels.size() == levels) << "an older host still logs the line";
	g_host.lastSaved.clear();
	EXPECT_TRUE(!olderCtx.Saver().Save("Tuning", "Eb") && g_host.lastSaved.empty()) << "and can't save";

	g_host.modsStructSize = sizeof(RSModsV1);
	g_host.settingsStructSize = sizeof(RSSettingsV1);
	FetchInterfaces();
}

// The reader outlives the hook it came from, and a failed call leaves no value.
TEST(PluginSdk, AMemoryReaderReturnsWhatTheHostReads) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::MemoryReader memory = RSModsSdk::Context(FakeContext(), interfaces, nullptr).Memory();

	EXPECT_EQ(memory.Locate(0x401000, 0x1000), 0x401000u);
	EXPECT_FALSE(memory.Locate(0, 0x1000));
	EXPECT_EQ(memory.Follow(0x401000, { 0x10, 0x50 }), kReadable);
	EXPECT_EQ(g_host.lastOffsets, (std::vector<std::uint32_t>{ 0x10, 0x50 })) << "the host gets the offsets in order";
	EXPECT_FALSE(memory.Follow(0, { 0x10 }));
	EXPECT_EQ(memory.Read<float>(kReadable), 12.5f);
	EXPECT_FALSE(memory.Read<float>(kReadable + 4));

	g_host.offerMemory = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::MemoryReader missing = RSModsSdk::Context(FakeContext(), older, nullptr).Memory();
	EXPECT_TRUE(!missing.Locate(0x401000, 0x1000) && !missing.Follow(0x401000, { 0x10 }) && !missing.Read<float>(kReadable))
		<< "an older host reads nothing";
	g_host.offerMemory = true;
}

TEST(PluginSdk, FeaturesAreHeldThroughTheHost) {
	const RSModsSdk::Interfaces interfaces = FetchInterfaces();
	const RSModsSdk::Context ctx(FakeContext(), interfaces, nullptr);
	EXPECT_TRUE(ctx.HoldFeature("AllowLooping", false) && g_host.lastFeature == "AllowLooping=off");
	EXPECT_TRUE(ctx.HoldFeature("AllowLooping", true) && g_host.lastFeature == "AllowLooping=on");
	EXPECT_TRUE(ctx.ReleaseFeature("AllowLooping") && g_host.lastFeature == "AllowLooping released");

	g_host.offerFeatures = false;
	const RSModsSdk::Interfaces older = FetchInterfaces();
	const RSModsSdk::Context olderCtx(FakeContext(), older, nullptr);
	EXPECT_TRUE(!olderCtx.HoldFeature("AllowLooping", false) && !olderCtx.ReleaseFeature("AllowLooping"));
	g_host.offerFeatures = true;
}
