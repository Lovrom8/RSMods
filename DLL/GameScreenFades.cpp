#include "stdafx.h"
#include "GameScreenFades.hpp"

#include "Framework/RenderThreadLog.hpp"
#include "Framework/ScreenFades.hpp"

#include <algorithm>

using Framework::ScreenEffect;
using Framework::ScreenFade;

namespace {
	using SaturationFadeFn = void(__cdecl*)(float amount, float in, float hold, float out);
	using ColorFadeFn = void(__cdecl*)(float red, float green, float blue, float in, float hold, float out);

	// Set on MainThread before the first fade is accepted, then only read.
	SaturationFadeFn saturationFade = nullptr;
	ColorFadeFn colorFade = nullptr;
	std::atomic<bool> available = false;

	// The part of the picture's processing that can take its colours away or tint it. The game's own fades don't use it.
	class ColorFilter {
	public:
		virtual void Destroy() = 0;
		virtual void SetEnabled(bool enabled) = 0;
		virtual bool IsEnabled() = 0;

		// Whether the game could load its shaders.
		bool IsReady() const {
			return At<bool>(0x15);
		}

		// What the filter changes: each effect has shaders of its own, and so do both together.
		void Show(bool changesSaturation, bool changesColor) {
			constexpr int kColor = 0x1;
			constexpr int kSaturation = 0x100;
			At<int>(0x30) = (changesColor ? kColor : 0) | (changesSaturation ? kSaturation : 0);
		}

		void SetSaturation(float saturation) {
			At<float>(0x34) = saturation;
			// The picture's brightness is multiplied by this.
			At<float>(0x38) = 1.0f;
		}

		// The filter adds its colour to the picture, while 1 is a fade's usual colour.
		void SetColor(const float* color) {
			float* const added = &At<float>(0x3C);
			std::transform(color, color + 3, added, [](float part) { return part - 1.0f; });
			added[3] = 1.0f;
		}

	private:
		template <typename T>
		T& At(uintptr_t offset) const {
			return *reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(this) + offset);
		}
	};

	// The game's side of its fades. Both times count down to 0 or less.
	struct PostEffects {
		char* memory = nullptr;

		ColorFilter* Filter() const {
			return *reinterpret_cast<ColorFilter**>(memory + 0x238);
		}

		const float* Saturation() const {
			return *reinterpret_cast<float**>(memory + 0xCC);
		}

		const float* Color() const {
			return *reinterpret_cast<float**>(memory + 0xF0);
		}

		bool IsSaturationFading() const {
			return *reinterpret_cast<float*>(memory + 0xD0) > 0.0f;
		}

		bool IsColorFading() const {
			return *reinterpret_cast<float*>(memory + 0xF4) > 0.0f;
		}
	};

	// Asked for the way the game's own fades do.
	PostEffects Effects() {
		constexpr std::uint32_t kPostEffectsService = 0x01009816;
		constexpr int kServiceSlot = 15;
		constexpr int kAsServiceSlot = 5;
		using ServiceFn = void*(__thiscall*)(void* services, std::uint32_t service);
		using AsServiceFn = bool(__thiscall*)(void* object, std::uint32_t service, char** found);

		// The saturation fade starts by loading the game's services: mov eax, [address].
		constexpr uintptr_t kGameOperand = 5;
		void** const game = **reinterpret_cast<void****>(reinterpret_cast<uintptr_t>(saturationFade) + kGameOperand);
		void* const services = game ? game[1] : nullptr;
		if (!services)
			return {};

		void* const object = reinterpret_cast<ServiceFn>((*static_cast<void***>(services))[kServiceSlot])(services, kPostEffectsService);
		if (!object)
			return {};

		char* service = nullptr;
		const auto asService = reinterpret_cast<AsServiceFn>((*static_cast<void***>(object))[kAsServiceSlot]);
		if (!asService(object, kPostEffectsService, &service) || !service)
			return {};

		return { *reinterpret_cast<char**>(service + 0x10) };
	}

	// The frame thread's own: whether a fade of ours may still be running.
	bool showing = false;

	// The game counts the fades, and the filter shows how far they are.
	void ShowFades() {
		const PostEffects effects = Effects();
		ColorFilter* const filter = effects.memory ? effects.Filter() : nullptr;
		if (!filter || !effects.Saturation() || !effects.Color()) {
			showing = false;
			return;
		}

		const bool saturationFading = effects.IsSaturationFading();
		const bool colorFading = effects.IsColorFading();
		showing = saturationFading || colorFading;

		filter->SetSaturation(*effects.Saturation());
		filter->SetColor(effects.Color());
		filter->Show(saturationFading, colorFading);
		filter->SetEnabled(showing);
	}

	bool HasFilter() {
		const PostEffects effects = Effects();
		const ColorFilter* const filter = effects.memory ? effects.Filter() : nullptr;
		return filter && filter->IsReady();
	}

	// These two hold no objects of their own, as __try requires.
	bool TryShow() {
		__try {
			ShowFades();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TryStart(const ScreenFade& fade, bool& started) {
		__try {
			started = HasFilter();
			if (!started)
				return true;

			if (fade.effect == ScreenEffect::Saturation)
				saturationFade(fade.amount[0], fade.in, fade.hold, fade.out);
			else
				colorFade(fade.amount[0], fade.amount[1], fade.amount[2], fade.in, fade.hold, fade.out);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	class LiveScreen final : public Framework::GameScreen {
	public:
		void Start(const ScreenFade& fade) override {
			if (!available)
				return;

			bool started = false;
			Survived(TryStart(fade, started), "starting a fade");
			showing = showing || started;
			if (available && !started)
				Framework::RenderLog().Write("SCREEN FADES", "The game has no colour filter ready, so the fade can't show");
		}

		void Update() {
			if (available && showing)
				Survived(TryShow(), "showing a fade");
		}

	private:
		// After a crash nothing here touches the picture again.
		void Survived(bool returned, const char* what) {
			if (returned)
				return;

			available = false;
			Framework::RenderLog().Write("SCREEN FADES", "The game crashed while %s; there won't be any more fades", what);
		}
	};

	bool Prepare() {
		const uintptr_t saturation = GameVersion::CheckedSite("SCREEN FADES", "saturation fade",
			SeptSites::kSaturationFade, LnpSites::kSaturationFade);
		const uintptr_t color = GameVersion::CheckedSite("SCREEN FADES", "color fade",
			SeptSites::kColorFade, LnpSites::kColorFade);

		saturationFade = reinterpret_cast<SaturationFadeFn>(saturation);
		colorFade = reinterpret_cast<ColorFadeFn>(color);
		available = saturation != 0 && color != 0;
		return available;
	}
}

bool GameScreenFades::Available() {
	static const bool prepared = Prepare();
	return prepared && available;
}

void GameScreenFades::OnFrame() {
	static LiveScreen screen;
	Framework::Screen().Apply(screen);
	screen.Update();
}
