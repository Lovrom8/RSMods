#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "GamePhase.hpp"
#include "CommandRouter.hpp"
#include "HudRegistry.hpp"
#include "MenuRegistry.hpp"
#include "DrawRegistry.hpp"
#include "AudioInput.hpp"

namespace Settings {
	// Opaque declarations keep this header free of the settings store; only ModContext.cpp pulls it in. 
	// Scoped enums default to an int underlying type, so these stay ABI-compatible with the definitions in SettingsStore.hpp.
	enum class When;
	enum class StringColorMode;
	enum class NoteColorMode;
}

namespace Framework {
	class IMod;

	struct CommandBinder {
		CommandRouter& router;
		const IMod* mod;

		bool BindSetting(std::string keySetting, KeyEdge edge, Availability availability,
			KeyAction action, KeyPredicate predicate = {}, std::string logMessage = {}) const {
			return router.BindSetting(mod, std::move(keySetting), edge, availability, std::move(action),
				std::move(predicate), std::move(logMessage));
		}

		bool BindKey(std::string name, std::uint32_t virtualKey, KeyEdge edge,
			Availability availability, KeyAction action,
			KeyPredicate predicate = {}, std::string logMessage = {}) const {
			return router.BindKey(mod, std::move(name), virtualKey, edge, availability,
				std::move(action), std::move(predicate), std::move(logMessage));
		}
	};

	struct HudBinder {
		HudRegistry& hud;
		const IMod* mod;

		// Publish (or update) an on-screen text element keyed by `id` within this mod. Call it every
		// tick with the current snapshot; publish `{ .visible = false }` to hide it. The element is torn
		// down automatically when the mod deactivates or faults. `placement` brace-inits from a bare
		// anchor (order 0) for single-occupant elements: Set("id", { HudAnchor::TopLeft }, snapshot).
		void Set(std::string id, HudPlacement placement, HudText snapshot) const {
			hud.Set(mod, std::move(id), placement, std::move(snapshot));
		}
	};

	struct MenuBinder {
		MenuRegistry& registry;
		const IMod* mod;

		// playerFacing applies to standalone windows: shown in release builds too, not only as a debug tool.
		void Register(std::string id, std::string title, int order, MenuDrawFn drawFn,
			Availability availability = Availability::Active, bool standaloneWindow = false,
			bool playerFacing = false) const {
			registry.Register(mod, std::move(id), std::move(title), order,
				std::move(drawFn), availability, standaloneWindow, playerFacing);
		}

		// Draws in game every frame while the mod is Active, menu open or not (MenuRegistry::RegisterOverlay).
		void RegisterOverlay(std::string id, int order, MenuDrawFn drawFn) const {
			registry.RegisterOverlay(mod, std::move(id), order, std::move(drawFn));
		}

		// Adds fonts to the ImGui atlas before the next frame, once for the game's lifetime (MenuRegistry::RegisterFonts).
		void RegisterFonts(FontLoadFn fn) const {
			registry.RegisterFonts(mod, std::move(fn));
		}
	};

	struct DrawBinder {
		DrawRegistry& draw;
		const IMod* mod;

		void Register(std::string id, int priority, DrawPath path, DrawInterceptor fn) const {
			draw.Register(mod, std::move(id), priority, path, std::move(fn));
		}

		// Register regen + release together; preferred for mods that own D3D textures.
		void RegisterTextureLifecycle(TextureRegenCallback regenFn, TextureReleaseCallback releaseFn) const {
			draw.RegisterTextureLifecycle(mod, std::move(regenFn), std::move(releaseFn));
		}

		// Register regen-only (no deferred release); use when no D3D textures are owned.
		void RegisterTextureRegen(TextureRegenCallback fn) const {
			draw.RegisterTextureRegen(mod, std::move(fn));
		}

		// Queue a deferred release for this mod's textures. Safe to call from OnDisabled.
		// Actual release runs at the next RunPendingReleases call (EndScene).
		void RequestTextureRelease() const {
			draw.RequestTextureRelease(mod);
		}

		// Cancel a pending deferred release (e.g. if re-enabled before EndScene).
		void CancelTextureRelease() const {
			draw.CancelTextureRelease(mod);
		}

