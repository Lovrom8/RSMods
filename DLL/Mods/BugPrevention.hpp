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
	void FixIndexKeyTableOverflow();
	void FixLyricsGlyphCountOverflow();
	void FixPhraseDifficultyCacheOverflow();
	void FixCalibrationSampleCount();
	void FixModifyingFunctions();
	void FixScaleformGlyphCache();
}
