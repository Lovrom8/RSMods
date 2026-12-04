#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace Framework::CompositeGamepad {
	struct Collection {
		std::wstring_view path;
		bool usageKnown = false;
		uint16_t usagePage = 0;
		uint16_t usage = 0;
	};

	struct Interface {
		std::wstring_view hardware;
		std::wstring_view parent;
		unsigned int vid = 0, pid = 0, mi = 0, col = 0;
		bool valid = false;
	};

	inline wchar_t Lower(wchar_t c) noexcept {
		return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
	}

	inline bool Equal(std::wstring_view a, std::wstring_view b) noexcept {
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); ++i)
			if (Lower(a[i]) != Lower(b[i])) return false;
		return true;
	}

	inline bool Hex(std::wstring_view text, unsigned int& value) noexcept {
		value = 0;
		for (wchar_t c : text) {
			c = Lower(c);
			const int digit = c >= L'0' && c <= L'9' ? c - L'0'
				: c >= L'a' && c <= L'f' ? c - L'a' + 10 : -1;
			if (digit < 0) return false;
			value = value * 16 + static_cast<unsigned int>(digit);
		}
		return !text.empty();
	}

	// Windows HID collection paths share a parent instance, except for the final collection ordinal.
	inline Interface Parse(std::wstring_view path) noexcept {
		Interface result;
		if (path.size() < 8 || !Equal(path.substr(0, 8), LR"(\\?\hid#)")) return result;
		const size_t hardwareEnd = path.find(L'#', 8);
		if (hardwareEnd == path.npos) return result;
		const auto hardware = path.substr(8, hardwareEnd - 8);
		if (hardware.size() != 29 || !Equal(hardware.substr(0, 4), L"vid_")
			|| !Equal(hardware.substr(8, 5), L"&pid_")
			|| !Equal(hardware.substr(17, 4), L"&mi_")
			|| !Equal(hardware.substr(23, 4), L"&col")) return result;
		if (!Hex(hardware.substr(4, 4), result.vid) || !Hex(hardware.substr(13, 4), result.pid)
			|| !Hex(hardware.substr(21, 2), result.mi) || !Hex(hardware.substr(27), result.col))
			return result;

		const size_t instanceEnd = path.find(L'#', hardwareEnd + 1);
		if (instanceEnd == path.npos || instanceEnd + 1 == path.size()) return result;
		const auto instance = path.substr(hardwareEnd + 1, instanceEnd - hardwareEnd - 1);
		const size_t ordinal = instance.rfind(L'&');
		unsigned int ignored = 0;
		if (ordinal == instance.npos || ordinal == 0 || instance.size() - ordinal != 5
			|| !Hex(instance.substr(ordinal + 1), ignored)) return result;
		result.hardware = hardware.substr(0, 23);
		result.parent = instance.substr(0, ordinal);
		result.valid = true;
		return result;
	}

	inline bool Sibling(std::wstring_view a, std::wstring_view b) noexcept {
		const auto first = Parse(a), second = Parse(b);
		return first.valid && second.valid && first.col != second.col
			&& Equal(first.hardware, second.hardware) && Equal(first.parent, second.parent);
	}

	inline bool IsGamepad(const Collection& device) noexcept {
		return device.usageKnown && device.usagePage == 1 && (device.usage == 4 || device.usage == 5);
	}

	inline bool ShouldSkip(const Collection& device, std::span<const Collection> collections,
		bool enumerationComplete) noexcept {
		if (!IsGamepad(device) || !Parse(device.path).valid || !enumerationComplete) return false;
		bool keyboardOrMouse = false;
		for (const auto& sibling : collections) {
			if (!Sibling(device.path, sibling.path)) continue;
			if (!sibling.usageKnown) return false;
			keyboardOrMouse = keyboardOrMouse || (sibling.usagePage == 1
				&& (sibling.usage == 6 || sibling.usage == 2));
		}
		return keyboardOrMouse;
	}
}
