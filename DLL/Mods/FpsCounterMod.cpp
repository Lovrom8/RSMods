#include "../stdafx.h"
#include "FpsCounterMod.hpp"

#include "EnumerationDrain.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabledSetting[] = "FpsCounterEnabled";
	constexpr char kFrameTimeSetting[] = "FpsCounterFrameTime";
	constexpr char kLongestFrameSetting[] = "FpsCounterLongestFrame";
	constexpr char kBootTimeSetting[] = "FpsCounterBootTime";
	constexpr char kUptimeSetting[] = "FpsCounterUptime";
	constexpr char kCornerSetting[] = "FpsCounterCorner";
	constexpr std::array<std::string_view, 4> kCorners = {
		"top left", "top right", "bottom left", "bottom right"
	};

	std::optional<double> ProcessUptimeSeconds() {
		static const ULONGLONG created = [] {
			FILETIME start{}, exit{}, kernel{}, user{};
			if (!GetProcessTimes(GetCurrentProcess(), &start, &exit, &kernel, &user))
				return ULONGLONG{ 0 };
			return (ULONGLONG{ start.dwHighDateTime } << 32) | start.dwLowDateTime;
		}();
		if (!created)
			return std::nullopt;

		FILETIME now{};
		GetSystemTimePreciseAsFileTime(&now);
		const ULONGLONG ticks = (ULONGLONG{ now.dwHighDateTime } << 32) | now.dwLowDateTime;
		if (ticks <= created)
			return std::nullopt;

		return static_cast<double>(ticks - created) / 10'000'000.0;
	}
}

SettingDefs FpsCounterMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabledSetting, "Show FPS Counter")
			.Hint("Shows frame rate and selected readouts in the chosen screen corner.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Toggle(kFrameTimeSetting, "FPS Counter: frame time (ms)")
			.Hint("Adds average frame time in milliseconds.")
			.WithVisibleWhen(kEnabledSetting)
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Toggle(kLongestFrameSetting, kLongestFrameSetting, "FPS Counter: longest frame (ms)",
			"Toggle Switches", "Toggle Switches", "on")
			.Hint("Adds the longest frame of the last second in milliseconds.")
			.WithVisibleWhen(kEnabledSetting)
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Toggle(kBootTimeSetting, "Show Boot Time (s)")
			.Hint("Shows seconds from launch until the main menu. Works with or without the FPS counter.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::Toggle(kUptimeSetting, "Show Time Since Launch (s)")
			.Hint("Shows live seconds since the game process started. Works with or without the FPS counter.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
		SettingDef::EnumChoice(kCornerSetting, "Toggle Switches", kCornerSetting, "FPS Counter: corner", "top left",
			{ "top left", "top right", "bottom left", "bottom right" }, "Toggle Switches",
			"Screen corner for the FPS counter and time readouts.")
			.Heading(Framework::SettingHeading::OnScreenInfo),
	};
}

bool FpsCounterMod::IsEnabled(const ModContext& context) const {
	return context.IsOn(kEnabledSetting) || context.IsOn(kBootTimeSetting) || context.IsOn(kUptimeSetting);
}

void FpsCounterMod::OnInitialize(ModContext& context) {
	RefreshSettings(context);
	context.Menu().RegisterOverlay("fps-counter", 0, [this] { DrawOverlay(); });
}

void FpsCounterMod::OnEnabled(ModContext&) {
	resetPending_.store(true, std::memory_order_release);
}

void FpsCounterMod::OnSettingsChanged(ModContext& context) {
	RefreshSettings(context);
}

void FpsCounterMod::RefreshSettings(const ModContext& context) {
	const bool wasShowingFps = showFps_.load(std::memory_order_relaxed);
	const bool showFps = context.IsOn(kEnabledSetting);
	showFps_.store(showFps, std::memory_order_release);
	showFrameTime_.store(context.IsOn(kFrameTimeSetting), std::memory_order_release);
	showLongestFrame_.store(context.IsOn(kLongestFrameSetting), std::memory_order_release);
	showBootTime_.store(context.IsOn(kBootTimeSetting), std::memory_order_release);
	showUptime_.store(context.IsOn(kUptimeSetting), std::memory_order_release);

	const std::string selectedCorner = context.Value(kCornerSetting);
	int corner = 0;
	for (size_t index = 0; index < kCorners.size(); ++index) {
		if (selectedCorner == kCorners[index]) {
			corner = static_cast<int>(index);
			break;
		}
	}
	corner_.store(corner, std::memory_order_release);

	if (showFps && !wasShowingFps)
		resetPending_.store(true, std::memory_order_release);
}

void FpsCounterMod::DrawOverlay() {
	const bool showFps = showFps_.load(std::memory_order_acquire);
	if (showFps) {
		const auto now = std::chrono::steady_clock::now();
		if (resetPending_.exchange(false, std::memory_order_acq_rel)) {
			lastFrame_ = now;
			timing_.Reset();
		}
		else {
			timing_.RecordFrame(std::chrono::duration<double>(now - lastFrame_).count());
			lastFrame_ = now;
		}
	}

	const auto readySeconds = showBootTime_.load(std::memory_order_acquire)
		? EnumerationDrain::MainMenuReadySeconds() : 0.0;
	const std::optional<double> bootSeconds = readySeconds > 0.0
		? std::optional<double>(readySeconds) : std::nullopt;
	const std::optional<double> uptimeSeconds = showUptime_.load(std::memory_order_acquire)
		? ProcessUptimeSeconds() : std::nullopt;
	const auto text = FpsCounter::FormatReadout(timing_.Current(), showFps,
		showFrameTime_.load(std::memory_order_acquire), showLongestFrame_.load(std::memory_order_acquire),
		bootSeconds, uptimeSeconds);
	if (text[0] == '\0')
		return;

	const ImVec2 textSize = ImGui::CalcTextSize(text.data());
	const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
	const int corner = corner_.load(std::memory_order_acquire);
	const bool right = (corner & 1) != 0;
	const bool bottom = (corner & 2) != 0;
	const float x = right ? (std::max)(0.0f, displaySize.x - textSize.x - 10.0f) : 10.0f;
	const float y = bottom ? (std::max)(0.0f, displaySize.y - textSize.y - 10.0f) : 10.0f;
	ImDrawList* drawList = ImGui::GetForegroundDrawList();
	drawList->AddText(ImVec2(x + 1.0f, y + 1.0f), IM_COL32(0, 0, 0, 200), text.data());
	drawList->AddText(ImVec2(x, y), IM_COL32(255, 255, 255, 255), text.data());
}

static Framework::ModRegistrar<FpsCounterMod> _fpsCounterModReg;
