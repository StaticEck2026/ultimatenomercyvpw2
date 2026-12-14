/* the arena's layout: one set of numbers that both the drawing (stage.c) and the collision (collide.c) are built from,
 * so what you see is what you bump into. Engine units (1 m = 367), y down, the mat at 0, the floor at FLOOR_Y. */
#ifndef ARENA_H
#define ARENA_H
#include "fighter.h"

#define MAT_Y       0
#define APRON       APRON_EDGE                /* the apron's outer edge (the skirt hangs from it) */
#define RH          (RING_HALF + 40)          /* where the ropes meet at the corners */
#define POST_TOP    (-520)                    /* the posts' tops: 1.42 m above the mat */
#define POST_AT     (APRON - 40)              /* the posts: at the corners of the apron */
#define POST_R      30                        /* steel, 16 cm across */

#define BARRIER     (FLOOR_HALF + 40)         /* the barricade's inner face */
#define BARRIER_H   300                       /* its height above the floor */
#define RAMP_W      300                       /* the entrance ramp's half-width (in the +x barricade) */

/* the steel steps: three tiers against the apron, on the -x,-z and +x,+z sides near the corners */
#define STEPS_OUT   10                        /* their gap from the apron */
#define STEPS_DEPTH 300                       /* the bottom tier, out from the apron */
#define STEPS_Z0    (APRON - 420)             /* (from the middle of that side) */
#define STEPS_W     320                       /* along the apron */

/* the announce table, ringside on the -x side */
#define TABLE_X0    (APRON + 520)             /* (out from the apron) */
#define TABLE_X1    (APRON + 900)
#define TABLE_HZ    600                       /* half its length */
#define TABLE_H     300                       /* its top, above the floor */

#endif
