/* stage.c: the arena -- the ring (mat, apron, posts, turnbuckles, ropes), the floor, the barricade and the crowd. All
 * flat-shaded geometry of the engine's own design, drawn in world space through the view matrix. */
#include <stdint.h>
#include <psxgpu.h>
#include <psxgte.h>
#include <inline_c.h>
#include "stage.h"
#include "model.h"
#include "fighter.h"
#include "mathx.h"

#define MAT_Y     0
#define RH        (RING_HALF + 40)      /* the posts */
#define APRON     APRON_EDGE
#define APRON_Y   FLOOR_Y
#define POST_TOP  (-520)                /* 1.42 m above the mat */

static int ot_len_;

static char *quad(char *pri, uint32_t *ot, SVECTOR *a, SVECTOR *b, SVECTOR *c, SVECTOR *d, int r, int g, int bl, int bias) {
	POLY_F4 *p = (POLY_F4 *)pri;
	int nc, z0, z1, z2, z3;
	gte_ldv3(a, b, c);
	gte_rtpt();
	gte_nclip();
	gte_stopz(&nc);
	if (nc == 0) return pri;                                 /* (the arena is drawn two-sided: only edge-on quads go) */
	gte_stsz3(&z0, &z1, &z2);
	gte_stsxy3(&p->x0, &p->x1, &p->x2);
	gte_ldv0(d);
	gte_rtps();
	gte_stsxy(&p->x3);
	gte_stsz(&z3);
	if (z0 < 64 || z1 < 64 || z2 < 64 || z3 < 64) return pri;
	int otz = (z0 + z1 + z2 + z3) >> 6;                     /* the mean depth / 16, as the models sort */
	otz += bias;
	if (otz <= 0) otz = 1;
	if (otz >= ot_len_) return pri;
	for (int i = 0; i < 4; i++) {
		int16_t *xy = &p->x0 + i * 2;
		if (xy[0] < -1000 || xy[0] > 1320 || xy[1] < -1000 || xy[1] > 1240) return pri;
	}
	setPolyF4(p);
	setRGB0(p, r, g, bl);
	/* d sits opposite a: POLY_F4 wants a, b, c, d as a strip: a b d c */
	int16_t tx = p->x2, ty = p->y2;
	p->x2 = p->x3; p->y2 = p->y3; p->x3 = tx; p->y3 = ty;
	addPrim(ot + otz, p);
	return pri + sizeof(POLY_F4);
}

/* a quad given in order around its edge (a b c d), split into a grid so the PS1's affine, unclipped drawing holds up */
static char *grid(char *pri, uint32_t *ot, SVECTOR *a, SVECTOR *b, SVECTOR *c, SVECTOR *d, int n, int m,
                  int r, int g, int bl, int check, int bias) {
	for (int i = 0; i < n; i++) for (int j = 0; j < m; j++) {
		SVECTOR q[4];
		int us[4] = { i, i + 1, i + 1, i }, vs[4] = { j, j, j + 1, j + 1 };
		for (int k = 0; k < 4; k++) {
			int u = us[k], v = vs[k];
			/* bilinear */
			int x0 = a->vx + (b->vx - a->vx) * u / n, y0 = a->vy + (b->vy - a->vy) * u / n, z0 = a->vz + (b->vz - a->vz) * u / n;
			int x1 = d->vx + (c->vx - d->vx) * u / n, y1 = d->vy + (c->vy - d->vy) * u / n, z1 = d->vz + (c->vz - d->vz) * u / n;
			q[k].vx = x0 + (x1 - x0) * v / m; q[k].vy = y0 + (y1 - y0) * v / m; q[k].vz = z0 + (z1 - z0) * v / m;
		}
		int s = check && ((i + j) & 1) ? 10 : 0;
		pri = quad(pri, ot, &q[0], &q[1], &q[2], &q[3], r - s, g - s, bl - s, bias);
	}
	return pri;
}

