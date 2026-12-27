#include "../stdafx.h"
#include "UltrawideMod.hpp"
#include "UltrawideRRDim.hpp"
#include "UltrawideShaders.hpp"
#include "UltrawideFullStage.hpp"
#include "UltrawideState.hpp"

#include "../Framework/InstructionPatch.hpp"
#include "../LnpSiteCheck.hpp"
#include "../MemUtil.hpp"
#include "../VersioningStruct.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <memory>
#include <span>
#include <vector>

using Framework::ModContext;
using Framework::Observe;
namespace DeviceEvent = Framework::DeviceEvent;

namespace {
	constexpr double sixteenByNine = static_cast<double>(AspectRatio::referenceAspect);
	constexpr uint32_t stockAspectAddress = 0x01224580; // 2022's shared 16:9 constant.
	constexpr Framework::GameVersion::Site cameraFrustumSite{ "camera frustum",
		0x009BAE27, 0x005B9AD7 };
	constexpr Framework::GameVersion::Site adjusterAspectSite{ "display ratio",
		0x0082AFBB, 0x0042B32B };
	constexpr std::array<unsigned char, 6> adjusterAspectBytes{ 0xDD, 0x05, 0x80, 0x45, 0x22, 0x01 };

	template <std::size_t Size>
	Framework::InstructionPatch::BytePattern<Size> ExpandLnpPattern(const char* text) {
		std::vector<unsigned char> expanded;
		if (!LnpSites::Expand(text, static_cast<std::uint32_t>(GameVersion::ModuleBase()), expanded)
			|| expanded.size() != Size)
			return Framework::InstructionPatch::UnavailablePattern<Size>();
		std::array<std::uint8_t, Size> bytes{};
		std::copy(expanded.begin(), expanded.end(), bytes.begin());
		return Framework::InstructionPatch::ExactPattern(bytes);
	}

	alignas(8) std::atomic<uint64_t> horizontalAspectBits{ std::bit_cast<uint64_t>(sixteenByNine) };
	alignas(8) std::atomic<uint64_t> verticalTermBits{ std::bit_cast<uint64_t>(1.0) };
	// The adjuster's 16:9 comparator also supplies the tall branch's target extent.
	alignas(8) std::atomic<uint64_t> adjusterAspectBits{ std::bit_cast<uint64_t>(sixteenByNine) };
	// Keep the prepared patch metadata alive for the entire lifetime of its installed code.
	std::unique_ptr<MemUtil::PreparedPatchSet> aspectPatch;
	std::atomic<bool> aspectPatchInstalled = false;

	void PublishFrustum(double horizontal, double vertical) {
		horizontalAspectBits.store(std::bit_cast<uint64_t>(horizontal), std::memory_order_relaxed);
		verticalTermBits.store(std::bit_cast<uint64_t>(vertical), std::memory_order_relaxed);
	}

	void PublishAdjusterAspect(double aspect) {
		adjusterAspectBits.store(std::bit_cast<uint64_t>(aspect), std::memory_order_relaxed);
	}

	// Disabling restores stock values in this installed patch.
	void PublishInactive() {
		UltrawideState::active.store(false);
		UltrawideState::tall.store(false);
		PublishFrustum(sixteenByNine, 1.0);
		PublishAdjusterAspect(sixteenByNine);
		Framework::Hud().SetLayoutAspect(0.0f);
	}

