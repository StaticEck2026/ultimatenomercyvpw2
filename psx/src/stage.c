/* stage.c: the arena -- the ring (mat, apron, posts, turnbuckles, ropes), the floor, the barricade and the crowd. All
 * flat-shaded geometry of the engine's own design, drawn in world space through the view matrix. */
#include <stdint.h>
#include <psxgpu.h>
#include <string.h>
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
#define POST_AT   (APRON - 40)          /* the posts: at the corners of the apron */
#ifndef SKIRT_CULL
#define SKIRT_CULL (-1)
#endif
#define CORNER_CUT 90                   /* (the skirt stops short of each corner, round the post) */

static int ot_len_;
static int cull_;          /* (solid shapes: their back faces are skipped) */

static char *quad(char *pri, uint32_t *ot, SVECTOR *a, SVECTOR *b, SVECTOR *c, SVECTOR *d, int r, int g, int bl, int bias) {
	POLY_F4 *p = (POLY_F4 *)pri;
	int nc, z0, z1, z2, z3;
	gte_ldv3(a, b, c);
	gte_rtpt();
	gte_nclip();
	gte_stopz(&nc);
	if (nc == 0 || (cull_ > 0 && nc < 0) || (cull_ < 0 && nc > 0)) return pri;            /* (the arena is drawn two-sided: only edge-on quads go) */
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

/* an upright round post (eight sides) */
static char *prism(char *pri, uint32_t *ot, int x, int z, int rad, int y0, int y1, int r, int g, int b) {
	static const int SH[8] = { 120, 104, 84, 70, 64, 74, 92, 112 };
	cull_ = 1;
	for (int i = 0; i < 8; i++) {
		int a0 = i * 512, a1 = a0 + 512;
		SVECTOR p = { x + (icos(a0) * rad >> 12), y0, z + (isin(a0) * rad >> 12) };
		SVECTOR q = { x + (icos(a1) * rad >> 12), y0, z + (isin(a1) * rad >> 12) };
		SVECTOR q2 = { q.vx, y1, q.vz }, p2 = { p.vx, y1, p.vz };
		pri = quad(pri, ot, &p, &q, &q2, &p2, r * SH[i] >> 7, g * SH[i] >> 7, b * SH[i] >> 7, 0);
	}
	SVECTOR c[4];                                            /* the top */
	for (int i = 0; i < 4; i++) { c[i].vx = x + (icos(i * 1024) * rad >> 12); c[i].vy = y0; c[i].vz = z + (isin(i * 1024) * rad >> 12); }
	pri = quad(pri, ot, &c[0], &c[1], &c[2], &c[3], r, g, b, 0);
	cull_ = 0;
	return pri;
}

/* a box turned on the ground: centre (x, y, z), facing (ux, uz) (a 4096 unit vector), half depth along the facing,
 * half width across, half height */
static char *obox(char *pri, uint32_t *ot, int x, int y, int z, int ux, int uz, int hd, int hw, int hh, int r, int g, int b) {
	int ax = ux * hd >> 12, az = uz * hd >> 12;              /* (along) */
	int cx = -uz * hw >> 12, cz = ux * hw >> 12;             /* (across) */
	SVECTOR v[8];
	for (int i = 0; i < 8; i++) {
		int sa = (i & 1) ? 1 : -1, sc = (i & 2) ? 1 : -1, sy = (i & 4) ? 1 : -1;
		v[i].vx = x + sa * ax + sc * cx; v[i].vz = z + sa * az + sc * cz; v[i].vy = y + sy * hh;
	}
	/* faces: front (+along) brightest, the top, the sides, the back */
	static const uint8_t F[6][4] = { {1,3,7,5}, {0,4,6,2}, {0,1,5,4}, {2,6,7,3}, {0,2,3,1}, {4,5,7,6} };
	static const int SH[6] = { 132, 60, 96, 96, 112, 70 };
	cull_ = 1;
	for (int f = 0; f < 6; f++)
		pri = quad(pri, ot, &v[F[f][0]], &v[F[f][1]], &v[F[f][2]], &v[F[f][3]], r * SH[f] >> 7, g * SH[f] >> 7, b * SH[f] >> 7, 0);
	cull_ = 0;
	return pri;
}

/* ---- the ropes: they give where a body leans or runs into them, and shake when the ring takes a big impact ---------- */
static int nbody, body_x[2], body_z[2];
static int wobble, wob_t;

void stage_bodies(int n, const int *x, const int *z) {
	nbody = n > 2 ? 2 : n;
	for (int i = 0; i < nbody; i++) { body_x[i] = x[i]; body_z[i] = z[i]; }
}

void stage_impact(int strength) { if (strength > wobble) wobble = strength; }

/* how far the rope at (px, pz) is pushed out (along its outward normal nx, nz) by a body against it */
static int rope_give(int px, int pz, int nx, int nz) {
	int best = 0;
	for (int i = 0; i < nbody; i++) {
		int out = body_x[i] * nx + body_z[i] * nz;                    /* (how far out the body is) */
		int depth = out + 70 - RH;
		if (depth <= 0) continue;
		int along = nx ? body_z[i] - pz : body_x[i] - px;
		if (along < 0) along = -along;
		if (along >= 420) continue;
		int g = depth * (420 - along) / 420;
		if (g > best) best = g;
	}
	return best > 120 ? 120 : best;
}

static char *rope(char *pri, uint32_t *ot, int x0, int z0, int x1, int z1, int y, int r, int g, int b) {
	/* a rope: segments of thin vertical quads, both faces; pushed out where a body is against it */
	const int n = 12, t = 9;
	int nx = x0 == x1 ? (x0 > 0 ? 1 : -1) : 0, nz = x0 == x1 ? 0 : (z0 > 0 ? 1 : -1);
	SVECTOR p[13];
	for (int i = 0; i <= n; i++) {
		int px = x0 + (x1 - x0) * i / n, pz = z0 + (z1 - z0) * i / n;
		int give = (i == 0 || i == n) ? 0 : rope_give(px, pz, nx, nz);
		int w = wobble ? (wobble * isin(wob_t * 600) >> 12) * isin(i * 2048 / n) >> 12 : 0;
		p[i].vx = px + nx * give; p[i].vz = pz + nz * give; p[i].vy = y + w;
	}
	for (int i = 0; i < n; i++) {
		SVECTOR a = { p[i].vx, p[i].vy - t, p[i].vz }, c = { p[i + 1].vx, p[i + 1].vy - t, p[i + 1].vz };
		SVECTOR a2 = { a.vx, p[i].vy + t, a.vz }, c2 = { c.vx, p[i + 1].vy + t, c.vz };
		pri = quad(pri, ot, &a, &c, &c2, &a2, r, g, b, -2);
		pri = quad(pri, ot, &c, &a, &a2, &c2, r * 3 / 4, g * 3 / 4, b * 3 / 4, -2);
	}
	return pri;
}

/* ---- block letters (the arena's own logo, "UNM") ------------------------------------------------------------------------- */
static const uint8_t LOGO[3][5] = {
	{ 0x11, 0x11, 0x11, 0x11, 0x0E },     /* U */
	{ 0x11, 0x19, 0x15, 0x13, 0x11 },     /* N */
	{ 0x11, 0x1B, 0x15, 0x11, 0x11 },     /* M */
};
/* the logo on a plane: o its top-left corner, u one cell to the right, v one cell down */
static char *logo(char *pri, uint32_t *ot, SVECTOR *o, SVECTOR *u, SVECTOR *v, int r, int g, int b, int bias) {
	for (int L = 0; L < 3; L++)
		for (int row = 0; row < 5; row++)
			for (int col = 0; col < 5; col++) {
				if (!(LOGO[L][row] & (0x10 >> col))) continue;
				int run = 1;                               /* (a run of cells along the row: one quad) */
				while (col + run < 5 && (LOGO[L][row] & (0x10 >> (col + run)))) run++;
				int cx = L * 6 + col, cy = row;
				col += run - 1;
				SVECTOR q[4];
				int us[4] = { cx, cx + run, cx + run, cx }, vs[4] = { cy, cy, cy + 1, cy + 1 };
				for (int k = 0; k < 4; k++) {
					q[k].vx = o->vx + u->vx * us[k] + v->vx * vs[k];
					q[k].vy = o->vy + u->vy * us[k] + v->vy * vs[k];
					q[k].vz = o->vz + u->vz * us[k] + v->vz * vs[k];
				}
				pri = quad(pri, ot, &q[0], &q[1], &q[2], &q[3], r, g, b, bias);
			}
	return pri;
}

/* a lit floor: the cells shaded by how far they are from a light over (lx, lz) */
static char *lit_floor(char *pri, uint32_t *ot, int x0, int z0, int x1, int z1, int y, int n, int r, int g, int b,
                       int lx, int lz, int reach, int bias) {
	for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
		int ax = x0 + (x1 - x0) * i / n, bx = x0 + (x1 - x0) * (i + 1) / n;
		int az = z0 + (z1 - z0) * j / n, bz = z0 + (z1 - z0) * (j + 1) / n;
		int dx = (ax + bx) / 2 - lx, dz = (az + bz) / 2 - lz;
		int d = isqrt32(dx * dx + dz * dz);
		int k = 150 - d * 70 / reach;
		if (k < 60) k = 60;
		SVECTOR p0 = { ax, y, az }, p1 = { bx, y, az }, p2 = { bx, y, bz }, p3 = { ax, y, bz };
		int rr = r * k >> 7, gg = g * k >> 7, bb = b * k >> 7;
		pri = quad(pri, ot, &p0, &p1, &p2, &p3, rr > 255 ? 255 : rr, gg > 255 ? 255 : gg, bb > 255 ? 255 : bb, bias);
	}
	return pri;
}

