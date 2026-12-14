#ifndef STAGE_H
#define STAGE_H
#include <stdint.h>

char *stage_draw(uint32_t *ot, int ot_len, char *pri, int flash);
/* the bodies the ropes can give under (inside the ring), and a big impact (the ropes shake) */
void stage_bodies(int n, const int *x, const int *z);
void stage_impact(int strength);
/* makes the crowd's picture (once, at start-up) */
void stage_init(void);
char *shadow_draw(uint32_t *ot, int ot_len, char *pri, int x, int z, int r, int gy);

#endif
