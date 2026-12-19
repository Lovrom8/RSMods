#include "stdafx.h"
#include "GameDumps.hpp"

#ifdef _DEBUG
#include "GameFolderPath.hpp"

#include <array>
#include <atomic>
#include <fstream>

namespace {
	// Each kind's state name, which is also its file name. Indexed by GameDumps::Kind.
	constexpr std::array<std::string_view, 3> kStates{
		RecordedReads::kChartTuning,
		RecordedReads::kTunerTuning,
		RecordedReads::kTrueTuning,
	};

	std::array<std::atomic<bool>, kStates.size()> saved{};

	size_t Index(GameDumps::Kind kind) {
		return static_cast<size_t>(kind);
	}
}

bool GameDumps::Saved(Kind kind) {
	return saved[Index(kind)].load(std::memory_order_relaxed);
}

void GameDumps::SaveFirst(Kind kind, Framework::GameMemoryDump& dump) {
	if (saved[Index(kind)].exchange(true))
		return;

	dump.SetFact("build", Framework::GameVersion::BuildName(GameVersion::Current()));
	const std::filesystem::path folder = PathNextToGame(L"RSMods_GameDumps");
	std::error_code ignored;
	std::filesystem::create_directories(folder, ignored);

	const std::filesystem::path path = folder / (std::string(kStates[Index(kind)]) + ".txt");
	std::ofstream file(path, std::ios::binary);
	file << dump.ToText();
	if (file)
		LOG_INFO("Saved a game memory dump to " << path.string() << std::endl);
	else
		LOG_WARNING("Couldn't save a game memory dump to " << path.string() << std::endl);
}
#endif
