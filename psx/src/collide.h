/* the arena's solid things, and pushing bodies out of them (and out of each other) */
#ifndef COLLIDE_H
#define COLLIDE_H

/* what a body ran into (for the crash: its banner and sound) */
enum { HIT_NONE, HIT_BARRIER, HIT_APRON, HIT_POST, HIT_STEPS, HIT_TABLE };

typedef struct {
	int kind;          /* HIT_* of the deepest contact */
	int nx, nz;        /* its push-out direction (a 4096 unit vector) */
	int depth;         /* how far he was in */
} Contact;

/* builds the solids from the arena's layout (arena.h), sorted into zones; once, at start-up */
void collide_init(void);
/* pushes a standing body (a cylinder of radius r over the floor height gy, h tall) out of every solid it overlaps
 * near it; returns 1 and the deepest contact if it touched anything */
int collide_body(int *x, int *z, int gy, int r, int h, Contact *c);
/* the solids in the zone at (x, z), for tests: how many */
int collide_zone_count(int x, int z);

#endif
