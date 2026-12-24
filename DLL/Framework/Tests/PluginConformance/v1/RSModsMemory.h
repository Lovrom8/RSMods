/* rsmods.memory v1: reads of the game's memory that fail instead of crashing the game when the memory isn't there.
 *
 * Every function runs on any thread, a hook's callback included: none of them allocates, locks or logs. The game keeps
 * running meanwhile, so what was read may have changed since, and an object it frees and reuses still reads. */
#ifndef RSMODS_MEMORY_H
#define RSMODS_MEMORY_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_MEMORY_INTERFACE "rsmods.memory"
#define RS_MEMORY_VERSION 1

typedef struct {
	RSInterfaceHeader hdr;
	/* Where a place in the game's executable, such as a global, is in this run. `september2022` is its virtual address on
	 * the September 2022 Steam build and `learnAndPlayDec2024` its offset from the start of the image on Learn & Play, as
	 * in RSPatchSite; 0 for a build it isn't known on. RSErr for that build, for a game build RSMods doesn't know, and
	 * for a place outside the executable. */
	RSResult (RSCALL *locate)(uint32_t september2022, uint32_t learnAndPlayDec2024, uint32_t* out);
	/* Copies `size` bytes. RSErr when any of them can't be read, with some of `out` possibly written. */
	RSResult (RSCALL *read)(uint32_t address, void* out, uint32_t size);
	/* Follows a pointer chain the way Cheat Engine lists one: reads the pointer at `base` and adds the first offset, reads
	 * the pointer there and adds the next, and so on. `out` is the address after the last offset, which hasn't been read
	 * yet. RSErr when a pointer can't be read or is below 0x10000, which is normal while the game has no such object. */
	RSResult (RSCALL *follow)(uint32_t base, const uint32_t* offsets, uint32_t offsetCount, uint32_t* out);
} RSMemoryV1;

#ifdef __cplusplus
}
#endif

#endif
