#pragma once

#include <string>

struct ImFont;

// ImGui needs a font's actual bytes, so this resolves a user-selected face through GDI (same matching
// ID3DXFont used) and reads each face once.
namespace ImGuiHud {
	// The ImFont* for a face, added on first use; ImGui bakes its glyphs at whatever size they're drawn.
	// nullptr if GDI has no bytes for the face; caller falls back to the default font.
	ImFont* AcquireFont(const std::string& face);
}
