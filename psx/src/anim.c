/* anim.c: the engine's poses and animations (its own, keyframed by hand).
 *
 * Signs (y down, z ahead): a hanging limb's +x rotation swings it forward; a shin's -x bends the knee; a forearm's +x
 * bends the elbow; the chest's -x leans forward; side A (-x) raises outward with +z, side B with -z. */
#include <string.h>
#include "anim.h"

#define D(a) ((a) * 4096 / 360)
#define R(x, y, z) { D(x), D(y), D(z), 0 }
/* pelvis, chest, head, arm A up/lo, arm B up/lo, leg A up/lo, leg B up/lo */
#define POSE(pe, ch, he, aau, aal, abu, abl, lau, lal, lbu, lbl) { { pe, ch, he, aau, aal, abu, abl, lau, lal, lbu, lbl } }
#define Z0 R(0, 0, 0)

const Pose poses[NPOSES] = {
	[P_STAND]      = POSE(Z0, R(-6,0,0), R(4,0,0), R(6,0,10), R(25,0,0), R(6,0,-10), R(25,0,0), R(14,0,3), R(-22,0,0), R(14,0,-3), R(-22,0,0)),
	[P_WALK1]      = POSE(Z0, R(-8,4,0), R(4,0,0), R(-22,0,10), R(30,0,0), R(26,0,-10), R(35,0,0), R(32,0,3), R(-18,0,0), R(-14,0,-3), R(-34,0,0)),
	[P_WALK2]      = POSE(Z0, R(-8,-4,0), R(4,0,0), R(26,0,10), R(35,0,0), R(-22,0,-10), R(30,0,0), R(-14,0,3), R(-34,0,0), R(32,0,-3), R(-18,0,0)),
	[P_RUN1]       = POSE(Z0, R(-20,6,0), R(10,0,0), R(-40,0,12), R(80,0,0), R(50,0,-12), R(80,0,0), R(55,0,3), R(-30,0,0), R(-30,0,-3), R(-80,0,0)),
	[P_RUN2]       = POSE(Z0, R(-20,-6,0), R(10,0,0), R(50,0,12), R(80,0,0), R(-40,0,-12), R(80,0,0), R(-30,0,3), R(-80,0,0), R(55,0,-3), R(-30,0,0)),
	[P_PUNCH_WIND] = POSE(Z0, R(-8,30,0), R(4,-20,0), R(30,0,40), R(110,0,0), R(40,0,-20), R(90,0,0), R(20,0,3), R(-25,0,0), R(10,0,-3), R(-25,0,0)),
	[P_PUNCH_HIT]  = POSE(Z0, R(-14,-35,0), R(4,25,0), R(88,0,6), R(4,0,0), R(30,0,-20), R(100,0,0), R(26,0,3), R(-20,0,0), R(-6,0,-3), R(-20,0,0)),
	[P_KICK_WIND]  = POSE(Z0, R(6,0,0), R(0,0,0), R(10,0,30), R(40,0,0), R(10,0,-30), R(40,0,0), R(40,0,6), R(-90,0,0), R(4,0,-3), R(-10,0,0)),
	[P_KICK_HIT]   = POSE(Z0, R(16,0,0), R(-6,0,0), R(-10,0,40), R(30,0,0), R(-10,0,-40), R(30,0,0), R(84,0,4), R(-4,0,0), R(-8,0,-3), R(-10,0,0)),
	[P_REACH]      = POSE(Z0, R(-20,0,0), R(10,0,0), R(80,0,-6), R(20,0,0), R(80,0,6), R(20,0,0), R(34,0,3), R(-30,0,0), R(-6,0,-3), R(-20,0,0)),
	[P_TIEUP]      = POSE(Z0, R(-24,0,0), R(12,0,0), R(75,0,-12), R(55,0,0), R(75,0,12), R(55,0,0), R(26,0,3), R(-30,0,0), R(-14,0,-3), R(-30,0,0)),
	[P_LIFT]       = POSE(Z0, R(8,0,0), R(-10,0,0), R(168,0,8), R(20,0,0), R(168,0,-8), R(20,0,0), R(20,0,8), R(-30,0,0), R(20,0,-8), R(-30,0,0)),
	[P_SLAM]       = POSE(Z0, R(-36,0,0), R(14,0,0), R(80,0,4), R(10,0,0), R(80,0,-4), R(10,0,0), R(40,0,8), R(-60,0,0), R(40,0,-8), R(-60,0,0)),
	[P_HIT]        = POSE(Z0, R(18,0,0), R(24,0,0), R(-20,0,30), R(40,0,0), R(-20,0,-30), R(40,0,0), R(-4,0,3), R(-10,0,0), R(24,0,-3), R(-40,0,0)),
	[P_HIT2]       = POSE(Z0, R(-30,20,0), R(-20,0,0), R(30,0,20), R(60,0,0), R(30,0,-20), R(60,0,0), R(30,0,3), R(-40,0,0), R(10,0,-3), R(-30,0,0)),
	[P_LIMP]       = POSE(Z0, R(6,0,0), R(14,0,10), R(-8,0,24), R(20,0,0), R(-8,0,-24), R(20,0,0), R(6,0,10), R(-14,0,0), R(10,0,-10), R(-30,0,0)),
	[P_KNEEL]      = POSE(Z0, R(-10,0,0), R(6,0,0), R(40,0,10), R(40,0,0), R(40,0,-10), R(40,0,0), R(90,0,6), R(-90,0,0), R(4,0,-6), R(-90,0,0)),
	[P_CROUCH]     = POSE(Z0, R(-36,0,0), R(20,0,0), R(50,0,6), R(30,0,0), R(50,0,-6), R(30,0,0), R(84,0,6), R(-110,0,0), R(84,0,-6), R(-110,0,0)),
	[P_STOMP_UP]   = POSE(Z0, R(-16,0,0), R(-10,0,0), R(10,0,30), R(40,0,0), R(10,0,-30), R(40,0,0), R(70,0,4), R(-80,0,0), R(10,0,-3), R(-14,0,0)),
	[P_STOMP_DOWN] = POSE(Z0, R(-26,0,0), R(-24,0,0), R(20,0,30), R(40,0,0), R(20,0,-30), R(40,0,0), R(36,0,4), R(-20,0,0), R(10,0,-3), R(-20,0,0)),
	[P_PIN]        = POSE(Z0, R(-50,0,0), R(10,0,0), R(70,0,-10), R(10,0,0), R(70,0,10), R(10,0,0), R(90,0,8), R(-100,0,0), R(20,0,-8), R(-100,0,0)),
	[P_TAUNT]      = POSE(Z0, R(4,0,0), R(-14,0,0), R(0,0,150), R(30,0,0), R(0,0,-150), R(30,0,0), R(6,0,10), R(-10,0,0), R(6,0,-10), R(-10,0,0)),
	[P_CLOTHES]    = POSE(Z0, R(-20,-20,0), R(10,0,0), R(40,0,80), R(0,0,0), R(10,0,-20), R(60,0,0), R(40,0,3), R(-30,0,0), R(-30,0,-3), R(-60,0,0)),
	[P_TUCK]       = POSE(Z0, R(-30,0,0), R(-20,0,0), R(60,0,10), R(90,0,0), R(60,0,-10), R(90,0,0), R(100,0,6), R(-120,0,0), R(100,0,-6), R(-120,0,0)),
	[P_SIT]        = POSE(Z0, R(-16,0,0), R(-10,0,0), R(70,0,8), R(20,0,0), R(70,0,-8), R(20,0,0), R(90,0,8), R(-10,0,0), R(90,0,-8), R(-10,0,0)),
	[P_HEADBUTT]   = POSE(Z0, R(-40,0,0), R(-30,0,0), R(70,0,-10), R(50,0,0), R(70,0,10), R(50,0,0), R(30,0,3), R(-30,0,0), R(-10,0,-3), R(-30,0,0)),
	[P_ARMS_OUT]   = POSE(Z0, R(0,0,0), R(0,0,0), R(0,0,80), R(10,0,0), R(0,0,-80), R(10,0,0), R(0,0,6), R(0,0,0), R(0,0,-6), R(0,0,0)),
	[P_DIVE]       = POSE(Z0, R(-10,0,0), R(-20,0,0), R(150,0,6), R(20,0,0), R(150,0,-6), R(20,0,0), R(-10,0,6), R(-30,0,0), R(-10,0,-6), R(-30,0,0)),
	[P_REF_UP]     = POSE(Z0, R(-30,0,0), R(10,0,0), R(165,0,6), R(10,0,0), R(50,0,-10), R(60,0,0), R(90,0,6), R(-90,0,0), R(4,0,-6), R(-90,0,0)),
	[P_REF_DOWN]   = POSE(Z0, R(-70,0,0), R(20,0,0), R(60,0,6), R(0,0,0), R(50,0,-10), R(60,0,0), R(90,0,6), R(-90,0,0), R(4,0,-6), R(-90,0,0)),
	/* forearms up in front of the face */
	[P_BLOCK]      = POSE(Z0, R(-10,0,0), R(10,0,0), R(60,0,20), R(120,0,0), R(60,0,-20), R(120,0,0), R(20,0,3), R(-25,0,0), R(10,0,-3), R(-25,0,0)),
	/* a step up the turnbuckle: hands up on the top rope, one knee high */
	[P_CLIMB]      = POSE(Z0, R(-10,0,0), R(-6,0,0), R(150,0,10), R(30,0,0), R(150,0,-10), R(30,0,0), R(80,0,4), R(-90,0,0), R(10,0,-3), R(-10,0,0)),
	/* crouched on the top rope, arms out for balance */
	[P_PERCH]      = POSE(Z0, R(-30,0,0), R(10,0,0), R(40,0,40), R(30,0,0), R(40,0,-40), R(30,0,0), R(84,0,6), R(-110,0,0), R(84,0,-6), R(-110,0,0)),
	/* kneeling over a man on the mat, arms wrapped low */
	[P_GHOLD]      = POSE(Z0, R(-40,0,0), R(20,0,0), R(60,0,-14), R(60,0,0), R(60,0,14), R(60,0,0), R(90,0,8), R(-100,0,0), R(30,0,-8), R(-100,0,0)),
	[P_REF_POINT]  = POSE(Z0, R(-6,0,0), R(4,0,0), R(150,0,30), R(0,0,0), R(6,0,-10), R(25,0,0), R(14,0,3), R(-22,0,0), R(14,0,-3), R(-22,0,0)),
};

