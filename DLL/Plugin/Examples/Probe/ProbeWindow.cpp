#include "ProbeWindow.hpp"

#include <d3d9.h>

#include "../../../Lib/ImGUI/imgui.h"

#include <cstdint>
#include <cstring>
#include <string>

namespace Probe {
	namespace {
		constexpr int kTextureSize = 32;
		constexpr ImVec4 kGreen(0.40f, 0.85f, 0.40f, 1.0f);
		constexpr ImVec4 kRed(0.95f, 0.40f, 0.40f, 1.0f);
		constexpr ImVec4 kGrey(0.60f, 0.60f, 0.60f, 1.0f);
		constexpr ImVec4 kWhite(1.0f, 1.0f, 1.0f, 1.0f);

		ImVec4 ColorOf(State state) {
			switch (state) {
			case State::Passed: return kGreen;
			case State::Failed: return kRed;
			case State::Skipped: return kGrey;
			default: return kWhite;
			}
		}

		// The host's ImGui is a copy of its own, so this one's globals have to point at the host's context and heap.
		void UseHostContext(const RSImGuiV1& imgui) {
			void* allocate = nullptr;
			void* release = nullptr;
			void* user = nullptr;
			imgui.allocators(&allocate, &release, &user);

			ImGui::SetAllocatorFunctions(reinterpret_cast<ImGuiMemAllocFunc>(allocate),
				reinterpret_cast<ImGuiMemFreeFunc>(release), user);
			ImGui::SetCurrentContext(static_cast<ImGuiContext*>(imgui.context()));
		}

		// D3DPOOL_MANAGED, so the game's device can still be reset. Null when the device refuses.
		IDirect3DTexture9* CreateCheckerboard(IDirect3DDevice9* device) {
			IDirect3DTexture9* texture = nullptr;
			if (FAILED(device->CreateTexture(kTextureSize, kTextureSize, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)))
				return nullptr;

			D3DLOCKED_RECT locked{};
			if (FAILED(texture->LockRect(0, &locked, nullptr, 0))) {
				texture->Release();
				return nullptr;
			}

			for (int y = 0; y < kTextureSize; ++y) {
				auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(locked.pBits) + y * locked.Pitch);
				for (int x = 0; x < kTextureSize; ++x)
					row[x] = (x / 8 + y / 8) % 2 == 0 ? 0xFFFF8000u : 0xFF0080FFu;
			}
			texture->UnlockRect(0);
			return texture;
		}
	}

	void Window::Register(const RSModsSdk::Context& ctx) {
		imgui_ = ctx.Host().imgui;
		const bool usable = RSModsSdk::Has(imgui_, &RSImGuiV1::device) && imgui_->imguiVersionNum == IMGUI_VERSION_NUM;
		if (!usable) {
			for (const Check check : { Check::ImGui, Check::Texture, Check::Typing })
				report_.Settle(check, State::Skipped, "this RSMods has another ImGui");
			return;
		}

		RSMenuDesc overlay{};
		overlay.structSize = sizeof(overlay);
		overlay.id = RSModsSdk::Str("probe");
		overlay.draw = &DrawOverlay;
		overlay.user = this;
		if (imgui_->registerOverlay(ctx.Raw(), &overlay) != RSOk)
			report_.Settle(Check::ImGui, State::Failed, "the overlay was refused");
	}

	RSResult RSCALL Window::DrawOverlay(void* self) {
		try {
			static_cast<Window*>(self)->Draw();
			return RSOk;
		}
		catch (...) {
			return RSErr;
		}
	}

	void Window::Draw() {
		if (!open_)
			return;

		UseHostContext(*imgui_);
		if (!IMGUI_CHECKVERSION()) {
			report_.Settle(Check::ImGui, State::Failed, "its ImGui was built differently");
			return;
		}
		report_.Settle(Check::ImGui, State::Passed);

		// The game keeps the arrow keys and Enter, so they mustn't move through this window as well.
		imgui_->claimInput();
		constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing
			| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
		ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("RSMods probe", nullptr, kFlags)) {
			DrawTexture();
			DrawTyping();
			DrawChecks();
		}
		ImGui::End();
	}

	void Window::DrawTexture() {
		auto* device = static_cast<IDirect3DDevice9*>(imgui_->device());
		if (!texture_ && device)
			texture_ = CreateCheckerboard(device);

		report_.Settle(Check::Texture, texture_ != nullptr, texture_ ? "" : "no device or no texture");
		if (!texture_)
			return;

		ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<std::intptr_t>(texture_)), ImVec2(kTextureSize, kTextureSize));
		ImGui::SameLine();
		ImGui::TextUnformatted("An orange and blue checkerboard.");
	}

	void Window::DrawTyping() {
		ImGui::SetNextItemWidth(180);
		ImGui::InputText("Type \"probe\"; the game shouldn't react", typed_, sizeof(typed_));
		if (std::strcmp(typed_, "probe") == 0)
			report_.Settle(Check::Typing, State::Passed);
	}

	void Window::DrawChecks() {
		const Results results = report_.Snapshot();
		for (std::size_t i = 0; i < results.size(); ++i) {
			ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(results[i].state));
			ImGui::TextUnformatted(Line(i, results[i]).c_str());
			ImGui::PopStyleColor();

			const bool unanswered = IsQuestion(static_cast<Check>(i)) && results[i].state == State::Waiting;
			if (unanswered && results[static_cast<std::size_t>(Check::Seek)].state != State::Waiting)
				DrawQuestion(i);
		}
	}

	void Window::DrawQuestion(std::size_t index) {
		ImGui::PushID(static_cast<int>(index));
		ImGui::SameLine();
		if (ImGui::SmallButton("Yes"))
			report_.Settle(static_cast<Check>(index), State::Passed, "yes");
		ImGui::SameLine();
		if (ImGui::SmallButton("No"))
			report_.Settle(static_cast<Check>(index), State::Failed, "no");
		ImGui::PopID();
	}
}
