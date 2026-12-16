#pragma once

// The C++ SDK for RSMods plugins, header-only. A plugin's mods derive from RSModsSdk::Mod, declare their settings
// with the framework's own builders, and start from the plugin's one export:
//
//     RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
//         static DropPedalMod dropPedal;
//         return RSModsSdk::Start(host, { &dropPedal }) ? 1 : 0;
//     }
//
// Only C types cross into the host. An exception stops at the hook it was thrown from and becomes RSErr, which
// faults that mod, as a throw does for an in-tree mod.

#include <cstdint>
#include <deque>
#include <exception>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "RSModsPlugin.h"
#include "RSModsMods.h"
#include "RSModsSettings.h"
#include "RSModsCommands.h"
#include "RSModsHud.h"
#include "RSModsAudio.h"
#include "RSModsImGui.h"
#include "../../Framework/SettingJson.hpp"

// True when the host's interface table has `field`, i.e. the host was built with a header at least as new.
#define RS_HAS(table, field) RS_HAS_FIELD(std::remove_cvref_t<decltype(*(table))>, table, field)

namespace RSModsSdk {
	using Framework::SettingDef;
	using Framework::SettingDefs;

	// Borrowed for one call, like every string the host receives.
	inline RSStr Str(std::string_view text) {
		return RSStr{ text.data(), static_cast<std::uint32_t>(text.size()) };
	}

	// The host's interfaces. One the host doesn't offer is null.
	struct Interfaces {
		const RSModsV1* mods = nullptr;
		const RSSettingsV1* settings = nullptr;
		const RSCommandsV1* commands = nullptr;
		const RSHudV1* hud = nullptr;
		const RSAudioV1* audio = nullptr;
		const RSImGuiV1* imgui = nullptr;
	};

	// What a hook gets. Valid only during the hook: the host's context dies when it returns.
	class Context {
	public:
		Context(RSCtx ctx, const Interfaces& host, RSMod mod)
			: ctx_(ctx), host_(host), mod_(mod) {}

		[[nodiscard]] bool IsOn(std::string_view key) const {
			return host_.settings && host_.settings->isOn(ctx_, Str(key)) != 0;
		}

		[[nodiscard]] int Int(std::string_view key) const {
			return host_.settings ? host_.settings->getInt(ctx_, Str(key)) : 0;
		}

		[[nodiscard]] std::string Value(std::string_view key) const {
			if (!host_.settings)
				return {};

			std::string value(64, '\0');
			std::uint32_t length = host_.settings->getString(ctx_, Str(key), value.data(), static_cast<std::uint32_t>(value.size()));
			if (length > value.size()) {
				value.resize(length);
				length = host_.settings->getString(ctx_, Str(key), value.data(), length);
			}

			value.resize(length < value.size() ? length : value.size());
			return value;
		}

		[[nodiscard]] RSGamePhase Phase() const {
			return host_.mods->phase(ctx_);
		}

		void RequestFastTick() const {
			host_.mods->requestFastTick(ctx_);
		}

		void Log(std::string_view message) const {
			host_.mods->log(mod_, Str(message));
		}

		// For the interfaces the SDK doesn't wrap: pass Raw() as their RSCtx.
		[[nodiscard]] RSCtx Raw() const { return ctx_; }
		[[nodiscard]] const Interfaces& Host() const { return host_; }

	private:
		RSCtx ctx_;
		const Interfaces& host_;
		RSMod mod_;
	};

	// A mod in a plugin. Mirrors Framework::IMod, and the host calls its hooks under the same rules, on MainThread.
	class Mod {
	public:
		virtual ~Mod() = default;

		virtual std::string_view Id() const = 0;
		virtual SettingDefs Settings() const { return {}; }
		virtual std::vector<std::string_view> ClaimsExclusive() const { return {}; }
		virtual int Priority() const { return 0; }

		// Cheap and side-effect free.
		virtual bool IsEnabled(const Context&) const { return true; }

		virtual void OnInitialize(Context&) {}
		virtual void OnShutdown(Context&) {}
		virtual void OnSettingsChanged(Context&) {}
		virtual void OnEnabled(Context&) {}
		virtual void OnDisabled(Context&) {}
		virtual void OnTick(Context&) {}
		virtual void OnMenuTick(Context&) {}
		virtual void OnSongEnter(Context&) {}
		virtual void OnSongTick(Context&) {}
		virtual void OnSongExit(Context&) {}
	};

	// A mod's settings as the host reads them: a JSON array of declarations.
	inline std::string SettingsJson(const SettingDefs& settings) {
		nlohmann::ordered_json declarations = nlohmann::ordered_json::array();
		for (const SettingDef& setting : settings)
			declarations.push_back(Framework::DeclarationJson(setting));

		return declarations.dump();
	}

	namespace Detail {
		// What each hook gets back as `self`.
		struct Registration {
			Mod* mod = nullptr;
			const Interfaces* host = nullptr;
			RSMod handle = nullptr;
		};

		// Never destroyed: the host keeps calling hooks with these until the process exits, and a plugin is never
		// unloaded. A deque keeps every element where it is as more are added.
		inline std::deque<Registration>& Registrations() {
			static auto& registrations = *new std::deque<Registration>();
			return registrations;
		}

