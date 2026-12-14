/* model.h: a wrestler's model -- rigid parts on an 11-bone skeleton -- and the renderer that poses and draws it.
 *
 * A model comes either from ROSTER.BIN (psx/tools/psxconv.py: made from the player's own ROM) or from the built-in
 * wrestlers (builtin.c: the engine's own box-figure designs). Both use the same layout, so the renderer has one path. */
#ifndef MODEL_H
#define MODEL_H

#include <stdint.h>
#include <psxgte.h>

enum {
	B_PELVIS, B_CHEST, B_HEAD,
	B_ARM_A_UP, B_ARM_A_LO, B_ARM_B_UP, B_ARM_B_LO,
	B_LEG_A_UP, B_LEG_A_LO, B_LEG_B_UP, B_LEG_B_LO,
	NBONES
};

extern const uint8_t bone_parent[NBONES];

typedef struct {
	uint8_t a, b, c, pad;
	uint8_t u0, v0, u1, v1, u2, v2;
	uint16_t pad2;
} Tri;

typedef struct {
	uint8_t bone, tex;          /* tex 0xFF: untextured, drawn in r g b */
	uint16_t nv, nt;
	uint8_t r, g, b, pad;
	SVECTOR *v;                 /* relative to the bone's pivot; .pad holds the baked shade (128 = 1.0) */
	Tri *t;
} Part;

typedef struct {
	uint16_t tpage, clut;       /* (once uploaded) */
	uint8_t u, v;               /* the picture's corner inside its texture page */
} TexRef;

/* a wrestler's own moves (ROSTER.BIN version 2, or builtin.c): what each control does for him */
enum {
	MV_WEAK_A, MV_WEAK_A_UP, MV_WEAK_A_SIDE, MV_WEAK_A_DOWN,
	MV_WEAK_B, MV_WEAK_B_UP, MV_WEAK_B_SIDE, MV_WEAK_B_DOWN,
	MV_STRONG_A, MV_STRONG_A_UP, MV_STRONG_A_SIDE, MV_STRONG_A_DOWN,
	MV_STRONG_B, MV_STRONG_B_UP, MV_STRONG_B_SIDE, MV_STRONG_B_DOWN,
	MV_FINISHER, MV_BACK_A, MV_BACK_B, MV_RUNNING,
	MV_PUNCH, MV_KICK, MV_STOMP, MV_ELBOWDROP, MV_RUN_STRIKE,
	/* ground moves on a lying man: at his head or his legs, he face up or face down (a hold, or a strike) */
	MV_GROUND_HEAD_UP, MV_GROUND_HEAD_DOWN, MV_GROUND_LEGS_UP, MV_GROUND_LEGS_DOWN,
	NMOVES
};
#define NMOVES_V2 25        /* (the first ROSTER.BIN v2 packs carried these many) */

typedef struct {
	char name[20];
	uint8_t arc;               /* the animation kind (anim.h ARC_*); 0xFF: none */
	uint8_t power;             /* damage */
	uint16_t pad;
} MoveDef;

#define MAX_PARTS 32
#define MAX_TEX   32

typedef struct {
	int nparts, ntex;
	int stand_h;                /* pelvis pivot to the soles */
	int weight;                 /* pounds (0: not known) */
	SVECTOR pivot[NBONES];
	MoveDef moves[NMOVES];
	int has_moves;
	Part part[MAX_PARTS];
	TexRef tex[MAX_TEX];
} Model;

/* a pose: each bone's rotation (4096 = a turn) */
typedef struct {
	SVECTOR rot[NBONES];
} Pose;

/* the model's root in the world: where the pelvis pivot is, its facing (yaw) and its tilt (pitch: lying down; roll) */
typedef struct {
	VECTOR pos;
	int yaw, pitch, roll;
} Root;

/* ROSTER.BIN blob -> model; uploads its textures into VRAM slot 0 or 1. Returns 0 when the blob is bad. */
int model_from_blob(Model *m, uint8_t *blob, int size, int slot, int version);

/* the camera (set once per frame) */
void cam_set(VECTOR *eye, int yaw, int pitch);

/* pose + draw into the ordering table; returns the next free primitive pointer */
char *model_draw(Model *m, Root *root, Pose *pose, uint32_t *ot, int ot_len, char *pri, int tint);

/* the world matrix of a bone after the last model_draw of that model (for hit points, holds) */
void model_bone_world(int bone, VECTOR *out_point, SVECTOR *local);

/* the view matrix (for drawing world geometry) */
extern MATRIX view_mtx;
void world_to_view(MATRIX *world, MATRIX *out);

#endif