/* single animations: pose, frames, drop, pitch, fwd */
static const Key k_idle[] = { {P_STAND, 20, 0, 0, 0}, {P_STAND, 20, 6, 0, 0} };
static const Key k_walk[] = { {P_WALK1, 9, 4, 0, 0}, {P_STAND, 6, 0, 0, 0}, {P_WALK2, 9, 4, 0, 0}, {P_STAND, 6, 0, 0, 0} };
static const Key k_run[]  = { {P_RUN1, 6, 14, 0, 0}, {P_RUN2, 6, 14, 0, 0} };
static const Key k_punch[] = { {P_PUNCH_WIND, 5, 6, 0, 0}, {P_PUNCH_HIT, 4, 6, 0, 30}, {P_PUNCH_HIT, 4, 6, 0, 30}, {P_STAND, 8, 0, 0, 0} };
static const Key k_kick[]  = { {P_KICK_WIND, 7, 0, 0, 0}, {P_KICK_HIT, 5, 0, 0, 20}, {P_KICK_HIT, 5, 0, 0, 20}, {P_STAND, 10, 0, 0, 0} };
static const Key k_reach[] = { {P_REACH, 8, 12, 0, 20}, {P_REACH, 6, 12, 0, 20}, {P_STAND, 8, 0, 0, 0} };
static const Key k_tieup[] = { {P_TIEUP, 6, 20, 0, 0}, {P_TIEUP, 10, 26, 0, 0} };
static const Key k_hit[]   = { {P_HIT, 4, 0, 0, -30}, {P_HIT, 8, 4, 0, -40}, {P_STAND, 8, 0, 0, -40} };
static const Key k_knockdown[] = { {P_HIT, 5, 20, 300, -60}, {P_ARMS_OUT, 9, 290, 1024, -160}, {P_ARMS_OUT, 4, 296, 1024, -160} };
static const Key k_down[]  = { {P_ARMS_OUT, 20, 296, 1024, 0}, {P_LIMP, 30, 296, 1024, 0} };
static const Key k_getup[] = { {P_LIMP, 1, 296, 1024, 0}, {P_TUCK, 12, 250, 700, 0}, {P_KNEEL, 14, 150, 0, 0}, {P_STAND, 12, 0, 0, 0} };
static const Key k_stomp[] = { {P_STOMP_UP, 8, 0, 0, 0}, {P_STOMP_DOWN, 4, 0, 0, 20}, {P_STOMP_DOWN, 4, 0, 0, 20}, {P_STAND, 10, 0, 0, 0} };
static const Key k_pin[]   = { {P_PIN, 10, 150, 0, 40}, {P_PIN, 200, 150, 0, 40} };
static const Key k_taunt[] = { {P_TAUNT, 10, 0, 0, 0}, {P_TAUNT, 30, -10, 0, 0}, {P_STAND, 10, 0, 0, 0} };
static const Key k_clothes[] = { {P_CLOTHES, 6, 20, 0, 0}, {P_CLOTHES, 12, 20, 0, 0}, {P_STAND, 10, 0, 0, 0} };
static const Key k_elbow[] = { {P_STOMP_UP, 8, -40, 0, 0}, {P_DIVE, 8, 200, 600, 120}, {P_DIVE, 6, 296, 1024, 150},
                               {P_LIMP, 10, 296, 1024, 150}, {P_TUCK, 10, 250, 700, 150}, {P_KNEEL, 10, 150, 0, 150}, {P_STAND, 10, 0, 0, 150} };