		// Inside a catch block, so it must not throw itself.
		inline void LogException(const Interfaces& host, RSMod mod, std::string_view where, const char* what) noexcept {
			try {
				const std::string message = std::string(where) + " threw: " + what;
				host.mods->log(mod, Str(message));
			}
			catch (...) {
			}
		}

		template <void (Mod::*Hook)(Context&)>
		RSResult RSCALL CallHook(void* self, RSCtx ctx) {
			const Registration& registration = *static_cast<Registration*>(self);
			Context context(ctx, *registration.host, registration.handle);

			try {
				(registration.mod->*Hook)(context);
				return RSOk;
			}
			catch (const std::exception& e) {
				LogException(*registration.host, registration.handle, "A hook", e.what());
				return RSErr;
			}
			catch (...) {
				LogException(*registration.host, registration.handle, "A hook", "an unknown exception");
				return RSErr;
			}
		}

		// -1 for a throw, which faults the mod as it does an in-tree one.
		inline int32_t RSCALL CallIsEnabled(void* self, RSCtx ctx) {
			const Registration& registration = *static_cast<Registration*>(self);
			const Context context(ctx, *registration.host, registration.handle);

			try {
				return registration.mod->IsEnabled(context) ? 1 : 0;
			}
			catch (const std::exception& e) {
				LogException(*registration.host, registration.handle, "IsEnabled", e.what());
				return -1;
			}
			catch (...) {
				LogException(*registration.host, registration.handle, "IsEnabled", "an unknown exception");
				return -1;
			}
		}

		template <typename Table>
		const Table* Fetch(const RSHost& host, std::string_view name, std::uint32_t version) {
			return reinterpret_cast<const Table*>(host.getInterface(Str(name), version));
		}

		inline Interfaces FetchInterfaces(const RSHost& host) {
			Interfaces interfaces;
			interfaces.mods = Fetch<RSModsV1>(host, RS_MODS_INTERFACE, RS_MODS_VERSION);
			interfaces.settings = Fetch<RSSettingsV1>(host, RS_SETTINGS_INTERFACE, RS_SETTINGS_VERSION);
			interfaces.commands = Fetch<RSCommandsV1>(host, RS_COMMANDS_INTERFACE, RS_COMMANDS_VERSION);
			interfaces.hud = Fetch<RSHudV1>(host, RS_HUD_INTERFACE, RS_HUD_VERSION);
			interfaces.audio = Fetch<RSAudioV1>(host, RS_AUDIO_INTERFACE, RS_AUDIO_VERSION);
			interfaces.imgui = Fetch<RSImGuiV1>(host, RS_IMGUI_INTERFACE, RS_IMGUI_VERSION);
			return interfaces;
		}

		inline RSModDesc Describe(Registration& registration, const std::string& id, const std::string& settingsJson,
			const std::vector<RSStr>& claims) {
			RSModDesc desc{};
			desc.structSize = sizeof(desc);
			desc.id = Str(id);
			desc.priority = registration.mod->Priority();
			desc.claims = claims.data();
			desc.claimCount = static_cast<std::uint32_t>(claims.size());
			desc.settingsJson = Str(settingsJson);

			desc.isEnabled = &CallIsEnabled;
			desc.onInitialize = &CallHook<&Mod::OnInitialize>;
			desc.onShutdown = &CallHook<&Mod::OnShutdown>;
			desc.onSettingsChanged = &CallHook<&Mod::OnSettingsChanged>;
			desc.onEnabled = &CallHook<&Mod::OnEnabled>;
			desc.onDisabled = &CallHook<&Mod::OnDisabled>;
			desc.onTick = &CallHook<&Mod::OnTick>;
			desc.onMenuTick = &CallHook<&Mod::OnMenuTick>;
			desc.onSongEnter = &CallHook<&Mod::OnSongEnter>;
			desc.onSongTick = &CallHook<&Mod::OnSongTick>;
			desc.onSongExit = &CallHook<&Mod::OnSongExit>;
			return desc;
		}

		// The host copies the description, so the strings only need to live through registerMod.
		inline RSMod Register(const Interfaces& host, Mod& mod) {
			Registration& registration = Registrations().emplace_back(Registration{ &mod, &host, nullptr });

			const std::string id(mod.Id());
			const std::string settingsJson = SettingsJson(mod.Settings());
			std::vector<RSStr> claims;
			for (std::string_view claim : mod.ClaimsExclusive())
				claims.push_back(Str(claim));

			const RSModDesc desc = Describe(registration, id, settingsJson, claims);
			registration.handle = host.mods->registerMod(&desc, &registration);
			return registration.handle;
		}
	}

	// Fetches the host's interfaces and registers `mods`, which must live as long as the game. A mod the host refuses
	// is logged and the others still load. False only when the host doesn't offer rsmods.mods v1, in which case
	// RSModsPluginMain should return 0.
	inline bool Start(const RSHost* host, std::initializer_list<Mod*> mods) {
		static Interfaces interfaces;
		interfaces = Detail::FetchInterfaces(*host);
		if (!interfaces.mods)
			return false;

		for (Mod* mod : mods) {
			try {
				Detail::Register(interfaces, *mod);
			}
			catch (const std::exception& e) {
				Detail::LogException(interfaces, nullptr, "Registering a mod", e.what());
			}
			catch (...) {
				Detail::LogException(interfaces, nullptr, "Registering a mod", "an unknown exception");
			}
		}

		return true;
	}
}
