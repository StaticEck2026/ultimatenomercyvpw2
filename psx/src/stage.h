#ifndef STAGE_H
#define STAGE_H
#include <stdint.h>

char *stage_draw(uint32_t *ot, int ot_len, char *pri, int flash);
char *shadow_draw(uint32_t *ot, int ot_len, char *pri, int x, int z, int r, int gy);

#endif
