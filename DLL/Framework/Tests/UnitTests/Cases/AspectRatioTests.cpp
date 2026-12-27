#include "AspectRatio.hpp"

#include <initializer_list>
#include <string>

namespace {
	// -----------------------------------------------------------------------------------------
	// Data below is transcribed from real captures so the tests exercise exactly what the hook sees.
	// -----------------------------------------------------------------------------------------

	// The game's main camera at 3440x1440. Identical at 1280x720. The projection ignores resolution.
	const float kGameCamera[16] = {
		2.11395e-07f,  1.20904f,      1.44176e-08f,  879.607f,
		1.87907e-07f, -2.56314e-08f,  2.1494f,      -377.31f,
		-1.001f,       1.75021e-07f,  8.75103e-08f,  186.254f,
		-1.0f,         1.74846e-07f,  8.74228e-08f,  196.068f,
	};

	// A full-target blit quad's orthographic "WorldViewProjection": maps [0,1] to NDC with the
	// half-pixel offsets of an 860x360 target baked in. Named like a camera, but affine.
	const float kBlitQuadOrtho[16] = {
		2.0f,  0.0f,  0.0f,       -1.00116f,
		0.0f, -2.0f,  0.0f,        1.00278f,
		0.0f,  0.0f,  0.00010001f, 0.0f,
		0.0f,  0.0f,  0.0f,        1.0f,
	};

	// A world transform: identity rotation, translation in .w, last register (0,0,0,1).
	const float kWorldTransform[16] = {
		1.0f, 0.0f, 0.0f, -125.349f,
		0.0f, 1.0f, 0.0f,  61.3734f,
		0.0f, 0.0f, 1.0f,  322.819f,
		0.0f, 0.0f, 0.0f,  1.0f,
	};

	struct Constant { const char* name; unsigned int reg; unsigned int count; };

	AspectRatio::ShaderLayout LayoutOf(std::initializer_list<Constant> table) {
		AspectRatio::ShaderLayout layout;
		for (const Constant& c : table)
			AspectRatio::AccumulateConstant(layout, c.name, c.reg, c.count);
		return layout;
	}
}

TEST(AspectRatio, ClipXScale) {
	EXPECT_TRUE(AspectRatio::ClipXScale(1920, 1080) == 1.0f) << "1920x1080 is an exact no-op";
	EXPECT_TRUE(AspectRatio::ClipXScale(1280, 720) == 1.0f) << "1280x720 is an exact no-op";
	EXPECT_TRUE(AspectRatio::ClipXScale(3840, 2160) == 1.0f) << "3840x2160 is an exact no-op";
	EXPECT_NEAR(AspectRatio::ClipXScale(3440, 1440), 0.744186f, 1.0e-5f) << "3440x1440 -> 0.744186";
	EXPECT_NEAR(AspectRatio::ClipXScale(2560, 1080), 0.750000f, 1.0e-5f) << "2560x1080 -> 0.75";
	EXPECT_NEAR(AspectRatio::ClipXScale(5120, 1440), 0.500000f, 1.0e-5f) << "5120x1440 (32:9) -> 0.5";
	EXPECT_TRUE(AspectRatio::ClipXScale(1920, 0) == 1.0f) << "zero height is a no-op, not a divide by zero";
	EXPECT_TRUE(AspectRatio::ClipXScale(0, 1080) == 1.0f) << "zero width is a no-op";
	EXPECT_TRUE(AspectRatio::ClipXScale(1024, 768) > 1.0f) << "4:3 produces a scale above 1.0";
}

// A scale above 1.0 is not correctable by this mod: widening the frustum and remapping the
// viewport both run off the edge of the backbuffer. Only wider-than-16:9 displays qualify.
TEST(AspectRatio, IsWiderThanReference) {
	EXPECT_TRUE(AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(3440, 1440))) << "21:9 qualifies";
	EXPECT_TRUE(AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(2560, 1080))) << "2560x1080 qualifies";
	EXPECT_TRUE(AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(5120, 1440))) << "32:9 qualifies";

	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(1920, 1080))) << "16:9 does not qualify";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(1024, 768))) << "4:3 does not qualify";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(1920, 1200))) << "16:10 does not qualify";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(1280, 1024))) << "5:4 does not qualify";

	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(AspectRatio::ClipXScale(1920, 0))) << "a zero-height no-op does not qualify";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(0.0f)) << "a zero scale does not qualify";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(-1.0f)) << "a negative scale does not qualify";
}

