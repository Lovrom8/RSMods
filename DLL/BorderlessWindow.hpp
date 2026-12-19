#pragma once

namespace BorderlessWindow {
	struct Size {
		long width;
		long height;
	};

	constexpr Size TargetSize(Size monitor, Size client, Size window, Size physical) {
		// Keep a desktop-sized game client or window when Windows reports a smaller logical desktop.
		const bool nativeClient = client.width == physical.width && client.height == physical.height;
		const bool nativeWindow = window.width == physical.width && window.height == physical.height;
		const bool covers = physical.width >= monitor.width && physical.height >= monitor.height;
		return (nativeClient || nativeWindow) && covers ? physical : monitor;
	}
}
