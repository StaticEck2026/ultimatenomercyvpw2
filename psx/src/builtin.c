/* builtin.c: the engine's own wrestlers -- original designs, built from rounded lofted shapes, so the game runs with no ROSTER.BIN at all. */
#include <stdint.h>
#include <string.h>
#include "model.h"
#include "builtin.h"
#include "anim.h"

/* the built-ins' moves: a shared base, each with his own finisher and a few of his own (all the engine's own names) */
#define M(n, a, p) { n, a, p, 0 }
static const MoveDef base_moves[NMOVES] = {
	M("CHEST CHOP", ARC_CHOP, 30), M("HEADBUTT", ARC_STRIKE, 30), M("SMALL PACKAGE", ARC_ROLLUP, 24), M("KNEE LIFT", ARC_KNEE, 30),
	M("SCOOP SLAM", ARC_SLAM, 34), M("SNAP SUPLEX", ARC_SUPLEX, 34), M("ARM DRAG", ARC_FLIP, 28), M("HEADLOCK", ARC_HOLD, 30),
	M("BRAINBUSTER", ARC_SUPLEX, 60), M("POWERSLAM", ARC_POWERSLAM, 58), M("NECKBREAKER", ARC_NECKBREAKER, 55), M("PILEDRIVER", ARC_DRIVER, 64),
	M("DDT", ARC_DDT, 56), M("BELLY TO BELLY", ARC_BELLY, 58), M("SLEEPER HOLD", ARC_HOLD, 50), M("CHOKE LIFT", ARC_LIFT, 62),
	M("CIRCUIT BREAKER", ARC_DRIVER, 110), M("BACKBREAKER", ARC_BACKBREAKER, 50), M("ATOMIC DROP", ARC_SLAM, 48), M("SPEAR", ARC_SPEAR, 52),
	M("JAB", ARC_NAME, 0), M("FRONT KICK", ARC_NAME, 0), M("STOMP", ARC_NAME, 0), M("ELBOW DROP", ARC_NAME, 0), M("CLOTHESLINE", ARC_NAME, 0),
	M("ARMBAR", ARC_HOLD, 40), M("CAMEL CLUTCH", ARC_GHOLD_SIT, 46), M("LEG LOCK", ARC_HOLD, 42), M("KNEE DROP", ARC_STRIKE, 36),
};
static const struct { const char *finisher; uint8_t arc; uint8_t swap_slot; MoveDef swap; } own[] = {
	{ "IRON CURTAIN",   ARC_POWERBOMB, MV_STRONG_B_UP,   M("POWERBOMB", ARC_POWERBOMB, 66) },
	{ "VOLTAGE DROP",   ARC_STUNNER,    MV_STRONG_A_SIDE, M("JUMPING NECKBREAKER", ARC_NECKBREAKER, 58) },
	{ "RELAMPAGO",      ARC_TAKEDOWN, MV_WEAK_B_SIDE, M("HEAD SCISSORS", ARC_TAKEDOWN, 34) },
	{ "GRIZZLY MAUL",   ARC_LIFT,   MV_STRONG_B_DOWN, M("BEAR HUG", ARC_BEARHUG, 56) },
	{ "SUPERNOVA",      ARC_GERMAN, MV_STRONG_A_UP,   M("BRIDGING SUPLEX", ARC_GERMAN, 62) },
	{ "QUITTING TIME",  ARC_FACEBUSTER,   MV_STRONG_A,      M("SPINEBUSTER", ARC_SLAM, 62) },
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

#define MAXV 1000
#define MAXT 1000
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

/* ---- rounded shapes ------------------------------------------------------------------------------------------------ */
/* the light, as the ROM models are lit: from above, in front, to one side (y down), 4096 = 1 */
#define LX (-1843)
#define LY (-3072)
#define LZ (2048)

/* a vertex's shade (128 = 1.0) from its normal (4096 = 1): ambient plus the light */
static int shade_of(int nx, int ny, int nz) {
	int d = (nx * LX + ny * LY + nz * LZ) >> 12;
	if (d < 0) d = d / 4;                          /* (a little back light, so the dark side keeps its shape) */
	int s = 70 + d * 64 / 4096;
	return s < 36 ? 36 : s > 150 ? 150 : s;
}

/* one cross-section of a lofted shape: at height y, an ellipse rx by rz, pushed oz forward */
typedef struct { int16_t y, rx, rz, oz; } Sec;
enum { CAP_TOP = 1, CAP_BOTTOM = 2 };

static Part *new_part(Model *m, Alloc *A, int bone, RGB c, int nv, int nt) {
	if (m->nparts >= MAX_PARTS || A->nv + nv > MAXV || A->nt + nt > MAXT || nv > 255) return 0;
	Part *p = &m->part[m->nparts++];
	p->bone = bone; p->tex = 0xFF;
	p->r = c.r; p->g = c.g; p->b = c.b;
	p->v = A->v + A->nv; p->t = A->t + A->nt;
	p->nv = nv; p->nt = nt;
	memset(p->t, 0, sizeof(Tri) * nt);
	A->nv += nv; A->nt += nt;
	return p;
}

static void tri(Part *p, int *n, int a, int b, int c) { Tri *t = &p->t[(*n)++]; t->a = a; t->b = b; t->c = c; }

/* a lofted shape round a vertical axis at (cx, cz): sections from the top (smallest y) down. Smoothly shaded; `stripe`
 * -1 draws every side, 0 / 1 only the even / odd ones (for a striped shirt: two calls, two colours). */
static void loft(Model *m, Alloc *A, int bone, RGB c, int cx, int cz, const Sec *s, int ns, int sides, int caps, int k16, int stripe) {
	int nv = ns * sides + ((caps & CAP_TOP) != 0) + ((caps & CAP_BOTTOM) != 0);
	int nside = (ns - 1) * sides;
	if (stripe >= 0) nside = (ns - 1) * (sides / 2);
	int nt = nside * 2 + ((caps & CAP_TOP) ? sides : 0) + ((caps & CAP_BOTTOM) ? sides : 0);
	Part *p = new_part(m, A, bone, c, nv, nt);
	if (!p) return;
	const SVECTOR *pv = &PIV[bone];
	for (int j = 0; j < ns; j++) {
		/* the surface's slope (narrowing upward faces up a little) */
		int up = j > 0 ? s[j - 1].rx : s[j].rx, dn = j + 1 < ns ? s[j + 1].rx : s[j].rx;
		int dy = (j + 1 < ns ? s[j + 1].y : s[j].y) - (j > 0 ? s[j - 1].y : s[j].y);
		int slope = dy ? (dn - up) * 4096 / dy : 0;          /* dr/dy */
		if (slope > 4096) slope = 4096;
		if (slope < -4096) slope = -4096;
		for (int k = 0; k < sides; k++) {
			int a = k * 4096 / sides + 4096 / (sides * 2);
			int co = icos(a), si = isin(a);
			SVECTOR *v = &p->v[j * sides + k];
			v->vx = cx + (co * (s[j].rx * k16 / 16) >> 12) - pv->vx;
			v->vy = s[j].y - pv->vy;
			v->vz = cz + s[j].oz + (si * (s[j].rz * k16 / 16) >> 12) - pv->vz;
			v->pad = shade_of(co, -slope, si);
		}
	}
	int n = 0, ci = ns * sides;
	for (int j = 0; j + 1 < ns; j++)
		for (int k = 0; k < sides; k++) {
			if (stripe >= 0 && (k & 1) != stripe) continue;
			int k1 = (k + 1) % sides;
			int a = j * sides + k, b = j * sides + k1, c2 = (j + 1) * sides + k1, d = (j + 1) * sides + k;
			tri(p, &n, a, c2, b);
			tri(p, &n, a, d, c2);
		}
	if (caps & CAP_TOP) {
		SVECTOR *v = &p->v[ci];
		v->vx = cx - pv->vx; v->vy = s[0].y - pv->vy; v->vz = cz + s[0].oz - pv->vz; v->pad = shade_of(0, -4096, 0);
		for (int k = 0; k < sides; k++) tri(p, &n, ci, k, (k + 1) % sides);
		ci++;
	}
	if (caps & CAP_BOTTOM) {
		int b0 = (ns - 1) * sides;
		SVECTOR *v = &p->v[ci];
		v->vx = cx - pv->vx; v->vy = s[ns - 1].y - pv->vy; v->vz = cz + s[ns - 1].oz - pv->vz; v->pad = shade_of(0, 4096, 0);
		for (int k = 0; k < sides; k++) tri(p, &n, ci, b0 + (k + 1) % sides, b0 + k);
	}
}

/* a flat decal facing forward (+z): eyes, brows, a mouth, an emblem */
static void plate(Model *m, Alloc *A, int bone, RGB c, int x0, int y0, int x1, int y1, int z) {
	Part *p = new_part(m, A, bone, c, 4, 2);
	if (!p) return;
	const SVECTOR *pv = &PIV[bone];
	int X[4] = { x0, x1, x1, x0 }, Y[4] = { y0, y0, y1, y1 };
	for (int i = 0; i < 4; i++) {
		p->v[i].vx = X[i] - pv->vx; p->v[i].vy = Y[i] - pv->vy; p->v[i].vz = z - pv->vz; p->v[i].pad = 118;
	}
	int n = 0;
	tri(p, &n, 0, 1, 2);
	tri(p, &n, 0, 2, 3);
}

#define SECS(a) a, (int)(sizeof a / sizeof a[0])

/* the body, top to bottom (y down; the pelvis pivot at 0, the soles at +352: a 6'2" man stands 690 tall) */
static const Sec S_HEAD[]  = { {-350, 16, 17, 0}, {-334, 32, 34, 0}, {-310, 33, 36, 2}, {-286, 29, 34, 5}, {-266, 17, 22, 8} };
static const Sec S_HAIR[]  = { {-356, 22, 23, -3}, {-336, 36, 38, -4}, {-318, 37, 35, -8} };
static const Sec S_NECK[]  = { {-272, 18, 17, -2}, {-240, 22, 20, -2} };
static const Sec S_TORSO[] = { {-258, 34, 22, -2}, {-238, 70, 33, 0}, {-204, 70, 40, 5}, {-150, 56, 36, 4}, {-90, 50, 33, 0} };
static const Sec S_BELT[]  = { {-104, 53, 36, 0}, {-86, 53, 36, 0} };
static const Sec S_HIPS[]  = { {-100, 50, 33, 0}, {-30, 56, 37, -1}, {22, 50, 34, 0}, {36, 34, 25, 0} };
static const Sec S_THIGH[] = { {-6, 31, 31, 0}, {70, 29, 29, 1}, {150, 20, 22, 2} };
static const Sec S_KNEE[]  = { {140, 25, 26, 3}, {180, 24, 25, 4} };
static const Sec S_BOOT[]  = { {168, 20, 21, 1}, {220, 21, 23, 0}, {330, 19, 21, 2} };
static const Sec S_SHIN[]  = { {168, 20, 21, 1}, {220, 21, 23, 0}, {272, 18, 19, 0} };
static const Sec S_UPARM[] = { {-248, 22, 23, 0}, {-226, 27, 27, 0}, {-170, 21, 20, 0}, {-112, 16, 16, 0} };
static const Sec S_FORE[]  = { {-118, 16, 16, 0}, {-88, 18, 17, 1}, {-12, 12, 11, 0} };
static const Sec S_TAPE[]  = { {-44, 14, 13, 0}, {-14, 13, 12, 0} };
static const Sec S_HAND[]  = { {-10, 12, 10, 2}, {36, 12, 8, 3} };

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
	const RGB black = { 20, 20, 20 }, white = { 245, 245, 245 };
	RGB chest = d->singlet ? d->trunks : d->skin;
	RGB legs = d->stripes ? d->trunks : d->skin;       /* (the referee's slacks) */
	/* the trunk */
	if (d->stripes) {
		loft(m, &A, B_CHEST, white, 0, 0, SECS(S_TORSO), 8, CAP_TOP, k, 0);
		loft(m, &A, B_CHEST, black, 0, 0, SECS(S_TORSO), 8, 0, k, 1);
	} else {
		loft(m, &A, B_CHEST, chest, 0, 0, SECS(S_TORSO), 8, CAP_TOP, k, -1);
	}
	if (d->singlet) plate(m, &A, B_CHEST, d->accent, -W(18), -206, W(18), -170, W(44));
	loft(m, &A, B_PELVIS, d->trunks, 0, 0, SECS(S_HIPS), 8, CAP_BOTTOM, k, -1);
	loft(m, &A, B_PELVIS, d->stripes ? black : d->accent, 0, 0, SECS(S_BELT), 8, 0, k, -1);
	/* the head */
	loft(m, &A, B_HEAD, d->skin, 0, 0, SECS(S_NECK), 6, 0, 16, -1);
	loft(m, &A, B_HEAD, d->mask ? d->accent : d->skin, 0, 0, SECS(S_HEAD), 8, CAP_TOP | CAP_BOTTOM, 16, -1);
	if (d->mask) {
		plate(m, &A, B_HEAD, white, -22, -318, -6, -304, 37);
		plate(m, &A, B_HEAD, white, 6, -318, 22, -304, 37);
		plate(m, &A, B_HEAD, d->skin, -10, -290, 10, -280, 36);           /* (the mouth hole) */
	} else {
		loft(m, &A, B_HEAD, d->hair, 0, 0, SECS(S_HAIR), 8, CAP_TOP, 16, -1);
		plate(m, &A, B_HEAD, white, -19, -312, -7, -305, 37);
		plate(m, &A, B_HEAD, white, 7, -312, 19, -305, 37);
		plate(m, &A, B_HEAD, (RGB){30, 25, 20}, -15, -311, -10, -306, 38);
		plate(m, &A, B_HEAD, (RGB){30, 25, 20}, 10, -311, 15, -306, 38);
		plate(m, &A, B_HEAD, d->hair, -21, -320, -6, -316, 37);
		plate(m, &A, B_HEAD, d->hair, 6, -320, 21, -316, 37);
		plate(m, &A, B_HEAD, (RGB){130, 60, 50}, -10, -285, 10, -281, 38);
	}
	/* arms (side A at -x, side B at +x) */
	for (int sd = 0; sd < 2; sd++) {
		int sg = sd ? 1 : -1, up = sd ? B_ARM_B_UP : B_ARM_A_UP, lo = sd ? B_ARM_B_LO : B_ARM_A_LO;
		loft(m, &A, up, d->skin, sg * W(94), 0, SECS(S_UPARM), 6, CAP_TOP, k, -1);
		loft(m, &A, lo, d->skin, sg * W(97), 0, SECS(S_FORE), 6, 0, k, -1);
		if (!d->stripes) loft(m, &A, lo, d->accent, sg * W(97), 0, SECS(S_TAPE), 6, 0, k, -1);
		loft(m, &A, lo, d->skin, sg * W(97), 0, SECS(S_HAND), 6, CAP_BOTTOM, k, -1);
	}
	/* legs */
	for (int sd = 0; sd < 2; sd++) {
		int sg = sd ? 1 : -1, up = sd ? B_LEG_B_UP : B_LEG_A_UP, lo = sd ? B_LEG_B_LO : B_LEG_A_LO;
		int cx = sg * W(46);
		loft(m, &A, up, legs, cx, 0, SECS(S_THIGH), 6, 0, k, -1);
		if (d->stripes) loft(m, &A, lo, legs, cx, 0, SECS(S_SHIN), 6, 0, k, -1);
		else loft(m, &A, lo, d->accent, cx, 0, SECS(S_KNEE), 6, 0, k, -1);
		loft(m, &A, lo, d->boots, cx, 0, d->stripes ? S_BOOT + 1 : S_BOOT, d->stripes ? 2 : 3, 6, CAP_BOTTOM, k, -1);
		box(m, &A, lo, d->boots, cx - W(19), 324, -W(20), cx + W(19), 352, W(46));     /* the foot */
	}
	#undef W
}
