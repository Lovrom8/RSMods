#pragma once

#include "InSongTunerReadout.hpp"
#include "../Framework/Framework.hpp"

#include <cstdint>

class InSongTunerMod final : public Framework::IMod {
public:
	MOD_ID(InSongTunerMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;
	void OnSongExit(Framework::ModContext& c) override;

private:
	void Publish(Framework::ModContext& c, const std::string& text) const;

	bool checked_ = false;
	std::uint32_t rootGlobal_ = 0;
	InSongTuner::Display display_;
};
