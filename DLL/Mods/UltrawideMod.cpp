#include "../stdafx.h"
#include "UltrawideMod.hpp"
#include "UltrawideRRDim.hpp"
#include "UltrawideShaders.hpp"
#include "UltrawideFullStage.hpp"
#include "UltrawideState.hpp"

#include <atomic>
#include <bit>

using Framework::ModContext;
using Framework::Observe;
namespace DeviceEvent = Framework::DeviceEvent;

namespace {
	// Makes the game build its camera frustums at the display aspect instead of the 16:9 it
	// assumes.
	constexpr BYTE aspectLoadSignature[] = {
		0xD9, 0x44, 0x24, 0x1C,
		0xDD, 0x05, 0x00, 0x00, 0x00, 0x00,
		0xD8, 0xC9,
		0xD9, 0x5C, 0x24, 0x1C
	};
	constexpr char aspectLoadMask[] = "xxxxxx????xxxxxx";
	constexpr size_t aspectLoadOperandOffset = 6;
	constexpr double sixteenByNine = 16.0 / 9.0;

	// The aspect the game's load instruction reads: the patched operand points straight at this
	// 8-byte slot (fld qword ptr), so it is an aligned atomic integer holding the double's bits.
	// The render thread writes it and the game thread reads it, and an aligned 8-byte access
	// cannot tear. Starts as the stock constant and is only ever pointed at once it has a value.
	alignas(8) std::atomic<uint64_t> displayAspectBits{ std::bit_cast<uint64_t>(sixteenByNine) };

	// The game's own constant, read when the site is located; what "off" publishes.
	std::atomic<double> stockAspectValue{ sixteenByNine };

	void PublishAspect(double aspect) {
		displayAspectBits.store(std::bit_cast<uint64_t>(aspect), std::memory_order_relaxed);
	}

	// Back to stock: no draw confinement, stock camera, HUD over the whole display.
	void PublishInactive() {
		UltrawideState::active.store(false);
		PublishAspect(stockAspectValue.load(std::memory_order_relaxed));
		Framework::Hud().SetLayoutAspect(0.0f);
	}

	uintptr_t FindUniqueAspectLoad() {
		const uint32_t start = MemUtil::GetTextSectionAddress();
		const size_t length = MemUtil::GetTextSectionLength();
		constexpr size_t patternLength = sizeof(aspectLoadSignature);
		if (!start || length < patternLength)
			return 0;

		uintptr_t match = 0;
		const auto* text = reinterpret_cast<const BYTE*>(start);
		for (size_t offset = 0; offset <= length - patternLength; ++offset) {
			if (!MemUtil::bCompare(text + offset, aspectLoadSignature, aspectLoadMask))
				continue;
			if (match)
				return 0;
			match = static_cast<uintptr_t>(start) + offset;
		}
		return match;
	}

