#pragma once

namespace GameOverlay {
	// Two phases around Menu::RenderImGuiMenu's ImGui frame, so reading font files stays out of the frame.
	void PrepareImGuiHud(); // before NewFrame: snapshot HUD, load faces it hasn't used yet
	void DrawImGuiHud();    // inside frame: emit text into the background draw list
}
