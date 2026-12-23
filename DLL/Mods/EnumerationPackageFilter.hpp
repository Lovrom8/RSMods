#pragma once

#include <array>
#include <algorithm>
#include <string_view>

namespace EnumerationPackageFilter {
	inline bool HasPsarcSuffix(std::wstring_view name) {
		constexpr std::wstring_view suffix = L".psarc";
		if (name.size() < suffix.size())
			return false;
		for (size_t i = 0; i < suffix.size(); ++i) {
			wchar_t c = name[name.size() - suffix.size() + i];
			if (c >= L'A' && c <= L'Z')
				c += L'a' - L'A';
			if (c != suffix[i])
				return false;
		}
		return true;
	}

	// RS Extended Range packages use PSXR so a game without that mod never loads them.
	inline bool HasPsarcMagic(const unsigned char* bytes, size_t size) {
		constexpr std::array<unsigned char, 4> magic{ 'P', 'S', 'A', 'R' };
		constexpr std::array<unsigned char, 4> extendedMagic{ 'P', 'S', 'X', 'R' };
		return size >= magic.size() && (std::equal(magic.begin(), magic.end(), bytes)
			|| std::equal(extendedMagic.begin(), extendedMagic.end(), bytes));
	}
}