	// Once per frame, so the per-draw and per-bind paths never touch Settings or query the swap chain.
	void UpdateState(IDirect3DDevice9* device) {
		using namespace UltrawideState;

		const bool patchReady = aspectPatchInstalled.load(std::memory_order_acquire);
		const bool isWide = patchReady && backBufferValid
			&& AspectRatio::IsWiderThanReference(clipXScale);
		const bool isTall = patchReady && backBufferValid
			&& AspectRatio::IsTallerThanReference(clipYScale);
		const bool isActive = isWide || isTall;

		active.store(isActive, std::memory_order_relaxed);
		tall.store(isTall, std::memory_order_relaxed);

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
		const double displayAspect = backBufferHeight
			? static_cast<double>(backBufferWidth) / backBufferHeight : sixteenByNine;
		const AspectRatio::FrustumTerms terms = isActive
			? AspectRatio::FrustumTermsFor(displayAspect, sixteenByNine)
			: AspectRatio::FrustumTerms{ sixteenByNine, 1.0 };
		PublishFrustum(terms.horizontal, terms.vertical);
		const double adjusterAspect = isTall ? static_cast<double>(static_cast<float>(displayAspect))
			: sixteenByNine;
		PublishAdjusterAspect(adjusterAspect);

		if (backBufferValid || !device)
			return;

		IDirect3DSwapChain9* swapChain = nullptr;
		if (FAILED(device->GetSwapChain(0, &swapChain)) || !swapChain)
			return;

		D3DPRESENT_PARAMETERS presentParameters{};
		if (SUCCEEDED(swapChain->GetPresentParameters(&presentParameters))
			&& presentParameters.BackBufferWidth && presentParameters.BackBufferHeight) {

			clipXScale = AspectRatio::ClipXScale(presentParameters.BackBufferWidth, presentParameters.BackBufferHeight);
			clipYScale = AspectRatio::ClipYScale(presentParameters.BackBufferWidth,
				presentParameters.BackBufferHeight);
			backBufferWidth = presentParameters.BackBufferWidth;
			backBufferHeight = presentParameters.BackBufferHeight;
			backBufferValid = true;

			IDirect3DSurface9* backBuffer = nullptr;
			if (SUCCEEDED(swapChain->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &backBuffer)) && backBuffer) {
				backBufferSurface = backBuffer;
				backBuffer->Release();
			}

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

		// The registry and the scene mirror below are read only while the correction applies.
		const bool correctionActive = active.load(std::memory_order_relaxed);
		if (e.index != 0 || !correctionActive)
			return;

		// One GetDesc serves both the render-target registry below and the scene test after it.
		D3DSURFACE_DESC targetDescription{};
		const bool haveDescription = e.target && SUCCEEDED(e.target->GetDesc(&targetDescription));

		if (haveDescription && AspectRatio::ShouldRegisterRenderTarget(correctionActive, e.target, backBufferSurface)) {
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

			const bool matchesDisplay = AspectRatio::SameAspect(width, height,
				backBufferWidth, backBufferHeight);
			const bool matchesTallSource = tall.load(std::memory_order_relaxed)
				&& sceneSource.MatchesTexture(width, height);
			isScene = matchesDisplay || matchesTallSource;
		}

		renderTargetIsScene = isScene;
		renderTargetWidth = width;
		renderTargetHeight = height;
	}

