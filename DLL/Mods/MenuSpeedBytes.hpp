#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <string_view>

#include "TitleFadeBytes.hpp"

// The menu movies' TweenLite reads its time as getTimer() * 0.001 in three places. A larger number there runs
// that movie's tweens faster and leaves every other timer alone.
namespace MenuSpeedBytes {
	struct Movie {
		std::string_view name;
		uint32_t fileSize;
		// Where each of the three multiplications starts, at its getTimer.
		std::array<uint32_t, 3> clocks;
	};

	// The push of 0.001, the multiply and the start of the next action.
	inline constexpr std::array<std::array<unsigned char, GfxDurationBytes::kActionSize>, 3> kActions = { {
		{ 0x96, 0x09, 0x00, 0x06, 0x4D, 0x62, 0x50, 0x3F, 0xFC, 0xA9, 0xF1, 0xD2, 0x0C, 0x4F, 0x96, 0x02 },
		{ 0x96, 0x09, 0x00, 0x06, 0x4D, 0x62, 0x50, 0x3F, 0xFC, 0xA9, 0xF1, 0xD2, 0x0C, 0x96, 0x02, 0x00 },
		{ 0x96, 0x09, 0x00, 0x06, 0x4D, 0x62, 0x50, 0x3F, 0xFC, 0xA9, 0xF1, 0xD2, 0x0C, 0x96, 0x02, 0x00 }
	} };

	// SWF stores a double as two little-endian words, the high one first.
	constexpr std::array<unsigned char, GfxDurationBytes::kDurationSize> Scale(int factor) {
		const uint64_t bits = std::bit_cast<uint64_t>(0.001 * factor);
		const uint64_t swapped = (bits >> 32) | (bits << 32);
		return std::bit_cast<std::array<unsigned char, GfxDurationBytes::kDurationSize>>(swapped);
	}

	constexpr GfxDurationBytes::Site Site(const Movie& movie, size_t clock, int factor) {
		return { movie.fileSize, movie.clocks[clock] + 1, kActions[clock], Scale(factor) };
	}