/* ---- the crowd: one generated picture of a row of fans (two frames: sitting, and up cheering), on big slanted strips -- */
#define CROWD_TX  896                 /* (a free texture page, beside the wrestlers' slots and below the font) */
#define CROWD_CY  128
static uint16_t crowd_tpage, crowd_clut;

static uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16; return x; }

void stage_init(void) {
	/* 64 x 64 pixels, 4-bit: two frames of 32 rows, eight fans to a frame row */
	static uint8_t pix[64 * 64 / 2];
	static uint16_t clut[16];
	static const uint8_t pal[16][3] = {
		{ 18, 16, 22 }, { 222, 178, 142 }, { 190, 140, 100 }, { 140, 96, 64 }, { 92, 62, 42 },          /* seats; skin x4 */
		{ 170, 30, 30 }, { 30, 50, 140 }, { 220, 220, 220 }, { 30, 30, 34 }, { 40, 120, 60 },             /* shirts */
		{ 190, 160, 40 }, { 120, 40, 130 }, { 70, 70, 80 }, { 40, 30, 22 }, { 245, 245, 235 }, { 8, 8, 10 },
	};
	for (int i = 0; i < 16; i++) clut[i] = (pal[i][0] >> 3) | ((pal[i][1] >> 3) << 5) | ((pal[i][2] >> 3) << 10) | (i ? 0 : 0x8000);
	memset(pix, 0, sizeof pix);
	for (int fr = 0; fr < 2; fr++)
		for (int fan = 0; fan < 8; fan++) {
			uint32_t h = hash32(fan * 977 + 13);
			int up = fr && (h & 3) != 0;                   /* (most stand and cheer) */
			int x0 = fan * 8, top = 4 + (h >> 4 & 3) - up * 3, skin = 1 + (h >> 8 & 3), shirt = 5 + (h >> 12 & 7);
			int hair = (h >> 16 & 1) ? 13 : 15, sign = !fr && (h >> 20 & 15) == 3;
			for (int y = 0; y < 32; y++)
				for (int x = 0; x < 8; x++) {
					int c = 0, dx = x - 3;
					if (y >= top && y < top + 6 && dx >= -2 && dx <= 1) c = y == top ? hair : skin;            /* the head */
					else if (y >= top + 6 && y < 26 && dx >= -3 && dx <= 2) c = shirt;                     /* the body */
					if (up && y >= top - 4 && y < top + 7 && (dx == -4 || dx == 3)) c = skin;              /* arms up */
					if (sign && y >= 2 && y < 9 && dx >= -3 && dx <= 3) c = 14;                           /* a sign */
					int px = x0 + x, py = fr * 32 + y;
					uint8_t *b = &pix[(py * 64 + px) >> 1];
					if (px & 1) *b = (*b & 0x0F) | (c << 4); else *b = (*b & 0xF0) | c;
				}
		}
	RECT r = { CROWD_TX, 0, 16, 64 };
	LoadImage(&r, (uint32_t *)pix);
	RECT rc = { CROWD_TX, CROWD_CY, 16, 1 };
	LoadImage(&rc, (uint32_t *)clut);
	DrawSync(0);
	crowd_tpage = getTPage(0, 0, CROWD_TX, 0);
	crowd_clut = getClut(CROWD_TX, CROWD_CY);
}

