#include "stdafx.h"
#include "ImGuiFontManager.hpp"
#include "ImGuiFontValidation.hpp"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace {
	std::string NormalizeFace(std::string s) {
		auto not_space = [](int c) { return !std::isspace(c); };
		s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
		s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
		std::transform(s.begin(), s.end(), s.begin(),
			[](unsigned char c) { return char(std::tolower(c)); });
		return s;
	}

	std::span<const unsigned char> AsBytes(const std::vector<char>& data) {
		return { reinterpret_cast<const unsigned char*>(data.data()), data.size() };
	}

	// GetFontData with a zero table returns the file from the selected font's table directory on.
	// For a collection that drops the 'ttcf' header, while every table offset in it still counts
	// from the start of the whole file. The 'ttcf' table is the whole file, so the difference of the
	// two sizes is exactly where the selected font's directory sits in the collection.
	bool ReadFace(HDC hdc, std::vector<char>& out, int& fontNo) {
		constexpr DWORD kTtcfTag = 0x66637474; // 'ttcf' as GetFontData reads a tag
		const DWORD sliceSize = GetFontData(hdc, 0, 0, nullptr, 0);
		if (sliceSize == GDI_ERROR || sliceSize == 0) return false;

		const DWORD collectionSize = GetFontData(hdc, kTtcfTag, 0, nullptr, 0);
		if (collectionSize != GDI_ERROR && collectionSize > 0) {
			if (sliceSize > collectionSize) return false;

			out.resize(collectionSize);
			if (GetFontData(hdc, kTtcfTag, 0, out.data(), collectionSize) != collectionSize) return false;

			const auto index = ImGuiFontValidation::ResolveTtcIndexByOffset(AsBytes(out), collectionSize - sliceSize);
			if (!index) return false;

			fontNo = *index;
			return true;
		}

		out.resize(sliceSize);
		return GetFontData(hdc, 0, 0, out.data(), sliceSize) == sliceSize;
	}

	// Raw font-file bytes GDI resolves for `face`. The HFONT height is irrelevant - it only selects the
	// typeface; ImGui sizes the glyphs. fontNo is the sub-font ImGui should pick. False if GDI has no
	// byte data for the face or stb_truetype could not read it, so the caller falls back to the default font.
	bool LoadFaceBytes(const std::string& face, std::vector<char>& out, int& fontNo) {
		fontNo = 0;
		HFONT hFont = CreateFontA(0, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
			DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
			DEFAULT_PITCH | FF_DONTCARE, face.c_str());
		if (!hFont) return false;

		HDC hdc = CreateCompatibleDC(nullptr);
		if (!hdc) { DeleteObject(hFont); return false; }
		HGDIOBJ old = SelectObject(hdc, hFont);

		const bool read = ReadFace(hdc, out, fontNo);

		SelectObject(hdc, old);
		DeleteDC(hdc);
		DeleteObject(hFont);

		if (read && ImGuiFontValidation::IsStbTruetypeCompatible(AsBytes(out), fontNo)) return true;

		out.clear();
		LOG_WARNING("(HUD) Font '" << face << "' cannot be read by ImGui; using the default font" << std::endl);
		return false;
	}

	// ImGui reads the bytes whenever it bakes a new size or glyph, so they live as long as the atlas.
	struct Face {
		std::vector<char> bytes;
		ImFont* font = nullptr;  // nullptr caches a GDI miss, so it isn't asked again every frame
	};

	// By normalized name: trimmed and lower-case.
	std::unordered_map<std::string, std::unique_ptr<Face>> g_faces;

	std::unique_ptr<Face> LoadFace(const std::string& name) {
		auto face = std::make_unique<Face>();
		int fontNo = 0;
		if (!LoadFaceBytes(name, face->bytes, fontNo))
			return face;

		ImFontConfig config;
		config.FontDataOwnedByAtlas = false;
		config.FontNo = fontNo;  // sub-font index for TTC collections
		face->font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
			face->bytes.data(), static_cast<int>(face->bytes.size()), 0.0f, &config);

		if (!face->font)
			LOG_WARNING("(HUD) ImGui could not load font '" << name << "'; using the default font" << std::endl);
		return face;
	}
}

ImFont* ImGuiHud::AcquireFont(const std::string& face) {
	auto& loaded = g_faces[NormalizeFace(face)];
	if (!loaded)
		loaded = LoadFace(face);

	return loaded->font;
}
