#pragma once

#include "Framework/InstructionPatch.hpp"
#include "MemUtil.hpp"

namespace QualityOfLife {
	HANDLE GetMessageBoxProcess();
	void StopTwoRSInstances();
	void LowerNoteDetectionFloor();
	void RetryFastLoadUponSoftLock();
	void FixNonExclusiveFullscreen();
	bool IsExclusiveFullscreen();
	LRESULT ForwardActivateApp(HWND hWnd, WPARAM active, LPARAM lParam);
	void SetGameWindowBackgroundBlack(HWND hWnd);
	void SupportMonoToStereoChannel();
}