static const Key k_headbutt[] = { {P_TIEUP, 4, 20, 0, 0}, {P_HEADBUTT, 4, 20, 0, 10}, {P_HEADBUTT, 6, 20, 0, 10}, {P_STAND, 8, 0, 0, 0} };
/* rolling under the bottom rope (in or out): down, over, up */
static const Key k_roll[] = { {P_CROUCH, 8, 160, 0, 0}, {P_TUCK, 8, 260, 700, 0}, {P_ARMS_OUT, 8, 296, 1024, 0},
                              {P_TUCK, 8, 250, 700, 0}, {P_KNEEL, 8, 150, 0, 0}, {P_STAND, 8, 0, 0, 0} };
/* the referee: hand up, slap the mat (40 frames: one count) */
static const Key k_refslap[] = { {P_REF_UP, 30, 150, 0, 0}, {P_REF_DOWN, 6, 150, 0, 0}, {P_REF_DOWN, 4, 150, 0, 0} };
static const Key k_refout[] = { {P_REF_POINT, 15, 0, 0, 0}, {P_STAND, 15, 0, 0, 0} };
/* R1: a block that, timed, becomes a counter (the first 16 frames are live) */
static const Key k_guard[] = { {P_BLOCK, 3, 10, 0, 0}, {P_BLOCK, 13, 10, 0, 0}, {P_STAND, 7, 0, 0, 0} };
/* up the turnbuckle (the code lifts him and moves him into the corner) */
static const Key k_climb[] = { {P_CLIMB, 9, 0, 0, 0}, {P_PERCH, 9, 60, 0, 0}, {P_CLIMB, 9, 0, 0, 0}, {P_PERCH, 9, 120, 0, 0} };
static const Key k_perch[] = { {P_PERCH, 20, 120, 0, 0}, {P_PERCH, 20, 104, 0, 0} };
/* off the top: spring, stretch out, land flat on the front (24 frames in the air) */
static const Key k_dive[] = { {P_CROUCH, 5, 110, 0, 0}, {P_DIVE, 9, 0, -600, 0}, {P_ARMS_OUT, 10, 296, -1024, 0}, {P_ARMS_OUT, 20, 296, -1024, 0} };
static const Key k_ghold[] = { {P_GHOLD, 8, 170, 0, 30}, {P_GHOLD, 14, 160, 0, 30}, {P_GHOLD, 14, 176, 0, 30} };
/* hauling a man up off the mat */
static const Key k_pickup[] = { {P_CROUCH, 8, 120, 0, 0}, {P_REACH, 12, 30, 0, -20}, {P_STAND, 8, 0, 0, -20} };
/* hitting the mat: the body bounces once, then settles */
static const Key k_landed[] = { {P_ARMS_OUT, 4, 264, 1024, 0}, {P_ARMS_OUT, 5, 296, 1024, 0}, {P_LIMP, 24, 296, 1024, 0} };
/* clinch strikes: a knee up into the gut; a chop across the chest */
static const Key k_kneelift[] = { {P_TIEUP, 4, 20, 0, 0}, {P_STOMP_UP, 4, 10, 0, 10}, {P_STOMP_UP, 6, 10, 0, 10}, {P_STAND, 8, 0, 0, 0} };
static const Key k_chop[] = { {P_PUNCH_WIND, 5, 6, 0, 0}, {P_CLOTHES, 4, 10, 0, 20}, {P_CLOTHES, 5, 10, 0, 20}, {P_STAND, 8, 0, 0, 0} };
/* a hold on the mat sitting on him (a camel clutch, a crab: sitting back) */
static const Key k_ghold_sit[] = { {P_SIT, 8, 230, 0, 0}, {P_SIT, 14, 220, -80, 0}, {P_SIT, 14, 236, -40, 0} };
static const Key k_dizzy[] = { {P_HIT2, 16, 10, 0, 0}, {P_LIMP, 16, 10, 0, 0} };

