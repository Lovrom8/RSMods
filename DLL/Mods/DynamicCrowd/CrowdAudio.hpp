#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "CrowdEngine.hpp"

namespace DynamicCrowd::Audio {

struct PackSummary {
std::string name;
int bedCount = 0;
int stingerCount = 0;
bool loaded = false;
};

void InstallHook();
bool IsHooked();
void LogStatus();

std::vector<std::string> DiscoverPacks(const std::filesystem::path& packsRoot);
PackSummary LoadPack(const std::filesystem::path& packDir);
void UnloadPack();
PackSummary CurrentPackSummary();
float GetPoolMaxDurationSec(CrowdPool pool);

void SetMasterEnabled(bool enabled);
void SetBedsActive(bool active);
void SetGains(float masterGain, float bedGain, float reactionGain);
void SetBedWeights(const std::array<float, 4>& weights);

bool TriggerPool(CrowdPool pool, float gainScale = 1.0f, float pan = 0.0f, uint32_t delayMs = 0);
bool TriggerLayered(CrowdPool pool, int layers, float gainScale = 1.0f);
void StopAllOneShots();

} // namespace DynamicCrowd::Audio