static char *box(char *pri, uint32_t *ot, int x0, int y0, int z0, int x1, int y1, int z1, int r, int g, int b) {
	SVECTOR v[8] = {
		{x0,y0,z0},{x1,y0,z0},{x1,y1,z0},{x0,y1,z0},
		{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1},
	};
	/* the faces, each wound outward (seen from outside: a b c d counter-clockwise in the engine's convention) */
	static const uint8_t F[6][4] = { {1,0,3,2}, {4,5,6,7}, {0,4,7,3}, {5,1,2,6}, {0,1,5,4}, {7,6,2,3} };
	static const int SH[6] = { 100, 90, 80, 110, 130, 60 };
	for (int f = 0; f < 6; f++)
		pri = quad(pri, ot, &v[F[f][0]], &v[F[f][1]], &v[F[f][2]], &v[F[f][3]], r * SH[f] >> 7, g * SH[f] >> 7, b * SH[f] >> 7, 0);
	return pri;
}

static char *rope(char *pri, uint32_t *ot, int x0, int z0, int x1, int z1, int y, int r, int g, int b) {
	/* a rope: segments of thin vertical quads, both faces */
	const int n = 8, t = 9;
	for (int i = 0; i < n; i++) {
		SVECTOR a = { x0 + (x1 - x0) * i / n, y - t, z0 + (z1 - z0) * i / n };
		SVECTOR c = { x0 + (x1 - x0) * (i + 1) / n, y - t, z0 + (z1 - z0) * (i + 1) / n };
		SVECTOR a2 = { a.vx, y + t, a.vz }, c2 = { c.vx, y + t, c.vz };
		pri = quad(pri, ot, &a, &c, &c2, &a2, r, g, b, -2);
		pri = quad(pri, ot, &c, &a, &a2, &c2, r * 3 / 4, g * 3 / 4, b * 3 / 4, -2);
	}
	return pri;
}

