#pragma once

namespace DxvkFrameBudget {
	void Install();
	void Enforce();
	// True when the d3d9.dll in the game folder is DXVK.
	bool GameUsesDxvk();
}