		// Once per frame on the render thread while this mod is enabled, before the HUD is laid out.
		void RegisterFrame(FrameCallback fn) const {
			draw.RegisterFrame(mod, std::move(fn));
		}

		// Just before every device Reset, enabled or not: release D3DPOOL_DEFAULT resources (call OnLostDevice on an
		// ID3DXFont), or Reset fails. Recreate them in the RegisterDeviceReset callback.
		void RegisterBeforeReset(DeviceResetCallback fn) const {
			draw.RegisterBeforeReset(mod, std::move(fn));
		}

		// After every successful device Reset, enabled or not: drop caches keyed by D3D object pointers.
		void RegisterDeviceReset(DeviceResetCallback fn) const {
			draw.RegisterDeviceReset(mod, std::move(fn));
		}

		// Device-state events (DeviceEvents.hpp), render thread. One handler per mod per event.
		void OnTextureBound(std::function<void(DeviceEvent::TextureBound&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().textureBound.Register(mod, when, std::move(fn));
		}
		void OnRenderTargetBound(std::function<void(DeviceEvent::RenderTargetBound&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().renderTargetBound.Register(mod, when, std::move(fn));
		}
		void OnVertexShaderBinding(std::function<void(DeviceEvent::VertexShaderBinding&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().vertexShaderBinding.Register(mod, when, std::move(fn));
		}
		void OnVertexShaderBound(std::function<void(DeviceEvent::VertexShaderBound&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().vertexShaderBound.Register(mod, when, std::move(fn));
		}
		void OnPixelShaderBound(std::function<void(DeviceEvent::PixelShaderBound&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().pixelShaderBound.Register(mod, when, std::move(fn));
		}
		void OnVertexShaderConstants(std::function<void(DeviceEvent::VertexShaderConstants&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().vertexShaderConstants.Register(mod, when, std::move(fn));
		}
		void OnStretchRect(std::function<void(DeviceEvent::StretchRect&)> fn, Observe when = Observe::WhileEnabled) const {
			draw.Device().stretchRect.Register(mod, when, std::move(fn));
		}
	};

	struct AudioBinder {
		AudioInputChain& audio;
		const IMod* mod;

		// From OnInitialize. Runs `processor` on the guitar input before pitch detection, once a mod hooking the audio
		// driver starts the tap. `processor` must outlive the mod's registration (make it a member). False when the tap
		// started without it, so it won't run.
		bool AddInputProcessor(IInputProcessor& processor, int order = 0) const {
			return audio.Add(mod, processor, order);
		}

		[[nodiscard]] bool InputTapLive() const { return audio.TapLive(); }
		[[nodiscard]] bool InputTapLive(std::uint32_t input) const { return audio.TapLive(input); }
	};

	// Internal per-hook context
	struct ModContext {
		GamePhase phase = GamePhase::Loading;
		const IMod* currentMod = nullptr; // Set by the registry before each hook call.
		bool fastTickRequested = false; // Raised by a mod that needs a tighter tick this pass; the registry resets and consumes it.

		// Ask the MainThread loop to shorten its next maintenance interval. Call it every pass the need
		// persists (e.g. while watching a loop end for a seek-back); it self-clears when no mod requests it.
		void RequestFastTick() { fastTickRequested = true; }

		CommandBinder Commands() const { return { Framework::Commands(), currentMod }; }
		HudBinder Hud() const { return { Framework::Hud(), currentMod }; }
		MenuBinder Menu() const { return { Framework::Menus(), currentMod }; }
		DrawBinder Draw() const { return { Framework::Draw(), currentMod }; }
		AudioBinder Audio() const { return { Framework::AudioInput(), currentMod }; }

		// Defined in ModContext.cpp so this header stays free of the settings store.
		bool IsOn(std::string_view key) const;
		bool IsOff(std::string_view key) const;
		std::string Value(std::string_view key) const;
		int  Int(std::string_view key) const;

		Settings::When When(std::string_view key) const;
		Settings::StringColorMode ColorMode() const;
		Settings::NoteColorMode NoteColorMode() const;
	};
}
