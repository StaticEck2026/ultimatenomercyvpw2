/* collision: the arena is a set of solids -- boxes (the apron, the steps, the table, the barricade's walls) and round
 * posts -- each over a range of heights. A body is an upright cylinder. The floor is cut into a grid of zones, and each
 * zone keeps a short list of the solids that reach into it, so a body only tests the few near it. A body that overlaps
 * a solid is pushed out the shortest way (along the face, or off a corner or a post radially), which makes him slide
 * along a wall instead of sticking to it. */
#include <stdint.h>
#include "collide.h"
#include "arena.h"
#include "mathx.h"

enum { SH_BOX, SH_POST };

typedef struct {
	uint8_t shape, kind;
	int16_t x0, z0, x1, z1;      /* a box's corners; a post: its centre (x0, z0) and radius (x1) */
	int16_t y0, y1;              /* the heights it fills (y down: y0 the top) */
} Solid;

#define MAXSOLIDS 40
static Solid solids[MAXSOLIDS];
static int nsolids;

/* the zones: an 8 x 8 grid over the floor */
#define ZONE_N     8
#define ZONE_SPAN  6144                         /* (-3072 .. 3072) */
#define ZONE_SIZE  (ZONE_SPAN / ZONE_N)
#define ZONE_MAX   12
#define REACH      120                          /* (the widest body a zone list allows for) */
static uint8_t zone[ZONE_N][ZONE_N][ZONE_MAX];
static uint8_t zone_n[ZONE_N][ZONE_N];

static int zone_of(int v) {
	int i = (v + ZONE_SPAN / 2) / ZONE_SIZE;
	return i < 0 ? 0 : i >= ZONE_N ? ZONE_N - 1 : i;
}

static void add_box(int kind, int x0, int z0, int x1, int z1, int y0, int y1) {
	if (nsolids >= MAXSOLIDS) return;
	Solid *s = &solids[nsolids++];
	s->shape = SH_BOX; s->kind = kind;
	s->x0 = x0 < x1 ? x0 : x1; s->x1 = x0 < x1 ? x1 : x0;
	s->z0 = z0 < z1 ? z0 : z1; s->z1 = z0 < z1 ? z1 : z0;
	s->y0 = y0; s->y1 = y1;
}

static void add_post(int kind, int x, int z, int r, int y0, int y1) {
	if (nsolids >= MAXSOLIDS) return;
	Solid *s = &solids[nsolids++];
	s->shape = SH_POST; s->kind = kind;
	s->x0 = x; s->z0 = z; s->x1 = r; s->z1 = 0;
	s->y0 = y0; s->y1 = y1;
}

void collide_init(void) {
	nsolids = 0;
	/* the ring, from the floor: the apron's skirt all round, from the mat down (a body in the ring stands on its top) */
	add_box(HIT_APRON, -APRON, -APRON, APRON, APRON, MAT_Y + 1, FLOOR_Y);
	/* the four posts, floor to top */
	for (int i = 0; i < 4; i++)
		add_post(HIT_POST, (i & 1) ? POST_AT : -POST_AT, (i & 2) ? POST_AT : -POST_AT, POST_R, POST_TOP, FLOOR_Y);
	/* the steel steps, as one block each (the tiers' full footprint) */
	for (int c = 0; c < 2; c++) {
		int sx = c ? 1 : -1, sz = c ? 1 : -1;
		int xa = sx * (APRON + STEPS_OUT), xb = xa + sx * STEPS_DEPTH;
		int za = sz * STEPS_Z0, zb = za + sz * STEPS_W;
		add_box(HIT_STEPS, xa, za, xb, zb, FLOOR_Y - (FLOOR_Y - MAT_Y), FLOOR_Y);
	}
	/* the announce table */
	add_box(HIT_TABLE, -TABLE_X1, -TABLE_HZ, -TABLE_X0, TABLE_HZ, FLOOR_Y - TABLE_H, FLOOR_Y);
	/* the barricade: four thick walls round the floor (the ramp's mouth is closed for now: a wall across it) */
	const int T = 300, B = BARRIER, top = FLOOR_Y - BARRIER_H - 400;
	add_box(HIT_BARRIER, -B - T, B, B + T, B + T, top, FLOOR_Y);
	add_box(HIT_BARRIER, -B - T, -B - T, B + T, -B, top, FLOOR_Y);
	add_box(HIT_BARRIER, -B - T, -B, -B, B, top, FLOOR_Y);
	add_box(HIT_BARRIER, B, -B, B + T, B, top, FLOOR_Y);
	/* the zones: each lists the solids whose footprint, widened by the widest body, reaches into it */
	for (int i = 0; i < ZONE_N; i++) for (int j = 0; j < ZONE_N; j++) zone_n[i][j] = 0;
	for (int k = 0; k < nsolids; k++) {
		Solid *s = &solids[k];
		int x0, x1, z0, z1;
		if (s->shape == SH_POST) { x0 = s->x0 - s->x1; x1 = s->x0 + s->x1; z0 = s->z0 - s->x1; z1 = s->z0 + s->x1; }
		else { x0 = s->x0; x1 = s->x1; z0 = s->z0; z1 = s->z1; }
		for (int i = zone_of(x0 - REACH); i <= zone_of(x1 + REACH); i++)
			for (int j = zone_of(z0 - REACH); j <= zone_of(z1 + REACH); j++)
				if (zone_n[i][j] < ZONE_MAX) zone[i][j][zone_n[i][j]++] = k;
	}
}

