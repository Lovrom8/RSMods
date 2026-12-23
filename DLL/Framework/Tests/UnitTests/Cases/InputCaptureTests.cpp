#include "Framework/InputCapture.hpp"

#include <cstdint>

using Framework::InputCapture;

namespace {
	// DIMOUSESTATE2 layout, without pulling dinput.h into a host-agnostic test.
	struct MouseState2 {
		int32_t x, y, z;
		uint8_t buttons[8];
	};
	static_assert(sizeof(MouseState2) == InputCapture::kMouseState2Size);

	struct KeyboardState {
		uint8_t keys[InputCapture::kKeyboardStateSize];
	};
	static_assert(sizeof(KeyboardState) == InputCapture::kKeyboardStateSize);

	MouseState2 Moving() { return { 5, -3, 120, { 0x80, 0, 0x80, 0, 0, 0, 0, 0x80 } }; }

	KeyboardState Pressed() {
		KeyboardState state{};
		state.keys[0x2A] = 0x80;
		state.keys[0x53] = 0x80;
		return state;
	}

	bool IsBlank(const MouseState2& s) {
		if (s.x || s.y || s.z)
			return false;
		for (uint8_t b : s.buttons) {
			if (b)
				return false;
		}
		return true;
	}

	bool IsBlank(const KeyboardState& state) {
		for (uint8_t key : state.keys) {
			if (key)
				return false;
		}
		return true;
	}
}

TEST(InputCapture, NotCapturedPassesThrough) {
	InputCapture ic;
	MouseState2 s = Moving();
	uint32_t count = 4;
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(s), &s) && s.z == 120) << "uncaptured state untouched";
	EXPECT_TRUE(!ic.FilterDeviceData(true, &count) && count == 4) << "uncaptured events untouched";

	KeyboardState keys = Pressed();
	count = 4;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys)
		&& keys.keys[0x2A] == 0x80) << "uncaptured keyboard state untouched";
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, &count) && count == 4) << "uncaptured keyboard events untouched";
}

TEST(InputCapture, CapturedBlanksMouse) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	MouseState2 s = Moving();
	EXPECT_TRUE(ic.FilterDeviceState(true, sizeof(s), &s) && IsBlank(s)) << "captured DIMOUSESTATE2 blanked";

	MouseState2 small = Moving();
	EXPECT_TRUE(ic.FilterDeviceState(true, InputCapture::kMouseStateSize, &small)
		&& small.x == 0 && small.z == 0 && small.buttons[3] == 0) << "captured DIMOUSESTATE blanked";
	EXPECT_TRUE(small.buttons[7] == 0x80) << "DIMOUSESTATE leaves bytes past its size";

	uint32_t count = 4;
	EXPECT_TRUE(ic.FilterDeviceData(true, &count) && count == 0) << "captured events dropped";
}

TEST(InputCapture, CapturedBlanksKeyboard) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);
	KeyboardState keys = Pressed();
	EXPECT_TRUE(ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && IsBlank(keys)) << "captured keyboard state blanked";

	keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys) - 1, &keys) && keys.keys[0x2A] == 0x80)
		<< "unexpected keyboard state size untouched";

	uint32_t count = 4;
	EXPECT_TRUE(ic.FilterKeyboardDeviceData(true, &count) && count == 0) << "captured keyboard events dropped";
}

TEST(InputCapture, OtherDevicesUntouched) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	MouseState2 s = Moving();
	uint32_t count = 4;
	EXPECT_TRUE(!ic.FilterDeviceState(false, sizeof(s), &s) && s.x == 5) << "keyboard state untouched";
	EXPECT_TRUE(!ic.FilterDeviceData(false, &count) && count == 4) << "keyboard events untouched";

	KeyboardState keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && keys.keys[0x2A] == 0x80)
		<< "mouse capture leaves keyboard state untouched";
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, &count) && count == 4) << "mouse capture leaves keyboard events untouched";

	// DIJOYSTATE: not a mouse format even if the device claims to be one.
	uint8_t joystick[80] = { 1 };
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(joystick), joystick) && joystick[0] == 1) << "unknown format untouched";
}

TEST(InputCapture, NullBuffersIgnored) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	EXPECT_TRUE(!ic.FilterDeviceState(true, InputCapture::kMouseStateSize, nullptr)) << "null state ignored";
	EXPECT_TRUE(!ic.FilterDeviceData(true, nullptr)) << "null count ignored";

	ic.SetKeyboardCaptured(true);
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, InputCapture::kKeyboardStateSize, nullptr)) << "null keyboard state ignored";
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, nullptr)) << "null keyboard count ignored";
}

TEST(InputCapture, ReleaseRestoresInput) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	ic.SetMouseCaptured(false);
	MouseState2 s = Moving();
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(s), &s) && s.x == 5) << "released -> state passes";

	ic.SetKeyboardCaptured(true);
	ic.SetKeyboardCaptured(false);
	KeyboardState keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && keys.keys[0x2A] == 0x80)
		<< "released -> keyboard state passes";
}

TEST(InputCapture, KeyboardHeldUntilKeysAreUp) {
	InputCapture ic;
	ic.UpdateKeyboardCapture(false, true);
	EXPECT_FALSE(ic.IsKeyboardCaptured()) << "a held key alone doesn't start the capture";

	ic.UpdateKeyboardCapture(true, true);
	EXPECT_TRUE(ic.IsKeyboardCaptured()) << "typing does";
	ic.UpdateKeyboardCapture(false, true);
	EXPECT_TRUE(ic.IsKeyboardCaptured()) << "the key that closed the field is still down";
	ic.UpdateKeyboardCapture(false, false);
	EXPECT_FALSE(ic.IsKeyboardCaptured()) << "released with it";
	ic.UpdateKeyboardCapture(false, true);
	EXPECT_FALSE(ic.IsKeyboardCaptured()) << "the next key is the game's";
}

TEST(InputCapture, OverlayClaimLastsOneFrame) {
	InputCapture ic;
	EXPECT_FALSE(ic.OverlayWantsInput()) << "nothing claimed";

	ic.BeginOverlays();
	ic.ClaimForOverlay();
	EXPECT_FALSE(ic.OverlayWantsInput()) << "a claim counts once every overlay has drawn";
	ic.EndOverlays();
	EXPECT_TRUE(ic.OverlayWantsInput()) << "claimed in the last frame";
	EXPECT_FALSE(ic.IsMouseCaptured() || ic.IsKeyboardCaptured()) << "a claim alone keeps nothing from the game";

	ic.BeginOverlays();
	EXPECT_TRUE(ic.OverlayWantsInput()) << "the last frame's claim holds while the next is drawn";
	ic.EndOverlays();
	EXPECT_FALSE(ic.OverlayWantsInput()) << "an overlay that stops drawing gives the input back";
}