#define A(k, loop) { k, sizeof k / sizeof k[0], loop }
const Anim anims[NANIMS] = {
	[A_IDLE] = A(k_idle, 1), [A_WALK] = A(k_walk, 1), [A_RUN] = A(k_run, 1), [A_PUNCH] = A(k_punch, 0), [A_KICK] = A(k_kick, 0),
	[A_REACH] = A(k_reach, 0), [A_TIEUP] = A(k_tieup, 1), [A_HIT] = A(k_hit, 0), [A_KNOCKDOWN] = A(k_knockdown, 0),
	[A_DOWN] = A(k_down, 1), [A_GETUP] = A(k_getup, 0), [A_STOMP] = A(k_stomp, 0), [A_PIN] = A(k_pin, 0),
	[A_TAUNT] = A(k_taunt, 0), [A_CLOTHES] = A(k_clothes, 0), [A_ELBOWDROP] = A(k_elbow, 0), [A_HEADBUTT] = A(k_headbutt, 0),
	[A_DIZZY] = A(k_dizzy, 1), [A_ROLL] = A(k_roll, 0), [A_REFSLAP] = A(k_refslap, 0), [A_REFOUT] = A(k_refout, 1),
	[A_GUARD] = A(k_guard, 0), [A_CLIMB] = A(k_climb, 0), [A_PERCH] = A(k_perch, 1), [A_DIVE] = A(k_dive, 0),
	[A_GHOLD] = A(k_ghold, 1), [A_PICKUP] = A(k_pickup, 0), [A_LANDED] = A(k_landed, 0),
	[A_KNEELIFT] = A(k_kneelift, 0), [A_CHOP] = A(k_chop, 0), [A_GHOLD_SIT] = A(k_ghold_sit, 1),
};

