#pragma once

#include "../Framework/Framework.hpp"
#include "../MemUtil.hpp"

#include <cstdint>
#include <memory>

class CalibrationMod : public Framework::IMod {
public:
	MOD_ID(CalibrationMod)

	static void InstallSustainHold();
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;
	void OnInitialize(Framework::ModContext& c) override;
	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
	static bool OverlayVisible() noexcept;

private:
	bool InstallHooks();
	void DrawOverlay();
	void DrawPlayerPanel(std::uint32_t player, const char* windowId, float left, float top,
		float width, float unit, float visibility, bool multiplayer);
	void DrawResults(std::uint32_t screenLastSeen);

	std::uint32_t lastMultiplayerTick_ = 0;
	std::uint32_t resultNotBefore_ = 0;
	std::unique_ptr<MemUtil::PreparedPatchSet> patches_;
	bool hooksInstalled_ = false;
	float visibility_ = 0.0f;
	std::uint32_t lastLoggedState_ = 0xFFFFFFFF;
};