// The path a narrow display would have taken: RemapHorizontal drives the left edge negative,
// which becomes an enormous DWORD once assigned to D3DVIEWPORT9::X.
TEST(AspectRatio, NarrowDisplayWouldRunOffTheSurface) {
	const float narrow = AspectRatio::ClipXScale(1920, 1200);

	int left = 0;
	int right = 1920;
	AspectRatio::RemapHorizontal(left, right, 1920, narrow);

	EXPECT_TRUE(left < 0) << "16:10 remap drives the left edge negative";
	EXPECT_TRUE(right > 1920) << "16:10 remap drives the right edge past the surface";
	EXPECT_TRUE(!AspectRatio::IsWiderThanReference(narrow)) << "so the gate must reject it before it is used";
}

TEST(AspectRatio, SameAspect) {
	EXPECT_TRUE(AspectRatio::SameAspect(3440, 1440, 3440, 1440)) << "the scene target itself";
	EXPECT_TRUE(AspectRatio::SameAspect(1720, 720, 3440, 1440)) << "the half-size depth-of-field pass";
	EXPECT_TRUE(AspectRatio::SameAspect(860, 360, 3440, 1440)) << "a quarter-size pass";
	EXPECT_TRUE(!AspectRatio::SameAspect(1024, 1024, 3440, 1440)) << "a shadow map";
	EXPECT_TRUE(!AspectRatio::SameAspect(1024, 512, 3440, 1440)) << "Scaleform scratch (2:1)";
	EXPECT_TRUE(!AspectRatio::SameAspect(3440, 96, 3440, 1440)) << "a text strip";
	EXPECT_TRUE(!AspectRatio::SameAspect(1144, 88, 3440, 1440)) << "the loading bar";
	EXPECT_TRUE(!AspectRatio::SameAspect(0, 0, 3440, 1440)) << "a zero-sized target";
}

TEST(AspectRatio, IsAffine) {
	EXPECT_TRUE(!AspectRatio::IsAffine(kGameCamera)) << "the camera is perspective";
	EXPECT_TRUE(AspectRatio::IsAffine(kBlitQuadOrtho)) << "a blit quad's ortho is affine, even under a camera's name";
	EXPECT_TRUE(AspectRatio::IsAffine(kWorldTransform)) << "a world transform is affine";
}

TEST(AspectRatio, CameraProjectionNames) {
	for (const char* name : { "WorldViewProj", "WorldViewProjection", "ViewProj", "g_ViewProj", "g_viewProj", "ViewProjXf" })
		EXPECT_TRUE(AspectRatio::IsCameraProjectionName(name)) << std::string("accepts ") + name;

	for (const char* name : { "World", "g_World", "g_worldTransform", "InvViewProjection", "InvWorldViewProj", "ProjTranspose",
		"g_ProjectedShadowMapWorldProjectionTransform0", "UVSet2_TexTransform", "Bone", "g_SkinBoneMatrix3", "PhraseInfo", "mvp", "vfuniforms" })
		EXPECT_TRUE(!AspectRatio::IsCameraProjectionName(name)) << std::string("rejects ") + name;
}