/* throws: attacker key, defender key, defender's pelvis from the attacker's ground point (x, y, z), his yaw */
#define STAND_Y (-352)
static const PairKey t_slam[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_CROUCH, 10, 120, 0, 0}, {P_HIT2, 10, 0, 0, 0},      0, STAND_Y + 60, 110, 2048 },
	{ {P_LIFT, 14, 0, 0, 0},   {P_ARMS_OUT, 14, 0, -1024, 0},0, -720, 40, 3072 },
	{ {P_LIFT, 10, 0, 0, 0},   {P_ARMS_OUT, 10, 0, -1024, 0},0, -730, 40, 3072 },
	{ {P_SLAM, 7, 40, 0, 0},   {P_ARMS_OUT, 7, 0, -1024, 0}, 0, -60, 240, 3072 },
	{ {P_SLAM, 12, 40, 0, 0},  {P_ARMS_OUT, 12, 0, -1024, 0},0, -56, 250, 3072 },
	{ {P_STAND, 10, 0, 0, 0},  {P_LIMP, 10, 0, -1024, 0},    0, -56, 250, 3072 },
};
static const PairKey t_suplex[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_CROUCH, 10, 100, 0, 0}, {P_HIT2, 10, 0, 0, 0},      0, STAND_Y + 40, 110, 2048 },
	{ {P_LIFT, 14, 0, -100, 0}, {P_ARMS_OUT, 14, 0, 2048, 0}, 0, -800, 30, 2048 },
	{ {P_LIFT, 16, 0, -100, 0}, {P_ARMS_OUT, 16, 0, 2048, 0}, 0, -820, 10, 2048 },
	{ {P_ARMS_OUT, 10, 200, 700, 0}, {P_ARMS_OUT, 10, 0, 2900, 0}, 0, -400, -260, 2048 },
	{ {P_ARMS_OUT, 6, 296, 1024, 0}, {P_ARMS_OUT, 6, 0, 3072, 0}, 0, -60, -560, 2048 },
	{ {P_LIMP, 16, 296, 1024, 0}, {P_LIMP, 16, 0, 3072, 0},   0, -56, -560, 2048 },
};
static const PairKey t_driver[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_CROUCH, 10, 120, 0, 0}, {P_HIT2, 10, 0, -400, 0},   0, STAND_Y + 140, 120, 2048 },
	{ {P_TIEUP, 14, 20, 0, 0}, {P_TUCK, 14, 0, 2048, 0},     0, -560, 90, 2048 },
	{ {P_TIEUP, 20, 20, 0, 0}, {P_TUCK, 20, 0, 2048, 0},     0, -570, 90, 2048 },
	{ {P_SIT, 6, 250, 0, 0},   {P_TUCK, 6, 0, 2048, 0},      0, -330, 90, 2048 },
	{ {P_SIT, 14, 250, 0, 0},  {P_TUCK, 14, 0, 2048, 0},     0, -330, 90, 2048 },
	{ {P_KNEEL, 12, 150, 0, 0}, {P_ARMS_OUT, 12, 0, 1024, 0}, 0, -56, 200, 0 },
	{ {P_STAND, 12, 0, 0, 0},  {P_LIMP, 12, 0, 1024, 0},     0, -56, 200, 0 },
};
static const PairKey t_ddt[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_TIEUP, 10, 40, 0, 0}, {P_HIT2, 10, 60, -500, 0},    0, STAND_Y + 120, 120, 2048 },
	{ {P_ARMS_OUT, 10, 200, 700, 0}, {P_HIT2, 10, 0, -800, 0}, 0, -300, 160, 2048 },
	{ {P_ARMS_OUT, 6, 296, 1024, 0}, {P_ARMS_OUT, 6, 0, -1024, 0}, 0, -60, 170, 2048 },
	{ {P_LIMP, 12, 296, 1024, 0}, {P_LIMP, 12, 0, -1024, 0},  0, -56, 170, 2048 },
};
/* a lift by the throat: up at arm's length, then down on his back */
static const PairKey t_lift[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_REACH, 10, 20, 0, 0}, {P_HIT2, 10, 0, 0, 0},        0, STAND_Y, 170, 2048 },
	{ {P_DIVE, 14, -20, 0, 0}, {P_LIMP, 14, 0, 0, 0},        0, STAND_Y - 260, 170, 2048 },
	{ {P_DIVE, 12, -20, 0, 0}, {P_ARMS_OUT, 12, 0, 0, 0},    0, STAND_Y - 280, 170, 2048 },
	{ {P_SLAM, 6, 60, 0, 0},   {P_ARMS_OUT, 6, 0, 1024, 0},  0, -60, 230, 2048 },
	{ {P_SLAM, 12, 60, 0, 0},  {P_LIMP, 12, 0, 1024, 0},     0, -56, 230, 2048 },
	{ {P_STAND, 10, 0, 0, 0},  {P_LIMP, 10, 0, 1024, 0},     0, -56, 230, 2048 },
};
/* a takedown: pulled down to the mat */
static const PairKey t_takedown[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_CROUCH, 8, 120, 0, 0}, {P_HIT2, 8, 80, 0, 0},       0, STAND_Y + 80, 170, 2048 },
	{ {P_KNEEL, 8, 150, 0, 0}, {P_ARMS_OUT, 8, 0, 1024, 0},  0, -60, 220, 2048 },
	{ {P_KNEEL, 10, 150, 0, 0}, {P_LIMP, 10, 0, 1024, 0},    0, -56, 220, 2048 },
	{ {P_STAND, 10, 0, 0, 0},  {P_LIMP, 10, 0, 1024, 0},     0, -56, 220, 2048 },
};
/* a hold: he is brought to his knees and held (key 2: escapable); then let go */
static const PairKey t_hold[] = {
	{ {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},       0, STAND_Y + 26, 150, 2048 },
	{ {P_HEADBUTT, 10, 60, 0, 0}, {P_KNEEL, 10, 0, 0, 0},    0, STAND_Y + 150, 140, 2048 },
	{ {P_HEADBUTT, 90, 70, 0, 0}, {P_HIT2, 90, 0, 0, 0},     0, STAND_Y + 160, 140, 2048 },
	{ {P_STAND, 10, 0, 0, 0},  {P_HIT, 10, 0, 0, 0},         0, STAND_Y, 200, 2048 },
};
/* ---- more of the engine's own throws, one per family of moves (each authored here from scratch) ---------------------- */
#define TIE { {P_TIEUP, 1, 26, 0, 0},  {P_TIEUP, 1, 26, 0, 0},  0, STAND_Y + 26, 150, 2048 }
/* a powerbomb: bent over, hoisted up to sit on his shoulders, driven down on his back in front */
static const PairKey t_powerbomb[] = { TIE,
	{ {P_CROUCH, 10, 130, 0, 0}, {P_HIT2, 10, 0, -700, 0},   0, STAND_Y + 90, 110, 2048 },
	{ {P_LIFT, 14, 0, 0, 0},     {P_SIT, 14, 0, 150, 0},     0, -610, 40, 2048 },
	{ {P_LIFT, 12, 0, 0, 0},     {P_SIT, 12, 0, 220, 0},     0, -630, 40, 2048 },
	{ {P_SLAM, 7, 70, 0, 0},     {P_ARMS_OUT, 7, 0, 1024, 0}, 0, -60, 230, 2048 },
	{ {P_SLAM, 12, 70, 0, 0},    {P_LIMP, 12, 0, 1024, 0},   0, -56, 230, 2048 },
	{ {P_STAND, 10, 0, 0, 0},    {P_LIMP, 10, 0, 1024, 0},   0, -56, 230, 2048 },
};
/* a belly-to-belly: hugged, and thrown over as he falls back -- low and fast, no hang at the top */
static const PairKey t_belly[] = { TIE,
	{ {P_TIEUP, 8, 40, 0, 0},       {P_HIT2, 8, 0, 0, 0},          0, STAND_Y + 20, 120, 2048 },
	{ {P_ARMS_OUT, 9, 170, 520, 0}, {P_ARMS_OUT, 9, 0, -1200, 0},  0, -620, -20, 2048 },
	{ {P_ARMS_OUT, 7, 296, 1024, 0}, {P_ARMS_OUT, 7, 0, -2900, 0}, 0, -120, -380, 2048 },
	{ {P_ARMS_OUT, 4, 296, 1024, 0}, {P_ARMS_OUT, 4, 0, -3072, 0}, 0, -60, -400, 2048 },
	{ {P_LIMP, 14, 296, 1024, 0},   {P_LIMP, 14, 0, -3072, 0},     0, -56, -400, 2048 },
};
/* a German suplex, from behind: lifted, arched back over into a bridge, dropped on his neck */
static const PairKey t_german[] = {
	{ {P_TIEUP, 1, 26, 0, 0},        {P_HIT, 1, 0, 0, 0},          0, STAND_Y + 10, 140, 0 },
	{ {P_CROUCH, 8, 90, 0, 0},       {P_HIT2, 8, 0, 0, 0},         0, STAND_Y + 30, 110, 0 },
	{ {P_ARMS_OUT, 11, 160, 600, 0}, {P_ARMS_OUT, 11, 0, 1024, 0}, 0, -580, -40, 0 },
	{ {P_ARMS_OUT, 8, 220, 1150, 0}, {P_TUCK, 8, 0, 2048, 0},      0, -320, -380, 0 },
	{ {P_ARMS_OUT, 16, 220, 1150, 0}, {P_TUCK, 16, 0, 2100, 0},    0, -300, -380, 0 },
	{ {P_KNEEL, 12, 150, 0, 0},      {P_LIMP, 12, 0, 3072, 0},     0, -56, -460, 0 },
	{ {P_STAND, 12, 0, 0, 0},        {P_LIMP, 12, 0, 3072, 0},     0, -56, -460, 0 },
};
/* a neckbreaker: spun round beside him, and both fall back, his neck across the shoulder */
static const PairKey t_neckbreaker[] = { TIE,
	{ {P_TIEUP, 8, 40, 0, 0},         {P_HIT2, 8, 0, 300, 0},       120, STAND_Y + 30, 60, 0 },
	{ {P_ARMS_OUT, 8, 296, 1024, 0},  {P_ARMS_OUT, 8, 0, 1024, 0},  140, -60, 0, 0 },
	{ {P_ARMS_OUT, 12, 296, 1024, 0}, {P_LIMP, 12, 0, 1024, 0},     140, -56, 0, 0 },
	{ {P_TUCK, 10, 250, 700, 0},      {P_LIMP, 10, 0, 1024, 0},     140, -56, 0, 0 },
	{ {P_KNEEL, 10, 150, 0, 0},       {P_LIMP, 10, 0, 1024, 0},     140, -56, 0, 0 },
	{ {P_STAND, 10, 0, 0, 0},         {P_LIMP, 10, 0, 1024, 0},     140, -56, 0, 0 },
};
/* face first: bent over beside him, driven into the mat face down (a bulldog, a facebuster) */
static const PairKey t_facebuster[] = { TIE,
	{ {P_TIEUP, 8, 40, 0, 0},          {P_HIT2, 8, 0, -400, 0},      110, STAND_Y + 60, 70, 0 },
	{ {P_DIVE, 7, 200, -500, 0},       {P_ARMS_OUT, 7, 0, -1024, 0}, 110, -60, 260, 0 },
	{ {P_ARMS_OUT, 10, 296, -1024, 0}, {P_LIMP, 10, 0, -1024, 0},    110, -56, 260, 0 },
	{ {P_KNEEL, 12, 150, 0, 0},        {P_LIMP, 12, 0, -1024, 0},    110, -56, 260, 0 },
	{ {P_STAND, 10, 0, 0, 0},          {P_LIMP, 10, 0, -1024, 0},    110, -56, 260, 0 },
};
/* a jaw-breaker: he drops to a sit with the jaw on his shoulder; the jolt throws the man back onto the mat */
static const PairKey t_stunner[] = { TIE,
	{ {P_TIEUP, 8, 30, 0, 0}, {P_HIT2, 8, 0, -300, 0},     0, STAND_Y + 40, 130, 2048 },
	{ {P_SIT, 6, 250, 0, 0},  {P_HIT, 6, 0, 250, 0},       0, STAND_Y + 10, 150, 2048 },
	{ {P_SIT, 8, 250, 0, 0},  {P_ARMS_OUT, 8, 0, 800, 0},  0, -260, 290, 2048 },
	{ {P_SIT, 8, 250, 0, 0},  {P_LIMP, 8, 0, 1024, 0},     0, -56, 340, 2048 },
	{ {P_KNEEL, 12, 150, 0, 0}, {P_LIMP, 12, 0, 1024, 0},  0, -56, 340, 2048 },
	{ {P_STAND, 10, 0, 0, 0}, {P_LIMP, 10, 0, 1024, 0},    0, -56, 340, 2048 },
};
/* over the hip: a hip toss, an arm drag -- he turns right over and lands on his back */
static const PairKey t_flip[] = { TIE,
	{ {P_TIEUP, 6, 60, 0, 0},  {P_HIT2, 6, 0, -200, 0},       110, STAND_Y + 30, 70, 1024 },
	{ {P_CROUCH, 8, 110, 0, 0}, {P_ARMS_OUT, 8, 0, -1500, 0}, 120, -520, 40, 1024 },
	{ {P_CROUCH, 7, 100, 0, 0}, {P_ARMS_OUT, 7, 0, -3072, 0}, 120, -60, 230, 1024 },
	{ {P_STAND, 12, 0, 0, 0},  {P_LIMP, 12, 0, -3072, 0},     120, -56, 230, 1024 },
};
/* a spear, a tackle: driven through him, both go down, he on his back */
static const PairKey t_spear[] = { TIE,
	{ {P_DIVE, 5, 140, -300, 0},       {P_HIT, 5, 0, 0, 0},          0, STAND_Y, 160, 2048 },
	{ {P_DIVE, 8, 250, -800, 0},       {P_ARMS_OUT, 8, 0, 1024, 0},  0, -60, 330, 2048 },
	{ {P_ARMS_OUT, 10, 290, -1024, 0}, {P_LIMP, 10, 0, 1024, 0},     0, -56, 330, 2048 },
	{ {P_KNEEL, 12, 150, 0, 0},        {P_LIMP, 12, 0, 1024, 0},     0, -56, 330, 2048 },
	{ {P_STAND, 10, 0, 0, 0},          {P_LIMP, 10, 0, 1024, 0},     0, -56, 330, 2048 },
};
/* a powerslam: scooped up across the chest, and he falls forward on top of him */
static const PairKey t_powerslam[] = { TIE,
	{ {P_CROUCH, 10, 120, 0, 0},       {P_HIT2, 10, 0, 0, 0},        0, STAND_Y + 60, 110, 2048 },
	{ {P_LIFT, 12, 30, 0, 0},          {P_ARMS_OUT, 12, 0, 1024, 0}, 0, -500, 70, 3072 },
	{ {P_LIFT, 6, 30, 0, 0},           {P_ARMS_OUT, 6, 0, 1024, 0},  0, -510, 90, 3072 },
	{ {P_DIVE, 7, 240, -700, 0},       {P_ARMS_OUT, 7, 0, 1024, 0},  0, -60, 240, 3072 },
	{ {P_ARMS_OUT, 10, 290, -1024, 0}, {P_LIMP, 10, 0, 1024, 0},     0, -56, 240, 3072 },
	{ {P_KNEEL, 12, 150, 0, 0},        {P_LIMP, 12, 0, 1024, 0},     0, -56, 240, 3072 },
	{ {P_STAND, 10, 0, 0, 0},          {P_LIMP, 10, 0, 1024, 0},     0, -56, 240, 3072 },
};
/* a backbreaker: lifted, and dropped back-first across a knee */
static const PairKey t_backbreaker[] = { TIE,
	{ {P_CROUCH, 10, 120, 0, 0}, {P_HIT2, 10, 0, 0, 0},        0, STAND_Y + 60, 110, 2048 },
	{ {P_LIFT, 12, 0, 0, 0},     {P_ARMS_OUT, 12, 0, 1024, 0}, 0, -700, 40, 1024 },
	{ {P_KNEEL, 6, 150, 0, 0},   {P_ARMS_OUT, 6, 0, 1024, 0},  0, -250, 60, 1024 },
	{ {P_KNEEL, 14, 150, 0, 0},  {P_LIMP, 14, 0, 1100, 0},     0, -240, 60, 1024 },
	{ {P_STAND, 10, 0, 0, 0},    {P_LIMP, 10, 0, 1024, 0},     0, -56, 220, 1024 },
};
/* a roll-up: tipped over onto his back and held down for the count */
static const PairKey t_rollup[] = { TIE,
	{ {P_CROUCH, 6, 160, 0, 0}, {P_HIT2, 6, 0, -300, 0},      0, STAND_Y + 60, 130, 2048 },
	{ {P_PIN, 8, 150, 0, 40},   {P_ARMS_OUT, 8, 0, 1024, 0},  0, -60, 200, 2048 },
	{ {P_PIN, 4, 150, 0, 40},   {P_LIMP, 4, 0, 1024, 0},      0, -56, 200, 2048 },
};
/* a bear hug: squeezed and lifted off his feet (key 2: escapable) */
static const PairKey t_bearhug[] = { TIE,
	{ {P_TIEUP, 10, 30, 150, 0}, {P_HIT2, 10, 0, 0, 0},  0, STAND_Y - 70, 100, 2048 },
	{ {P_TIEUP, 90, 36, 170, 0}, {P_LIMP, 90, 0, 0, 0},  0, STAND_Y - 80, 100, 2048 },
	{ {P_STAND, 10, 0, 0, 0},    {P_HIT, 10, 0, 0, 0},   0, STAND_Y, 180, 2048 },
};
#undef TIE

