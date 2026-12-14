#include <stdint.h>
#include <psxgte.h>
#include "mathx.h"

static void ident(MATRIX *m) {
	for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m->m[i][j] = i == j ? 4096 : 0;
	m->t[0] = m->t[1] = m->t[2] = 0;
}

void mat_rotx(MATRIX *m, int a) {
	int s = isin(a), c = icos(a);
	ident(m);
	m->m[1][1] = c; m->m[1][2] = -s;
	m->m[2][1] = s; m->m[2][2] = c;
}

void mat_roty(MATRIX *m, int a) {
	int s = isin(a), c = icos(a);
	ident(m);
	m->m[0][0] = c; m->m[0][2] = s;
	m->m[2][0] = -s; m->m[2][2] = c;
}

void mat_rotz(MATRIX *m, int a) {
	int s = isin(a), c = icos(a);
	ident(m);
	m->m[0][0] = c; m->m[0][1] = -s;
	m->m[1][0] = s; m->m[1][1] = c;
}

void mat_rot(MATRIX *m, SVECTOR *r) {
	MATRIX a, b, c;
	if (!r->vy && !r->vz) { mat_rotx(m, r->vx); return; }
	mat_roty(&a, r->vy);
	mat_rotx(&b, r->vx);
	MulMatrix0(&a, &b, &c);
	mat_rotz(&a, r->vz);
	MulMatrix0(&c, &a, m);
	m->t[0] = m->t[1] = m->t[2] = 0;
}

/* atan2 by an octant split and a polynomial on the ratio (error well under a degree) */
int iatan2(int y, int x) {
	if (x == 0 && y == 0) return 0;
	int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
	int r, a;
	if (ax >= ay) {
		r = (ay << 12) / ax;                         /* 0..4096 = tan in [0, 1] */
		a = (r * (512 + ((4096 - r) * 145 >> 12))) >> 12;   /* ~ atan(t) in 4096ths of a turn (512 = 45 deg) */
	} else {
		r = (ax << 12) / ay;
		a = 1024 - ((r * (512 + ((4096 - r) * 145 >> 12))) >> 12);
	}
	if (x < 0) a = 2048 - a;
	if (y < 0) a = -a;
	return a & 4095;
}

int isqrt32(unsigned v) {
	unsigned r = 0, b = 1u << 30;
	while (b > v) b >>= 2;
	while (b) {
		if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
		else r >>= 1;
		b >>= 2;
	}
	return (int)r;
}

int angle_diff(int a, int b) {
	int d = (a - b) & 4095;
	return d >= 2048 ? d - 4096 : d;
}

static uint32_t seed = 0x1234567;
int rnd(int n) {
	seed = seed * 1103515245u + 12345u;
	return (int)((seed >> 16) % (unsigned)n);
}
