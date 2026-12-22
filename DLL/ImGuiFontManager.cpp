#include "stdafx.h"
#include "ImGuiFontManager.hpp"
#include "ImGuiFontValidation.hpp"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace {
	struct Key {
		std::string face; // normalized: trimmed + lower-case
		int size;
		bool operator==(const Key& o) const { return size == o.size && face == o.face; }
	};

	struct KeyHash {
		size_t operator()(const Key& k) const {
			size_t h = std::hash<std::string>()(k.face);
			h ^= std::hash<int>()(k.size) + 0x9e3779b9 + (h << 6) + (h >> 2);
			return h;
		}
	};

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

	// One copy of the file per face, shared by every size baked from it. ok=false caches a GDI miss.
	struct FaceData {
		std::vector<char> bytes;
		int fontNo = 0;
		bool ok = false;
	};

	// ImGui 1.85 can't drop one font from the atlas, so bound it instead: past this many bakes a new
	// size reuses the face's nearest baked size, drawn scaled. The size slider bakes once per release.
	constexpr size_t kMaxBakedFonts = 8;
	// Above the setting's Range so it never bites normally; stops a hand-edited INI baking a huge atlas.
	constexpr int kMaxPixelHeight = 128;

	struct Pending {
		Key key;
		ImFont* font;
	};

	struct Manager {
		std::unordered_map<Key, ImFont*, KeyHash> fonts;
		// Atlas doesn't own the font bytes (FontDataOwnedByAtlas=false), and Build() re-reads them on
		// every rebuild, so keep them alive for the atlas lifetime.
		std::unordered_map<std::string, std::unique_ptr<FaceData>> faces;
		// Fonts added since the last Build, so a build that refuses one can take it back out.
		std::vector<Pending> pending;
		size_t baked = 0;
		bool dirty = false;
	};

	Manager& Mgr() {
		static Manager m;
		return m;
	}

	const FaceData& Face(Manager& m, const std::string& face, const std::string& faceNorm) {
		auto& data = m.faces[faceNorm];
		if (!data) {
			data = std::make_unique<FaceData>();
			data->ok = LoadFaceBytes(face, data->bytes, data->fontNo);
		}
		return *data;
	}

	// Closest size already baked for this face, or nullptr if none is.
	ImFont* NearestBaked(const Manager& m, const std::string& faceNorm, int pixelHeight) {
		ImFont* best = nullptr;
		int bestDistance = INT_MAX;
		for (const auto& [key, font] : m.fonts) {
			if (!font || key.face != faceNorm) continue;
			const int distance = std::abs(key.size - pixelHeight);
			if (distance < bestDistance) {
				best = font;
				bestDistance = distance;
			}
		}
		return best;
	}

	bool FontIsUsable(const ImFont* font) {
		return font && font->IsLoaded() && font->FontSize > 0.0f && font->FallbackGlyph;
	}

	// Takes a font the atlas could not build back out of it, with the config that made it.
	void RemoveFont(ImFontAtlas* atlas, ImFont* font) {
		for (int i = 0; i < atlas->ConfigData.Size; ++i) {
			if (atlas->ConfigData[i].DstFont != font) continue;

			atlas->ConfigData.erase(&atlas->ConfigData[i]);
			break;
		}
		atlas->Fonts.find_erase(font);
		IM_DELETE(font);
	}
}

ImFont* ImGuiHud::AcquireFont(const std::string& face, int pixelHeight) {
	pixelHeight = std::clamp(pixelHeight, 1, kMaxPixelHeight);
	Key key{ NormalizeFace(face), pixelHeight };

	Manager& m = Mgr();
	if (auto it = m.fonts.find(key); it != m.fonts.end())
		return it->second; // hit (possibly a cached nullptr miss)

	const FaceData& data = Face(m, face, key.face);
	if (!data.ok) {
		m.fonts.emplace(key, nullptr); // cache the miss so we don't hammer GDI every frame
		return nullptr;
	}
	if (m.baked >= kMaxBakedFonts)
		return NearestBaked(m, key.face, pixelHeight); // not cached, so the lookup stays nearest if sizes change

	ImFontConfig cfg;
	cfg.FontDataOwnedByAtlas = false; // we own the bytes (see Manager::faces)
	cfg.FontNo = data.fontNo;         // sub-font index for TTC collections
	ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
		const_cast<char*>(data.bytes.data()), static_cast<int>(data.bytes.size()),
		static_cast<float>(pixelHeight), &cfg);

	m.fonts.emplace(key, font);
	m.pending.push_back({ key, font });
	++m.baked;
	m.dirty = true;
	return font;
}

bool ImGuiHud::BuildAtlasIfDirty() {
	Manager& m = Mgr();
	if (!m.dirty) return false;
	m.dirty = false;

	ImFontAtlas* atlas = ImGui::GetIO().Fonts;
	const bool built = atlas->Build();
	const bool allUsable = built && std::all_of(m.pending.begin(), m.pending.end(),
		[](const Pending& p) { return FontIsUsable(p.font); });

	if (!allUsable) {
		// A failed build leaves the whole atlas empty, so take the new fonts back out and build
		// again: the menu font and every earlier face stay usable.
		for (const Pending& p : m.pending) {
			if (built && FontIsUsable(p.font)) continue;

			LOG_WARNING("(HUD) ImGui could not bake font '" << p.key.face << "'; using the default font" << std::endl);
			RemoveFont(atlas, p.font);
			m.fonts[p.key] = nullptr;
			if (auto face = m.faces.find(p.key.face); face != m.faces.end()) face->second->ok = false;
			--m.baked;
		}
		atlas->Build();
	}

	m.pending.clear();
	return true;
}