	// Once per frame, so the per-draw and per-bind paths never touch Settings or query the swap chain.
	void UpdateState(IDirect3DDevice9* device) {
		using namespace UltrawideState;

		// Only widen. A narrower-than-16:9 display gives a scale above 1.0, which would push the
		// camera frustum and the remapped viewport outside the backbuffer, so the mod stays inert.
		const bool isActive = backBufferValid && AspectRatio::IsWiderThanReference(clipXScale);

		active.store(isActive, std::memory_order_relaxed);

		// Once per frame: the query compares strings, and the draw path reads the
		// result per draw.
		inGuitarcade.store(GameState::Menus::IsInGuitarcadeGame(), std::memory_order_relaxed);
		inVideoPlayer.store(GameState::currentMenu == "VideoPlayer", std::memory_order_relaxed);
		// Full-stage bitmaps: the title backdrop is widened on the title screens (the "connecting"
		// SelectionListDialog included, the loft is not up yet there) and dropped under the
		// sign-in dialogs.
		UltrawideFullStage::onTitle.store(GameState::currentMenu.empty() || GameState::currentMenu == "pre_enter_prompt"
			|| GameState::currentMenu == "TitleScreen" || GameState::currentMenu == "SelectionListDialog", std::memory_order_relaxed);

		// Publish the backbuffer aspect only while the correction applies. Otherwise the game must
		// keep building its stock 16:9 frustum: the viewport and HUD paths are inert on a display
		// the gate rejected, and a camera that follows the display alone would drift from them.
		PublishAspect(isActive && backBufferHeight
			? static_cast<double>(backBufferWidth) / backBufferHeight
			: stockAspectValue.load(std::memory_order_relaxed));

		if (backBufferValid || !device)
			return;

		IDirect3DSwapChain9* swapChain = nullptr;
		if (FAILED(device->GetSwapChain(0, &swapChain)) || !swapChain)
			return;

		D3DPRESENT_PARAMETERS presentParameters{};
		if (SUCCEEDED(swapChain->GetPresentParameters(&presentParameters))
			&& presentParameters.BackBufferWidth && presentParameters.BackBufferHeight) {

			clipXScale = AspectRatio::ClipXScale(presentParameters.BackBufferWidth, presentParameters.BackBufferHeight);
			backBufferWidth = presentParameters.BackBufferWidth;
			backBufferHeight = presentParameters.BackBufferHeight;
			backBufferValid = true;

			// Stage verdicts compare a target's size against the backbuffer aspect, so any cached
			// before this point was known was decided on the wrong comparison.
			UltrawideShaders::TextureStages::Invalidate();
		}

		swapChain->Release();
	}

	// Tracks whether the scene target is bound, so the correction can confine itself to draws that
	// actually reach the screen.
	void OnRenderTargetBound(const DeviceEvent::RenderTargetBound& e) {
		using namespace UltrawideState;

		if (e.index != 0)
			return;

		// One GetDesc serves both the render-target registry below and the scene test after it.
		D3DSURFACE_DESC targetDescription{};
		const bool haveDescription = e.target && SUCCEEDED(e.target->GetDesc(&targetDescription));

		if (haveDescription) {
			IDirect3DTexture9* container = nullptr;
			if (SUCCEEDED(e.target->GetContainer(__uuidof(IDirect3DTexture9), reinterpret_cast<void**>(&container))) && container) {
				const auto existing = renderTargetTextures.find(container);
				const std::pair<UINT, UINT> size{ targetDescription.Width, targetDescription.Height };

				// A texture only just discovered to be a render target may already be sitting in a
				// texture stage classified as an ordinary texture, so retire the cached verdicts.
				if (existing == renderTargetTextures.end() || existing->second != size) {
					renderTargetTextures[container] = size;
					UltrawideShaders::TextureStages::Invalidate();
				}

				container->Release();
			}
		}

		bool isScene = false;
		UINT width = 0;
		UINT height = 0;

		if (haveDescription && backBufferValid) {
			width = targetDescription.Width;
			height = targetDescription.Height;

			isScene = AspectRatio::SameAspect(width, height, backBufferWidth, backBufferHeight);
		}

		renderTargetIsScene = isScene;
		renderTargetWidth = width;
		renderTargetHeight = height;
	}

	// A StretchRect destination is a render-target copy even when the game never binds it as a target. With
	// depth of field off the scene reaches the backbuffer as such a copy drawn on one quad; registered here,
	// that quad samples a scene target and ConfineDraw leaves it full width.
	void RegisterCopyTarget(IDirect3DSurface9* dest) {
		D3DSURFACE_DESC description{};
		if (!dest || FAILED(dest->GetDesc(&description)))
			return;

		IDirect3DTexture9* container = nullptr;
		if (FAILED(dest->GetContainer(__uuidof(IDirect3DTexture9), reinterpret_cast<void**>(&container))) || !container)
			return;

		const std::pair<UINT, UINT> size{ description.Width, description.Height };
		try {
			const auto existing = UltrawideState::renderTargetTextures.find(container);
			if (existing == UltrawideState::renderTargetTextures.end() || existing->second != size) {
				UltrawideState::renderTargetTextures[container] = size;
				UltrawideShaders::TextureStages::Invalidate();
			}
		}
		catch (...) {
			container->Release();
			throw;
		}
		container->Release();
	}