char *stage_draw(uint32_t *ot, int ot_len, char *pri, int flash) {
	ot_len_ = ot_len;
	gte_SetRotMatrix(&view_mtx);
	gte_SetTransMatrix(&view_mtx);
	/* the mat */
	{
		SVECTOR a = { -APRON, MAT_Y, APRON }, b = { APRON, MAT_Y, APRON }, c = { APRON, MAT_Y, -APRON }, d = { -APRON, MAT_Y, -APRON };
		pri = grid(pri, ot, &a, &b, &c, &d, 8, 8, 70, 90, 150, 1, 24);
	}
	/* the apron's skirt */
	for (int s = 0; s < 4; s++) {
		static const int sx[4][4] = { {-1,1,1,1}, {1,1,1,-1}, {1,-1,-1,-1}, {-1,-1,-1,1} };
		SVECTOR a = { sx[s][0] * APRON, MAT_Y, sx[s][1] * APRON }, b = { sx[s][2] * APRON, MAT_Y, sx[s][3] * APRON };
		SVECTOR c = { b.vx, APRON_Y, b.vz }, d = { a.vx, APRON_Y, a.vz };
		pri = grid(pri, ot, &b, &a, &d, &c, 6, 1, 25, 25, 30, 0, 24);
		pri = grid(pri, ot, &a, &b, &c, &d, 6, 1, 25, 25, 30, 0, 24);
	}
	/* the floor */
	{
		const int F = FLOOR_HALF + 1400;
		SVECTOR a = { -F, APRON_Y, F }, b = { F, APRON_Y, F }, c = { F, APRON_Y, -F }, d = { -F, APRON_Y, -F };
		pri = grid(pri, ot, &a, &b, &c, &d, 8, 8, 40, 36, 34, 1, 40);
	}
	/* the barricade and the crowd: tiers rising away on three sides */
	for (int side = 0; side < 3; side++) {
		for (int tier = 0; tier < 4; tier++) {
			int dist = FLOOR_HALF + 100 + tier * 300, y0 = APRON_Y - 120 - tier * 220, y1 = y0 + 220 + (tier ? 0 : 120);
			SVECTOR a, b;
			if (side == 0) { a = (SVECTOR){-dist, y0, dist}; b = (SVECTOR){dist, y0, dist}; }
			else if (side == 1) { a = (SVECTOR){dist, y0, dist}; b = (SVECTOR){dist, y0, -dist}; }
			else { a = (SVECTOR){-dist, y0, -dist}; b = (SVECTOR){-dist, y0, dist}; }
			int lit = 30 + tier * 6 + (flash ? 40 : 0);
			/* a mottled crowd: alternating cells */
			for (int k = 0; k < 10; k++) {
				SVECTOR p0 = { a.vx + (b.vx - a.vx) * k / 10, y0, a.vz + (b.vz - a.vz) * k / 10 };
				SVECTOR p1 = { a.vx + (b.vx - a.vx) * (k + 1) / 10, y0, a.vz + (b.vz - a.vz) * (k + 1) / 10 };
				SVECTOR p2 = { p1.vx, y1, p1.vz }, p3 = { p0.vx, y1, p0.vz };
				int h = (k * 7 + tier * 13 + side * 5) % 5;
				int rr = tier == 0 ? 20 : lit + h * 9, gg = tier == 0 ? 20 : lit + (4 - h) * 6, bb = tier == 0 ? 60 : lit + h * 4;
				pri = quad(pri, ot, &p1, &p0, &p3, &p2, rr, gg, bb, 60);
			}
		}
	}
	/* posts and turnbuckles */
	for (int i = 0; i < 4; i++) {
		int x = (i & 1) ? RH : -RH, z = (i & 2) ? RH : -RH;
		pri = box(pri, ot, x - 22, POST_TOP, z - 22, x + 22, APRON_Y, z + 22, 180, 180, 190);
		for (int k = 0; k < 3; k++) {
			int y = ROPE_Y(k);
			pri = box(pri, ot, x - 30, y - 30, z - 30, x + 30, y + 30, z + 30, i == 0 ? 200 : 40, 40, i == 0 ? 40 : 200);
		}
	}
	/* ropes */
	for (int k = 0; k < 3; k++) {
		int y = ROPE_Y(k);
		int r = k == 1 ? 230 : 200, g = k == 1 ? 230 : 40, b = k == 1 ? 230 : 40;
		pri = rope(pri, ot, -RH, -RH, RH, -RH, y, r, g, b);
		pri = rope(pri, ot, RH, -RH, RH, RH, y, r, g, b);
		pri = rope(pri, ot, RH, RH, -RH, RH, y, r, g, b);
		pri = rope(pri, ot, -RH, RH, -RH, -RH, y, r, g, b);
	}
	return pri;
}

/* a dark disc under a wrestler, subtracted from what is under it */
char *shadow_draw(uint32_t *ot, int ot_len, char *pri, int x, int z, int r, int gy) {
	ot_len_ = ot_len;
	gte_SetRotMatrix(&view_mtx);
	gte_SetTransMatrix(&view_mtx);
	char *start = pri;
	/* an octagon as four quads fanned from the centre: centre, then three corners each */
	SVECTOR c = { x, MAT_Y - 2 + gy, z }, p[8];
	for (int i = 0; i < 8; i++) {
		p[i].vx = x + (icos(i * 512) * r >> 12);
		p[i].vy = MAT_Y - 2 + gy;
		p[i].vz = z + (isin(i * 512) * r >> 12);
	}
	for (int i = 0; i < 8; i += 2)
		pri = quad(pri, ot, &c, &p[i], &p[i + 1], &p[(i + 2) & 7], 40, 40, 40, 8);
	for (POLY_F4 *p = (POLY_F4 *)start; (char *)p < pri; p++) setSemiTrans(p, 1);
	return pri;
}