#define TH(k, hit, dmg, heat, down, name) { k, sizeof k / sizeof k[0], hit, dmg, heat, down, 0, 0, 0, name }
const Throw throws[NTHROWS] = {
	[T_SLAM]   = TH(t_slam, 4, 70, 12, 0, "BODY SLAM"),
	[T_SUPLEX] = TH(t_suplex, 5, 95, 16, 1, "SUPLEX"),
	[T_DRIVER] = TH(t_driver, 4, 220, 0, 0, "CIRCUIT BREAKER"),
	[T_DDT]    = TH(t_ddt, 3, 85, 14, 1, "SPIKE DDT"),
	[T_LIFT]   = TH(t_lift, 4, 90, 15, 0, "CHOKE LIFT"),
	[T_TAKEDOWN] = TH(t_takedown, 2, 40, 8, 0, "TAKEDOWN"),
	[T_HOLD]   = { t_hold, sizeof t_hold / sizeof t_hold[0], 0xFF, 50, 10, 0, 1, 2, 0, "HOLD" },
	[T_POWERBOMB]   = TH(t_powerbomb, 4, 100, 16, 0, "POWERBOMB"),
	[T_BELLY]       = TH(t_belly, 3, 85, 14, 1, "BELLY TO BELLY"),
	[T_GERMAN]      = TH(t_german, 3, 95, 16, 0, "GERMAN SUPLEX"),
	[T_NECKBREAKER] = TH(t_neckbreaker, 2, 70, 12, 0, "NECKBREAKER"),
	[T_FACEBUSTER]  = TH(t_facebuster, 2, 75, 12, 0, "FACEBUSTER"),
	[T_STUNNER]     = TH(t_stunner, 2, 70, 12, 0, "JAWBREAKER"),
	[T_FLIP]        = TH(t_flip, 3, 45, 8, 0, "HIP TOSS"),
	[T_SPEAR]       = TH(t_spear, 2, 80, 14, 0, "SPEAR"),
	[T_POWERSLAM]   = TH(t_powerslam, 4, 85, 14, 0, "POWERSLAM"),
	[T_BACKBREAKER] = TH(t_backbreaker, 3, 75, 12, 0, "BACKBREAKER"),
	[T_ROLLUP]      = { t_rollup, sizeof t_rollup / sizeof t_rollup[0], 2, 20, 6, 0, 0, 0, 1, "ROLL-UP" },
	[T_BEARHUG]     = { t_bearhug, sizeof t_bearhug / sizeof t_bearhug[0], 0xFF, 50, 10, 0, 1, 2, 0, "BEAR HUG" },
};

