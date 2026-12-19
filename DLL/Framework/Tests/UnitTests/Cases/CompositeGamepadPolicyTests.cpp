#include "Framework/CompositeGamepadPolicy.hpp"

#include <string>

using namespace Framework::CompositeGamepad;

namespace {
	std::wstring Path(const wchar_t* collection, const wchar_t* interfaceId = L"01",
		const wchar_t* parent = L"8&180f1c9b&0", const wchar_t* pid = L"e3de") {
		return std::wstring(LR"(\\?\hid#vid_342d&pid_)") + pid + L"&mi_" + interfaceId
			+ L"&col" + collection + L"#" + parent + L"&0005#{4d1e55b2-f16f-11cf-88cb-001111000030}";
	}

	// The GMMK's gamepad collection and its keyboard and mouse siblings on the same interface.
	class CompositeGamepadPolicy : public testing::Test {
	protected:
		const std::wstring gamepad = Path(L"06");
		const std::wstring keyboard = Path(L"01");
		const std::wstring mouse = Path(L"02");
		Collection device{ gamepad, true, 1, 5 };
		Collection siblings[2] = { { keyboard, true, 1, 6 }, { mouse, true, 1, 2 } };
	};
}

TEST_F(CompositeGamepadPolicy, SkipsGamepadWithKeyboardOrMouseSibling) {
	EXPECT_TRUE((ShouldSkip(device, { siblings, 1 }, true))) << "GMMK gamepad with keyboard sibling";
	EXPECT_TRUE((ShouldSkip(device, { siblings + 1, 1 }, true))) << "GMMK gamepad with mouse sibling";
	device.usage = 4;
	EXPECT_TRUE(ShouldSkip(device, siblings, true)) << "composite joystick";
	device.usage = 5;
	const auto upper = std::wstring(LR"(\\?\HID#VID_342D&PID_E3DE&MI_01&COL01#8&180F1C9B&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})");
	Collection upperSibling{ upper, true, 1, 6 };
	EXPECT_TRUE((ShouldSkip(device, { &upperSibling, 1 }, true))) << "case and collection ordinal differ";
}

TEST_F(CompositeGamepadPolicy, KeepsOtherDevices) {
	Collection vjoy[] = { { keyboard, true, 1, 4 }, { mouse, true, 1, 5 } };
	EXPECT_TRUE(!ShouldSkip(device, vjoy, true)) << "multi-COL joysticks without keyboard or mouse stay";
	const std::wstring vjoyPath = LR"(\\?\hid#vid_1234&pid_bead&col01#2&12345678&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	const std::wstring vjoyOther = LR"(\\?\hid#vid_1234&pid_bead&col02#2&12345678&0&0001#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	Collection vjoySibling{ vjoyOther, true, 1, 4 };
	EXPECT_TRUE((!ShouldSkip({ vjoyPath, true, 1, 4 }, { &vjoySibling, 1 }, true))) << "vJoy multi-COL paths stay";
	const auto otherGamepad = Path(L"06", L"01", L"8&180f1c9b&0", L"1234");
	const auto otherKeyboard = Path(L"01", L"01", L"8&180f1c9b&0", L"1234");
	Collection otherSibling{ otherKeyboard, true, 1, 6 };
	EXPECT_TRUE((ShouldSkip({ otherGamepad, true, 1, 5 }, { &otherSibling, 1 }, true))) << "class rule has no product allowlist";
	const std::wstring plain = LR"(\\?\hid#vid_045e&pid_028e#7&123&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030})";
	EXPECT_TRUE((!ShouldSkip({ plain, true, 1, 5 }, siblings, true))) << "plain controller stays";
	EXPECT_TRUE((!ShouldSkip(device, {}, true))) << "no siblings stays";
	EXPECT_TRUE(!ShouldSkip(device, siblings, false)) << "incomplete enumeration stays";
	EXPECT_TRUE((!ShouldSkip({ {}, true, 1, 5 }, siblings, true))) << "missing HID path stays";
	EXPECT_TRUE((!ShouldSkip({ gamepad, false, 1, 5 }, siblings, true))) << "short DIDEVICEINSTANCE usage stays";
	EXPECT_TRUE((!ShouldSkip({ gamepad, true, 2, 5 }, siblings, true))) << "non-desktop usage stays";
	EXPECT_TRUE((!ShouldSkip({ gamepad, true, 1, 6 }, siblings, true))) << "keyboard candidate stays";
	EXPECT_TRUE((!ShouldSkip({ gamepad, true, 1, 2 }, siblings, true))) << "mouse candidate stays";
}

// The old test ran the unrelated-path checks after both siblings had become unreadable; this keeps that order.
TEST_F(CompositeGamepadPolicy, UnreadableSiblingsAndUnrelatedPaths) {
	siblings[1].usageKnown = false;
	EXPECT_TRUE(ShouldSkip(device, siblings, true)) << "unreadable vendor sibling plus readable keyboard skips";
	siblings[0].usageKnown = false;
	EXPECT_TRUE(!ShouldSkip(device, siblings, true)) << "only unreadable siblings stay";
	EXPECT_TRUE((!ShouldSkip(device, { siblings, 1 }, true))) << "single unreadable sibling stays";

	const auto otherMi = Path(L"01", L"02");
	const auto otherPid = Path(L"01", L"01", L"8&180f1c9b&0", L"e3df");
	const auto otherUnit = Path(L"01", L"01", L"8&abcdef12&0");
	for (const auto* path : { &otherMi, &otherPid, &otherUnit, &gamepad }) {
		Collection unrelated{ *path, true, 1, 6 };
		EXPECT_TRUE((!ShouldSkip(device, { &unrelated, 1 }, true))) << "different interface, device or same collection stays";
	}
	const auto badCol = Path(L"XX");
	const auto badMi = Path(L"01", L"GG");
	EXPECT_TRUE((!ShouldSkip({ badCol, true, 1, 5 }, siblings, true))) << "malformed collection stays";
	EXPECT_TRUE((!ShouldSkip({ badMi, true, 1, 5 }, siblings, true))) << "malformed interface stays";
	EXPECT_TRUE((!ShouldSkip({ gamepad.substr(0, 20), true, 1, 5 }, siblings, true))) << "truncated path stays";
	Collection vendor{ keyboard, true, 0xFF00, 6 };
	EXPECT_TRUE((!ShouldSkip(device, { &vendor, 1 }, true))) << "vendor usage sibling stays";
}
