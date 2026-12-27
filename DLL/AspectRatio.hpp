#pragma once

// Aspect-ratio correction for Rocksmith's hardcoded 16:9 rendering.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace AspectRatio {

	// The aspect Rocksmith hardcodes into its projections
	inline constexpr float referenceAspect = 16.0f / 9.0f;

	inline float AspectOf(unsigned int width, unsigned int height) {
		return (height == 0) ? 0.0f : static_cast<float>(width) / static_cast<float>(height);
	}

	inline float ClipXScale(unsigned int backBufferWidth, unsigned int backBufferHeight) {
		const float actual = AspectOf(backBufferWidth, backBufferHeight);
		if (actual <= 0.0f)
			return 1.0f;

		const float scale = referenceAspect / actual;

		return (std::fabs(scale - 1.0f) < 1.0e-4f) ? 1.0f : scale;
	}

	// Whether a ClipXScale describes a display wider than the 16:9 reference.
	inline bool IsWiderThanReference(float clipXScale) {
		return clipXScale > 0.0f && clipXScale < 1.0f;
	}

	// How far the UI fits into a centred 16:9 region on a taller display.
	inline float ClipYScale(unsigned int backBufferWidth, unsigned int backBufferHeight) {
		const float actual = AspectOf(backBufferWidth, backBufferHeight);
		if (actual <= 0.0f)
			return 1.0f;

		const float scale = actual / referenceAspect;
		return scale >= 1.0f - 1.0e-4f ? 1.0f : scale;
	}

	inline bool IsTallerThanReference(float clipYScale) {
		return clipYScale > 0.0f && clipYScale < 1.0f;
	}

	struct FrustumTerms {
		double horizontal;
		double vertical;
	};

	// Keep horizontal view at the stock extent on tall displays and expand vertical view to fill them.
	inline FrustumTerms FrustumTermsFor(double displayAspect, double stockAspect) {
		if (!(displayAspect > 0.0) || !(stockAspect > 0.0))
			return { stockAspect, 1.0 };
		if (displayAspect < stockAspect)
			return { stockAspect, stockAspect / displayAspect };
		return { displayAspect, 1.0 };
	}

	// The replacement writes the same frustum fields without changing the camera call's stack layout.
	inline constexpr std::size_t frustumCodeLength = 42;
	inline constexpr std::size_t frustumOperandOffset = 6;
	using FrustumCode = std::array<unsigned char, frustumCodeLength>;

	inline void PutAddress(unsigned char* at, std::uint32_t address) {
		for (int i = 0; i < 4; ++i)
			at[i] = static_cast<unsigned char>(address >> (8 * i));
	}

	inline FrustumCode StockFrustumCode(std::uint32_t aspectOperand) {
		FrustumCode code = {
			0xD9, 0x44, 0x24, 0x1C,
			0xDD, 0x05, 0, 0, 0, 0,
			0xD8, 0xC9,
			0xD9, 0x5C, 0x24, 0x1C,
			0xD9, 0x44, 0x24, 0x1C,
			0xD9, 0xC0,
			0xD9, 0xE0,
			0xD9, 0x5C, 0x24, 0x64,
			0xD9, 0x5C, 0x24, 0x68,
			0xD9, 0x54, 0x24, 0x6C,
			0xD9, 0xE0,
			0xD9, 0x5C, 0x24, 0x70,
		};
		PutAddress(&code[frustumOperandOffset], aspectOperand);
		return code;
	}

	inline FrustumCode AspectFrustumCode(std::uint32_t horizontalOperand,
		std::uint32_t verticalOperand) {
		FrustumCode code = {
			0xD9, 0x44, 0x24, 0x1C,
			0xD9, 0xC0,
			0xDC, 0x0D, 0, 0, 0, 0,
			0xD9, 0xC9,
			0xDC, 0x0D, 0, 0, 0, 0,
			0xD9, 0xC0,
			0xD9, 0xE0,
			0xD9, 0x5C, 0x24, 0x64,
			0xD9, 0x5C, 0x24, 0x68,
			0xD9, 0x54, 0x24, 0x6C,
			0xD9, 0xE0,
			0xD9, 0x5C, 0x24, 0x70,
		};
		PutAddress(&code[8], verticalOperand);
		PutAddress(&code[16], horizontalOperand);
		return code;
	}

	inline bool SameAspect(unsigned int width, unsigned int height, unsigned int referenceWidth, unsigned int referenceHeight) {
		const float aspect = AspectOf(width, height);
		const float reference = AspectOf(referenceWidth, referenceHeight);

		if (aspect <= 0.0f || reference <= 0.0f)
			return false;

		return std::fabs(aspect - reference) < 0.01f;
	}

	// Whether a bound render target or copy destination belongs in the render-target registry. The
	// registry holds textures, and it is only read while the correction applies. The backbuffer is
	// no texture's surface, and asking it for its container is a failed query on every call.
	inline bool ShouldRegisterRenderTarget(bool correctionActive, const void* surface, const void* backBuffer) {
		const bool isBackBuffer = backBuffer && surface == backBuffer;

		return correctionActive && surface && !isBackBuffer;
	}

	// ---- The letterbox composite --------------------------------------------------------------------

	struct Rect {
		int left, top, right, bottom;

		int Width() const { return right - left; }
		int Height() const { return bottom - top; }

		bool operator==(const Rect&) const = default;
	};

	inline bool IsCentredLetterbox(const Rect& destination, unsigned int surfaceWidth, unsigned int surfaceHeight) {
		if (surfaceWidth == 0 || surfaceHeight == 0)
			return false;

		if (destination.Width() <= 0 || destination.Height() <= 0)
			return false;

		if (destination.top != 0 || destination.bottom != static_cast<int>(surfaceHeight))
			return false;

		if (destination.Width() >= static_cast<int>(surfaceWidth))
			return false;

		// The band the game composites its 16:9 frame into is 16:9 by construction. Anything
		// else that happens to be centred and full height is not the scene and stays as it
		// was drawn. One pixel of rounding in either dimension is allowed.
		const int aspectError = destination.Width() * 9 - destination.Height() * 16;
		if (aspectError > 9 + 16 || aspectError < -(9 + 16))
			return false;

		const int span = destination.left * 2 + destination.Width();
		const int surface = static_cast<int>(surfaceWidth);

		return span >= surface - 1 && span <= surface + 1;
	}

	inline bool WidenLetterbox(const Rect& destination, unsigned int surfaceWidth, unsigned int surfaceHeight, Rect& widened) {
		if (!IsCentredLetterbox(destination, surfaceWidth, surfaceHeight))
			return false;

		widened = { 0, 0, static_cast<int>(surfaceWidth), static_cast<int>(surfaceHeight) };
		return true;
	}

	inline bool CouldBeSplitScreenClip(Rect clip) {
		return clip.left == 0 && clip.right > 0 && clip.bottom > 0
			&& (clip.top == 0 || clip.top == clip.bottom / 2);
	}

	// A full-width, half-height UI viewport is already clipped to its own panel.
	inline bool IsScaledScene(int x, int y, int width, int height, int clipRight) {
		return x == 0 && y == 0 && width > 0 && width < clipRight && height >= 2;
	}

	// The split is clipped before the top-left scene is enlarged to fill the display.
	inline Rect SplitScreenClip(Rect clip, int targetWidth, int targetHeight, int sceneWidth, int sceneHeight) {
		if (clip.left != 0 || clip.right != targetWidth || sceneWidth <= 0 || sceneWidth >= targetWidth
			|| sceneHeight < 2 || sceneHeight >= targetHeight)
			return clip;

		if (clip.top == 0 && clip.bottom == targetHeight / 2)
			return { 0, 0, sceneWidth, sceneHeight / 2 };
		if (clip.top == targetHeight / 2 && clip.bottom == targetHeight)
			return { 0, sceneHeight / 2, sceneWidth, sceneHeight };

		return clip;
	}

	// The game can render into the top-left part of the backbuffer and then enlarge
	// that rectangle to the display. UI and post-processing run before this copy.
	struct SceneSource {
		unsigned int width = 0;
		unsigned int height = 0;

		bool operator==(const SceneSource&) const = default;

		unsigned int WidthForViewport(unsigned int targetWidth, unsigned int right, unsigned int bottom) const {
			return right <= width && bottom <= height ? width : targetWidth;
		}

		unsigned int HeightForViewport(unsigned int targetHeight, unsigned int right,
			unsigned int bottom) const {
			return right <= width && bottom <= height ? height : targetHeight;
		}

		bool MatchesTexture(unsigned int w, unsigned int h) const {
			return w <= width && h <= height && SameAspect(w, h, width, height);
		}
	};

	inline SceneSource CompositeSource(const Rect& source, unsigned int width, unsigned int height) {
		if (source.left != 0 || source.top != 0 || source.right <= 0 || source.bottom <= 0)
			return {};

		const auto w = static_cast<unsigned int>(source.right);
		const auto h = static_cast<unsigned int>(source.bottom);
		if (w > width || h > height || (w == width && h == height))
			return {};

		return { w, h };
	}

	inline void RemapHorizontal(int& left, int& right, unsigned int surfaceWidth, float scale) {
		const float band = (static_cast<float>(surfaceWidth) - static_cast<float>(surfaceWidth) * scale) * 0.5f;

		left = static_cast<int>(std::lround(band + static_cast<float>(left) * scale));
		right = static_cast<int>(std::lround(band + static_cast<float>(right) * scale));
	}

	inline void RemapVertical(int& top, int& bottom, unsigned int surfaceHeight, float scale) {
		RemapHorizontal(top, bottom, surfaceHeight, scale);
	}

	// ---- Shader constant layouts --------------------------------------------------------------------

	enum class LayoutKind {
		None,         // Nothing this correction understands: Leave the draw alone.
		Matrix,       // A named 4x4 camera projection (possibly fused with world/view): scale its first register.
		Scaleform,    // Scaleform UI: mvp or a vfuniforms[] batch of them: remap the viewport.
		ScreenSpace,  // Positions baked into the vertices in normalised screen space: remap the viewport.
		PassThrough,  // No constants at all: positions were transformed on the CPU with the game's 16:9 projection.
	};

	inline bool RemapPassThrough(unsigned int primitiveCount) {
		return primitiveCount > 2;
	}

	struct ShaderLayout {
		LayoutKind kind = LayoutKind::None;
		unsigned int registerIndex = 0; 
		unsigned int registerCount = 0;

		bool operator==(const ShaderLayout&) const = default;
	};

	/// <summary>
	/// The names the game's shaders give the camera projection.
	/// </summary>
	inline bool IsCameraProjectionName(std::string_view name) {
		return name == "WorldViewProj"
			|| name == "WorldViewProjection"
			|| name == "g_WorldViewProj"
			|| name == "g_WorldViewProjection"
			|| name == "ViewProj"
			|| name == "ViewProjection"
			|| name == "g_ViewProj"
			|| name == "g_viewProj"
			|| name == "ViewProjXf"
			|| name == "ViewProjMatrix"
			|| name == "VpXf"         // gcskullcell* skinned Guitarcade characters
			|| name == "WvpXf"        // gcskullcellpass0, gcforcefield, gcgradient*, gcskinnedsilhouette
			|| name == "WorldVProj";  // svc_lightmap
		// The whole vertex shader set in static.psarc classifies with these names: nothing is
		// left unclassified. g_matWorldViewProj (dof.fxo) is deliberately not a camera name: it
		// is the depth-of-field post pass, a full-screen quad that must stay full width (an
		// affine Matrix would confine it).
	}

	inline void AccumulateConstant(ShaderLayout& layout, std::string_view name, unsigned int registerIndex, unsigned int registerCount) {
		if (registerCount == 4 && IsCameraProjectionName(name)) {
			layout = { LayoutKind::Matrix, registerIndex, 4 };
			return;
		}

		if (layout.kind != LayoutKind::None)
			return;

		// mvp[2] is the flat GFx 2x4 transform; mvp[4] with texgen is the GFx 3D variant
		// (Session Mode HUD); vfmuniforms is the batched-instance variant. All interface.
		if ((name == "mvp" && (registerCount == 2 || registerCount == 4))
			|| ((name == "vfuniforms" || name == "vfmuniforms") && registerCount > 0))
			layout = { LayoutKind::Scaleform, registerIndex, registerCount };
		else if (name == "PhraseInfo")
			layout = { LayoutKind::ScreenSpace, 0, 0 };
		// lyricsapply / lyricsrender (the in-song lyrics pass, no projection constant) and
		// dof.fxo (the depth-of-field post pass): full width, as they always were.
		else if (name == "ApplyRectBias" || name == "RectBias" || name == "g_matWorldViewProj")
			layout = { LayoutKind::PassThrough, 0, 0 };
	}

	inline bool IsAffine(const float* fourRegisters) {
		return fourRegisters[12] == 0.0f && fourRegisters[13] == 0.0f && fourRegisters[14] == 0.0f && fourRegisters[15] == 1.0f;
	}

	inline bool NeedsViewportRemap(LayoutKind kind) {
		return kind == LayoutKind::Scaleform || kind == LayoutKind::ScreenSpace;
	}

	inline void MarkNoConstants(ShaderLayout& layout) {
		if (layout.kind == LayoutKind::None)
			layout = { LayoutKind::PassThrough, 0, 0 };
	}
}
