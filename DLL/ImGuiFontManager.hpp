#pragma once

#include <string>

struct ImFont;

// ImGui bakes glyphs into an atlas at fixed (face, size) pairs, so a user-selected font face has to
// be resolved to actual font bytes and baked. This resolves the face through GDI (same matching
// ID3DXFont used) and caches the result by (face, size), reading each face's bytes once.
namespace ImGuiHud {
	// Baked ImFont* for (face, pixelHeight), baked on first use. nullptr if GDI has no bytes for the
	// face; caller falls back to the default font. A new bake flips the atlas-dirty flag. Once the
	// bake cap is reached a new size gets the face's nearest baked font, so draw at the size asked for.
	ImFont* AcquireFont(const std::string& face, int pixelHeight);

	// Builds the atlas if a new face was baked since the last call, and returns true when it did:
	// caller must invalidate the backend font texture before ImGui::NewFrame(). A font ImGui cannot
	// build is taken back out and its face falls back to the default font.
	bool BuildAtlasIfDirty();
}
