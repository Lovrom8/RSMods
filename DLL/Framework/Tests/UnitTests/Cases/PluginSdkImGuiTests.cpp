// Whether a plugin's ImGui may work on the host's, as RSModsSdkImGui.hpp decides it. Nothing here calls ImGui itself.

#include "Plugin/include/RSModsSdkImGui.hpp"

namespace {
	RSImGuiV1 SameImGui() {
		RSImGuiV1 host{};
		host.hdr = { sizeof(RSImGuiV1), RS_IMGUI_VERSION };
		host.imguiVersionNum = IMGUI_VERSION_NUM;
		host.contextSize = sizeof(ImGuiContext);
		host.drawVertSize = sizeof(ImDrawVert);
		host.drawIdxSize = sizeof(ImDrawIdx);
		return host;
	}
}

TEST(PluginSdkImGui, MatchesOnlyTheSameBuild) {
	const RSImGuiV1 same = SameImGui();
	EXPECT_TRUE(RSModsSdk::ImGuiMatches(&same));
	EXPECT_FALSE(RSModsSdk::ImGuiMatches(nullptr)) << "a host without ImGui";

	RSImGuiV1 other = SameImGui();
	--other.imguiVersionNum;
	EXPECT_FALSE(RSModsSdk::ImGuiMatches(&other)) << "another version";

	// The same version with another imconfig.h.
	for (std::uint32_t RSImGuiV1::*size : { &RSImGuiV1::contextSize, &RSImGuiV1::drawVertSize, &RSImGuiV1::drawIdxSize }) {
		other = SameImGui();
		other.*size += 4;
		EXPECT_FALSE(RSModsSdk::ImGuiMatches(&other));
	}
}
