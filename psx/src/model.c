/* model.c: models from ROSTER.BIN blobs, their textures in VRAM, and the skeleton renderer. */
#include <stdint.h>
#include <string.h>
#include <psxgpu.h>
#include <psxgte.h>
#include <inline_c.h>
#include "model.h"
#include "mathx.h"

const uint8_t bone_parent[NBONES] = {
	0xFF, B_PELVIS, B_CHEST,
	B_CHEST, B_ARM_A_UP, B_CHEST, B_ARM_B_UP,
	B_PELVIS, B_LEG_A_UP, B_PELVIS, B_LEG_B_UP,
};

MATRIX view_mtx;

/* ---- VRAM: two model slots ---------------------------------------------------------------------------------------- */
#define SLOT_X(s)    (320 + (s) * 192)        /* three texture pages a slot */
#define SLOT_PAGES   3
#define CLUT_Y(s)    (256 + (s) * 96)

typedef struct { int page, x, y, shelf_h; int clut_x, clut_y; } Packer;

static int pack_tex(Packer *p, int slot, int wh, int h, int *ox, int *oy) {
	/* wh: width in VRAM halfwords */
	for (;;) {
		if (p->x + wh > 64) { p->x = 0; p->y += p->shelf_h; p->shelf_h = 0; }
		if (p->y + h > 256) { p->page++; p->x = 0; p->y = 0; p->shelf_h = 0; }
		if (p->page >= SLOT_PAGES) return 0;
		if (p->x + wh <= 64 && p->y + h <= 256) break;
	}
	*ox = SLOT_X(slot) + p->page * 64 + p->x;
	*oy = p->y;
	p->x += wh;
	if (h > p->shelf_h) p->shelf_h = h;
	return 1;
}

static int pack_clut(Packer *p, int slot, int n, int *ox, int *oy) {
	if (p->clut_x + n > 704) { p->clut_x = 0; p->clut_y++; }
	if (p->clut_y >= 96) return 0;
	*ox = 320 + p->clut_x; *oy = CLUT_Y(slot) + p->clut_y;
	p->clut_x += n;
	return 1;
}

int model_from_blob(Model *m, uint8_t *blob, int size, int slot, int version) {
	uint8_t *q = blob, *end = blob + size;
	Packer pk;
	memset(&pk, 0, sizeof pk);
	m->nparts = ((uint16_t *)q)[0];
	m->ntex = ((uint16_t *)q)[1];
	m->stand_h = ((int16_t *)q)[2];
	m->weight = ((int16_t *)q)[3];
	if (m->nparts > MAX_PARTS || m->ntex > MAX_TEX) return 0;
	q += 8;
	memcpy(m->pivot, q, sizeof(SVECTOR) * NBONES);
	q += sizeof(SVECTOR) * NBONES;
	m->has_moves = 0;
	if (version >= 2) {
		int n = ((uint16_t *)q)[0];
		q += 4;
		if (n > NMOVES) return 0;
		memcpy(m->moves, q, n * sizeof(MoveDef));
		for (int i = 0; i < n; i++) m->moves[i].name[19] = 0;
		for (int i = n; i < NMOVES; i++) { m->moves[i].name[0] = 0; m->moves[i].arc = 0xFF; }   /* (an older pack) */
		m->has_moves = n >= NMOVES_V2;
		q += n * sizeof(MoveDef);
	}
	for (int i = 0; i < m->ntex; i++) {
		int mode = q[0], w = ((uint16_t *)q)[1], h = ((uint16_t *)q)[2];
		int n = mode ? 256 : 16;
		int wh = mode ? w / 2 : w / 4;
		uint16_t *clut = (uint16_t *)(q + 8);
		uint8_t *pix = q + 8 + n * 2;
		int pixbytes = mode ? w * h : w * h / 2;
		pixbytes = (pixbytes + 3) & ~3;
		if (pix + pixbytes > end) return 0;
		int tx, ty, cx, cy;
		if (!pack_tex(&pk, slot, wh, h, &tx, &ty) || !pack_clut(&pk, slot, n, &cx, &cy)) {
			m->tex[i].tpage = 0xFFFF;               /* no room: drawn untextured */
		} else {
			RECT r = { tx, ty, wh, h };
			LoadImage(&r, (uint32_t *)pix);
			RECT rc = { cx, cy, n, 1 };
			LoadImage(&rc, (uint32_t *)clut);
			m->tex[i].tpage = getTPage(mode, 0, tx & ~63, 0);
			m->tex[i].clut = getClut(cx, cy);
			m->tex[i].u = (tx & 63) * (mode ? 2 : 4);
			m->tex[i].v = ty;
		}
		q = pix + pixbytes;
	}
	for (int i = 0; i < m->nparts; i++) {
		Part *p = &m->part[i];
		if (q + 12 > end) return 0;
		p->bone = q[0]; p->tex = q[1];
		p->nv = ((uint16_t *)q)[1]; p->nt = ((uint16_t *)q)[2];
		p->r = q[6]; p->g = q[7]; p->b = q[8];
		q += 12;
		p->v = (SVECTOR *)q; q += p->nv * sizeof(SVECTOR);
		p->t = (Tri *)q; q += p->nt * sizeof(Tri);
		if (q > end || p->bone >= NBONES) return 0;
		if (p->tex != 0xFF && (p->tex >= m->ntex || m->tex[p->tex].tpage == 0xFFFF)) p->tex = 0xFF;
	}
	DrawSync(0);
	return 1;
}