/* ---- the player ----------------------------------------------------------------------------------------------------- */
static void lerp_pose(const Pose *a, const Pose *b, int t, int n, Pose *out) {
	for (int i = 0; i < NBONES; i++) {
		out->rot[i].vx = a->rot[i].vx + (b->rot[i].vx - a->rot[i].vx) * t / n;
		out->rot[i].vy = a->rot[i].vy + (b->rot[i].vy - a->rot[i].vy) * t / n;
		out->rot[i].vz = a->rot[i].vz + (b->rot[i].vz - a->rot[i].vz) * t / n;
	}
}

/* easing: a body speeds up out of one pose and slows into the next (smoothstep); a fall speeds up all the way down, as
 * gravity has it (ease-in), and a rise slows at the top (ease-out). t in 0..n -> 0..n. */
static int ease_io(int t, int n) { return t * t * (3 * n - 2 * t) / (n * n); }
static int ease_in(int t, int n) { return t * t / n; }
static int ease_out(int t, int n) { return n - (n - t) * (n - t) / n; }

static void settle(Player *p) {
	const Key *k = &p->k[p->key];
	int n = k->frames ? k->frames : 1, t = p->t > n ? n : p->t;
	int te = ease_io(t, n);
	lerp_pose(&p->from_pose, &poses[k->pose], te, n, &p->cur);
	/* the body's height and tilt: falling (going down, or tipping over toward the mat) speeds up */
	int ap = k->pitch < 0 ? -k->pitch : k->pitch, fp = p->from.pitch < 0 ? -p->from.pitch : p->from.pitch;
	int falling = k->drop > p->from.drop + 60 || ap > fp + 300;
	int rising = k->drop + 60 < p->from.drop;
	int tv = falling ? ease_in(t, n) : rising ? ease_out(t, n) : te;
	p->drop = p->from.drop + (k->drop - p->from.drop) * tv / n;
	p->pitch = p->from.pitch + (k->pitch - p->from.pitch) * tv / n;
	p->fwd = p->from.fwd + (k->fwd - p->from.fwd) * t / n;      /* (steady along the ground) */
}

void anim_start_keys(Player *p, const Key *k, int n, int loop) {
	/* blend from wherever the body is now */
	p->from.drop = p->drop; p->from.pitch = p->pitch; p->from.fwd = 0;
	p->from_pose = p->cur;
	p->k = k; p->n = n; p->loop = loop;
	p->key = 0; p->t = 0; p->done = 0;
	p->fwd = 0;
	settle(p);
}

void anim_start(Player *p, const Anim *a) {
	anim_start_keys(p, a->k, a->n, a->loop);
}

void anim_step(Player *p) {
	if (!p->k || p->done) return;
	p->t++;
	if (p->t >= p->k[p->key].frames) {
		if (p->key + 1 < p->n || p->loop) {
			p->from = p->k[p->key];
			p->from_pose = poses[p->k[p->key].pose];
			p->key = (p->key + 1) % p->n;
			p->t = 0;
		} else {
			p->t = p->k[p->key].frames;
			p->done = 1;
		}
	}
	settle(p);
}

int anim_total(const Anim *a) {
	int n = 0;
	for (int i = 0; i < a->n; i++) n += a->k[i].frames;
	return n;
}
