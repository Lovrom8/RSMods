#include "../CompositeGamepadPolicy.hpp"

#include <iostream>
#include <string>

using namespace Framework::CompositeGamepad;

namespace {
	int g_failures = 0;
	void Check(const char* name, bool ok) {
		std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << '\n';
		if (!ok) ++g_failures;
	}

	std::wstring Path(const wchar_t* collection, const wchar_t* interfaceId = L"01",
		const wchar_t* parent = L"8&180f1c9b&0", const wchar_t* pid = L"e3de") {
		return std::wstring(LR"(\\?\hid#vid_342d&pid_)") + pid + L"&mi_" + interfaceId
			+ L"&col" + collection + L"#" + parent + L"&0005#{4d1e55b2-f16f-11cf-88cb-001111000030}";
	}
}

int main() {
	const auto gamepad = Path(L"06"), keyboard = Path(L"01"), mouse = Path(L"02");
	Collection device{ gamepad, true, 1, 5 };
	Collection siblings[] = { { keyboard, true, 1, 6 }, { mouse, true, 1, 2 } };
	Check("GMMK gamepad with keyboard sibling", ShouldSkip(device, { siblings, 1 }, true));
	Check("GMMK gamepad with mouse sibling", ShouldSkip(device, { siblings + 1, 1 }, true));
	device.usage = 4;
	Check("composite joystick", ShouldSkip(device, siblings, true));
	device.usage = 5;
	const auto upper = std::wstring(LR"(\\?\HID#VID_342D&PID_E3DE&MI_01&COL01#8&180F1C9B&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})");
	Collection upperSibling{ upper, true, 1, 6 };
	Check("case and collection ordinal differ", ShouldSkip(device, { &upperSibling, 1 }, true));

	Collection vjoy[] = { { keyboard, true, 1, 4 }, { mouse, true, 1, 5 } };
	Check("multi-COL joysticks without keyboard or mouse stay", !ShouldSkip(device, vjoy, true));
	const std::wstring vjoyPath = LR"(\\?\hid#vid_1234&pid_bead&col01#2&12345678&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	const std::wstring vjoyOther = LR"(\\?\hid#vid_1234&pid_bead&col02#2&12345678&0&0001#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	Collection vjoySibling{ vjoyOther, true, 1, 4 };
	Check("vJoy multi-COL paths stay", !ShouldSkip({ vjoyPath, true, 1, 4 }, { &vjoySibling, 1 }, true));
	const auto otherGamepad = Path(L"06", L"01", L"8&180f1c9b&0", L"1234");
	const auto otherKeyboard = Path(L"01", L"01", L"8&180f1c9b&0", L"1234");
	Collection otherSibling{ otherKeyboard, true, 1, 6 };
	Check("class rule has no product allowlist", ShouldSkip({ otherGamepad, true, 1, 5 }, { &otherSibling, 1 }, true));
	const std::wstring plain = LR"(\\?\hid#vid_045e&pid_028e#7&123&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	Check("plain controller stays", !ShouldSkip({ plain, true, 1, 5 }, siblings, true));
	Check("no siblings stays", !ShouldSkip(device, {}, true));
	Check("incomplete enumeration stays", !ShouldSkip(device, siblings, false));
	Check("missing HID path stays", !ShouldSkip({ {}, true, 1, 5 }, siblings, true));
	Check("short DIDEVICEINSTANCE usage stays", !ShouldSkip({ gamepad, false, 1, 5 }, siblings, true));
	Check("non-desktop usage stays", !ShouldSkip({ gamepad, true, 2, 5 }, siblings, true));
	Check("keyboard candidate stays", !ShouldSkip({ gamepad, true, 1, 6 }, siblings, true));
	Check("mouse candidate stays", !ShouldSkip({ gamepad, true, 1, 2 }, siblings, true));
	siblings[1].usageKnown = false;
	Check("unreadable vendor sibling plus readable keyboard skips", ShouldSkip(device, siblings, true));
	siblings[0].usageKnown = false;
	Check("only unreadable siblings stay", !ShouldSkip(device, siblings, true));
	Check("single unreadable sibling stays", !ShouldSkip(device, { siblings, 1 }, true));

	const auto otherMi = Path(L"01", L"02"), otherPid = Path(L"01", L"01", L"8&180f1c9b&0", L"e3df");
	const auto otherUnit = Path(L"01", L"01", L"8&abcdef12&0");
	for (const auto* path : { &otherMi, &otherPid, &otherUnit, &gamepad }) {
		Collection unrelated{ *path, true, 1, 6 };
		Check("different interface, device or same collection stays", !ShouldSkip(device, { &unrelated, 1 }, true));
	}
	const auto badCol = Path(L"XX"), badMi = Path(L"01", L"GG");
	Check("malformed collection stays", !ShouldSkip({ badCol, true, 1, 5 }, siblings, true));
	Check("malformed interface stays", !ShouldSkip({ badMi, true, 1, 5 }, siblings, true));
	Check("truncated path stays", !ShouldSkip({ gamepad.substr(0, 20), true, 1, 5 }, siblings, true));
	Collection vendor{ keyboard, true, 0xFF00, 6 };
	Check("vendor usage sibling stays", !ShouldSkip(device, { &vendor, 1 }, true));
	return g_failures ? 1 : 0;
}