/* ---- matrices ----------------------------------------------------------------------------------------------------- */
void mat_compose(MATRIX *a, MATRIX *b, MATRIX *out) {
	/* out = a * b, translations included */
	MATRIX r;
	VECTOR t;
	MulMatrix0(a, b, &r);
	ApplyMatrixLV(a, (VECTOR *)b->t, &t);
	r.t[0] = t.vx + a->t[0]; r.t[1] = t.vy + a->t[1]; r.t[2] = t.vz + a->t[2];
	*out = r;
}

void cam_set(VECTOR *eye, int yaw, int pitch) {
	MATRIX ry, rx;
	mat_roty(&ry, -yaw);
	mat_rotx(&rx, -pitch);
	MulMatrix0(&rx, &ry, &view_mtx);
	VECTOR e = { -eye->vx, -eye->vy, -eye->vz }, t;
	ApplyMatrixLV(&view_mtx, &e, &t);
	view_mtx.t[0] = t.vx; view_mtx.t[1] = t.vy; view_mtx.t[2] = t.vz;
}

void world_to_view(MATRIX *world, MATRIX *out) {
	mat_compose(&view_mtx, world, out);
}

static MATRIX bone_world[NBONES];

void model_bone_world(int bone, VECTOR *out, SVECTOR *local) {
	VECTOR l = { local->vx, local->vy, local->vz }, t;
	ApplyMatrixLV(&bone_world[bone], &l, &t);
	out->vx = t.vx + bone_world[bone].t[0];
	out->vy = t.vy + bone_world[bone].t[1];
	out->vz = t.vz + bone_world[bone].t[2];
}

static void pose_bones(Model *m, Root *root, Pose *pose) {
	MATRIX a, b, c;
	/* root: position, then yaw, pitch, roll, then the pelvis' own rotation */
	mat_roty(&a, root->yaw);
	mat_rotx(&b, root->pitch);
	MulMatrix0(&a, &b, &c);
	mat_rotz(&a, root->roll);
	MulMatrix0(&c, &a, &b);
	mat_rot(&a, &pose->rot[B_PELVIS]);
	MulMatrix0(&b, &a, &bone_world[B_PELVIS]);
	bone_world[B_PELVIS].t[0] = root->pos.vx;
	bone_world[B_PELVIS].t[1] = root->pos.vy;
	bone_world[B_PELVIS].t[2] = root->pos.vz;
	for (int i = 1; i < NBONES; i++) {
		int par = bone_parent[i];
		mat_rot(&a, &pose->rot[i]);
		a.t[0] = m->pivot[i].vx - m->pivot[par].vx;
		a.t[1] = m->pivot[i].vy - m->pivot[par].vy;
		a.t[2] = m->pivot[i].vz - m->pivot[par].vz;
		mat_compose(&bone_world[par], &a, &bone_world[i]);
	}
}

