#pragma once

namespace Loft {
	void ToggleLoft();
	// Sets the loft explicitly, so a start state another patch left behind cannot invert the result.
	void SetLoftOff(bool off);
	void ToggleDrunkMode(bool enable);
}