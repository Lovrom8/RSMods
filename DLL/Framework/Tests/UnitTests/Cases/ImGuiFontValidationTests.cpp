// Font bytes stb_truetype cannot read must be refused before they reach the ImGui atlas.
#include "ImGuiFontValidation.hpp"

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace ImGuiFontTests {
	using File = std::vector<unsigned char>;
	using namespace ImGuiFontValidation;

	void Put16(File& f, uint16_t v) {
		f.push_back(static_cast<unsigned char>(v >> 8));
		f.push_back(static_cast<unsigned char>(v));
	}

	void Put32(File& f, uint32_t v) {
		Put16(f, static_cast<uint16_t>(v >> 16));
		Put16(f, static_cast<uint16_t>(v));
	}

	void PutTag(File& f, const char (&tag)[5]) {
		for (int i = 0; i < 4; ++i) f.push_back(static_cast<unsigned char>(tag[i]));
	}

	struct Table {
		char tag[5];
		File body;
	};

	File Cmap(uint16_t platform, uint16_t encoding, uint16_t format) {
		File c;
		Put16(c, 0);
		Put16(c, 1);
		Put16(c, platform);
		Put16(c, encoding);
		Put32(c, 12);
		if (format == 12 || format == 13) {
			Put16(c, format);
			Put16(c, 0);
			Put32(c, 16);
			Put32(c, 0);
		}
		else {
			Put16(c, format);
			Put16(c, 16);
		}
		c.resize(c.size() + 8, 0);
		return c;
	}

	std::vector<Table> Tables(File cmap, bool outlines = true, bool postscript = false) {
		std::vector<Table> tables;
		if (!cmap.empty()) tables.push_back({ "cmap", std::move(cmap) });
		tables.push_back({ "head", File(54, 0) });
		tables.push_back({ "hhea", File(36, 0) });
		tables.push_back({ "hmtx", File(4, 0) });
		if (outlines && !postscript) {
			tables.push_back({ "glyf", File(4, 0) });
			tables.push_back({ "loca", File(4, 0) });
		}
		if (outlines && postscript) tables.push_back({ "CFF ", File(4, 0) });
		return tables;
	}

	// Appends one font to the file: its table directory, then its tables. Offsets count from the
	// start of the file, as they do inside a collection. Returns where the directory starts.
	uint32_t AppendFont(File& file, uint32_t version, const std::vector<Table>& tables) {
		const uint32_t dir = static_cast<uint32_t>(file.size());
		Put32(file, version);
		Put16(file, static_cast<uint16_t>(tables.size()));
		Put16(file, 0);
		Put16(file, 0);
		Put16(file, 0);

		uint32_t next = dir + 12 + static_cast<uint32_t>(tables.size()) * 16;
		for (const Table& table : tables) {
			PutTag(file, table.tag);
			Put32(file, 0);
			Put32(file, next);
			Put32(file, static_cast<uint32_t>(table.body.size()));
			next += static_cast<uint32_t>(table.body.size());
		}
		for (const Table& table : tables) file.insert(file.end(), table.body.begin(), table.body.end());
		return dir;
	}

	File Collection(std::vector<std::vector<Table>> fonts, std::vector<uint32_t>& directories) {
		File file;
		PutTag(file, "ttcf");
		Put32(file, 0x00010000);
		Put32(file, static_cast<uint32_t>(fonts.size()));
		const size_t offsetTable = file.size();
		file.resize(file.size() + fonts.size() * 4, 0);

		directories.clear();
		for (size_t i = 0; i < fonts.size(); ++i) {
			const uint32_t dir = AppendFont(file, 0x00010000, fonts[i]);
			directories.push_back(dir);
			for (int b = 0; b < 4; ++b) file[offsetTable + i * 4 + b] = static_cast<unsigned char>(dir >> (24 - 8 * b));
		}
		return file;
	}

	struct Encoding {
		uint16_t platform, encoding, format;
	};

	// A cmap with one encoding record per entry, in order, each pointing at its own subtable.
	// Formats 12 and 13 put a 32-bit length after a reserved field, format 14 (Unicode variation
	// sequences) right after the format.
	File CmapWith(const std::vector<Encoding>& encodings) {
		constexpr uint32_t kSubtableSize = 16;
		File c;
		Put16(c, 0);
		Put16(c, static_cast<uint16_t>(encodings.size()));

		const uint32_t first = 4 + static_cast<uint32_t>(encodings.size()) * 8;
		for (size_t i = 0; i < encodings.size(); ++i) {
			Put16(c, encodings[i].platform);
			Put16(c, encodings[i].encoding);
			Put32(c, first + static_cast<uint32_t>(i) * kSubtableSize);
		}

		for (const Encoding& e : encodings) {
			const size_t start = c.size();
			Put16(c, e.format);
			if (e.format == 12 || e.format == 13) {
				Put16(c, 0);
				Put32(c, kSubtableSize);
			}
			else if (e.format == 14) Put32(c, 10);
			else Put16(c, kSubtableSize);
			c.resize(start + kSubtableSize, 0);
		}
		return c;
	}

	bool Compatible(const File& file, int fontNo = 0) {
		return IsStbTruetypeCompatible(file, fontNo);
	}
}

