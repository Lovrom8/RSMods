#pragma once

#include <atomic>
#include <chrono>

#include "FpsCounterReadout.hpp"
#include "../Framework/Framework.hpp"

class FpsCounterMod final : public Framework::IMod {
public:
	MOD_ID(FpsCounterMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& context) const override;
	void OnInitialize(Framework::ModContext& context) override;
	void OnEnabled(Framework::ModContext&) override;
	void OnSettingsChanged(Framework::ModContext& context) override;

private:
	void RefreshSettings(const Framework::ModContext& context);
	void DrawOverlay();

	std::atomic<bool> resetPending_{ true };
	std::atomic<bool> showFps_{ false };
	std::atomic<bool> showFrameTime_{ false };
	std::atomic<bool> showLongestFrame_{ true };
	std::atomic<bool> showBootTime_{ false };
	std::atomic<bool> showUptime_{ false };
	std::atomic<int> corner_{ 0 };
	std::chrono::steady_clock::time_point lastFrame_{};
	FpsCounter::Timing timing_;
};
