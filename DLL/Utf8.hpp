#pragma once

#include <Windows.h>
#include <string>
#include <string_view>

inline std::string ToUtf8(std::wstring_view text) {
	if (text.empty())
		return {};

	const int length = static_cast<int>(text.size());
	const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
	std::string out(size > 0 ? size : 0, '\0');
	if (size > 0)
		WideCharToMultiByte(CP_UTF8, 0, text.data(), length, out.data(), size, nullptr, nullptr);

	return out;
}

inline std::wstring FromUtf8(std::string_view text) {
	if (text.empty())
		return {};

	const int length = static_cast<int>(text.size());
	const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
	std::wstring out(size > 0 ? size : 0, L'\0');
	if (size > 0)
		MultiByteToWideChar(CP_UTF8, 0, text.data(), length, out.data(), size);

	return out;
}
