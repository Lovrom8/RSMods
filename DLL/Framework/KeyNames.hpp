#pragma once

#include <string_view>

namespace Framework {
	// The Windows virtual-key code for a name RSMods.ini stores a key bind as ("A", "VK_F9"), 0 if it isn't one.
	// Key binds use these codes on every platform; a host maps its own key codes onto them.
	unsigned int VirtualKeyFromName(std::string_view name);

	// The RSMods.ini name for a virtual-key code, empty if it has none. A code with several names (0x15, 0x19)
	// always gives the first in name order. The view stays valid for the life of the process.
	std::string_view NameFromVirtualKey(unsigned int virtualKey);
}
