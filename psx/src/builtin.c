/* builtin.c: the engine's own wrestlers -- original box-figure designs, so the game runs with no ROSTER.BIN at all. */
#include <stdint.h>
#include <string.h>
#include "model.h"
#include "builtin.h"
#include "anim.h"

/* the built-ins' moves: a shared base, each with his own finisher and a few of his own (all the engine's own names) */
#define M(n, a, p) { n, a, p, 0 }
static const MoveDef base_moves[NMOVES] = {
	M("FOREARM SMASH", ARC_STRIKE, 30), M("HEADBUTT", ARC_STRIKE, 30), M("SNAPMARE", ARC_TAKEDOWN, 28), M("KNEE LIFT", ARC_STRIKE, 30),
	M("SCOOP SLAM", ARC_SLAM, 34), M("SNAP SUPLEX", ARC_SUPLEX, 34), M("ARM DRAG", ARC_TAKEDOWN, 28), M("HEADLOCK", ARC_HOLD, 30),
	M("BRAINBUSTER", ARC_SUPLEX, 60), M("POWERSLAM", ARC_SLAM, 58), M("NECKBREAKER", ARC_DDT, 55), M("PILEDRIVER", ARC_DRIVER, 64),
	M("DDT", ARC_DDT, 56), M("BELLY TO BELLY", ARC_SUPLEX, 58), M("SLEEPER HOLD", ARC_HOLD, 50), M("CHOKE LIFT", ARC_LIFT, 62),
	M("CIRCUIT BREAKER", ARC_DRIVER, 110), M("BACK DROP", ARC_SUPLEX, 50), M("ATOMIC DROP", ARC_SLAM, 48), M("SPEAR", ARC_TAKEDOWN, 52),
	M("JAB", ARC_NAME, 0), M("FRONT KICK", ARC_NAME, 0), M("STOMP", ARC_NAME, 0), M("ELBOW DROP", ARC_NAME, 0), M("CLOTHESLINE", ARC_NAME, 0),
	M("ARMBAR", ARC_HOLD, 40), M("CAMEL CLUTCH", ARC_HOLD, 46), M("LEG LOCK", ARC_HOLD, 42), M("KNEE DROP", ARC_STRIKE, 36),
};
static const struct { const char *finisher; uint8_t arc; uint8_t swap_slot; MoveDef swap; } own[] = {
	{ "IRON CURTAIN",   ARC_DRIVER, MV_STRONG_B_UP,   M("POWERBOMB", ARC_DRIVER, 66) },
	{ "VOLTAGE DROP",   ARC_DDT,    MV_STRONG_A_SIDE, M("JUMPING NECKBREAKER", ARC_DDT, 58) },
	{ "RELAMPAGO",      ARC_TAKEDOWN, MV_WEAK_B_SIDE, M("HEAD SCISSORS", ARC_TAKEDOWN, 34) },
	{ "GRIZZLY MAUL",   ARC_LIFT,   MV_STRONG_B_DOWN, M("BEAR HUG", ARC_HOLD, 56) },
	{ "SUPERNOVA",      ARC_SUPLEX, MV_STRONG_A_UP,   M("BRIDGING SUPLEX", ARC_SUPLEX, 62) },
	{ "QUITTING TIME",  ARC_SLAM,   MV_STRONG_A,      M("SPINEBUSTER", ARC_SLAM, 62) },
};

const MoveDef *default_moves(void) { return base_moves; }

static void builtin_moves(Model *m, int which) {
	memcpy(m->moves, base_moves, sizeof base_moves);
	m->has_moves = 1;
	if (which < 0) return;
	int k = which % (int)(sizeof own / sizeof own[0]);
	strcpy(m->moves[MV_FINISHER].name, own[k].finisher);
	m->moves[MV_FINISHER].arc = own[k].arc;
	m->moves[own[k].swap_slot] = own[k].swap;
}

typedef struct { uint8_t r, g, b; } RGB;

typedef struct {
	const char *name;
	RGB skin, trunks, boots, hair, accent;
	int bulk;          /* width x bulk / 16 */
	int mask;          /* a full mask in the accent colour */
	int singlet;       /* the trunks colour up the chest too */
	int weight;        /* pounds */
	int stripes;       /* a striped shirt (the referee) */
} Design;

