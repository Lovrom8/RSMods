/* rsmods.hooks v1: runs a plugin's function when the game reaches an address. The host puts the jump in, saves the
 * registers, calls the function and goes on where it says, so a plugin needs no assembly and never writes to the game's
 * executable itself. To replace bytes only, use rsmods.patch.
 *
 * The author checks one thing the host can't see: nothing in the game may jump into the middle of the replaced bytes. */
#ifndef RSMODS_HOOKS_H
#define RSMODS_HOOKS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_HOOKS_INTERFACE "rsmods.hooks"
#define RS_HOOKS_VERSION 1

/* Most sites one group may have on one build. */
#define RS_HOOKS_MAX_SITES 64
/* Most exits one site may have. */
#define RS_HOOKS_MAX_EXITS 8

/* Where the game goes on after a callback. Append-only. */
typedef enum RS_INT32 {
	RSHookFailed = -1, /* Switches the mod off as faulted. The game goes on as with RSHookRun, its registers unchanged */
	RSHookRun = 0,     /* The replaced instructions, then what follows them */
	RSHookSkip = 1,    /* What follows the replaced instructions */
	RSHookReturn = 2,  /* The function's caller, with regs->eax as the result. Only where [esp] is the return address */
	RSHookExit = 3     /* The site's exits[regs->exit] */
} RSHookNext;

/* The registers at the site, before the replaced instructions. Changes to the general registers and to the arithmetic
 * flags reach the game; the x87 and SSE registers are kept as they were. */
typedef struct {
	uint32_t structSize;
	uint32_t eax, ecx, edx, ebx, ebp, esi, edi;
	uint32_t eflags;
	uint32_t esp;   /* Read-only. What it points at, such as the arguments, may be changed in place */
	uint32_t exit;  /* For RSHookExit; 0 on entry */
	void* original; /* At a function's first instruction: calling it runs the function without the hook */
} RSHookRegisters;

/* Whichever game thread reaches the site, several at once if they do. The game may be on its audio thread there, or hold a
 * lock such as its allocator's, so don't allocate, lock, log or block, except at a function that does so itself, such as
 * one that opens a device. Gets no RSCtx: leave results in atomics and act on them in onTick. One that crashes counts as RSHookFailed. The game
 * must not throw a C++ exception through it, which it could from `original`. */
typedef RSHookNext (RSCALL *RSHookCallback)(void* user, RSHookRegisters* regs);

/* One place in the game's code. Frozen for good, so arrays of it are safe. */
typedef struct {
	uint32_t address;       /* Per build, see RSHookGroup */
	/* The game's own bytes there, written as in RSPatchSite. Whole instructions, 5 to 32 bytes in all. A jump or call
	 * with a relative target is only possible as the first of them, and only the 5-byte kind. */
	RSStr expected;
	RSHookCallback callback;
	void* user;             /* Must outlive the plugin, which is never unloaded */
	uint32_t argumentBytes; /* For RSHookReturn: the bytes of arguments the function pops, the N of its `ret N` */
	const uint32_t* exits;  /* For RSHookExit: addresses like `address`, outside the replaced bytes */
	uint32_t exitCount;
} RSHookSite;

/* Sites that are hooked together or not at all. The sites are listed per game build, since the builds differ in more
 * than addresses. A build with no sites is one the hooks don't support. */
typedef struct {
	uint32_t structSize;
	RSStr name; /* Names the group in remove and in the log; unique within the mod */
	/* Rocksmith 2014 Remastered on Steam, September 2022: virtual addresses, as a disassembler shows them. */
	const RSHookSite* september2022;
	uint32_t september2022Count;
	/* The Learn & Play edition, December 2024: offsets from the start of the executable's image (RVAs). */
	const RSHookSite* learnAndPlayDec2024;
	uint32_t learnAndPlayDec2024Count;
} RSHookGroup;

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread, from onEnabled or while the mod is Active. Checks every site and then hooks all of them; `group` and
	 * what it points to are only read during the call, `user` excepted. A callback may run before this returns. The
	 * game's other threads keep running while the jumps are written, so place hooks from onEnabled, where they usually go
	 * in while the game is still loading. RSErr, with the reason in the log, when the mod isn't Active, the game build
	 * is unknown or has no sites, a site's bytes differ, can't be read or can't be moved, another plugin's hook or patch
	 * is there, or the write fails. Don't retry on every tick. */
	RSResult (RSCALL *place)(RSCtx ctx, const RSHookGroup* group);
	/* MainThread. No callback of the group starts after it; one that is running may still finish. The host does the same
	 * for all of a mod's groups when it stops being Active, before its onDisabled runs. The jumps stay in the game
	 * until it exits and lead back to the replaced instructions, so placing the same sites again writes nothing.
	 * RSErr when the mod has no such group. */
	RSResult (RSCALL *remove)(RSCtx ctx, RSStr name);
} RSHooksV1;

#ifdef __cplusplus
}
#endif

#endif
