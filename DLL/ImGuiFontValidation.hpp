#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Checks font bytes the way stb_truetype will read them, so a font it cannot parse is refused
// before it reaches the ImGui atlas. Reads are bounds-checked and the format is big-endian.
namespace ImGuiFontValidation {
	using Bytes = std::span<const unsigned char>;

	inline bool ReadU16(Bytes data, size_t offset, uint16_t& value) {
		if (offset > data.size() || data.size() - offset < 2) return false;

		value = static_cast<uint16_t>((data[offset] << 8) | data[offset + 1]);
		return true;
	}

	inline bool ReadU32(Bytes data, size_t offset, uint32_t& value) {
		if (offset > data.size() || data.size() - offset < 4) return false;

		value = (uint32_t(data[offset]) << 24) | (uint32_t(data[offset + 1]) << 16)
			| (uint32_t(data[offset + 2]) << 8) | uint32_t(data[offset + 3]);
		return true;
	}

	inline bool TagEquals(Bytes data, size_t offset, const char (&tag)[5]) {
		if (offset > data.size() || data.size() - offset < 4) return false;

		for (size_t i = 0; i < 4; ++i)
			if (data[offset + i] != static_cast<unsigned char>(tag[i])) return false;
		return true;
	}

	// The sub-font of a 'ttcf' collection whose table directory starts at subfontOffset.
	inline std::optional<int> ResolveTtcIndexByOffset(Bytes data, uint32_t subfontOffset) {
		constexpr size_t kNumFontsField = 8, kOffsetTable = 12;
		if (!TagEquals(data, 0, "ttcf")) return std::nullopt;

		uint32_t numFonts = 0;
		if (!ReadU32(data, kNumFontsField, numFonts) || numFonts == 0) return std::nullopt;
		if (numFonts > (data.size() - kOffsetTable) / 4) return std::nullopt;

		for (uint32_t i = 0; i < numFonts; ++i) {
			uint32_t offset = 0;
			if (!ReadU32(data, kOffsetTable + size_t(i) * 4, offset)) return std::nullopt;
			if (offset == subfontOffset) return static_cast<int>(i);
		}
		return std::nullopt;
	}

	namespace detail {
		struct Table {
			size_t offset = 0;
			size_t length = 0;
			bool present = false;
		};

		inline bool FontDirectory(Bytes data, int fontNo, size_t& fontDir) {
			fontDir = 0;
			if (fontNo < 0) return false;
			if (!TagEquals(data, 0, "ttcf")) return fontNo == 0;

			uint32_t numFonts = 0, offset = 0;
			if (!ReadU32(data, 8, numFonts) || uint32_t(fontNo) >= numFonts) return false;
			if (!ReadU32(data, 12 + size_t(fontNo) * 4, offset)) return false;

			fontDir = offset;
			return true;
		}

		// stb_truetype walks every encoding record and keeps the last one it recognises (Windows Unicode,
		// or any Unicode-platform record), so judge that one. A font that lists a variation-sequence
		// subtable (0/5, format 14) before its Windows tables, as MS Gothic does, still reads fine.
		inline bool CmapIsUsable(Bytes data, const Table& cmap) {
			uint16_t count = 0;
			if (!ReadU16(data, cmap.offset + 2, count)) return false;
			if (4 + size_t(count) * 8 > cmap.length) return false;

			size_t indexMap = 0;
			for (uint16_t i = 0; i < count; ++i) {
				const size_t record = cmap.offset + 4 + size_t(i) * 8;
				uint16_t platform = 0, encoding = 0;
				uint32_t subtable = 0;
				if (!ReadU16(data, record, platform) || !ReadU16(data, record + 2, encoding)
					|| !ReadU32(data, record + 4, subtable)) return false;

				const bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
				if (unicode) indexMap = cmap.offset + subtable;
			}
			if (indexMap == 0 || indexMap + 2 > data.size()) return false;

			uint16_t format = 0;
			if (!ReadU16(data, indexMap, format)) return false;
			if (format == 0 || format == 4 || format == 6) {
				uint16_t length = 0;
				return ReadU16(data, indexMap + 2, length) && length >= 6
					&& indexMap + length <= data.size();
			}
			if (format == 12 || format == 13) {
				uint32_t length = 0;
				return ReadU32(data, indexMap + 4, length) && length >= 16
					&& indexMap + length <= data.size();
			}
			return false;
		}
	}

	// True when stb_truetype can open this font and look up a glyph without reading past the buffer.
	inline bool IsStbTruetypeCompatible(Bytes data, int fontNo) {
		constexpr size_t kDirectoryHeader = 12, kTableRecord = 16;

		size_t fontDir = 0;
		if (!detail::FontDirectory(data, fontNo, fontDir)) return false;

		uint32_t version = 0;
		if (!ReadU32(data, fontDir, version)) return false;
		if (version != 0x00010000 && version != 0x4F54544F && version != 0x74727565) return false;

		uint16_t numTables = 0;
		if (!ReadU16(data, fontDir + 4, numTables) || numTables == 0) return false;
		if (fontDir + kDirectoryHeader + size_t(numTables) * kTableRecord > data.size()) return false;

		detail::Table cmap, head, hhea, hmtx, glyf, loca, cff;
		for (uint16_t i = 0; i < numTables; ++i) {
			const size_t record = fontDir + kDirectoryHeader + size_t(i) * kTableRecord;
			uint32_t offset = 0, length = 0;
			if (!ReadU32(data, record + 8, offset) || !ReadU32(data, record + 12, length)) return false;
			if (offset > data.size() || length > data.size() - offset) return false;

			const detail::Table table{ offset, length, true };
			if (TagEquals(data, record, "cmap")) cmap = table;
			else if (TagEquals(data, record, "head")) head = table;
			else if (TagEquals(data, record, "hhea")) hhea = table;
			else if (TagEquals(data, record, "hmtx")) hmtx = table;
			else if (TagEquals(data, record, "glyf")) glyf = table;
			else if (TagEquals(data, record, "loca")) loca = table;
			else if (TagEquals(data, record, "CFF ")) cff = table;
		}

		if (!cmap.present || cmap.length < 4 || !head.present || head.length < 54) return false;
		if (!hhea.present || hhea.length < 36 || !hmtx.present || hmtx.length < 4) return false;
		if (!(glyf.present && loca.present) && !cff.present) return false;

		return detail::CmapIsUsable(data, cmap);
	}
}