/* a textured quad (a b c d round its edge), u0..u1 across and v0..v1 down, lit k (128 = 1.0) */
static char *tquad(char *pri, uint32_t *ot, SVECTOR *a, SVECTOR *b, SVECTOR *c, SVECTOR *d, int u0, int v0, int u1, int v1, int k, int bias) {
	POLY_FT4 *p = (POLY_FT4 *)pri;
	int nc, z0, z1, z2, z3;
	gte_ldv3(a, b, c);
	gte_rtpt();
	gte_nclip();
	gte_stopz(&nc);
	if (nc == 0) return pri;
	gte_stsz3(&z0, &z1, &z2);
	gte_stsxy3(&p->x0, &p->x1, &p->x3);
	gte_ldv0(d);
	gte_rtps();
	gte_stsxy(&p->x2);
	gte_stsz(&z3);
	if (z0 < 64 || z1 < 64 || z2 < 64 || z3 < 64) return pri;
	int otz = ((z0 + z1 + z2 + z3) >> 6) + bias;
	if (otz <= 0) otz = 1;
	if (otz >= ot_len_) return pri;
	for (int i = 0; i < 4; i++) {
		int16_t *xy = &p->x0 + i * 4;            /* (POLY_FT4: x, y, then u v / clut, per corner) */
		if (xy[0] < -1000 || xy[0] > 1320 || xy[1] < -1000 || xy[1] > 1240) return pri;
	}
	setPolyFT4(p);
	setRGB0(p, k, k, k);
	/* corners as a strip: a b d c */
	setUV4(p, u0, v0, u1, v0, u0, v1, u1, v1);
	p->tpage = crowd_tpage;
	p->clut = crowd_clut;
	addPrim(ot + otz, p);
	return pri + sizeof(POLY_FT4);
}

