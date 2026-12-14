/* anim.h: poses (each bone's rotation), keyframed animations and the paired throws */
#ifndef ANIM_H
#define ANIM_H

#include <stdint.h>
#include "model.h"

enum {
	P_STAND, P_WALK1, P_WALK2, P_RUN1, P_RUN2,
	P_PUNCH_WIND, P_PUNCH_HIT, P_KICK_WIND, P_KICK_HIT,
	P_REACH, P_TIEUP, P_LIFT, P_SLAM, P_HIT, P_HIT2, P_LIMP,
	P_KNEEL, P_CROUCH, P_STOMP_UP, P_STOMP_DOWN, P_PIN, P_TAUNT, P_CLOTHES,
	P_TUCK, P_SIT, P_HEADBUTT, P_ARMS_OUT, P_DIVE, P_REF_UP, P_REF_DOWN, P_REF_POINT,
	P_BLOCK, P_CLIMB, P_PERCH, P_GHOLD,
	NPOSES
};

extern const Pose poses[NPOSES];

/* one keyframe of one wrestler: the pose reached at the end of `frames`, his pelvis lowered by `drop` (from standing),
 * tilted by `pitch` (1024: lying on his back), moved `fwd` along his facing */
typedef struct {
	uint8_t pose, frames;
	int16_t drop, pitch, fwd;
} Key;

typedef struct {
	const Key *k;
	uint8_t n;
	uint8_t loop;
} Anim;

/* a throw: per key, the attacker's key, the defender's key and where the defender's pelvis is from the attacker's
 * ground point (x right, y down, z ahead; in the attacker's frame) and how he is turned (yaw) */
typedef struct {
	Key att, def;
	int16_t dx, dy, dz, dyaw;
} PairKey;

typedef struct {
	const PairKey *k;
	uint8_t n;
	uint8_t hit_key;          /* the key whose end is the impact */
	int16_t damage;
	int16_t heat;
	uint8_t att_ends_down;    /* the attacker lands down too (a suplex) */
	uint8_t def_ends_up;      /* the defender ends on his feet (a hold) */
	uint8_t hold_key;         /* a hold: the key he is held in (escapable, damage over time) */
	uint8_t ends_pin;         /* a roll-up: straight into a pin */
	const char *name;
} Throw;

enum { A_IDLE, A_WALK, A_RUN, A_PUNCH, A_KICK, A_REACH, A_TIEUP, A_HIT, A_KNOCKDOWN, A_DOWN, A_GETUP, A_STOMP, A_PIN,
       A_TAUNT, A_CLOTHES, A_ELBOWDROP, A_HEADBUTT, A_DIZZY, A_ROLL, A_REFSLAP, A_REFOUT,
       A_GUARD, A_CLIMB, A_PERCH, A_DIVE, A_GHOLD, A_PICKUP, A_LANDED, A_KNEELIFT, A_CHOP, A_GHOLD_SIT, NANIMS };
extern const Anim anims[NANIMS];

enum { T_SLAM, T_SUPLEX, T_DRIVER, T_DDT, T_LIFT, T_TAKEDOWN, T_HOLD,
       T_POWERBOMB, T_BELLY, T_GERMAN, T_NECKBREAKER, T_FACEBUSTER, T_STUNNER, T_FLIP, T_SPEAR, T_POWERSLAM,
       T_BACKBREAKER, T_ROLLUP, T_BEARHUG, NTHROWS };

/* a move's animation kind (MoveDef.arc), and the throw that plays it */
enum { ARC_STRIKE, ARC_SLAM, ARC_SUPLEX, ARC_DDT, ARC_DRIVER, ARC_LIFT, ARC_HOLD, ARC_TAKEDOWN, ARC_NAME,
       ARC_POWERBOMB, ARC_BELLY, ARC_GERMAN, ARC_NECKBREAKER, ARC_FACEBUSTER, ARC_STUNNER, ARC_FLIP, ARC_SPEAR,
       ARC_POWERSLAM, ARC_BACKBREAKER, ARC_ROLLUP, ARC_BEARHUG, ARC_KNEE, ARC_CHOP, ARC_GHOLD_SIT, NARCS };
extern const Throw throws[NTHROWS];

/* the state of a playing animation */
typedef struct {
	const Key *k;
	int n, loop;
	int key, t;          /* current key, frames into it */
	Key from;            /* where the current key started */
	Pose from_pose;
	Pose cur;
	int drop, pitch, fwd;
	int done;
} Player;

void anim_start(Player *p, const Anim *a);
void anim_start_keys(Player *p, const Key *k, int n, int loop);
void anim_step(Player *p);
int anim_total(const Anim *a);

#endif