using namespace ImGuiFontTests;

TEST(ImGuiFontValidation, AcceptsAStandaloneTrueTypeFont) {
	File file;
	AppendFont(file, 0x00010000, Tables(Cmap(3, 1, 4)));
	EXPECT_TRUE(Compatible(file));
}

TEST(ImGuiFontValidation, AcceptsAStandaloneCffFontWithFullUnicodeCmap) {
	File file;
	AppendFont(file, 0x4F54544F, Tables(Cmap(3, 10, 12), true, true));
	EXPECT_TRUE(Compatible(file));
}

TEST(ImGuiFontValidation, FindsEachFontOfACollectionByItsDirectoryOffset) {
	std::vector<uint32_t> directories;
	const File file = Collection({ Tables(Cmap(3, 1, 4)), Tables(Cmap(3, 1, 4)), Tables(Cmap(3, 1, 4)) }, directories);

	for (int i = 0; i < 3; ++i) {
		const auto index = ResolveTtcIndexByOffset(file, directories[i]);
		ASSERT_TRUE(index.has_value());
		EXPECT_EQ(*index, i);
		EXPECT_TRUE(Compatible(file, *index));
	}
	EXPECT_FALSE(ResolveTtcIndexByOffset(file, directories[1] + 1).has_value());
	EXPECT_FALSE(Compatible(file, 3));
	EXPECT_FALSE(Compatible(file, -1));
}

TEST(ImGuiFontValidation, RefusesACollectionSliceWithItsHeaderStripped) {
	// GetFontData with table 0 hands back the file from the selected font on, while the offsets in
	// it still count from the start of the collection.
	std::vector<uint32_t> directories;
	const File file = Collection({ Tables(Cmap(3, 1, 4)), Tables(Cmap(3, 1, 4)), Tables(Cmap(3, 1, 4)) }, directories);
	const File slice(file.begin() + directories[2], file.end());

	EXPECT_FALSE(Compatible(slice));
	EXPECT_FALSE(ResolveTtcIndexByOffset(slice, 0).has_value());
}

TEST(ImGuiFontValidation, JudgesTheLastUnicodeSubtableAsStbTruetypeUsesIt) {
	// stb_truetype walks every encoding record and keeps the last Unicode one. MS Gothic lists a
	// variation-sequence subtable (0/5, format 14) first and its Windows tables after it.
	File variationFirst;
	AppendFont(variationFirst, 0x00010000, Tables(CmapWith({ { 0, 5, 14 }, { 3, 1, 4 }, { 3, 10, 12 } })));
	EXPECT_TRUE(Compatible(variationFirst));

	// The other way round stb_truetype ends on format 14, which it cannot look glyphs up in.
	File variationLast;
	AppendFont(variationLast, 0x00010000, Tables(CmapWith({ { 3, 1, 4 }, { 0, 5, 14 } })));
	EXPECT_FALSE(Compatible(variationLast));

	// A record stb_truetype skips (symbol) after the Unicode one does not change its pick. Its
	// subtable is a format nothing reads, so choosing it by mistake fails the check.
	File symbolLast;
	AppendFont(symbolLast, 0x00010000, Tables(CmapWith({ { 3, 1, 4 }, { 3, 0, 2 } })));
	EXPECT_TRUE(Compatible(symbolLast));
}

TEST(ImGuiFontValidation, RefusesSymbolEncodedFonts) {
	File file;
	AppendFont(file, 0x00010000, Tables(Cmap(3, 0, 4)));
	EXPECT_FALSE(Compatible(file));
}

TEST(ImGuiFontValidation, RefusesFontsMissingATableStbTruetypeNeeds) {
	File noCmap, noOutlines;
	AppendFont(noCmap, 0x00010000, Tables({}));
	AppendFont(noOutlines, 0x00010000, Tables(Cmap(3, 1, 4), false));

	EXPECT_FALSE(Compatible(noCmap));
	EXPECT_FALSE(Compatible(noOutlines));
}

TEST(ImGuiFontValidation, RefusesTruncatedFontsAndUnknownCmapFormats) {
	File file;
	AppendFont(file, 0x00010000, Tables(Cmap(3, 1, 4)));
	file.resize(file.size() - 10);
	EXPECT_FALSE(Compatible(file));

	File format2;
	AppendFont(format2, 0x00010000, Tables(Cmap(3, 1, 2)));
	EXPECT_FALSE(Compatible(format2));

	EXPECT_FALSE(Compatible(File{}));
	EXPECT_FALSE(Compatible(File(3, 0)));
}

TEST(ImGuiFontValidation, RefusesUnknownFontVersions) {
	File file;
	AppendFont(file, 0x12345678, Tables(Cmap(3, 1, 4)));
	EXPECT_FALSE(Compatible(file));
}
