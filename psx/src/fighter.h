/* fighter.h: a wrestler in the match -- his state, the controls and the CPU */
#ifndef FIGHTER_H
#define FIGHTER_H

#include <stdint.h>
#include "model.h"
#include "anim.h"

/* Real-life scale: 1 m = 367 units, so a 1.88 m (6'2") wrestler stands 690 tall. The ring is a standard 20 ft (6.1 m)
 * inside the ropes, with a 2 ft apron, the mat 4 ft above the floor, ropes at 2, 3 and 4 ft, and about 12 ft (3.7 m)
 * of floor between the apron and the barricade. */
#define UNITS_PER_M 367
#define RING_HALF   1120      /* the ropes' inner edge, from the centre: 3.05 m */
#define APRON_EDGE  (RING_HALF + 220)   /* the apron's outer edge: 0.6 m past the ropes */
#define FLOOR_Y     448       /* the floor, below the mat: 1.22 m */
#define FLOOR_HALF  (APRON_EDGE + 1340) /* the barricade */
#define ROPE_Y(k)   (-224 - (k) * 112)   /* the three ropes' heights: 0.61, 0.91, 1.22 m */

enum {
	S_IDLE, S_WALK, S_RUN, S_STRIKE, S_REACH, S_TIEUP, S_TIED, S_THROW, S_THROWN, S_HIT, S_KNOCKDOWN, S_DOWN, S_GETUP,
	S_GROUND_ATK, S_PIN, S_PINNED, S_TAUNT, S_WHIPPED, S_DIZZY, S_WIN, S_LOSE, S_ROLL,
	S_GUARD,        /* R1: blocking; early on, a strike or a grab at him is countered */
	S_SUBMIT, S_SUBMITTED,   /* a hold on the mat: the one holding it, and the one in it */
	S_CLIMB, S_PERCH, S_DIVE /* up the turnbuckle, on top, and off it */
};

/* buttons (logical, after the pad mapping) */
enum {
	K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8,
	K_STRIKE = 16,   /* square */
	K_GRAB = 32,     /* circle */
	K_RUN = 64,      /* cross */
	K_KICK = 128,    /* triangle */
	K_TAUNT = 256,   /* L1 / L2 */
	K_START = 512,
	K_COUNTER = 1024,/* R1 / R2 */
};

typedef struct Fighter Fighter;
struct Fighter {
	int id;
	Model *model;
	const char *name;
	int x, z;              /* ground point */
	int gy;                /* the ground's height under him: 0 on the mat, FLOOR_Y outside */
	int outside;           /* on the floor */
	int edge_push;         /* frames pushing against the ropes / the apron */
	int roll_x0, roll_z0, roll_x1, roll_z1, roll_in;
	int weight;            /* pounds: hits harder, moves slower, harder to lift */
	int yaw;
	int vx, vz;            /* running velocity */
	int state, timer;
	Player anim;
	int last_fwd;
	int damage;            /* 0 .. 1000: how worn down he is */
	int heat;              /* 0 .. 100: momentum; full = the finisher */
	int combo;             /* strikes taken in a row */
	int hit_done;          /* this strike has landed */
	int strike_kind;
	int move_power;         /* the move being done: its damage and name */
	const char *move_name;
	int move_idx;
	const Throw *throw_;
	int throw_key, throw_t;
	int mash;              /* button presses in the tie-up / under a pin */
	int pin_count;
	int cpu;
	int ai_timer, ai_plan;
	uint16_t keys, pressed;
	int flash;
	int guard_cd;          /* frames before he can guard again */
	int ctr_tried;         /* has tried to reverse this throw */
	int picked;            /* hauled up: dizzy once on his feet */
	int heat_full;         /* frames with a full HEAT meter (it fades if he sits on it) */
	int hold_t;            /* frames into a hold on the mat */
	int gy0, gy1, tn;      /* climb / dive: the ground height from, to, and the frames it takes (roll_x0.. the path) */
	int dive_kind;         /* 0 onto a lying man, 1 into a standing one */
	int spd;               /* running: the speed built up so far */
	int mx, mz;            /* momentum: a slide, a stagger back from a blow (decays) */
	int rope_t, rope_v;    /* sinking into the ropes: frames left, and his speed going in */
	int look;              /* his head turned toward the other man */
	Fighter *opp;
	Root root;
};

typedef struct {
	int over;
	Fighter *winner;
	int count;             /* the referee's count: 0..3 */
	int out_count, out_timer;   /* the count-out: 0..10 */
	const char *method;    /* how it ended */
	int count_timer;
	const char *banner;    /* a move's name, shown for a while */
	int banner_timer;
	const char *sub;       /* a second line: REVERSAL!, ROPE BREAK... */
	int sub_timer;
	int shake;
} MatchState;

extern MatchState match;

void fighter_init(Fighter *f, int id, Model *m, const char *name, int x, int cpu, int weight);

/* the referee: he walks to the action; a pin is counted only once he is down beside it */
typedef struct {
	Model *model;
	int x, z, yaw;
	Player anim;
	int mode;              /* 0 watching, 1 counting a pin, 2 counting out */
	int ready;             /* down at the pin */
	int slap;              /* frames since his hand hit the mat */
	Root root;
} Referee;
extern Referee ref;
void referee_update(Fighter *a, Fighter *b);
void fighters_separate(Fighter *a, Fighter *b);
void match_rules(Fighter *a, Fighter *b);
void fighter_update(Fighter *f);
void fighter_pose_root(Fighter *f);
void cpu_think(Fighter *f);

#endif
