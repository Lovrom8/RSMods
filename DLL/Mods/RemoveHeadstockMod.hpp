#pragma once

#include <atomic>
#include "../Framework/GamePhase.hpp"
#include "../Framework/Framework.hpp"

class RemoveHeadstockMod : public Framework::IMod {
public:
    MOD_ID(RemoveHeadstockMod)

    bool IsEnabled(const Framework::ModContext& c) const override;
    Framework::SettingDefs Settings() const override;

    void OnInitialize(Framework::ModContext& c) override;
    void OnEnabled(Framework::ModContext& c) override;
    void OnDisabled(Framework::ModContext& c) override;
    void OnSettingsChanged(Framework::ModContext& c) override;
    void OnSongEnter(Framework::ModContext& c) override;
    void OnSongExit(Framework::ModContext& c) override;
    void OnTick(Framework::ModContext& c) override;

private:
    enum class TunerMode { None, SinglePlayer, Multiplayer };

    void SyncState(Framework::ModContext& c);

    bool active = false;

    std::atomic<bool> removeHeadstockInThisMenu = false;
    std::atomic<TunerMode> tunerMode = TunerMode::None;
};