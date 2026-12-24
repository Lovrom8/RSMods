/* rsmods.objects v1: the size, place and colour of things in the game during a song, such as the fret numbers, the venue
 * and its lights. The host holds each change, applies it on the game's own thread, also to objects that turn up later,
 * and puts the game's values back. */
#ifndef RSMODS_OBJECTS_H
#define RSMODS_OBJECTS_H

#include "RSModsPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RS_OBJECTS_INTERFACE "rsmods.objects"
#define RS_OBJECTS_VERSION 1

/* Append-only. */
typedef enum RS_INT32 {
	RSObjectSize = 0,        /* One number, times the game's own size. 0 hides it */
	RSObjectPosition = 1,    /* x, y and z, added to the game's own place; z is up */
	RSObjectColor = 2,       /* Red, green and blue of a light, instead of the game's. 1 is full, and more is brighter */
	RSObjectAmbientColor = 3, /* The same for the light it casts everywhere */
	RSObjectRotation = 4,    /* Degrees around x, y and z, added to the game's own */
	RSObjectSurfaceColor = 5, /* Red, green and blue its surface shows, instead of the game's. 1 is full */
	RSObjectFieldOfView = 6  /* One number, times a camera's own angle. Below 1 zooms in. Above 0 */
} RSObjectSetting;

typedef struct {
	uint32_t structSize; /* Set by the plugin in the first element, and the distance between elements */
	uint32_t has;        /* A bit for each RSObjectSetting the object has: 1 << RSObjectSize and so on */
	char kind[64];       /* Such as "MeshGuitarNumber1", ending in 0 */
	float size;
	float position[3];
	float color[3];
	float ambientColor[3];
	float rotation[3];
	float surfaceColor[3]; /* Of its first material */
	float fieldOfView;     /* Degrees */
} RSObject;

/* Everything here is MainThread only. A kind is the game's own name for it, or the start of one followed by *. */
typedef struct {
	RSInterfaceHeader hdr;
	/* While the mod is Active. Three finite numbers, of which a size and a field of view use the first. Replaces the mod's earlier change of
	 * the same kind and setting. It shows only during a song, within about a tenth of a second, and goes away with the
	 * mod. What the game places itself can't be moved or turned, and what it draws many at once, such as the notes, gutters
	 * and beat lines in play, can't be recoloured. RSErr on a game whose objects can't be changed. */
	RSResult (RSCALL *change)(RSCtx ctx, RSStr kind, RSObjectSetting setting, const float* amount);
	/* Undoes the mod's changes to `kind`, spelled as in `change`; an empty kind undoes all of them. */
	RSResult (RSCALL *restore)(RSCtx ctx, RSStr kind);
	/* During a song. Fills up to `capacity` objects as the game last had them and sets `count` to how many there are.
	 * RSErr until the game has been asked, which the first call does: try again next tick. Nobody asking for two seconds
	 * ends the reading, and the next call starts it again. */
	RSResult (RSCALL *list)(RSCtx ctx, RSStr kind, RSObject* objects, uint32_t capacity, uint32_t* count);
} RSObjectsV1;

#ifdef __cplusplus
}
#endif

#endif