/* a block of crowd along one side (0 far, 1 right, 2 near, 3 left), from..to along it: rows rising away, slanted */
static char *crowd(char *pri, uint32_t *ot, int side, int from, int to, int dist0, int flash, int frame) {
	const int seg = 720;                      /* (four fans' width of picture per strip) */
	int n = (to - from + seg - 1) / seg;
	for (int tier = 0; tier < 4; tier++) {
		int d0 = dist0 + tier * 300, d1 = d0 + 300;
		int yb = FLOOR_Y - 80 - tier * 210, yt = yb - 260;
		int k = (flash ? 170 : 104) - tier * 8;
		for (int i = 0; i < n; i++) {
			int a = from + (to - from) * i / n, b = from + (to - from) * (i + 1) / n;
			SVECTOR p0, p1, p2, p3;
			#define AT(v, s_, y_, d_) do { \
				if (side == 0) v = (SVECTOR){ s_, y_, d_ }; else if (side == 1) v = (SVECTOR){ d_, y_, -(s_) }; \
				else if (side == 2) v = (SVECTOR){ -(s_), y_, -(d_) }; else v = (SVECTOR){ -(d_), y_, s_ }; } while (0)
			AT(p0, a, yt, d1); AT(p1, b, yt, d1); AT(p2, b, yb, d0); AT(p3, a, yb, d0);
			#undef AT
			uint32_t h = hash32(side * 131 + tier * 17 + i);
			int cheer = flash || (((frame >> 4) + (h & 7)) & 7) == 0;
			int u0 = (h & 1) * 32, v0 = cheer ? 32 : 0;
			pri = tquad(pri, ot, &p0, &p1, &p2, &p3, u0, v0, u0 + 31, v0 + 31, k, 60);
		}
	}
	return pri;
}

