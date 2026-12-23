#pragma once

#include <atomic>
#include <d3d9.h>
#include <windows.h>

namespace Menu
{
	inline bool ImGuiInit = false;
	inline std::atomic<bool> menuEnabled = false; // Do we show the user the ImGUI settings menu? Toggled on MainThread, read by the window and render threads.

	void Init(IDirect3DDevice9* pDevice, LONG_PTR WndProc);
	void RenderImGuiMenu();
	bool IsOverlayCall();

	// Any thread. Whether ImGui gets the mouse and keyboard: the menu is open, or an overlay claimed them.
	bool InputWanted();

	// Window thread. Both queue input for the next ImGui frame, which the render thread may be starting meanwhile.
	// HandleMessage returns true for a message the game must not get.
	bool HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	void UpdateMousePosition(HWND window);
}
