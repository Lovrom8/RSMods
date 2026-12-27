#pragma once

#include "../Framework/Framework.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

// Fills in the release date the song lists sort and label by, when the game has none.
// Official DLC gets its US release date and custom songs the date their file was last changed.
// The game only gets official dates from Ubisoft's servers, and shows a song without a date as "NEW".
class SongDatesMod : public Framework::IMod {
public:
	MOD_ID(SongDatesMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;

private:
	struct PlacedHook {
		uintptr_t address = 0;
		std::vector<unsigned char> original;
	};

	bool PlaceHooks();
	bool PlaceHook(uintptr_t address, void* hook, const unsigned char* bytes, size_t size);
	void RemoveHooks();

	std::vector<PlacedHook> placed;
};

namespace SongDates {
	// The official release date, or when the song's package file was last changed as of its first mount this session.
	// UTC FILETIME; 0 when unknown. It never changes once known, so a sort can use it while packages load.
	uint64_t LoadedDate(std::string_view lowercaseKey);
}

