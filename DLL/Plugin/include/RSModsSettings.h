/* rsmods.settings v1: reading setting values. Mirrors ModContext::IsOn, Int and Value. */
#ifndef RSMODS_SETTINGS_H
#define RSMODS_SETTINGS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_SETTINGS_INTERFACE "rsmods.settings"
#define RS_SETTINGS_VERSION 1

typedef struct {
	RSInterfaceHeader hdr;
	/* MainThread. Any declared key, the plugin's own or core's. */
	int32_t (RSCALL *isOn)(RSCtx ctx, RSStr key);
	int32_t (RSCALL *getInt)(RSCtx ctx, RSStr key);
	/* Copies at most cap bytes into buf and returns the full length, so a caller can size buf and ask again. */
	uint32_t (RSCALL *getString)(RSCtx ctx, RSStr key, char* buf, uint32_t cap);
} RSSettingsV1;

#ifdef __cplusplus
}
#endif

#endif
