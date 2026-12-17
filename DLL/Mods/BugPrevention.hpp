#pragma once

namespace BugPrevention {
	void SkipDlcStorePrefetch();
	void DeferDlcOwnershipQueries();
	void PreventToneBankRace();
	void PreventStuckTone();
	void PreventPnPCrash();
	void AllowComplexPasswords();
	void BypassSaveFilePlatformIdCheck();
	void PreventAdvancedDisplayCrash();
	void PreventPortAudioInDeviceCrash();
	void PreventExtraAudioDevicesCrash();
	void HideAudioExclusivityWarnings();
	void PreventControllerAxisOverflow();
	void PreventInvalidInputTreeRootCrash();
	void FixCalibrationSampleCount();
	void FixModifyingFunctions();
}
