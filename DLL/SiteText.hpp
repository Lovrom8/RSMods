#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// The byte text both site tables use: two-digit hex bytes separated by spaces, and @hex for a 32-bit pointer.
namespace SiteText {
	inline int HexDigit(char c) {
		if (c >= '0' && c <= '9')
			return c - '0';
		if (c >= 'A' && c <= 'F')
			return c - 'A' + 10;
		if (c >= 'a' && c <= 'f')
			return c - 'a' + 10;
		return -1;
	}

	// The value of 1 to maxDigits hex digits; nothing if there are none, too many, or a non-hex character.
	inline std::optional<uint32_t> ParseHex(std::string_view digits, size_t maxDigits) {
		if (digits.empty() || digits.size() > maxDigits)
			return std::nullopt;

		uint32_t value = 0;
		for (const char c : digits) {
			const int digit = HexDigit(c);
			if (digit < 0)
				return std::nullopt;
			value = value * 16 + static_cast<uint32_t>(digit);
		}

		return value;
	}

	inline void AppendLittleEndian(uint32_t value, std::vector<unsigned char>& out) {
		for (int shift = 0; shift < 32; shift += 8)
			out.push_back(static_cast<unsigned char>(value >> shift));
	}

	// Appends one token: @hex as the pointer base + hex, anything else as a single two-digit byte.
	inline bool AppendToken(std::string_view token, uint32_t base, std::vector<unsigned char>& out) {
		if (token.front() == '@') {
			const auto offset = ParseHex(token.substr(1), 8);
			if (!offset)
				return false;

			AppendLittleEndian(base + *offset, out);
			return true;
		}

		if (token.size() != 2)
			return false;
		const auto byte = ParseHex(token, 2);
		if (!byte)
			return false;

		out.push_back(static_cast<unsigned char>(*byte));
		return true;
	}

	// Expands the text into out. False on a malformed token or text with no bytes.
	inline bool Expand(const char* text, uint32_t base, std::vector<unsigned char>& out) {
		out.clear();

		std::string_view rest = text;
		while (!rest.empty()) {
			const size_t space = rest.find(' ');
			const std::string_view token = rest.substr(0, space);
			rest = space == std::string_view::npos ? std::string_view{} : rest.substr(space + 1);

			if (!token.empty() && !AppendToken(token, base, out))
				return false;
		}

		return !out.empty();
	}
}
