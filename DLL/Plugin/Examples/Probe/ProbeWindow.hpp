#pragma once

#include "../../include/RSModsSdk.hpp"
#include "ProbeReport.hpp"

#include <atomic>

// The probe's window, drawn as an overlay through rsmods.imgui.
namespace Probe {
	class Window {
	public:
		explicit Window(Report& report)
			: report_(report) {}

		// From OnInitialize. Settles the ImGui checks as skipped when this host's ImGui can't be used.
		void Register(const RSModsSdk::Context& ctx);

		void SetOpen(bool open) { open_ = open; }
		void Toggle() { open_ = !open_; }

	private:
		Report& report_;
		std::atomic<bool> open_{ true };
		const RSImGuiV1* imgui_ = nullptr;

		// Render thread only.
		void* texture_ = nullptr;
		char typed_[32] = {};

		static RSResult RSCALL DrawOverlay(void* self);
		void Draw();
		void DrawTexture();
		void DrawTyping();
		void DrawChecks();
		void DrawQuestion(std::size_t index);
	};
}