static const Design designs[] = {
	{ "IRONCLAD",    {200,150,110}, {150, 20, 20}, { 40, 40, 40}, { 50, 30, 20}, {230,200, 40}, 18, 0, 0, 265, 0 },
	{ "VOLT KANE",   {220,170,130}, { 20, 60,170}, {230,230,230}, {230,200, 80}, {250,240, 60}, 16, 0, 0, 235, 0 },
	{ "EL RELAMPAGO",{180,120, 80}, { 40,140, 60}, { 40,140, 60}, { 20, 20, 20}, {240,240,240}, 14, 1, 0, 205, 0 },
	{ "BIG GRIZZ",   {150, 95, 60}, { 30, 30, 30}, { 90, 50, 20}, { 30, 20, 10}, {200, 60, 20}, 21, 0, 1, 390, 0 },
	{ "NOVA STAR",   {235,185,150}, {180, 40,160}, {180, 40,160}, {200, 40, 40}, {250,250,250}, 14, 0, 1, 215, 0 },
	{ "THE FOREMAN", {190,140,100}, {220,120, 20}, { 60, 60, 60}, {120,120,120}, { 40, 40, 40}, 19, 0, 0, 300, 0 },
};

#define NDESIGNS (sizeof designs / sizeof designs[0])
/* the referee: not on the roster */
static const Design referee = { "REFEREE", {205,160,120}, {25,25,25}, {20,20,20}, {60,40,25}, {20,20,20}, 13, 0, 0, 180, 1 };
int builtin_count(void) { return NDESIGNS; }
const char *builtin_name(int i) { return designs[i].name; }

/* the rest pose's pivots (y down; the pelvis at 0, the soles at +352) */
static const SVECTOR PIV[NBONES] = {
	{0, 0, 0}, {0, -90, 0}, {0, -244, 0},
	{-96, -224, 0}, {-98, -112, 0}, {96, -224, 0}, {98, -112, 0},
	{-44, -10, 0}, {-46, 146, 0}, {44, -10, 0}, {46, 146, 0},
};

#define MAXV 900
#define MAXT 450
static SVECTOR vbuf[3][MAXV];
static Tri tbuf[3][MAXT];

typedef struct { int nv, nt; SVECTOR *v; Tri *t; } Alloc;

/* a box on a bone; coordinates in the rest pose. Six faces, four vertices each (flat-lit per face). */
static void box(Model *m, Alloc *A, int bone, RGB c, int x0, int y0, int z0, int x1, int y1, int z1) {
	static const int8_t F[6][4][3] = {
		{{0,0,1},{1,0,1},{1,1,1},{0,1,1}},   /* front  (+z) */
		{{1,0,0},{0,0,0},{0,1,0},{1,1,0}},   /* back   (-z) */
		{{1,0,1},{1,0,0},{1,1,0},{1,1,1}},   /* +x */
		{{0,0,0},{0,0,1},{0,1,1},{0,1,0}},   /* -x */
		{{0,0,0},{1,0,0},{1,0,1},{0,0,1}},   /* top    (-y) */
		{{0,1,1},{1,1,1},{1,1,0},{0,1,0}},   /* bottom (+y) */
	};
	static const uint8_t SH[6] = { 140, 80, 110, 100, 150, 70 };
	if (m->nparts >= MAX_PARTS || A->nv + 24 > MAXV || A->nt + 12 > MAXT) return;
	Part *p = &m->part[m->nparts++];
	p->bone = bone; p->tex = 0xFF;
	p->r = c.r; p->g = c.g; p->b = c.b;
	p->v = A->v + A->nv; p->t = A->t + A->nt;
	p->nv = 24; p->nt = 12;
	int X[2] = { x0, x1 }, Y[2] = { y0, y1 }, Z[2] = { z0, z1 };
	for (int f = 0; f < 6; f++) {
		for (int k = 0; k < 4; k++) {
			SVECTOR *v = &p->v[f * 4 + k];
			v->vx = X[F[f][k][0]] - PIV[bone].vx;
			v->vy = Y[F[f][k][1]] - PIV[bone].vy;
			v->vz = Z[F[f][k][2]] - PIV[bone].vz;
			v->pad = SH[f];
		}
		Tri *t = &p->t[f * 2];
		memset(t, 0, sizeof(Tri) * 2);
		/* wound so that, seen from outside, the corners run 0 1 2 / 0 2 3 */
		t[0].a = f * 4; t[0].b = f * 4 + 1; t[0].c = f * 4 + 2;
		t[1].a = f * 4; t[1].b = f * 4 + 2; t[1].c = f * 4 + 3;
	}
	A->nv += 24; A->nt += 12;
}