TEST(AspectRatio, LayoutsFromRealConstantTables) {
	using AspectRatio::LayoutKind;
	using AspectRatio::ShaderLayout;

	EXPECT_TRUE((LayoutOf({ {"WorldViewProjection", 0, 4} }) == ShaderLayout{ LayoutKind::Matrix, 0, 4 }))
		<< "note highway: WorldViewProjection at c0";

	EXPECT_TRUE((LayoutOf({ {"g_AmbientLight", 11, 1}, {"g_MaterialAmbient", 10, 1}, {"g_MaterialDiffuse", 9, 1}, {"g_MaterialEmissive", 8, 1}, {"g_ViewProj", 4, 4}, {"g_World", 0, 4} })
		== ShaderLayout{ LayoutKind::Matrix, 4, 4 }))
		<< "venue material: g_ViewProj at c4, g_World at c0 ignored";

	EXPECT_TRUE((LayoutOf({ {"World", 0, 4}, {"WorldViewProj", 4, 4} }) == ShaderLayout{ LayoutKind::Matrix, 4, 4 }))
		<< "World + WorldViewProj at c4";

	EXPECT_TRUE((LayoutOf({ {"Bone", 0, 60}, {"TexTransform00", 64, 2}, {"TexTransform01", 66, 2}, {"ViewProjXf", 60, 4} })
		== ShaderLayout{ LayoutKind::Matrix, 60, 4 }))
		<< "skinned: ViewProjXf after the bone palette at c60";

	EXPECT_TRUE((LayoutOf({ {"g_SkinBoneMatrix3", 0, 90}, {"g_ViewProj", 90, 4}, {"g_MaterialEmissive", 94, 1} })
		== ShaderLayout{ LayoutKind::Matrix, 90, 4 }))
		<< "skinned: g_ViewProj at c90";

	EXPECT_TRUE((LayoutOf({ {"g_ProjectedShadowMapWorldProjectionTransform0", 8, 4}, {"g_ViewProj", 4, 4}, {"g_World", 0, 4} })
		== ShaderLayout{ LayoutKind::Matrix, 4, 4 }))
		<< "shadow receiver: g_ViewProj corrected, the shadow transform left alone";

	EXPECT_TRUE((LayoutOf({ {"cxadd", 0, 1}, {"cxmul", 1, 1}, {"mvp", 2, 2} }) == ShaderLayout{ LayoutKind::Scaleform, 2, 2 }))
		<< "Scaleform: mvp at c2";

	EXPECT_TRUE((LayoutOf({ {"mvp", 0, 2}, {"texgen", 2, 2} }) == ShaderLayout{ LayoutKind::Scaleform, 0, 2 }))
		<< "Scaleform with texgen: mvp at c0";

	EXPECT_TRUE((LayoutOf({ {"vfuniforms", 0, 96} }) == ShaderLayout{ LayoutKind::Scaleform, 0, 96 }))
		<< "Scaleform batch: vfuniforms[96]";

	EXPECT_TRUE((LayoutOf({ {"PhraseInfo", 0, 109}, {"bRenderBarColor", 109, 1}, {"fScreenX", 110, 1}, {"fScreenY", 111, 1} }).kind == LayoutKind::ScreenSpace))
		<< "phrase bars: screen-space, handled through the viewport";

	EXPECT_TRUE((LayoutOf({ {"PhraseInfo", 0, 109} }).kind == LayoutKind::ScreenSpace)) << "phrase bars (second variant): screen-space";

	EXPECT_TRUE((LayoutOf({ {"ApplyRectBias", 0, 1} }).kind == LayoutKind::PassThrough)) << "lyrics blit quad (ApplyRectBias): pass-through, full width";
	EXPECT_TRUE((LayoutOf({ {"g_matWorldViewProj", 0, 4} }).kind == LayoutKind::PassThrough)) << "depth-of-field post pass: pass-through, not a camera";
	EXPECT_TRUE((LayoutOf({ {"VpXf", 0, 4} }).kind == LayoutKind::Matrix && LayoutOf({ {"WvpXf", 0, 4} }).kind == LayoutKind::Matrix
		&& LayoutOf({ {"WorldVProj", 0, 4} }).kind == LayoutKind::Matrix)) << "Guitarcade and lightmap projection names are cameras";
	EXPECT_TRUE(LayoutOf({}).kind == LayoutKind::None) << "empty table: left alone";

	EXPECT_TRUE(AspectRatio::NeedsViewportRemap(LayoutKind::Scaleform) && AspectRatio::NeedsViewportRemap(LayoutKind::ScreenSpace))
		<< "UI kinds are remapped through the viewport";
	EXPECT_TRUE(!AspectRatio::NeedsViewportRemap(LayoutKind::Matrix) && !AspectRatio::NeedsViewportRemap(LayoutKind::None))
		<< "3D and unknown kinds are not";

	ShaderLayout empty;
	AspectRatio::MarkNoConstants(empty);
	EXPECT_TRUE(empty.kind == LayoutKind::PassThrough) << "a constant-free shader is pass-through";

	ShaderLayout camera = LayoutOf({ {"WorldViewProjection", 0, 4} });
	AspectRatio::MarkNoConstants(camera);
	EXPECT_TRUE(camera.kind == LayoutKind::Matrix) << "marking never overrides a real layout";

	EXPECT_TRUE(!AspectRatio::RemapPassThrough(2)) << "a two-triangle pass-through draw is a full-screen quad: left alone";
	EXPECT_TRUE(!AspectRatio::RemapPassThrough(1)) << "a single triangle is left alone";
	EXPECT_TRUE(AspectRatio::RemapPassThrough(3)) << "anything with more geometry is CPU-projected content: remapped";
	EXPECT_TRUE(AspectRatio::RemapPassThrough(40)) << "a sprite mesh is remapped";
}

