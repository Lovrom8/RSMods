#pragma once

// Batch startup through transition completion and during DLC scans.
namespace AssetLoadDrain {
	void Install();
	void SetActive(bool active);
	unsigned int ExtraSteps();
}