	// A StretchRect destination is a render-target copy even when the game never binds it as a target. With
	// depth of field off the scene reaches the backbuffer as such a copy drawn on one quad; registered here,
	// that quad samples a scene target and ConfineDraw leaves it full width.
	void RegisterCopyTarget(IDirect3DSurface9* dest) {
		const bool correctionActive = UltrawideState::active.load(std::memory_order_relaxed);
		if (!AspectRatio::ShouldRegisterRenderTarget(correctionActive, dest, UltrawideState::backBufferSurface))
			return;

		D3DSURFACE_DESC description{};
		if (FAILED(dest->GetDesc(&description)))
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

	// Keep the source size for tall UI mapping and widen the pillarbox for wide displays.
	void WidenLetterbox(DeviceEvent::StretchRect& e) {
		RegisterCopyTarget(e.dest);

		if (!e.destRect || !e.dest || UltrawideState::inVideoPlayer.load(std::memory_order_relaxed))
			return;

		D3DSURFACE_DESC destinationDescription{};
		if (FAILED(e.dest->GetDesc(&destinationDescription)))
			return;

		const AspectRatio::Rect destination{ e.destRect->left, e.destRect->top, e.destRect->right, e.destRect->bottom };
		AspectRatio::Rect widened{};

		if (UltrawideState::tall.load(std::memory_order_relaxed)) {
			TrackCompositeSource(e, destinationDescription);
			return;
		}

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
			if (UltrawideState::tall.load(std::memory_order_relaxed))
				UltrawideFullStage::StretchViewportTall(ctx.device, scope.CanvasHeight(),
					decision == UltrawideFullStage::Decision::Stretch);
			else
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

		const bool useWideHudBand = UltrawideState::active.load(std::memory_order_relaxed)
			&& !UltrawideState::tall.load(std::memory_order_relaxed);
		Framework::Hud().SetLayoutAspect(useWideHudBand ? static_cast<float>(sixteenByNine) : 0.0f);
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
		UltrawideState::backBufferSurface = nullptr;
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
	using namespace Framework::InstructionPatch;
	if (patched || patchTerminal)
		return;

	const auto build = GameVersion::Current();
	const AspectRatio::FrustumCode stockFrustum = AspectRatio::StockFrustumCode(stockAspectAddress);
	const AspectRatio::FrustumCode replacementFrustum = AspectRatio::AspectFrustumCode(
		static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&horizontalAspectBits)),
		static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&verticalTermBits)));
	std::array<unsigned char, 6> replacementAdjuster{ 0xDD, 0x05, 0, 0, 0, 0 };
	AspectRatio::PutAddress(&replacementAdjuster[2],
		static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&adjusterAspectBits)));

	const VersionedPattern<AspectRatio::frustumCodeLength> frustumExpected{
		ExactPattern(stockFrustum),
		ExpandLnpPattern<AspectRatio::frustumCodeLength>(LnpSites::kUltrawideFrustum.bytes)
	};
	const VersionedPattern<6> adjusterExpected{
		ExactPattern(adjusterAspectBytes), ExpandLnpPattern<6>(LnpSites::kUltrawideAdjusterAspect.bytes)
	};
	const auto frustum = MakeSite("camera frustum", GameVersion::Resolve(cameraFrustumSite), build,
		frustumExpected, replacementFrustum);
	const auto adjuster = MakeSite("display ratio", GameVersion::Resolve(adjusterAspectSite), build,
		adjusterExpected, replacementAdjuster);

	const auto captured = CaptureSites([](std::uintptr_t at, auto& bytes) {
		return MemUtil::TryRead(at, bytes);
	}, frustum, adjuster);
	if (captured.failure != ValidationFailure::None) {
		LOG_WARNING("(ULTRAWIDE) " << (captured.site ? captured.site : "aspect sites")
			<< " left unchanged: " << FailureName(captured.failure) << std::endl);
		return;
	}

	std::array<MemUtil::PreparedPatchRequest, 2> requests{};
	for (std::size_t i = 0; i < requests.size(); ++i) {
		const auto& site = captured.sites[i];
		requests[i].address = reinterpret_cast<LPVOID>(site.address);
		requests[i].kind = MemUtil::PreparedPatchKind::Bytes;
		requests[i].expectedBytes = site.original;
		requests[i].replacementBytes = site.replacement;
		requests[i].length = site.original.size();
	}

	auto patch = std::make_unique<MemUtil::PreparedPatchSet>();
	if (!patch->Prepare(requests)) {
		patch->Report("(ULTRAWIDE) native aspect");
		return;
	}

	const MemUtil::PatchResult result = patch->Commit();
	patch->Report("(ULTRAWIDE) native aspect");
	if (result == MemUtil::PatchResult::RollbackIncomplete) {
		patchTerminal = true;
		aspectPatch = std::move(patch);
		return;
	}
	if (result != MemUtil::PatchResult::Installed)
		return;

	aspectPatch = std::move(patch);
	patched = true;
	aspectPatchInstalled.store(true, std::memory_order_release);
	LOG_INFO("(ULTRAWIDE) Native aspect patch installed for camera and composite" << std::endl);
}

static Framework::ModRegistrar<UltrawideMod> _ultrawideReg;
