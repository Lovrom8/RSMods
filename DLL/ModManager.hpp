#pragma once

#include "QualityOfLife.hpp"
#include "Mods/VolumeControl.hpp"
#include "Mods/AudioDevices.hpp"
#include "Mods/BugPrevention.hpp"
#include "Mods/AnchorPassSpeedup.hpp"
#include "Mods/ChartPrepSpeedup.hpp"
#include "Mods/LyricsRenderSpeedup.hpp"
#include "Mods/SongSearchHooks.hpp"
#include "Mods/ProfileSaveStreaming.hpp"
#include "Keyboard.hpp"
#include "Keybindings.hpp"
#include "Mods/ExtendedRangeMode.hpp"
#include "Mods/ExtraSongLists.hpp"
#include "Mods/CustomSongTitles.hpp"
#include "Mods/Enumeration.hpp"
#include "Mods/EnumerationDrain.hpp"
#include "Mods/AssetLoadDrain.hpp"
#include "Mods/JsonNumberHash.hpp"
#include "Mods/UltrafastLoadMod.hpp"
#include "Mods/BootIntro.hpp"
#include "CC/ControlServer.hpp"
#include "D3DInfo.h"
#include <string>

namespace ModManager {

    void InitializeConfiguration();
    void InitializeMods(bool debug);
    void ApplyStartupMods();
    void HandlePostGameLoadedMods();
    void UpdateGameLoadingState();

    void CheckIfGameHasLoaded();
    void ApplyAudioDeviceConfiguration();
}