	// The last scene copy tells us which part of the backbuffer the game draws into.
	// Keep observing it while disabled so a live toggle uses the current render size.
	void TrackCompositeSource(const DeviceEvent::StretchRect& e, const D3DSURFACE_DESC& dest) {
		using namespace UltrawideState;
		if (!backBufferValid || dest.Width != backBufferWidth || dest.Height != backBufferHeight)
			return;

		AspectRatio::SceneSource source{};
		if (const auto* rect = e.sourceRect) {
			source = AspectRatio::CompositeSource({ rect->left, rect->top, rect->right, rect->bottom },
				backBufferWidth, backBufferHeight);
		}
		if (source == sceneSource)
			return;

		IDirect3DSurface9* back = nullptr;
		if (FAILED(e.device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || !back)
			return;
		const bool fromBackBuffer = e.source == back;
		back->Release();
		if (!fromBackBuffer)
			return;

		sceneSource = source;
		UltrawideShaders::TextureStages::Invalidate();
	}

	// Widens the game's 16:9 letterbox composite. The video player composites its frame through the
	// same path at its own aspect; leave it.
	void WidenLetterbox(DeviceEvent::StretchRect& e) {
		RegisterCopyTarget(e.dest);

		if (!e.destRect || !e.dest || UltrawideState::inVideoPlayer.load(std::memory_order_relaxed))
			return;

		D3DSURFACE_DESC destinationDescription{};
		if (FAILED(e.dest->GetDesc(&destinationDescription)))
			return;

		const AspectRatio::Rect destination{ e.destRect->left, e.destRect->top, e.destRect->right, e.destRect->bottom };
		AspectRatio::Rect widened{};

		if (!AspectRatio::WidenLetterbox(destination, destinationDescription.Width, destinationDescription.Height, widened))
			return;

		TrackCompositeSource(e, destinationDescription);
		if (!UltrawideState::active.load(std::memory_order_relaxed))
			return;

		static RECT widenedRect; // Render thread; only has to outlive this dispatch.
		widenedRect = { widened.left, widened.top, widened.right, widened.bottom };
		e.destRect = &widenedRect;
	}

	Framework::DrawResult ConfineDraw(Framework::DrawContext& ctx) {
		UltrawideShaders::DrawScope scope(ctx.device, ctx.mesh.PrimCount);
		scope.Apply();
		scope.RestoreAfter(ctx); // Registered before the full-stage restore, so it runs after it.

		// Full-stage bitmaps: the dim plate and the title backdrop are widened over the whole
		// scene, the backdrops dropped under the sign-in dialogs. Confined draws only, so
		// inert at 16:9.
		if (ctx.path != Framework::DrawPath::Indexed)
			return { Framework::DrawOutcome::Pass };

		const auto decision = UltrawideFullStage::Decide(ctx.device, ctx.mesh.PrimCount, scope.Confined());
		switch (decision) {
		case UltrawideFullStage::Decision::Skip:
			return { Framework::DrawOutcome::Hide };
		case UltrawideFullStage::Decision::Stretch:
		case UltrawideFullStage::Decision::StretchWide:
			UltrawideFullStage::StretchViewport(ctx.device, scope.CanvasWidth(),
				decision == UltrawideFullStage::Decision::Stretch);
			ctx.AfterDraw([device = ctx.device] { UltrawideFullStage::Restore(device); });
			return { Framework::DrawOutcome::Show };
		default:
			return { Framework::DrawOutcome::Pass };
		}
	}
}

void UltrawideMod::OnInitialize(ModContext& c) {
	c.Draw().RegisterFrame([](IDirect3DDevice9* device) {
		UpdateState(device);

		Framework::Hud().SetLayoutAspect(UltrawideState::active.load(std::memory_order_relaxed)
			? static_cast<float>(sixteenByNine) : 0.0f);
	});

	// All paths: parts of the interface are drawn through the UP calls.
	c.Draw().Register("UltrawideConfine", Framework::DrawPriority::DeviceState, Framework::DrawPath::All, ConfineDraw);
	// Always, like the bind mirrors below: the copy-target registry must not miss copies made while disabled.
	c.Draw().OnStretchRect(WidenLetterbox, Observe::Always);

	// Mirrors of what is bound. They run while disabled too: enabling mid-frame must not start
	// from a stale texture stage or render-target map.
	c.Draw().OnRenderTargetBound(OnRenderTargetBound, Observe::Always);
	c.Draw().OnTextureBound([](DeviceEvent::TextureBound& e) {
		UltrawideShaders::TextureStages::OnTextureBound(e.stage, e.texture);
	}, Observe::Always);
	c.Draw().OnVertexShaderBound([](DeviceEvent::VertexShaderBound& e) {
		UltrawideShaders::OnVertexShaderBound(e.shader);
	}, Observe::Always);

	// The game recreates its shaders, textures and render targets across a reset, and these caches are
	// keyed by raw pointer. Runs whether or not the mod is enabled.
	c.Draw().RegisterDeviceReset([](IDirect3DDevice9*) {
		UltrawideState::backBufferValid = false;
		UltrawideState::sceneSource = {};
		UltrawideState::renderTargetIsScene = false;
		UltrawideState::renderTargetTextures.clear();
		UltrawideShaders::Forget();
		UltrawideShaders::TextureStages::Forget();
	});
}

void UltrawideMod::OnEnabled(ModContext&) {
	// Installed once and left in place, never rewritten from a toggle: the game runs this code
	// on its own thread and a patch cannot be quiesced. Disabled, at 16:9 and narrower the
	// published aspect is the game's own constant and the RR dim gate follows UltrawideState::active.
	EnsurePatched();
	UltrawideRRDim::Install();
}

void UltrawideMod::OnDisabled(ModContext&) {
	// The frame callback stops once disabled, so undo what it published here.
	PublishInactive();
	UltrawideRRDim::SetActive(false);
}

void UltrawideMod::OnTick(ModContext&) {
	// UltrawideState::active is decided per frame on the render thread from the backbuffer
	// aspect, which a device reset re-reads, so it is the one flag that means "corrections apply".
	UltrawideRRDim::SetActive(UltrawideState::active.load(std::memory_order_relaxed));
}

void UltrawideMod::OnShutdown(ModContext&) {
	UltrawideRRDim::Uninstall();
}

void UltrawideMod::EnsurePatched() {
	if (patched)
		return;

	if (!operandAddress) {
		const uintptr_t match = FindUniqueAspectLoad();

		if (match) {
			const uintptr_t candidate = match + aspectLoadOperandOffset;
			const uint32_t constantAddress = *reinterpret_cast<const uint32_t*>(candidate);

			if (!MemUtil::IsBadReadPtr(reinterpret_cast<void*>(constantAddress))) {
				const double constant = *reinterpret_cast<const double*>(constantAddress);
				if (constant >= sixteenByNine - 0.01 && constant <= sixteenByNine + 0.01) {
					// Only latch on success, so a scan run before the text section is ready can retry.
					operandAddress = candidate;
					stockAspectValue.store(constant, std::memory_order_relaxed);
					PublishAspect(constant);
				}
			}
		}
	}

	if (!operandAddress)
		return;

	const uint32_t operand = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&displayAspectBits));
	if (MemUtil::PatchAdr(reinterpret_cast<LPVOID>(operandAddress), &operand, sizeof(operand))) {
		patched = true;
		LOG_INFO("(ULTRAWIDE) Aspect load patched once at 0x" << std::hex << operandAddress << std::dec << std::endl);
	}
}

static Framework::ModRegistrar<UltrawideMod> _ultrawideReg;