	// Screens shown while the player is playing are left out, as are the video players.
	inline constexpr Movie kMovies[] = {
		{ "audiosettingsmenu.gfx", 86258, { 0x06B8A, 0x07CA3, 0x0853A } },
		{ "calibrationmeter.gfx", 80625, { 0x06CE6, 0x07DFF, 0x08696 } },
		{ "changeinlaylist.gfx", 103418, { 0x06F70, 0x08089, 0x08920 } },
		{ "commonlib.gfx", 492301, { 0x2168C, 0x227A5, 0x2303C } },
		{ "contentpanel.gfx", 102044, { 0x06AD3, 0x07BEC, 0x08483 } },
		{ "credits.gfx", 127214, { 0x07DAC, 0x08EC5, 0x0975C } },
		{ "customizevisuals.gfx", 84512, { 0x06B51, 0x07C6A, 0x08501 } },
		{ "dialog.gfx", 300774, { 0x0AF65, 0x0C07E, 0x0C915 } },
		{ "difficultysettingsmenu.gfx", 85867, { 0x06B6C, 0x07C85, 0x0851C } },
		{ "displaysettings.gfx", 85074, { 0x06B4E, 0x07C67, 0x084FE } },
		{ "editsetting.gfx", 100689, { 0x06E68, 0x07F81, 0x08818 } },
		{ "experienceselect.gfx", 81134, { 0x06BFA, 0x07D13, 0x085AA } },
		{ "fe_inputselect.gfx", 83203, { 0x06D36, 0x07E4F, 0x086E6 } },
		{ "gamefeedback.gfx", 85091, { 0x06C34, 0x07D4D, 0x085E4 } },
		{ "gc_dialog.gfx", 235791, { 0x07473, 0x0858C, 0x08E23 } },
		{ "gc_gameslist.gfx", 96141, { 0x07638, 0x08751, 0x08FE8 } },
		{ "gc_ldbchlglist.gfx", 96671, { 0x07845, 0x0895E, 0x091F5 } },
		{ "gc_mainmenu.gfx", 78465, { 0x06B15, 0x07C2E, 0x084C5 } },
		{ "gc_songslist.gfx", 89651, { 0x06B35, 0x07C4E, 0x084E5 } },
		{ "ge_techniquehub.gfx", 110509, { 0x06F80, 0x08099, 0x08930 } },
		{ "ge_techniquelist.gfx", 95216, { 0x06A8B, 0x07BA4, 0x0843B } },
		{ "handselect.gfx", 80990, { 0x06BAC, 0x07CC5, 0x0855C } },
		{ "headstockselect.gfx", 81332, { 0x06CE4, 0x07DFD, 0x08694 } },
		{ "introsequence.gfx", 97443, { 0x077AA, 0x088C3, 0x0915A } },
		{ "las_replay.gfx", 75491, { 0x06AB3, 0x07BCC, 0x08463 } },
		{ "las_review.gfx", 20229, { 0x030A6, 0x041BF, 0x04A56 } },
		{ "las_riffrepeater.gfx", 155524, { 0x07376, 0x0848F, 0x08D26 } },
		{ "las_songoptions.gfx", 91369, { 0x06D1E, 0x07E37, 0x086CE } },
		{ "las_songoptions2.gfx", 80776, { 0x06C19, 0x07D32, 0x085C9 } },
		{ "las_songoptionsarrangement.gfx", 84229, { 0x06C07, 0x07D20, 0x085B7 } },
		{ "las_songoptionsphraseselect.gfx", 166529, { 0x0742F, 0x08548, 0x08DDF } },
		{ "las_songoptionstone.gfx", 83007, { 0x06BCF, 0x07CE8, 0x0857F } },
		{ "las_songoptionstoneplan.gfx", 82485, { 0x06BEF, 0x07D08, 0x0859F } },
		{ "las_songreview.gfx", 96811, { 0x071C3, 0x082DC, 0x08B73 } },
		{ "las_songslist.gfx", 95418, { 0x06B94, 0x07CAD, 0x08544 } },
		{ "mainmenu.gfx", 78794, { 0x06B0F, 0x07C28, 0x084BF } },
		{ "mainmenu_pause.gfx", 78735, { 0x06B48, 0x07C61, 0x084F8 } },
		{ "missionmenu.gfx", 102622, { 0x06B5A, 0x07C73, 0x0850A } },
		{ "missionpanel.gfx", 131131, { 0x076BB, 0x087D4, 0x0906B } },
		{ "mixermenu.gfx", 91916, { 0x06A29, 0x07B42, 0x083D9 } },
		{ "mp_main.gfx", 131129, { 0x06B8F, 0x07CA8, 0x0853F } },
		{ "mp_options.gfx", 99877, { 0x06CFB, 0x07E14, 0x086AB } },
		{ "notifications.gfx", 217470, { 0x07657, 0x08770, 0x09007 } },
		{ "nsp_hub.gfx", 173023, { 0x07D2C, 0x08E45, 0x096DC } },
		{ "nsp_main.gfx", 148252, { 0x06FEA, 0x08103, 0x0899A } },
		{ "nsp_songlist.gfx", 99693, { 0x06B4B, 0x07C64, 0x084FB } },
		{ "optionsmenu.gfx", 81182, { 0x06A8F, 0x07BA8, 0x0843F } },
		{ "overlay.gfx", 133004, { 0x0A43C, 0x0B555, 0x0BDEC } },
		{ "pathselect.gfx", 83710, { 0x0764C, 0x08765, 0x08FFC } },
		{ "pausemenu.gfx", 128898, { 0x06B7F, 0x07C98, 0x0852F } },
		{ "performance_fingerprint.gfx", 128340, { 0x06E7C, 0x07F95, 0x0882C } },
		{ "playedrs1select.gfx", 80627, { 0x06AF1, 0x07C0A, 0x084A1 } },
		{ "playsettings.gfx", 84568, { 0x06B36, 0x07C4F, 0x084E6 } },
		{ "profileselect.gfx", 101599, { 0x06F76, 0x0808F, 0x08926 } },
		{ "refresherselect.gfx", 80738, { 0x06AF1, 0x07C0A, 0x084A1 } },
		{ "rewardslist.gfx", 94185, { 0x06A6A, 0x07B83, 0x0841A } },
		{ "sa_leaderboard.gfx", 89397, { 0x08BB9, 0x09CD2, 0x0A569 } },
		{ "sa_songoptions.gfx", 144566, { 0x06C19, 0x07D32, 0x085C9 } },
		{ "sa_songreview.gfx", 104085, { 0x0A5F2, 0x0B70B, 0x0BFA2 } },
		{ "sad_songoptions.gfx", 84709, { 0x06B8D, 0x07CA6, 0x0853D } },
		{ "sad_songreview.gfx", 112497, { 0x0BD64, 0x0CE7D, 0x0D714 } },
		{ "sah2h_songoptions.gfx", 84872, { 0x06C2B, 0x07D44, 0x085DB } },
		{ "sah2h_songreview.gfx", 112701, { 0x0BE8C, 0x0CFA5, 0x0D83C } },
		{ "settingslist.gfx", 101862, { 0x06F1E, 0x08037, 0x088CE } },
		{ "shop.gfx", 77543, { 0x06B7D, 0x07C96, 0x0852D } },
		{ "shopgear.gfx", 113938, { 0x077BA, 0x088D3, 0x0916A } },
		{ "shoppacks.gfx", 114240, { 0x0787F, 0x08998, 0x0922F } },
		{ "shopsongs.gfx", 115298, { 0x07DA2, 0x08EBB, 0x09752 } },
		{ "sidelist.gfx", 110364, { 0x06B9A, 0x07CB3, 0x0854A } },
		{ "sm_bandcategorieslist.gfx", 93506, { 0x06BA0, 0x07CB9, 0x08550 } },
		{ "sm_bandsettings.gfx", 178202, { 0x07AE0, 0x08BF9, 0x09490 } },
		{ "sm_bandslist.gfx", 93899, { 0x06B58, 0x07C71, 0x08508 } },
		{ "sm_instrcategorieslist.gfx", 93899, { 0x06BA8, 0x07CC1, 0x08558 } },
		{ "sm_instrumentslist.gfx", 93849, { 0x06B88, 0x07CA1, 0x08538 } },
		{ "sm_options.gfx", 145779, { 0x075BF, 0x086D8, 0x08F6F } },
		{ "sm_pause.gfx", 79566, { 0x06B27, 0x07C40, 0x084D7 } },
		{ "songimport.gfx", 80551, { 0x06A80, 0x07B99, 0x08430 } },
		{ "statsmenu.gfx", 88937, { 0x06B13, 0x07C2C, 0x084C3 } },
		{ "td_amplist.gfx", 109078, { 0x06B89, 0x07CA2, 0x08539 } },
		{ "td_assignedtonelist.gfx", 105387, { 0x06FAF, 0x080C8, 0x0895F } },
		{ "td_balance.gfx", 104408, { 0x06BEA, 0x07D03, 0x0859A } },
		{ "td_cabinetlist.gfx", 107795, { 0x06BAD, 0x07CC6, 0x0855D } },
		{ "td_categorylist.gfx", 93628, { 0x06A7C, 0x07B95, 0x0842C } },
		{ "td_customtonelist.gfx", 105825, { 0x07178, 0x08291, 0x08B28 } },
		{ "td_editgear.gfx", 104300, { 0x06BF2, 0x07D0B, 0x085A2 } },
		{ "td_edittone.gfx", 74625, { 0x06B22, 0x07C3B, 0x084D2 } },
		{ "td_gearsettings.gfx", 106795, { 0x06BB8, 0x07CD1, 0x08568 } },
		{ "td_loadtone.gfx", 101279, { 0x06A9F, 0x07BB8, 0x0844F } },
		{ "td_minimap.gfx", 142706, { 0x076C6, 0x087DF, 0x09076 } },
		{ "td_pedallist.gfx", 104588, { 0x06B97, 0x07CB0, 0x08547 } },
		{ "td_racklist.gfx", 105118, { 0x06B8E, 0x07CA7, 0x0853E } },
		{ "td_selecttonetype.gfx", 76722, { 0x06A5C, 0x07B75, 0x0840C } },
		{ "td_skin.gfx", 127473, { 0x06AC2, 0x07BDB, 0x08472 } },
		{ "td_skinlist.gfx", 101732, { 0x06DB6, 0x07ECF, 0x08766 } },
		{ "td_songlist.gfx", 93832, { 0x06B5B, 0x07C74, 0x0850B } },
		{ "td_songtonelist.gfx", 102145, { 0x06DB1, 0x07ECA, 0x08761 } },
		{ "td_toneassignment.gfx", 102220, { 0x074C9, 0x085E2, 0x08E79 } },
		{ "titlescreen.gfx", 79861, { 0x06EC1, 0x07FDA, 0x08871 } },
		{ "tonedesigner_main.gfx", 76916, { 0x06B34, 0x07C4D, 0x084E4 } },
		{ "tuner.gfx", 55607, { 0x07F37, 0x09050, 0x098E7 } },
		{ "tunermenu.gfx", 80213, { 0x06AAF, 0x07BC8, 0x0845F } },
		{ "tunerpegprogress.gfx", 40612, { 0x044D4, 0x055ED, 0x05E84 } },
		{ "tuningoptionsmenu.gfx", 77294, { 0x06B57, 0x07C70, 0x08507 } },
	};

	// Takes the movie's path as the game names it; the names above are lowercase.
	constexpr const Movie* Find(std::string_view path) {
		const size_t slash = path.find_last_of("/\\");
		const std::string_view file = slash == std::string_view::npos ? path : path.substr(slash + 1);

		for (const Movie& movie : kMovies) {
			if (file.size() != movie.name.size())
				continue;

			bool same = true;
			for (size_t i = 0; same && i < file.size(); ++i) {
				const char character = file[i] >= 'A' && file[i] <= 'Z' ? static_cast<char>(file[i] + ('a' - 'A')) : file[i];
				same = character == movie.name[i];
			}

			if (same)
				return &movie;
		}

		return nullptr;
	}
}
