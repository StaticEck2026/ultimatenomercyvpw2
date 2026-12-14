/* mathx.h: fixed-point helpers (angles: 4096 = a turn; matrices: 4096 = 1.0) */
#ifndef MATHX_H
#define MATHX_H

#include <psxgte.h>

void mat_rotx(MATRIX *m, int a);
void mat_roty(MATRIX *m, int a);
void mat_rotz(MATRIX *m, int a);
void mat_rot(MATRIX *m, SVECTOR *r);          /* Ry * Rx * Rz (twist, swing, raise) */
void mat_compose(MATRIX *a, MATRIX *b, MATRIX *out);
int iatan2(int y, int x);                     /* -> 0..4095 */
int isqrt32(unsigned v);
int angle_diff(int a, int b);                 /* a - b wrapped to -2048..2047 */
int rnd(int n);                               /* 0..n-1 */

#endif
