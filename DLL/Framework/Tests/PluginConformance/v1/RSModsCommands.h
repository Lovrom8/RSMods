/* rsmods.commands v1: key bindings. Mirrors Framework::CommandBinder. */
#ifndef RSMODS_COMMANDS_H
#define RSMODS_COMMANDS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_COMMANDS_INTERFACE "rsmods.commands"
#define RS_COMMANDS_VERSION 1

typedef enum RS_INT32 {
	RSEdgeDown = 0,
	RSEdgeUp = 1
} RSKeyEdge;

typedef enum RS_INT32 {
	RSAvailActive = 0,      /* Only while the mod is Active */
	RSAvailInitialized = 1  /* From initialization until a fault or shutdown, even while disabled */
} RSAvailability;

typedef struct {
	uint32_t structSize;
	uint32_t virtualKey;
	RSKeyEdge edge;
	uint8_t control;
	uint8_t shift;
	uint8_t alt;
	uint8_t repeat;
} RSKeyEvent;

/* MainThread. */
typedef RSResult (RSCALL *RSKeyActionFn)(void* user, RSCtx ctx, const RSKeyEvent* ev);
/* MainThread. Nonzero lets the action run. */
typedef int32_t (RSCALL *RSKeyPredicateFn)(void* user, RSCtx ctx, const RSKeyEvent* ev);

typedef struct {
	uint32_t structSize;
	RSStr keySetting;            /* bindSetting: the Key setting that holds the key's name */
	RSStr name;                  /* bindKey: the command's name */
	uint32_t virtualKey;         /* bindKey: the fixed key */
	RSKeyEdge edge;              /* Zero = RSEdgeDown */
	RSAvailability availability; /* Zero = RSAvailActive */
	RSKeyActionFn action;
	RSKeyPredicateFn predicate;  /* NULL = always */
	void* user;
	RSStr logMessage;            /* Empty = none */
} RSKeyBinding;

typedef struct {
	RSInterfaceHeader hdr;
	/* From onInitialize only. Each reads only its own fields of the binding. RSErr when the binding is incomplete, or when
	 * there is one already for the same edge of the same key setting, or of the same name and key. */
	RSResult (RSCALL *bindSetting)(RSCtx ctx, const RSKeyBinding* binding);
	RSResult (RSCALL *bindKey)(RSCtx ctx, const RSKeyBinding* binding);
} RSCommandsV1;

#ifdef __cplusplus
}
#endif

#endif