int collide_zone_count(int x, int z) { return zone_n[zone_of(x)][zone_of(z)]; }

/* one solid against the circle (x, z, r): the push out, or 0 */
static int push_out(const Solid *s, int x, int z, int r, int *px, int *pz) {
	if (s->shape == SH_POST) {
		int dx = x - s->x0, dz = z - s->z0, R = r + s->x1;
		if (dx >= R || dx <= -R || dz >= R || dz <= -R) return 0;
		int d = isqrt32(dx * dx + dz * dz);
		if (d >= R) return 0;
		if (d == 0) { dx = 1; d = 1; }
		*px = dx * (R - d) / d; *pz = dz * (R - d) / d;
		return R - d;
	}
	/* a box: the nearest point of it */
	int cx = x < s->x0 ? s->x0 : x > s->x1 ? s->x1 : x;
	int cz = z < s->z0 ? s->z0 : z > s->z1 ? s->z1 : z;
	int dx = x - cx, dz = z - cz;
	if (dx >= r || dx <= -r || dz >= r || dz <= -r) return 0;
	if (dx == 0 && dz == 0) {
		/* the centre is inside: out through the nearest face */
		int l = x - s->x0, rr = s->x1 - x, n = z - s->z0, f = s->z1 - z, m = l;
		*px = -(l + r); *pz = 0;
		if (rr < m) { m = rr; *px = rr + r; *pz = 0; }
		if (n < m) { m = n; *px = 0; *pz = -(n + r); }
		if (f < m) { m = f; *px = 0; *pz = f + r; }
		return m + r;
	}
	int d = isqrt32(dx * dx + dz * dz);
	if (d >= r) return 0;
	if (d == 0) d = 1;
	*px = dx * (r - d) / d; *pz = dz * (r - d) / d;
	return r - d;
}

int collide_body(int *x, int *z, int gy, int r, int h, Contact *c) {
	int touched = 0;
	c->kind = HIT_NONE; c->nx = c->nz = 0; c->depth = 0;
	/* two passes: a push out of one solid can put him into the next (a corner) */
	for (int pass = 0; pass < 2; pass++) {
		int zi = zone_of(*x), zj = zone_of(*z);
		for (int k = 0; k < zone_n[zi][zj]; k++) {
			const Solid *s = &solids[zone[zi][zj][k]];
			if (gy <= s->y0 || gy - h >= s->y1) continue;           /* (above it, or under it) */
			int px, pz, depth = push_out(s, *x, *z, r, &px, &pz);
			if (!depth) continue;
			*x += px; *z += pz;
			touched = 1;
			if (depth > c->depth) {
				int len = isqrt32(px * px + pz * pz);
				c->depth = depth; c->kind = s->kind;
				c->nx = len ? px * 4096 / len : 0; c->nz = len ? pz * 4096 / len : 0;
			}
		}
	}
	return touched;
}