#define BARRIER   (FLOOR_HALF + 40)
#define RAMP_W    300                     /* the entrance ramp's half-width */
#define SET_X     (FLOOR_HALF + 1500)     /* the entrance stage's front edge */
#define SET_Y     (FLOOR_Y - 300)         /* its deck */

char *stage_draw(uint32_t *ot, int ot_len, char *pri, int flash) {
	static int frame;
	frame++;
	if (wobble) { wob_t++; wobble = wobble * 7 / 8; } else wob_t = 0;
	ot_len_ = ot_len;
	gte_SetRotMatrix(&view_mtx);
	gte_SetTransMatrix(&view_mtx);
	/* the canvas: lit from above the ring, with the logo in the middle */
	pri = lit_floor(pri, ot, -APRON, -APRON, APRON, APRON, MAT_Y, 8, 82, 104, 168, 0, 0, APRON * 2, 48);
	{
		SVECTOR o = { -476, MAT_Y - 1, 225 }, u = { 56, 0, 0 }, v = { 0, 0, -90 };
		pri = logo(pri, ot, &o, &u, &v, 210, 210, 225, 36);
	}
	/* the apron's skirt (black, a red band and the logo on each side), hung between the corner posts */
	for (int s = 0; s < 4; s++) {
		static const int sx[4][4] = { {-1,1,1,1}, {1,1,1,-1}, {1,-1,-1,-1}, {-1,-1,-1,1} };
		const int K = APRON - CORNER_CUT;
		/* (the side runs short of each corner by CORNER_CUT; the post stands in the cut) */
		SVECTOR a = { sx[s][0] * (sx[s][0] == sx[s][2] ? APRON : K), MAT_Y, sx[s][1] * (sx[s][1] == sx[s][3] ? APRON : K) };
		SVECTOR b = { sx[s][2] * (sx[s][0] == sx[s][2] ? APRON : K), MAT_Y, sx[s][3] * (sx[s][1] == sx[s][3] ? APRON : K) };
		SVECTOR c = { b.vx, APRON_Y, b.vz }, d = { a.vx, APRON_Y, a.vz };
		cull_ = SKIRT_CULL;                      /* (seen from outside only: from in the ring, it's under the canvas) */
		pri = grid(pri, ot, &a, &b, &c, &d, 6, 1, 18, 18, 22, 0, 24);
		{
			/* the cut corner behind the post at b's end */
			SVECTOR e = { b.vx, MAT_Y, b.vz }, f;
			f.vx = sx[s][2] * APRON; f.vz = sx[s][3] * APRON;
			if (sx[s][0] == sx[s][2]) { f.vx = sx[s][2] * K; f.vz = sx[s][3] * APRON; e.vz = sx[s][3] * K; e.vx = sx[s][2] * APRON; }
			else { f.vx = sx[s][2] * APRON; f.vz = sx[s][3] * K; e.vx = sx[s][2] * K; e.vz = sx[s][3] * APRON; }
			f.vy = MAT_Y;
			SVECTOR g = { f.vx, APRON_Y, f.vz }, h = { e.vx, APRON_Y, e.vz };
			pri = quad(pri, ot, &e, &f, &g, &h, 14, 14, 18, 24);
		}
		/* the red band along the top */
		SVECTOR e = { a.vx, MAT_Y + 40, a.vz }, f = { b.vx, MAT_Y + 40, b.vz };
		int ox = (b.vx > a.vx) - (b.vx < a.vx) == 0 ? (a.vx > 0 ? 2 : -2) : 0, oz = ox ? 0 : (a.vz > 0 ? 2 : -2);
		SVECTOR a1 = { a.vx + ox, a.vy, a.vz + oz }, b1 = { b.vx + ox, b.vy, b.vz + oz }, e1 = { e.vx + ox, e.vy, e.vz + oz }, f1 = { f.vx + ox, f.vy, f.vz + oz };
		pri = grid(pri, ot, &a1, &b1, &f1, &e1, 6, 1, 170, 20, 20, 0, 18);
		/* the logo, centred on the skirt, readable from outside (not on the far side: the ring hides it) */
		if (a.vz > 0 && b.vz > 0) continue;
		int cell = 40, w = 17 * cell;
		int dx = (b.vx > a.vx) - (b.vx < a.vx), dz = (b.vz > a.vz) - (b.vz < a.vz);   /* (unit along the side) */
		/* reading direction: seen from outside, left to right is the reverse of a->b for this winding */
		SVECTOR o = { (a.vx + b.vx) / 2 + ox * 2 + dx * w / 2, MAT_Y + 120, (a.vz + b.vz) / 2 + oz * 2 + dz * w / 2 };
		SVECTOR u = { -dx * cell, 0, -dz * cell }, v = { 0, 40, 0 };
		cull_ = -SKIRT_CULL;                     /* (the logo's cells run the other way round) */
		pri = logo(pri, ot, &o, &u, &v, 235, 235, 235, 12);
		cull_ = 0;
	}
	/* the canvas turned down over the apron's edge: a darker border all round */
	for (int s = 0; s < 4; s++) {
		int sg = s & 1 ? 1 : -1, w = 34;
		SVECTOR a, b, c, d;
		if (s < 2) { a = (SVECTOR){ sg * APRON, MAT_Y - 1, -APRON }; b = (SVECTOR){ sg * APRON, MAT_Y - 1, APRON };
		             c = (SVECTOR){ sg * (APRON - w), MAT_Y - 1, APRON - w }; d = (SVECTOR){ sg * (APRON - w), MAT_Y - 1, -APRON + w }; }
		else { a = (SVECTOR){ -APRON, MAT_Y - 1, sg * APRON }; b = (SVECTOR){ APRON, MAT_Y - 1, sg * APRON };
		       c = (SVECTOR){ APRON - w, MAT_Y - 1, sg * (APRON - w) }; d = (SVECTOR){ -APRON + w, MAT_Y - 1, sg * (APRON - w) }; }
		pri = grid(pri, ot, &a, &b, &c, &d, 6, 1, 56, 72, 120, 0, 40);
	}
	/* the floor: padded mats ringside, bare concrete beyond the barricade */
	pri = lit_floor(pri, ot, -BARRIER, -BARRIER, BARRIER, BARRIER, APRON_Y, 6, 34, 38, 60, 0, 0, BARRIER * 2, 44);
	{
		const int F = FLOOR_HALF + 2600;
		SVECTOR a = { -F, APRON_Y + 2, F }, b = { F, APRON_Y + 2, F }, c = { F, APRON_Y + 2, -F }, d = { -F, APRON_Y + 2, -F };
		pri = grid(pri, ot, &a, &b, &c, &d, 6, 6, 26, 24, 24, 0, 70);
	}
	/* the barricade: a padded steel wall round the floor, open where the ramp comes in */
	for (int s = 0; s < 4; s++) {
		for (int seg = 0; seg < 2; seg++) {
			int lo = seg ? RAMP_W : -BARRIER, hi = seg ? BARRIER : -RAMP_W;
			if (s != 1) { if (seg) continue; lo = -BARRIER; hi = BARRIER; }
			SVECTOR a, b, c, d;
			int top = APRON_Y - 300;
			if (s == 0) { a = (SVECTOR){lo, top, BARRIER}; b = (SVECTOR){hi, top, BARRIER}; }
			else if (s == 1) { a = (SVECTOR){BARRIER, top, lo}; b = (SVECTOR){BARRIER, top, hi}; }
			else if (s == 2) { a = (SVECTOR){lo, top, -BARRIER}; b = (SVECTOR){hi, top, -BARRIER}; }
			else { a = (SVECTOR){-BARRIER, top, lo}; b = (SVECTOR){-BARRIER, top, hi}; }
			c = (SVECTOR){ b.vx, APRON_Y, b.vz }; d = (SVECTOR){ a.vx, APRON_Y, a.vz };
			pri = grid(pri, ot, &a, &b, &c, &d, 8, 1, 30, 30, 36, 0, 40);
			/* the steel rail on top */
			SVECTOR e = { a.vx, top - 20, a.vz }, f = { b.vx, top - 20, b.vz };
			pri = grid(pri, ot, &e, &f, &b, &a, 8, 1, 150, 150, 160, 0, 39);
		}
	}
	/* the crowd: three sides of seating, and two blocks either side of the entrance set */
	pri = crowd(pri, ot, 0, -BARRIER - 900, BARRIER + 900, BARRIER + 260, flash, frame);
	pri = crowd(pri, ot, 2, -BARRIER - 900, BARRIER + 900, BARRIER + 260, flash, frame);
	pri = crowd(pri, ot, 3, -BARRIER - 900, BARRIER + 900, BARRIER + 260, flash, frame);
	pri = crowd(pri, ot, 1, -BARRIER - 900, -1300, BARRIER + 260, flash, frame);
	pri = crowd(pri, ot, 1, 1300, BARRIER + 900, BARRIER + 260, flash, frame);
	/* the entrance: a ramp up to a stage, a big screen and lights */
	{
		SVECTOR a = { BARRIER, APRON_Y, -RAMP_W }, b = { BARRIER, APRON_Y, RAMP_W }, c = { SET_X, SET_Y, RAMP_W }, d = { SET_X, SET_Y, -RAMP_W };
		pri = grid(pri, ot, &a, &b, &c, &d, 2, 6, 40, 40, 52, 0, 30);
		for (int sgn = -1; sgn <= 1; sgn += 2) {          /* the ramp's sides */
			SVECTOR e = { BARRIER, APRON_Y, sgn * RAMP_W }, f = { SET_X, SET_Y, sgn * RAMP_W }, g = { SET_X, APRON_Y, sgn * RAMP_W };
			pri = quad(pri, ot, &e, &f, &g, &g, 20, 20, 26, 30);
		}
		pri = box(pri, ot, SET_X, SET_Y, -1300, SET_X + 900, APRON_Y, 1300, 34, 34, 44);          /* the stage */
		SVECTOR s0 = { SET_X + 880, -2300, -1100 }, s3 = { SET_X + 880, SET_Y - 120, -1100 };
		/* the screen: slow colour bands, bright on a big moment */
		for (int i = 0; i < 6; i++) {
			SVECTOR q0 = { s0.vx, s0.vy + (s3.vy - s0.vy) * i / 6, s0.vz }, q1 = { s0.vx, q0.vy, -s0.vz };
			SVECTOR q2 = { s0.vx, s0.vy + (s3.vy - s0.vy) * (i + 1) / 6, -s0.vz }, q3 = { s0.vx, q2.vy, s0.vz };
			int ph = (frame * 3 + i * 40) & 255, k = flash ? 255 : 120 + (ph < 128 ? ph : 255 - ph) / 2;
			pri = grid(pri, ot, &q0, &q1, &q2, &q3, 6, 1, 40 * k >> 8, 60 * k >> 8, 190 * k >> 8, 0, 50);
		}
		SVECTOR o = { SET_X + 860, -1900, -500 }, u = { 0, 0, 58 }, v = { 0, 80, 0 };
		pri = logo(pri, ot, &o, &u, &v, 250, 250, 250, 48);
		pri = box(pri, ot, SET_X + 860, -2380, -1180, SET_X + 900, -2300, 1180, 70, 70, 80);       /* the truss */
		for (int i = 0; i < 6; i++) {
			int z = -1000 + i * 400, on = ((frame >> 3) + i) & 1;
			pri = box(pri, ot, SET_X + 780, -2370, z - 40, SET_X + 860, -2290, z + 40, on || flash ? 255 : 120, on || flash ? 240 : 110, 180);
		}
	}
	/* the announce table, ringside on the left, and the steel steps at two corners */
	pri = box(pri, ot, -APRON - 900, APRON_Y - 280, -600, -APRON - 520, APRON_Y, 600, 20, 22, 40);
	pri = box(pri, ot, -APRON - 880, APRON_Y - 300, -580, -APRON - 540, APRON_Y - 280, 580, 120, 110, 100);
	for (int i = 0; i < 2; i++) {
		int z = i ? 220 : -340;
		pri = box(pri, ot, -APRON - 820, APRON_Y - 420, z, -APRON - 800, APRON_Y - 300, z + 120, 30, 30, 34);   /* monitors */
	}
	for (int c = 0; c < 2; c++) {
		int sx = c ? 1 : -1, sz = c ? 1 : -1;
		int x0 = sx * (APRON + 10), z0 = sz * (APRON - 420);
		for (int k = 0; k < 3; k++) {
			int depth = 300 - k * 100, h = APRON_Y - (k + 1) * (APRON_Y / 3);
			int xa = x0, xb = x0 + sx * depth;
			pri = box(pri, ot, xa < xb ? xa : xb, h, z0 < 0 ? z0 - 320 : z0, xa < xb ? xb : xa, APRON_Y - k * (APRON_Y / 3), z0 < 0 ? z0 : z0 + 320, 120, 122, 130);
		}
	}
	/* the corners: a round steel post at each corner of the apron, padded from the apron up; three turnbuckles hooked
	 * to it, their pads turned to face the middle of the ring where the ropes meet */
	for (int i = 0; i < 4; i++) {
		int sx = (i & 1) ? 1 : -1, sz = (i & 2) ? 1 : -1;
		int px = sx * POST_AT, pz = sz * POST_AT;
		int red = i == 0 || i == 3;
		pri = prism(pri, ot, px, pz, 30, MAT_Y, APRON_Y, 170, 172, 180);                       /* steel, under the apron */
		pri = prism(pri, ot, px, pz, 40, POST_TOP, MAT_Y, 26, 26, 30);                         /* the post pad */
		pri = prism(pri, ot, px, pz, 42, POST_TOP + 60, POST_TOP + 150, red ? 190 : 30, 34, red ? 34 : 190);   /* its band */
		const int ux = -sx * 2896, uz = -sz * 2896;                                             /* (toward the middle) */
		for (int k = 0; k < 3; k++) {
			int y = ROPE_Y(k);
			/* the pad: just behind where the ropes meet */
			int cx = sx * (RH + 22), cz = sz * (RH + 22);
			pri = obox(pri, ot, cx, y, cz, ux, uz, 24, 64, 42, red ? 200 : 40, 40, red ? 40 : 200);
			/* the steel turnbuckle behind it, to the post */
			{
				SVECTOR a = { cx, y - 7, cz }, b = { px, y - 7, pz }, c = { px, y + 7, pz }, d = { cx, y + 7, cz };
				pri = quad(pri, ot, &a, &b, &c, &d, 150, 150, 160, 0);
			}
		}
	}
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
