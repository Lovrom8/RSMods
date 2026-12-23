/* rsmods.patch v1: replaces bytes of the game's code. The host checks the bytes, writes them and puts them back, so a
 * plugin never writes to the game's executable itself.
 *
 * Byte replacement only. Hooks are out of scope for v1: replacement bytes must not send the game into the plugin,
 * through a jump, a call or a naked stub. The host builds no gateway, saves no registers, and doesn't wait for a
 * thread that is still inside the plugin before it puts the bytes back.
 *
 * The game's other threads keep running while a group is written. Patch code that isn't executing at that moment, or
 * where a half-written group does no harm. */
#ifndef RSMODS_PATCH_H
#define RSMODS_PATCH_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_PATCH_INTERFACE "rsmods.patch"
#define RS_PATCH_VERSION 1

/* Most sites one group may have on one build. */
#define RS_PATCH_MAX_SITES 64

/* One run of bytes inside the game's executable. Frozen for good, so arrays of it are safe. */
typedef struct {
	uint32_t address;           /* Per build, see RSPatchGroup */
	uint32_t size;              /* Length of each array below; at least 1 */
	const uint8_t* expected;    /* The game's own bytes. The whole site has to match, or nothing is written */
	/* NULL compares every byte, which is right wherever the bytes are known. Otherwise 0xFF compares a byte and 0
	 * skips it. Only a whole 4-byte operand that holds an address inside the game's executable may be skipped, since
	 * those are what relocation changes; the host checks that it holds one. */
	const uint8_t* mask;
	const uint8_t* replacement; /* Written in full, over skipped bytes too. To keep an operand, leave it out of the site */
} RSPatchSite;

/* Sites that are written together or not at all. The sites are listed per game build, since one build's addresses mean
 * nothing in another. A build with no sites is one the patch doesn't support. */
typedef struct {
	uint32_t structSize;
	RSStr name; /* Names the group in revert and in the log; unique within the mod */
	/* Rocksmith 2014 Remastered on Steam, September 2022. It is never relocated: addresses are virtual addresses, as a
	 * disassembler shows them. */
	const RSPatchSite* september2022;
	uint32_t september2022Count;
	/* The Learn & Play edition, December 2024. It is relocated at load: addresses are offsets from the start of the
	 * executable's image (RVAs), and absolute operands in its code differ from run to run. */
	const RSPatchSite* learnAndPlayDec2024;
	uint32_t learnAndPlayDec2024Count;
} RSPatchGroup;

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from onEnabled or while the mod is Active. Checks every site and then writes all of them; `group` and
	 * what it points to are only read during the call. The host reverts the group when the mod stops being Active,
	 * before its onDisabled runs, and when its onEnabled fails. RSErr, with the reason in the log, when the mod isn't
	 * Active, the game build is unknown or has no sites, a site's bytes differ or can't be read, a site overlaps a
	 * plugin's patch, or the write fails. A site RSMods has patched itself no longer holds the game's own bytes, so it
	 * differs. Don't retry on every tick. */
	RSResult (RSCALL *apply)(RSCtx ctx, const RSPatchGroup* group);
	/* MainThread. Reverts one group while the mod stays Active. RSErr when the mod has no such group, or when its bytes
	 * can't be put back because something else has changed them since; they are then left as they are. */
	RSResult (RSCALL *revert)(RSCtx ctx, RSStr name);
} RSPatchV1;

#ifdef __cplusplus
}
#endif

#endif