void builtin_model(Model *m, int which, int slot) {
	const Design *d = which < 0 ? &referee : &designs[which % NDESIGNS];
	Alloc A = { 0, 0, vbuf[slot], tbuf[slot] };
	int k = d->bulk;
	#define W(x) ((x) * k / 16)
	memset(m, 0, sizeof *m);
	m->stand_h = 352;
	m->weight = d->weight;
	builtin_moves(m, which);
	memcpy(m->pivot, PIV, sizeof PIV);
	RGB chest = d->singlet ? d->trunks : d->stripes ? (RGB){235, 235, 235} : d->skin;
	/* pelvis: the trunks */
	box(m, &A, B_PELVIS, d->trunks, -W(56), -96, -W(34), W(56), 30, W(34));
	/* chest, shoulders */
	box(m, &A, B_CHEST, chest, -W(60), -236, -W(36), W(60), -96, W(38));
	box(m, &A, B_CHEST, d->skin, -W(76), -244, -W(30), W(76), -206, W(30));
	if (d->stripes)
		for (int k = 0; k < 4; k++)
			box(m, &A, B_CHEST, (RGB){20, 20, 20}, -W(62) + k * W(34), -234, -W(38), -W(62) + k * W(34) + W(12), -98, W(40));
	if (d->singlet) box(m, &A, B_CHEST, d->accent, -W(20), -200, W(38), W(20), -140, W(40));
	/* head and neck */
	box(m, &A, B_HEAD, d->skin, -20, -262, -20, 20, -236, 20);
	box(m, &A, B_HEAD, d->mask ? d->accent : d->skin, -34, -340, -32, 34, -258, 36);
	if (d->mask) {
		box(m, &A, B_HEAD, (RGB){250, 250, 250}, -24, -320, 36, -6, -306, 38);
		box(m, &A, B_HEAD, (RGB){250, 250, 250}, 6, -320, 36, 24, -306, 38);
	} else {
		box(m, &A, B_HEAD, d->hair, -36, -356, -36, 36, -330, 30);
		box(m, &A, B_HEAD, (RGB){20, 20, 20}, -20, -316, 36, -8, -308, 38);
		box(m, &A, B_HEAD, (RGB){20, 20, 20}, 8, -316, 36, 20, -308, 38);
	}
	/* arms (side A at -x, side B at +x) */
	for (int s = 0; s < 2; s++) {
		int sg = s ? 1 : -1, up = s ? B_ARM_B_UP : B_ARM_A_UP, lo = s ? B_ARM_B_LO : B_ARM_A_LO;
		int cx = sg * W(96);
		box(m, &A, up, d->skin, cx - W(20), -236, -W(20), cx + W(20), -108, W(20));
		box(m, &A, lo, d->skin, cx - W(17), -116, -W(17), cx + W(17), 0, W(17));
		box(m, &A, lo, d->accent, cx - W(19), -40, -W(19), cx + W(19), -14, W(19));     /* wrist tape */
		box(m, &A, lo, d->skin, cx - W(16), 0, -W(14), cx + W(16), 40, W(16));          /* fist */
	}
	/* legs */
	for (int s = 0; s < 2; s++) {
		int sg = s ? 1 : -1, up = s ? B_LEG_B_UP : B_LEG_A_UP, lo = s ? B_LEG_B_LO : B_LEG_A_LO;
		int cx = sg * W(46);
		box(m, &A, up, d->skin, cx - W(26), 20, -W(26), cx + W(26), 150, W(26));
		box(m, &A, lo, d->boots, cx - W(23), 140, -W(23), cx + W(23), 330, W(23));
		box(m, &A, lo, d->boots, cx - W(23), 320, -W(23), cx + W(23), 352, W(46));     /* foot */
		box(m, &A, lo, d->accent, cx - W(25), 150, -W(25), cx + W(25), 176, W(25));     /* knee pad */
	}
	#undef W
}
