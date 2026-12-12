#pragma once

// Lets Non-Stop Play use the extra song lists (up to 20) the GUI adds to a profile.
// The rest of the game already sizes itself from the profile's list array; Non-Stop Play stops at the
// stock 8 options (All Songs, Favorites, Song List 1-6) in its menu, and its pool builder's switch
// returns an empty pool for any higher id.
namespace ExtraSongLists {
	// Lets both menu loops run to 2 + the profile's list count (8 to 22) and sends pool ids above 7 to the
	// song list path when the list exists. With the stock 6 lists nothing changes. Call once at boot,
	// before Non-Stop Play builds its menu.
	void Install();
}
