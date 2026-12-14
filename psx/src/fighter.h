/* fighter.h: a wrestler in the match -- his state, the controls and the CPU */
#ifndef FIGHTER_H
#define FIGHTER_H

#include <stdint.h>
#include "model.h"
#include "anim.h"

#define RING_HALF   1200      /* the ropes' inner edge, from the centre */

enum {
	S_IDLE, S_WALK, S_RUN, S_STRIKE, S_REACH, S_TIEUP, S_TIED, S_THROW, S_THROWN, S_HIT, S_KNOCKDOWN, S_DOWN, S_GETUP,
	S_GROUND_ATK, S_PIN, S_PINNED, S_TAUNT, S_WHIPPED, S_DIZZY, S_WIN, S_LOSE
};

/* buttons (logical, after the pad mapping) */
enum {
	K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8,
	K_STRIKE = 16,   /* square */
	K_GRAB = 32,     /* circle */
	K_RUN = 64,      /* cross */
	K_KICK = 128,    /* triangle */
	K_TAUNT = 256,   /* L1 / R1 */
	K_START = 512,
};

typedef struct Fighter Fighter;
struct Fighter {
	int id;
	Model *model;
	const char *name;
	int x, z;              /* ground point */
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
	const Throw *throw_;
	int throw_key, throw_t;
	int mash;              /* button presses in the tie-up / under a pin */
	int pin_count;
	int cpu;
	int ai_timer, ai_plan;
	uint16_t keys, pressed;
	int flash;
	Fighter *opp;
	Root root;
};

typedef struct {
	int over;
	Fighter *winner;
	int count;             /* the referee's count: 0..3 */
	int count_timer;
	const char *banner;    /* a move's name, shown for a while */
	int banner_timer;
	int shake;
} MatchState;

extern MatchState match;

void fighter_init(Fighter *f, int id, Model *m, const char *name, int x, int cpu);
void fighter_update(Fighter *f);
void fighter_pose_root(Fighter *f);
void cpu_think(Fighter *f);

#endif