TEST(AspectRatio, RemapHorizontal) {
	const float scale = AspectRatio::ClipXScale(3440, 1440);

	int left = 0, right = 3440;
	AspectRatio::RemapHorizontal(left, right, 3440, scale);
	EXPECT_TRUE(left == 440 && right == 3000) << "the full display maps onto the centred 16:9 region";

	// The Riff Repeater sub-movie viewport as the game sets it.
	left = 589; right = 589 + 2050;
	AspectRatio::RemapHorizontal(left, right, 3440, scale);
	EXPECT_TRUE(left == 878 && right == 2404) << "a sub-movie viewport lands where the letterbox used to put it";

	left = 0; right = 1920;
	AspectRatio::RemapHorizontal(left, right, 1920, AspectRatio::ClipXScale(1920, 1080));
	EXPECT_TRUE(left == 0 && right == 1920) << "at 16:9 the remap is the identity";
}

TEST(AspectRatio, ScaledScene) {
	// A 1280x720 viewport inside a 3440x1440 backbuffer. The game enlarges the
	// upper-left rectangle after the viewport and scissor corrections have run.
	const auto scene = AspectRatio::CompositeSource({ 0, 0, 1280, 720 }, 3440, 1440);
	const auto scale = AspectRatio::ClipXScale(3440, 1440);
	const auto width = scene.WidthForViewport(3440, 1280, 720);
	EXPECT_TRUE(width == 1280) << "confine inside the source of the final stretch";
	int left = 0;
	int right = 1280;
	AspectRatio::RemapHorizontal(left, right, width, scale);
	EXPECT_TRUE(left == 164 && right == 1116) << "the scaled interface stays centered in the rendered area";
	EXPECT_NEAR(left * 3440.0f / width, 440.0f, 1.0f) << "the final left edge lands at the display margin";
	EXPECT_NEAR(right * 3440.0f / width, 3000.0f, 1.0f) << "the final right edge lands at the display margin";

	left = 0;
	right = 640;
	AspectRatio::RemapHorizontal(left, right, scene.WidthForViewport(3440, 640, 720), scale);
	EXPECT_TRUE(left == 164 && right == 640) << "a half-width scissor uses the whole scene as its reference";
	EXPECT_TRUE(scene.WidthForViewport(3440, 3440, 1440) == 3440) << "display overlays keep their output coordinates";
	EXPECT_TRUE(scene.MatchesTexture(1280, 720) && scene.MatchesTexture(320, 180)) << "post-processing uses the render aspect";
	EXPECT_TRUE(!scene.MatchesTexture(1144, 88)) << "text strips remain interface content";

	const auto native = AspectRatio::CompositeSource({ 0, 0, 3440, 1440 }, 3440, 1440);
	EXPECT_TRUE(native.WidthForViewport(3440, 640, 720) == 3440) << "native sub-movies keep the full display as reference";
	EXPECT_TRUE(!native.MatchesTexture(1280, 720)) << "native rendering clears the scaled texture classification";
	EXPECT_TRUE((AspectRatio::CompositeSource({ 1, 0, 1280, 720 }, 3440, 1440) == native)) << "ignore an offset crop";
	EXPECT_TRUE((AspectRatio::CompositeSource({ 0, 0, 3840, 2160 }, 3440, 1440) == native)) << "ignore an oversized source";
}

TEST(AspectRatio, WidenLetterbox) {
	AspectRatio::Rect widened{};

	//   StretchRect from 3440x1440 { 0,0 -> 3440,1440 } to 3440x1440 { 440,0 -> 3000,1440 }
	EXPECT_TRUE((AspectRatio::WidenLetterbox({ 440, 0, 3000, 1440 }, 3440, 1440, widened) && widened == AspectRatio::Rect{ 0, 0, 3440, 1440 }))
		<< "recognises the captured 2560x1440 letterbox and widens it to the whole surface";

	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 0, 0, 1920, 1080 }, 1920, 1080, widened)) << "leaves a full-surface destination alone (the 16:9 no-op)";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 100, 0, 2660, 1440 }, 3440, 1440, widened)) << "leaves an off-centre rectangle alone";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 440, 100, 3000, 1340 }, 3440, 1440, widened)) << "leaves a rectangle that is not full-height alone";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 0, 0, 512, 512 }, 512, 512, widened)) << "leaves a square off-screen surface alone";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 440, 0, 3000, 1440 }, 0, 0, widened)) << "rejects a zero-sized surface";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 3000, 0, 440, 1440 }, 3440, 1440, widened)) << "rejects an inverted rectangle";
	EXPECT_TRUE(AspectRatio::WidenLetterbox({ 440, 0, 2999, 1439 }, 3439, 1439, widened)) << "tolerates one pixel of centring error on an odd width";
	EXPECT_TRUE(!AspectRatio::WidenLetterbox({ 720, 0, 2720, 1440 }, 3440, 1440, widened)) << "leaves a centred full-height band that is not 16:9 alone";
	EXPECT_TRUE((AspectRatio::WidenLetterbox({ 640, 0, 1920, 720 }, 2560, 720, widened) && widened == AspectRatio::Rect{ 0, 0, 2560, 720 }))
		<< "recognises the 32:9 test rig's 1280x720 band";
}