#define SHADE(s, c) ((((s) * (c)) >> 7) > 255 ? 255 : (((s) * (c)) >> 7))

char *model_draw(Model *m, Root *root, Pose *pose, uint32_t *ot, int ot_len, char *pri, int tint) {
	MATRIX fv[NBONES];
	pose_bones(m, root, pose);
	for (int i = 0; i < NBONES; i++) world_to_view(&bone_world[i], &fv[i]);
	int cur = -1;
	for (int pi = 0; pi < m->nparts; pi++) {
		Part *p = &m->part[pi];
		if (p->bone != cur) {
			cur = p->bone;
			gte_SetRotMatrix(&fv[cur]);
			gte_SetTransMatrix(&fv[cur]);
		}
		TexRef *tx = p->tex != 0xFF ? &m->tex[p->tex] : 0;
		for (int ti = 0; ti < p->nt; ti++) {
			Tri *t = &p->t[ti];
			SVECTOR *v0 = &p->v[t->a], *v1 = &p->v[t->b], *v2 = &p->v[t->c];
			int nc, z0, z1, z2;
			gte_ldv3(v0, v1, v2);
			gte_rtpt();
			gte_nclip();
			gte_stopz(&nc);
			if (nc <= 0) continue;
			gte_stsz3(&z0, &z1, &z2);
			if (z0 < 32 || z1 < 32 || z2 < 32) continue;
			int otz = ((z0 + z1 + z2) * 21) >> 10;          /* the mean depth / 16 */
			if (otz <= 0 || otz >= ot_len) continue;
			int s0 = v0->pad, s1 = v1->pad, s2 = v2->pad;
			if (tint) { s0 = s0 * 3 / 2; s1 = s1 * 3 / 2; s2 = s2 * 3 / 2; }
			if (tx) {
				POLY_GT3 *g = (POLY_GT3 *)pri;
				setPolyGT3(g);
				gte_stsxy3(&g->x0, &g->x1, &g->x2);
				if ((unsigned)(g->x0 + 512) > 1536 || (unsigned)(g->x1 + 512) > 1536 || (unsigned)(g->x2 + 512) > 1536 ||
				    (unsigned)(g->y0 + 512) > 1280 || (unsigned)(g->y1 + 512) > 1280 || (unsigned)(g->y2 + 512) > 1280) continue;
				setRGB0(g, SHADE(s0, 128), SHADE(s0, 128), SHADE(s0, 128));
				setRGB1(g, SHADE(s1, 128), SHADE(s1, 128), SHADE(s1, 128));
				setRGB2(g, SHADE(s2, 128), SHADE(s2, 128), SHADE(s2, 128));
				setUV3(g, tx->u + t->u0, tx->v + t->v0, tx->u + t->u1, tx->v + t->v1, tx->u + t->u2, tx->v + t->v2);
				g->tpage = tx->tpage;
				g->clut = tx->clut;
				addPrim(ot + otz, g);
				pri += sizeof(POLY_GT3);
			} else {
				POLY_G3 *g = (POLY_G3 *)pri;
				setPolyG3(g);
				gte_stsxy3(&g->x0, &g->x1, &g->x2);
				if ((unsigned)(g->x0 + 512) > 1536 || (unsigned)(g->x1 + 512) > 1536 || (unsigned)(g->x2 + 512) > 1536 ||
				    (unsigned)(g->y0 + 512) > 1280 || (unsigned)(g->y1 + 512) > 1280 || (unsigned)(g->y2 + 512) > 1280) continue;
				setRGB0(g, SHADE(s0, p->r), SHADE(s0, p->g), SHADE(s0, p->b));
				setRGB1(g, SHADE(s1, p->r), SHADE(s1, p->g), SHADE(s1, p->b));
				setRGB2(g, SHADE(s2, p->r), SHADE(s2, p->g), SHADE(s2, p->b));
				addPrim(ot + otz, g);
				pri += sizeof(POLY_G3);
			}
		}
	}
	return pri;
}
