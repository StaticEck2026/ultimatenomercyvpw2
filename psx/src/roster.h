/* roster.h: who can be picked -- the built-in wrestlers, then those in ROSTER.BIN on the disc (psx/tools/psxconv.py) */
#ifndef ROSTER_H
#define ROSTER_H
#include "model.h"

void roster_init(void);
int roster_count(void);
const char *roster_name(int i);
int roster_is_builtin(int i);
/* loads wrestler i into model slot 0 or 1 (its textures into that slot's VRAM); returns 0 when it could not */
int roster_load(int i, Model *m, int slot);

#endif