TEST(AspectRatio, SplitScreenClipsMeetAtSceneMidpoint) {
	using AspectRatio::Rect;
	using AspectRatio::SplitScreenClip;
	EXPECT_EQ(SplitScreenClip({ 0, 0, 1920, 540 }, 1920, 1080, 1280, 720), (Rect{ 0, 0, 1280, 360 }));
	EXPECT_EQ(SplitScreenClip({ 0, 540, 1920, 1080 }, 1920, 1080, 1280, 720), (Rect{ 0, 360, 1280, 720 }));
	EXPECT_EQ(SplitScreenClip({ 0, 720, 2560, 1440 }, 2560, 1440, 1366, 769), (Rect{ 0, 384, 1366, 769 }));
}

TEST(AspectRatio, SplitScreenLeavesOtherClipsAlone) {
	using AspectRatio::Rect;
	using AspectRatio::SplitScreenClip;
	const Rect lower{ 0, 540, 1920, 1080 };
	EXPECT_EQ(SplitScreenClip(lower, 1920, 1080, 1920, 1080), lower);
	EXPECT_EQ(SplitScreenClip(lower, 1920, 1080, 0, 0), lower);
	EXPECT_EQ(SplitScreenClip(lower, 1920, 1080, 2560, 1440), lower);
	for (const Rect clip : { Rect{ 0, 0, 1920, 1080 }, Rect{ 0, 360, 1280, 720 },
		Rect{ 1, 540, 1920, 1080 }, Rect{ 0, 539, 1920, 1080 } })
		EXPECT_EQ(SplitScreenClip(clip, 1920, 1080, 1280, 720), clip);
}

TEST(AspectRatio, NativePlayerPanelIsAlreadyClipped) {
	const AspectRatio::Rect upper{ 0, 0, 1920, 540 };
	EXPECT_FALSE(AspectRatio::IsScaledScene(0, 0, 1920, 540, upper.right));
	EXPECT_EQ(AspectRatio::SplitScreenClip(upper, 1920, 1080, 1920, 540), upper);
}

TEST(AspectRatio, SplitScreenCandidatesAllowOddHeightsAndRejectOffsetViews) {
	EXPECT_TRUE(AspectRatio::CouldBeSplitScreenClip({ 0, 0, 1920, 540 }));
	EXPECT_TRUE(AspectRatio::CouldBeSplitScreenClip({ 0, 540, 1920, 1081 }));
	EXPECT_FALSE(AspectRatio::CouldBeSplitScreenClip({ 0, 539, 1920, 1080 }));
	EXPECT_FALSE(AspectRatio::CouldBeSplitScreenClip({ 1, 540, 1920, 1080 }));
	EXPECT_TRUE(AspectRatio::IsScaledScene(0, 0, 1280, 720, 1920));
	EXPECT_FALSE(AspectRatio::IsScaledScene(1, 0, 1280, 720, 1920));
	EXPECT_FALSE(AspectRatio::IsScaledScene(0, 1, 1280, 720, 1920));
}

TEST(AspectRatio, RenderTargetRegistrySkipsTheBackBufferAndAnInactiveCorrection) {
	int backBuffer = 0;
	int texture = 0;

	EXPECT_TRUE(AspectRatio::ShouldRegisterRenderTarget(true, &texture, &backBuffer));
	EXPECT_FALSE(AspectRatio::ShouldRegisterRenderTarget(true, &backBuffer, &backBuffer));
	EXPECT_FALSE(AspectRatio::ShouldRegisterRenderTarget(false, &texture, &backBuffer));
	EXPECT_FALSE(AspectRatio::ShouldRegisterRenderTarget(true, nullptr, &backBuffer));
}

TEST(AspectRatio, RenderTargetRegistryStillAcceptsTargetsBeforeTheBackBufferIsKnown) {
	int texture = 0;

	EXPECT_TRUE(AspectRatio::ShouldRegisterRenderTarget(true, &texture, nullptr));
	EXPECT_FALSE(AspectRatio::ShouldRegisterRenderTarget(true, nullptr, nullptr));
}
