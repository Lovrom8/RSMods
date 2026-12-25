#pragma once

// Optional, for a plugin that draws windows through rsmods.imgui. The plugin compiles in the ImGui of the SDK, and these two
// make that copy work on RSMods' data:
//
//     void OnInitialize(Context& ctx) override {
//         if (!RSModsSdk::ImGuiMatches(ctx.Host().imgui))
//             return;
//
//         // Register menus and overlays here.
//     }
//
// Each of their draw callbacks then starts with RSModsSdk::UseHostImGui(*imgui).

#include "RSModsSdk.hpp"
#include "../../Lib/ImGUI/imgui.h"
#include "../../Lib/ImGUI/imgui_internal.h"

namespace RSModsSdk {
	// Whether RSMods has an ImGui, and it is built as the plugin's is. False means no windows; the plugin still works.
	inline bool ImGuiMatches(const RSImGuiV1* host) {
		if (!Has(host, &RSImGuiV1::drawIdxSize))
			return false;

		const bool sameLayout = host->contextSize == sizeof(ImGuiContext) && host->drawVertSize == sizeof(ImDrawVert)
			&& host->drawIdxSize == sizeof(ImDrawIdx);
		return host->imguiVersionNum == IMGUI_VERSION_NUM && sameLayout;
	}

	// Render thread, first thing in every draw and font callback. Points the plugin's copy at RSMods' context and heap.
	inline void UseHostImGui(const RSImGuiV1& host) {
		void* allocate = nullptr;
		void* release = nullptr;
		void* user = nullptr;
		host.allocators(&allocate, &release, &user);

		ImGui::SetAllocatorFunctions(reinterpret_cast<ImGuiMemAllocFunc>(allocate), reinterpret_cast<ImGuiMemFreeFunc>(release), user);
		ImGui::SetCurrentContext(static_cast<ImGuiContext*>(host.context()));
	}
}
