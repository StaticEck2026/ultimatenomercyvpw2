/* fighter.c: the match rules -- moving, strikes, the tie-up, throws, ground attacks, pins -- and the CPU wrestler. */
#include <stdint.h>
#include <string.h>
#include <psxgte.h>
#include "fighter.h"
#include "mathx.h"
#include "sound.h"
#include "builtin.h"
#include "stage.h"
#include "collide.h"

MatchState match;
Referee ref;

#define WALK_SPEED   15
#define RUN_SPEED    40
#define EDGE         (RING_HALF - 90)

static int dist_to(Fighter *f, Fighter *o) {
	int dx = o->x - f->x, dz = o->z - f->z;
	return isqrt32(dx * dx + dz * dz);
}

static int angle_to(Fighter *f, Fighter *o) {
	return iatan2(o->x - f->x, o->z - f->z);    /* yaw convention: forward = (sin, cos) */
}

static const MoveDef *move_of(Fighter *f, int idx) {
	const MoveDef *m = f->model->has_moves ? &f->model->moves[idx] : &default_moves()[idx];
	if (m->arc == 0xFF) m = &default_moves()[idx];        /* (a slot he has nothing in) */
	return m;
}

static int lifts(int arc) {
	return arc == ARC_SLAM || arc == ARC_SUPLEX || arc == ARC_DRIVER || arc == ARC_LIFT || arc == ARC_POWERBOMB ||
	       arc == ARC_BELLY || arc == ARC_GERMAN || arc == ARC_POWERSLAM || arc == ARC_BACKBREAKER || arc == ARC_BEARHUG;
}

static int facing_ok(Fighter *f, Fighter *o, int tol) {
	int d = angle_diff(angle_to(f, o), f->yaw);
	return d > -tol && d < tol;
}

static int upright(Fighter *f) {
	switch (f->state) {
	case S_IDLE: case S_WALK: case S_RUN: case S_STRIKE: case S_REACH: case S_HIT: case S_TAUNT: case S_WHIPPED: case S_DIZZY:
	case S_GUARD:
		return 1;
	}
	return 0;
}

static int lying(Fighter *f) { return f->state == S_DOWN; }
static int same_level(Fighter *f, Fighter *o) { return f->outside == o->outside && f->state != S_ROLL && o->state != S_ROLL; }

/* weight: 240 lb is the norm. Heavier hits harder and moves slower. */
static int walk_speed(Fighter *f) { int v = WALK_SPEED * (620 - f->weight) / 380; return v < 10 ? 10 : v > 19 ? 19 : v; }
static int run_speed(Fighter *f)  { int v = RUN_SPEED * (620 - f->weight) / 380; return v < 30 ? 30 : v > 48 ? 48 : v; }
static int power(Fighter *f, int dmg) { return dmg * (f->weight + 260) / 500; }

static void set_anim(Fighter *f, int a) {
	anim_start(&f->anim, &anims[a]);
	f->last_fwd = 0;
}

static void go(Fighter *f, int state, int a) {
	f->state = state;
	f->timer = 0;
	if (a >= 0) set_anim(f, a);
}

static void banner(const char *s) { match.banner = s; match.banner_timer = 60; }
static void sub_banner(const char *s) { match.sub = s; match.sub_timer = 60; }

/* near enough the ropes to reach them (inside the ring) */
static int at_ropes(Fighter *f) {
	if (f->outside) return 0;
	int ax = f->x < 0 ? -f->x : f->x, az = f->z < 0 ? -f->z : f->z;
	return ax >= EDGE - 150 || az >= EDGE - 150;
}

/* in a corner of the ring, by the turnbuckle */
static int in_corner(Fighter *f) {
	if (f->outside) return 0;
	int ax = f->x < 0 ? -f->x : f->x, az = f->z < 0 ? -f->z : f->z;
	return ax >= EDGE - 220 && az >= EDGE - 220;
}

/* is he guarding against o, early enough to counter? */
static int guarding(Fighter *f, Fighter *o, int live) {
	if (f->state != S_GUARD || f->timer > live) return 0;
	int d = angle_diff(iatan2(o->x - f->x, o->z - f->z), f->yaw);
	return d > -800 && d < 800;
}

static void end_match(Fighter *w, const char *how) {
	match.over = 1;
	match.winner = w;
	match.method = how;
}

static void add_heat(Fighter *f, int n) {
	f->heat += n;
	if (f->heat > 100) f->heat = 100;
	if (f->heat < 0) f->heat = 0;
}

static void hurt(Fighter *f, int dmg) {
	f->damage += dmg;
	if (f->damage > 1000) f->damage = 1000;
	add_heat(f, -dmg / 12);
	f->flash = 6;
}

void fighter_init(Fighter *f, int id, Model *m, const char *name, int x, int cpu, int weight) {
	memset(f, 0, sizeof *f);
	f->id = id; f->model = m; f->name = name; f->cpu = cpu;
	f->weight = weight > 90 && weight < 700 ? weight : 240;
	f->x = x; f->z = 0;
	f->yaw = x < 0 ? 1024 : 3072;
	f->anim.cur = poses[P_STAND];
	go(f, S_IDLE, A_IDLE);
}

/* ---- strikes -------------------------------------------------------------------------------------------------------- */
enum { SK_PUNCH, SK_KICK, SK_CLOTHES, SK_STOMP, SK_ELBOW, SK_HEADBUTT, SK_GMOVE, SK_KNEE, SK_CHOP };
static const struct { int16_t range, dmg, heat, key, knock; } strike_tab[] = {
	[SK_PUNCH]    = { 250, 22, 6, 1, 0 },
	[SK_KICK]     = { 300, 34, 8, 1, 0 },
	[SK_CLOTHES]  = { 280, 60, 12, 1, 1 },
	[SK_STOMP]    = { 330, 24, 5, 1, 0 },
	[SK_ELBOW]    = { 460, 60, 14, 2, 0 },
	[SK_HEADBUTT] = { 300, 40, 9, 1, 0 },
	[SK_GMOVE]    = { 380, 36, 8, 1, 0 },     /* a named ground strike (knee drop...) */
	[SK_KNEE]     = { 260, 40, 9, 1, 0 },     /* clinch strikes, from the tie-up */
	[SK_CHOP]     = { 280, 36, 10, 1, 0 },
};

static void start_strike(Fighter *f, int kind) {
	static const uint8_t an[] = { A_PUNCH, A_KICK, A_CLOTHES, A_STOMP, A_ELBOWDROP, A_HEADBUTT, A_STOMP, A_KNEELIFT, A_CHOP };
	f->strike_kind = kind;
	f->hit_done = 0;
	if (kind != SK_HEADBUTT && kind != SK_GMOVE && kind != SK_KNEE && kind != SK_CHOP) f->move_power = 0;
	go(f, (kind == SK_STOMP || kind == SK_ELBOW || kind == SK_GMOVE) ? S_GROUND_ATK : S_STRIKE, an[kind]);
	sfx(SFX_WHOOSH);
}

static void land_strike(Fighter *f) {
	Fighter *o = f->opp;
	int k = f->strike_kind;
	int ground = k == SK_STOMP || k == SK_ELBOW || k == SK_GMOVE;
	/* a man up on the turnbuckle: any strike that reaches knocks him off */
	if (!ground && (o->state == S_PERCH || o->state == S_CLIMB) && !f->outside && dist_to(f, o) < strike_tab[k].range + 200) {
		f->hit_done = 1;
		hurt(o, power(f, 30) + 30);
		o->gy = 0;
		o->x = o->x > 0 ? EDGE - 60 : -(EDGE - 60);
		o->z = o->z > 0 ? EDGE - 60 : -(EDGE - 60);
		o->yaw = angle_to(o, f);
		go(o, S_KNOCKDOWN, A_KNOCKDOWN);
		banner("OFF THE TOP!");
		add_heat(f, 12);
		match.shake = 6;
		sfx(SFX_SLAM);
		return;
	}
	if (ground) {
		if (!lying(o) || !same_level(f, o)) return;
		/* anywhere along his body */
		if (dist_to(f, o) > strike_tab[k].range) return;
	} else {
		if (!upright(o) || !same_level(f, o)) return;
		if (dist_to(f, o) > strike_tab[k].range || !facing_ok(f, o, 600)) return;
	}
	f->hit_done = 1;
	if (!ground && guarding(o, f, 18)) {
		/* blocked; caught early, it's countered */
		if (o->timer <= 9) {
			hurt(f, power(o, 18));
			o->yaw = angle_to(o, f);
			f->yaw = angle_to(f, o);
			go(f, S_HIT, A_HIT);
			add_heat(o, 10); add_heat(f, -6);
			banner("COUNTER!");
			sfx(SFX_PUNCH);
		} else {
			add_heat(o, 3);
			sub_banner("BLOCKED");
			sfx(SFX_GRAB);
		}
		return;
	}
	hurt(o, power(f, (k == SK_HEADBUTT || k == SK_GMOVE || k == SK_KNEE || k == SK_CHOP) && f->move_power ? f->move_power : strike_tab[k].dmg));
	if (k == SK_CLOTHES || k == SK_ELBOW) {
		const MoveDef *md = move_of(f, k == SK_CLOTHES ? MV_RUN_STRIKE : MV_ELBOWDROP);
		if (md->name[0]) banner(md->name);
	}
	add_heat(f, strike_tab[k].heat);
	match.shake = ground ? 4 : 2;
	sfx(k == SK_PUNCH ? SFX_PUNCH : SFX_SLAM);
	if (ground) {
		o->timer = o->timer < 24 ? 24 : o->timer;
		return;
	}
	o->combo++;
	o->yaw = (angle_to(o, f)) & 4095;
	{
		/* the blow pushes him back: harder from a heavier man, less into a heavier one */
		int kb = (3 + strike_tab[k].dmg / 9) * (f->weight + 200) / (o->weight + 200);
		if (k == SK_CLOTHES) kb = kb * 2;
		int dir = angle_to(f, o);
		o->mx = isin(dir) * kb >> 12;
		o->mz = icos(dir) * kb >> 12;
	}
	if (strike_tab[k].knock || o->state == S_WHIPPED || o->state == S_RUN || o->combo >= 4 ||
	    (k == SK_KICK && o->damage > 400 && rnd(3) == 0)) {
		o->combo = 0;
		go(o, S_KNOCKDOWN, A_KNOCKDOWN);
	} else if (k == SK_HEADBUTT) {
		go(o, S_DIZZY, A_DIZZY);
		o->timer = -50;
	} else {
		go(o, S_HIT, A_HIT);
	}
}

/* ---- the tie-up and throws ------------------------------------------------------------------------------------------ */
/* what a wrestler asks for in the tie-up, by his last button and the direction he holds:
 * 0 nothing; 1..4 the A set (SQUARE) none/up/side/down; 5..8 the B set (CIRCLE); 9 the finisher (TRIANGLE / L1 / R1);
 * 10 the Irish whip (CROSS) */
enum { W_NONE = 0, W_FINISH = 9, W_WHIP = 10 };

static int dir_of(Fighter *f) {
	if (f->keys & K_UP) return 1;
	if (f->keys & K_DOWN) return 3;
	if (f->keys & (K_LEFT | K_RIGHT)) return 2;
	return 0;
}

static int wish_of(Fighter *f) {
	if (f->pressed & (K_TAUNT | K_KICK)) return W_FINISH;
	if (f->pressed & K_RUN) return W_WHIP;
	if (f->pressed & K_STRIKE) return 1 + dir_of(f);
	if (f->pressed & K_GRAB) return 5 + dir_of(f);
	return W_NONE;
}

static void start_throw(Fighter *a, int t);
static void start_strike(Fighter *f, int kind);
static void start_pin(Fighter *f);

/* does a wrestler's move idx to his opponent (they're together: tie-up, from behind, or running) */
static void do_move(Fighter *w, int idx) {
	Fighter *l = w->opp;
	const MoveDef *m = move_of(w, idx);
	w->yaw = angle_to(w, l);
	if (lifts(m->arc) && l->weight > w->weight + 130 && l->weight > 330) {
		banner("TOO HEAVY!");
		go(l, S_IDLE, A_IDLE);
		go(w, S_HIT, A_HIT);
		return;
	}
	w->move_power = m->power ? m->power : 40;
	w->move_name = m->name;
	w->move_idx = idx;
	if (idx == MV_FINISHER) w->move_power += w->heat / 4;
	static const uint8_t throw_of[NARCS] = {
		[ARC_SLAM] = T_SLAM, [ARC_SUPLEX] = T_SUPLEX, [ARC_DDT] = T_DDT, [ARC_DRIVER] = T_DRIVER,
		[ARC_LIFT] = T_LIFT, [ARC_HOLD] = T_HOLD, [ARC_TAKEDOWN] = T_TAKEDOWN,
		[ARC_POWERBOMB] = T_POWERBOMB, [ARC_BELLY] = T_BELLY, [ARC_GERMAN] = T_GERMAN, [ARC_NECKBREAKER] = T_NECKBREAKER,
		[ARC_FACEBUSTER] = T_FACEBUSTER, [ARC_STUNNER] = T_STUNNER, [ARC_FLIP] = T_FLIP, [ARC_SPEAR] = T_SPEAR,
		[ARC_POWERSLAM] = T_POWERSLAM, [ARC_BACKBREAKER] = T_BACKBREAKER, [ARC_ROLLUP] = T_ROLLUP, [ARC_BEARHUG] = T_BEARHUG,
	};
	int arc = m->arc;
	if (arc == ARC_GHOLD_SIT) arc = ARC_HOLD;           /* (a mat hold given as a standing move: the standing hold) */
	if (arc == ARC_STRIKE || arc == ARC_KNEE || arc == ARC_CHOP || arc >= NARCS || arc == ARC_NAME) {
		go(l, S_IDLE, A_IDLE);
		start_strike(w, arc == ARC_KNEE ? SK_KNEE : arc == ARC_CHOP ? SK_CHOP : SK_HEADBUTT);
		if (m->name[0]) banner(m->name);
		return;
	}
	start_throw(w, throw_of[arc]);
}

/* is f turned away from o? */
static int facing_away(Fighter *f, Fighter *o) {
	int d = angle_diff(angle_to(f, o), f->yaw);
	return d > 1300 || d < -1300;
}

/* puts d in front of a, 150 away: facing him (or, from behind, facing away) */
static void go_together(Fighter *a, Fighter *d, int behind) {
	int yaw = angle_to(a, d);
	a->yaw = yaw;
	d->yaw = behind ? yaw : (yaw + 2048) & 4095;
	d->x = a->x + (isin(yaw) * 150 >> 12);
	d->z = a->z + (icos(yaw) * 150 >> 12);
	d->state = S_TIED;
	a->move_idx = -1;
}

static void start_tieup(Fighter *a, Fighter *d) {
	int yaw = angle_to(a, d);
	a->yaw = yaw;
	d->yaw = (yaw + 2048) & 4095;
	/* face to face, 150 apart */
	d->x = a->x + (isin(yaw) * 300 >> 12) / 2;
	d->z = a->z + (icos(yaw) * 300 >> 12) / 2;
	go(a, S_TIEUP, A_TIEUP);
	go(d, S_TIED, A_TIEUP);
	a->mash = 4; d->mash = 0;              /* (the one who grabbed starts ahead) */
	a->ai_plan = d->ai_plan = W_NONE;
	a->move_idx = d->move_idx = -1;
	sfx(SFX_GRAB);
}

static void start_throw(Fighter *a, int t) {
	Fighter *d = a->opp;
	a->throw_ = &throws[t];
	a->throw_key = -1;
	a->throw_t = 0;
	a->state = S_THROW; a->timer = 0;
	d->state = S_THROWN; d->timer = 0;
	banner(a->move_name && a->move_name[0] ? a->move_name : throws[t].name);
	if (a->move_idx == MV_FINISHER) { match.banner_timer = 90; sfx(SFX_BELL); }
	d->mash = 0;
	d->ctr_tried = 0;
	a->hold_t = 0;
}

static void throw_root(Fighter *a, int key, int t, int n, int *dx, int *dy, int *dz, int *dyaw) {
	const PairKey *pk = &a->throw_->k[key];
	const PairKey *pp = key > 0 ? &a->throw_->k[key - 1] : pk;
	/* the thrown man's flight: up slows at the top, down speeds up to the mat (gravity) */
	int ty = pk->dy > pp->dy + 40 ? t * t / n : pk->dy + 40 < pp->dy ? n - (n - t) * (n - t) / n : t;
	*dx = pp->dx + (pk->dx - pp->dx) * t / n;
	*dy = pp->dy + (pk->dy - pp->dy) * ty / n;
	*dz = pp->dz + (pk->dz - pp->dz) * t / n;
	int ya = pp->dyaw, yb = pk->dyaw;
	*dyaw = ya + angle_diff(yb, ya) * t / n;
}

static void throw_step(Fighter *a) {
	Fighter *d = a->opp;
	const Throw *th = a->throw_;
	/* the reversal: R1 early in the throw, before he's off his feet. One try; the finisher is hard to stop. */
	if (a->throw_key >= 0 && a->throw_key <= 1 && !d->ctr_tried && !a->outside) {
		int tries = d->cpu ? (a->throw_key == 1 && a->throw_t == 1) : (d->pressed & K_COUNTER) != 0;
		if (tries) {
			d->ctr_tried = 1;
			int chance = 50 + d->heat / 3 - d->damage / 16 - a->heat / 6 - (a->move_idx == MV_FINISHER ? 30 : 0);
			if (d->cpu) chance = chance * 2 / 5;
			if (rnd(100) < chance) {
				go_together(d, a, 0);
				add_heat(d, 12); add_heat(a, -8);
				go(a, S_TIED, -1);
				d->move_idx = -1;
				do_move(d, (rnd(2) ? MV_WEAK_A : MV_WEAK_B) + dir_of(d));
				sub_banner("REVERSAL!");
				return;
			}
		}
	}
	if (th->def_ends_up && a->throw_key == th->hold_key) {
		/* held: he wears down, and can mash his way out; at the ropes the referee breaks it; worn out, he gives up */
		a->hold_t++;
		if ((a->throw_t % 10) == 9) { hurt(d, power(a, a->move_power) / 9); add_heat(a, 1); }
		if (d->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK)) d->mash++;
		int out = d->cpu ? rnd(1000) < 14 - d->damage / 100 : d->mash >= 8 + d->damage / 90;
		if (!out && at_ropes(d) && a->hold_t > 20) { out = 1; sub_banner("ROPE BREAK"); }
		else if (out) sub_banner("ESCAPED");
		if (out) a->throw_t = th->k[a->throw_key].att.frames;
		else if ((a->throw_t % 10) == 9 && !a->outside && d->damage >= 820 && rnd(100) < (d->damage - 780) / 5 + a->heat / 10) {
			banner("HE GIVES UP!");
			sfx(SFX_BELL);
			end_match(a, "SUBMISSION");
			go(a, S_WIN, A_TAUNT);
			go(d, S_LOSE, A_DOWN);
			d->root.pitch = 1024; d->ai_plan = 1;
			return;
		}
	}
	if (a->throw_key < 0 || a->throw_t >= th->k[a->throw_key].att.frames) {
		if (a->throw_key >= 0 && a->throw_key == th->hit_key) {
			hurt(d, power(a, a->move_power));
			add_heat(a, th->heat);
			match.shake = a->move_idx == MV_FINISHER ? 12 : 8;
			if (!a->outside) stage_impact(a->move_idx == MV_FINISHER ? 40 : 26);
			sfx(SFX_SLAM);
			if (a->move_idx == MV_FINISHER) a->heat = 0;
		}
		a->throw_key++;
		a->throw_t = 0;
		if (a->throw_key >= th->n) {
			/* done: the defender lies where he landed */
			const PairKey *last = &th->k[th->n - 1];
			int s = isin(a->yaw), c = icos(a->yaw);
			d->x = a->x + ((last->dx * c + last->dz * s) >> 12);
			d->z = a->z + ((-last->dx * s + last->dz * c) >> 12);
			d->yaw = (a->yaw + last->dyaw) & 4095;
			d->outside = a->outside; d->gy = a->gy;
			int p = last->def.pitch & 4095;
			if (th->def_ends_up) {
				go(d, S_HIT, A_HIT);
				go(a, S_IDLE, A_IDLE);
				return;
			}
			go(d, S_DOWN, -1);
			d->anim.pitch = 1024; d->anim.drop = 296;
			d->root.pitch = p;
			d->timer = 60 + d->damage / 6;
			d->flash = 0;
			anim_start(&d->anim, &anims[A_LANDED]);
			d->anim.pitch = 1024;
			d->root.roll = 0;
			d->ai_plan = p > 2048 ? -1 : 1;     /* (face down: his pitch sign) */
			if (th->att_ends_down) {
				go(a, S_DOWN, A_DOWN);
				a->timer = 16;
				a->ai_plan = 1;
			} else {
				go(a, S_IDLE, A_IDLE);
			}
			if (th->ends_pin && !a->outside) start_pin(a);
			return;
		}
		const PairKey *pk = &th->k[a->throw_key];
		anim_start_keys(&a->anim, &pk->att, 1, 0);
		anim_start_keys(&d->anim, &pk->def, 1, 0);
	}
	a->throw_t++;
	anim_step(&a->anim);
	anim_step(&d->anim);
	int dx, dy, dz, dyaw;
	int n = th->k[a->throw_key].att.frames;
	throw_root(a, a->throw_key, a->throw_t > n ? n : a->throw_t, n, &dx, &dy, &dz, &dyaw);
	int s = isin(a->yaw), c = icos(a->yaw);
	d->root.pos.vx = a->x + ((dx * c + dz * s) >> 12);
	d->root.pos.vz = a->z + ((-dx * s + dz * c) >> 12);
	d->root.pos.vy = dy + a->gy;
	d->root.yaw = (a->yaw + dyaw) & 4095;
	d->root.pitch = d->anim.pitch;
	d->root.roll = 0;
}

static void resolve_tieup(Fighter *f) {
	Fighter *o = f->opp;
	int gf = f->mash * 4 + f->heat / 5 + rnd(24) - f->damage / 40 + 6;
	int go_ = o->mash * 4 + o->heat / 5 + rnd(24) - o->damage / 40;
	Fighter *w = gf >= go_ ? f : o, *l = w->opp;
	int margin = gf >= go_ ? gf - go_ : go_ - gf;
	int wish = w->ai_plan;
#ifdef UNM_TEST_WHIP
	w = f->cpu ? o : f; l = w->opp; wish = W_WHIP;      /* (a test build: player one always whips) */
#endif
	/* a clear win (or the crowd behind him) gets the strong version */
	int strong = margin >= 14 || w->heat >= 60;
#ifdef UNM_TEST_THROW
	/* (a test build: player one's tie-ups always end in one chosen throw) */
	{
		Fighter *p = f->cpu ? f->opp : f;
		p->yaw = angle_to(p, p->opp); p->move_power = 50; p->move_name = throws[UNM_TEST_THROW].name; p->move_idx = MV_STRONG_A;
		start_throw(p, UNM_TEST_THROW);
		return;
	}
#endif
	w->yaw = angle_to(w, l);
	if (wish == W_WHIP) {
		go(w, S_IDLE, A_IDLE);
		l->yaw = w->yaw;
		l->vx = isin(w->yaw) * run_speed(l) >> 12;
		l->vz = icos(w->yaw) * run_speed(l) >> 12;
		go(l, S_WHIPPED, A_RUN);
		l->timer = 0;
		banner("IRISH WHIP");
		return;
	}
	int idx;
	if (wish == W_FINISH) idx = w->heat >= 100 ? MV_FINISHER : MV_STRONG_B;
	else if (wish == W_NONE) idx = strong ? MV_STRONG_A : MV_WEAK_A;
	else idx = (strong ? MV_STRONG_A : MV_WEAK_A) + (wish - 1);
	do_move(w, idx);
}

/* ---- pins ----------------------------------------------------------------------------------------------------------- */
static void start_pin(Fighter *f) {
	Fighter *o = f->opp;
	/* kneel at his side, facing him */
	int s = isin(o->yaw), c = icos(o->yaw);
	f->x = o->x + (c * 170 >> 12);
	f->z = o->z - (s * 170 >> 12);
	f->yaw = angle_to(f, o);
	go(f, S_PIN, A_PIN);
	o->state = S_PINNED;
	o->mash = 0;
	match.count = 0;
	match.count_timer = 0;
	/* the CPU decides now whether (and on which count) he kicks out */
	int chance = 100 - o->damage / 9;
	if (chance < 6) chance = 6;
	o->ai_timer = rnd(100) < chance ? 1 + rnd(2) : 9;
	sfx(SFX_GRAB);
}

static void end_pin(Fighter *f, int kicked) {
	Fighter *o = f->opp;
	if (kicked) {
		banner("KICK OUT");
		go(f, S_GETUP, -1);
		anim_start(&f->anim, &anims[A_IDLE]);
		f->timer = 10;
		go(o, S_DOWN, -1);
		o->timer = 24;
	}
	match.count = 0;
}

/* ---- per frame ------------------------------------------------------------------------------------------------------ */
static void move_by_input(Fighter *f, int speed) {
	int dx = 0, dz = 0;
	if (f->keys & K_LEFT) dx -= speed;
	if (f->keys & K_RIGHT) dx += speed;
	if (f->keys & K_UP) dz += speed;
	if (f->keys & K_DOWN) dz -= speed;
	if (dx && dz) { dx = dx * 3 / 4; dz = dz * 3 / 4; }
	f->x += dx; f->z += dz;
}

static void face_opp(Fighter *f, int rate) {
	int want = angle_to(f, f->opp);
	int d = angle_diff(want, f->yaw);
	if (d > rate) d = rate; else if (d < -rate) d = -rate;
	f->yaw = (f->yaw + d) & 4095;
}

static void apply_fwd(Fighter *f) {
	int d = f->anim.fwd - f->last_fwd;
	f->last_fwd = f->anim.fwd;
	if (d) {
		f->x += isin(f->yaw) * d >> 12;
		f->z += icos(f->yaw) * d >> 12;
	}
}

/* rolling under the bottom rope: pushing out against the ropes, or in against the apron, for a moment */
static void start_roll(Fighter *f, int axis, int sign, int in) {
	f->roll_x0 = f->x; f->roll_z0 = f->z;
	f->roll_x1 = f->x; f->roll_z1 = f->z;
	int to = in ? sign * (EDGE - 60) : sign * (APRON_EDGE + 150);
	if (axis == 0) f->roll_x1 = to; else f->roll_z1 = to;
	f->roll_in = in;
	f->yaw = axis == 0 ? (sign > 0 ? (in ? 3072 : 1024) : (in ? 1024 : 3072)) : (sign > 0 ? (in ? 2048 : 0) : (in ? 0 : 2048));
	f->edge_push = 0;
	go(f, S_ROLL, A_ROLL);
}

static int edge_check(Fighter *f) {
	int ax = f->x < 0 ? -f->x : f->x, az = f->z < 0 ? -f->z : f->z;
	int sx = f->x < 0 ? -1 : 1, sz = f->z < 0 ? -1 : 1;
	int px = (f->keys & K_RIGHT) ? 1 : (f->keys & K_LEFT) ? -1 : 0;
	int pz = (f->keys & K_UP) ? 1 : (f->keys & K_DOWN) ? -1 : 0;
	int axis = -1, sign = 0;
	if (!f->outside) {
		/* at the ropes, pushing out */
		if (ax >= EDGE - 4 && px == sx) { axis = 0; sign = sx; }
		else if (az >= EDGE - 4 && pz == sz) { axis = 1; sign = sz; }
	} else {
		/* at the apron, pushing in */
		if (ax <= APRON_EDGE + 70 && az < APRON_EDGE && px == -sx) { axis = 0; sign = sx; }
		else if (az <= APRON_EDGE + 70 && ax < APRON_EDGE && pz == -sz) { axis = 1; sign = sz; }
	}
	if (axis < 0) { f->edge_push = 0; return 0; }
	if (++f->edge_push < 14) return 0;
	start_roll(f, axis, sign, f->outside);
	return 1;
}

static void roll_step(Fighter *f) {
	const int n = 48;
	int t = f->timer > n ? n : f->timer;
	f->x = f->roll_x0 + (f->roll_x1 - f->roll_x0) * t / n;
	f->z = f->roll_z0 + (f->roll_z1 - f->roll_z0) * t / n;
	/* off the apron in the second half going out; up onto it in the first half coming in */
	if (f->roll_in) f->gy = t < n / 2 ? FLOOR_Y - FLOOR_Y * t * 2 / n : 0;
	else f->gy = t > n / 2 ? FLOOR_Y * (t - n / 2) * 2 / n : 0;
	if (f->anim.done) {
		f->outside = !f->roll_in;
		f->gy = f->outside ? FLOOR_Y : 0;
		go(f, S_IDLE, A_IDLE);
	}
}

/* ---- on the mat: ground moves, holds, hauling him up ------------------------------------------------------------------- */
static void start_ground_hold(Fighter *f, const MoveDef *m) {
	Fighter *o = f->opp;
	int s = isin(o->yaw), c = icos(o->yaw);
	if (m->arc == ARC_GHOLD_SIT) {
		/* sat across him, facing the way he lies */
		f->x = o->x; f->z = o->z;
		f->yaw = o->yaw;
	} else {
		f->x = o->x + (c * 170 >> 12);
		f->z = o->z - (s * 170 >> 12);
		f->yaw = angle_to(f, o);
	}
	f->move_power = m->power ? m->power : 40;
	f->move_name = m->name;
	f->hold_t = 0;
	go(f, S_SUBMIT, m->arc == ARC_GHOLD_SIT ? A_GHOLD_SIT : A_GHOLD);
	o->state = S_SUBMITTED;
	o->mash = 0;
	banner(m->name[0] ? m->name : "HOLD");
	sfx(SFX_GRAB);
}

static void end_ground_hold(Fighter *f, const char *why) {
	Fighter *o = f->opp;
	if (why) sub_banner(why);
	go(f, S_GETUP, -1);
	anim_start(&f->anim, &anims[A_IDLE]);
	f->timer = 10;
	go(o, S_DOWN, -1);
	o->timer = 20;
}

/* CIRCLE on a lying man: alone, the pin; with UP, haul him up; DOWN / a side, his ground move (legs / head) */
static int ground_grab(Fighter *f) {
	Fighter *o = f->opp;
	if (f->keys & K_UP) {
		f->yaw = angle_to(f, o);
		go(f, S_HIT, A_PICKUP);           /* (S_HIT: busy until the animation ends) */
		go(o, S_GETUP, A_GETUP);
		o->picked = 1;
		o->yaw = (f->yaw + 2048) & 4095;
		return 1;
	}
	if (!(f->keys & (K_DOWN | K_LEFT | K_RIGHT))) return 0;
	int legs = (f->keys & K_DOWN) != 0, face_down = o->ai_plan < 0;
	const MoveDef *m = move_of(f, MV_GROUND_HEAD_UP + legs * 2 + face_down);
	if (m->arc == ARC_HOLD || m->arc == ARC_GHOLD_SIT) { start_ground_hold(f, m); return 1; }
	f->yaw = angle_to(f, o);
	f->move_power = m->power ? m->power : 36;
	start_strike(f, SK_GMOVE);
	if (m->name[0]) banner(m->name);
	return 1;
}

static void ground_hold_step(Fighter *f) {
	Fighter *o = f->opp;
	f->hold_t++;
	/* he crawls for the ropes (the hold comes with him) */
	if (!o->outside) {
		int dx = 0, dz = 0;
		if (o->keys & K_LEFT) dx = -3;
		if (o->keys & K_RIGHT) dx = 3;
		if (o->keys & K_UP) dz = 3;
		if (o->keys & K_DOWN) dz = -3;
		if (dx || dz) {
			int ax = o->x + dx, az = o->z + dz;
			if (ax > -EDGE && ax < EDGE && az > -EDGE && az < EDGE) { o->x = ax; o->z = az; f->x += dx; f->z += dz; }
		}
	}
	if ((f->hold_t % 10) == 9) { hurt(o, power(f, f->move_power) / 10); add_heat(f, 1); o->flash = 0; }
	if (o->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK)) o->mash++;
	int out = o->cpu ? rnd(1000) < 16 - o->damage / 80 : o->mash >= 10 + o->damage / 80;
	if (out) { end_ground_hold(f, "ESCAPED"); return; }
	if (at_ropes(o) && f->hold_t > 15) { end_ground_hold(f, "ROPE BREAK"); return; }
	if ((f->hold_t % 10) == 9 && !f->outside && o->damage >= 820 && rnd(100) < (o->damage - 780) / 5 + f->heat / 10) {
		banner("HE GIVES UP!");
		sfx(SFX_BELL);
		end_match(f, "SUBMISSION");
		go(f, S_WIN, A_TAUNT);
		o->state = S_LOSE;
		return;
	}
	if (f->hold_t >= 150) end_ground_hold(f, 0);
}

/* ---- the turnbuckle ------------------------------------------------------------------------------------------------- */
#define PERCH_GY  ROPE_Y(2)               /* standing on the top rope */
#define PERCH_AT  (RING_HALF - 60)        /* by the post */

static void path(Fighter *f, int x1, int z1, int gy1, int n) {
	f->roll_x0 = f->x; f->roll_z0 = f->z; f->gy0 = f->gy;
	f->roll_x1 = x1; f->roll_z1 = z1; f->gy1 = gy1;
	f->tn = n;
}

static void path_step(Fighter *f, int arc) {
	int n = f->tn, t = f->timer > n ? n : f->timer;
	f->x = f->roll_x0 + (f->roll_x1 - f->roll_x0) * t / n;
	f->z = f->roll_z0 + (f->roll_z1 - f->roll_z0) * t / n;
	f->gy = f->gy0 + (f->gy1 - f->gy0) * t / n - arc * 4 * t * (n - t) / (n * n);
}

static void start_climb(Fighter *f) {
	int sx = f->x < 0 ? -1 : 1, sz = f->z < 0 ? -1 : 1;
	f->yaw = iatan2(sx, sz);                         /* (into the corner while climbing) */
	int n = 36 + (f->weight > 240 ? (f->weight - 240) / 6 : 0);
	path(f, sx * PERCH_AT, sz * PERCH_AT, PERCH_GY, n);
	go(f, S_CLIMB, A_CLIMB);
	f->ai_plan = 0;
}

/* off the top: onto him if he's lying, into him if he's standing; anywhere else, a crash */
static void start_dive(Fighter *f) {
	Fighter *o = f->opp;
	int tx = o->x, tz = o->z;
	f->dive_kind = lying(o) ? 0 : 1;
	int d = dist_to(f, o);
	if (o->outside || d > 1400 || !(lying(o) || upright(o))) {
		int yaw = o->outside ? iatan2(-f->x, -f->z) : angle_to(f, o);
		tx = f->x + (isin(yaw) * 900 >> 12);
		tz = f->z + (icos(yaw) * 900 >> 12);
		f->dive_kind = 2;
	}
	f->yaw = iatan2(tx - f->x, tz - f->z);
	path(f, tx, tz, f->dive_kind == 0 ? -40 : 0, 24);
	f->ai_plan = 0;
	go(f, S_DIVE, A_DIVE);
	sfx(SFX_WHOOSH);
}

static void land_dive(Fighter *f) {
	Fighter *o = f->opp;
	int d = dist_to(f, o);
	f->gy = 0;
	if (f->dive_kind == 0 && lying(o) && !o->outside && d < 280) {
		hurt(o, power(f, 80));
		add_heat(f, 16);
		o->timer += 30;
		banner("TOP ROPE SPLASH");
	} else if (f->dive_kind == 1 && upright(o) && !o->outside && d < 320) {
		if (guarding(o, f, 18)) {
			/* caught out of the air */
			hurt(f, 70);
			banner("CAUGHT!");
			add_heat(o, 12);
			go(f, S_DOWN, A_DOWN);
			f->timer = 50; f->ai_plan = 1;
			match.shake = 8; sfx(SFX_SLAM);
			return;
		}
		hurt(o, power(f, 64));
		add_heat(f, 14);
		o->yaw = angle_to(o, f);
		go(o, S_KNOCKDOWN, A_KNOCKDOWN);
		banner("FLYING CROSSBODY");
	} else {
		hurt(f, 45);
		banner("MISSED!");
		go(f, S_DOWN, A_DOWN);
		f->timer = 60; f->ai_plan = -1;
		match.shake = 6; sfx(SFX_SLAM);
		return;
	}
	go(f, S_DOWN, A_DOWN);
	f->timer = 18; f->ai_plan = -1;
	match.shake = 8;
	sfx(SFX_SLAM);
}

static void control(Fighter *f) {
	Fighter *o = f->opp;
	int dir = f->keys & (K_UP | K_DOWN | K_LEFT | K_RIGHT);
	int d = dist_to(f, o);
	if ((f->pressed & K_COUNTER) && !f->guard_cd) { f->guard_cd = 34; go(f, S_GUARD, A_GUARD); return; }
	if (f->pressed & K_TAUNT) { go(f, S_TAUNT, A_TAUNT); return; }
	if ((f->pressed & K_RUN) && !dir && in_corner(f)) { start_climb(f); return; }
	if (f->pressed & K_GRAB) {
		if (lying(o) && d < 360 && same_level(f, o)) {
			if (ground_grab(f)) return;
			if (f->outside) { banner("NO PINS ON THE FLOOR"); }
			else { start_pin(f); return; }
		}
		go(f, S_REACH, A_REACH);
		sfx(SFX_WHOOSH);
		return;
	}
	if (f->pressed & K_STRIKE) {
		if (lying(o) && d < 380 && same_level(f, o)) { f->yaw = angle_to(f, o); start_strike(f, SK_STOMP); }
		else start_strike(f, SK_PUNCH);
		return;
	}
	if (f->pressed & K_KICK) {
		if (lying(o) && d < 520 && same_level(f, o)) { f->yaw = angle_to(f, o); start_strike(f, SK_ELBOW); }
		else start_strike(f, SK_KICK);
		return;
	}
	if ((f->keys & K_RUN) && dir) {
		int dx = 0, dz = 0;
		if (f->keys & K_LEFT) dx = -1;
		if (f->keys & K_RIGHT) dx = 1;
		if (f->keys & K_UP) dz = 1;
		if (f->keys & K_DOWN) dz = -1;
		f->yaw = iatan2(dx, dz);
		if (f->outside) { move_by_input(f, walk_speed(f) * 3 / 2); if (f->state != S_WALK) go(f, S_WALK, A_WALK); return; }
		f->spd = run_speed(f) / 3;
		f->rope_t = 0;
		f->vx = isin(f->yaw) * f->spd >> 12;
		f->vz = icos(f->yaw) * f->spd >> 12;
		go(f, S_RUN, A_RUN);
		return;
	}
	if (dir) {
		if (f->state != S_WALK) go(f, S_WALK, A_WALK);
		move_by_input(f, walk_speed(f));
		if (edge_check(f)) return;
	} else {
		f->edge_push = 0;
		if (f->state != S_IDLE) go(f, S_IDLE, A_IDLE);
	}
	face_opp(f, 160);
}

static void run_step(Fighter *f, int forced) {
	if (f->outside) { f->x += f->vx; f->z += f->vz; return; }    /* (no ropes on the floor: he runs till he hits something) */
	/* into the ropes: they give (he sinks in, slowing), then fling him back a little faster than he came */
	if (f->rope_t) {
		int ax = (f->x > EDGE || f->x < -EDGE);
		if (ax) f->vx = f->vx * 5 / 8; else f->vz = f->vz * 5 / 8;
		f->x += f->vx; f->z += f->vz;
		if (--f->rope_t == 0) {
			int back = -f->rope_v * 17 / 16, top = run_speed(f) * 6 / 5;
			if (back > top) back = top;
			if (back < -top) back = -top;
			if (ax) { f->vx = back; f->x = f->x > 0 ? EDGE : -EDGE; } else { f->vz = back; f->z = f->z > 0 ? EDGE : -EDGE; }
			f->yaw = iatan2(f->vx, f->vz);
			f->spd = run_speed(f);
			if (forced) f->timer = 1000;
		}
		return;
	}
	f->x += f->vx; f->z += f->vz;
	if (f->x > EDGE || f->x < -EDGE) { f->rope_t = 7; f->rope_v = f->vx; f->x = f->x > 0 ? EDGE + 1 : -EDGE - 1; sfx(SFX_ROPE); }
	else if (f->z > EDGE || f->z < -EDGE) { f->rope_t = 7; f->rope_v = f->vz; f->z = f->z > 0 ? EDGE + 1 : -EDGE - 1; sfx(SFX_ROPE); }
}

void fighter_update(Fighter *f) {
	Fighter *o = f->opp;
	if (f->flash) f->flash--;
	if (f->guard_cd) f->guard_cd--;
	/* a full HEAT meter fades if he sits on it for 20 seconds */
	if (f->heat >= 100) { if (++f->heat_full > 600) { f->heat = 80; f->heat_full = 0; } } else f->heat_full = 0;
	f->timer++;
	switch (f->state) {
	case S_IDLE: case S_WALK:
		control(f);
		break;
	case S_RUN:
		if ((!(f->keys & K_RUN) || f->outside) && !f->rope_t) {
			f->mx = f->vx * 3 / 4; f->mz = f->vz * 3 / 4;         /* (a few steps to stop) */
			go(f, S_IDLE, A_IDLE);
			break;
		}
		if (!f->rope_t) {
			/* building speed: quicker for a lighter man */
			int top = run_speed(f), acc = 4 * 240 / (f->weight > 120 ? f->weight : 120);
			f->spd += acc < 1 ? 1 : acc;
			if (f->spd > top) f->spd = top;
			f->vx = isin(f->yaw) * f->spd >> 12;
			f->vz = icos(f->yaw) * f->spd >> 12;
		}
		if (f->pressed & (K_STRIKE | K_KICK)) { start_strike(f, SK_CLOTHES); break; }
		if ((f->pressed & K_GRAB) && upright(o) && same_level(f, o) && dist_to(f, o) < 320 && facing_ok(f, o, 600)) {
			f->vx = f->vz = 0;
			if (guarding(o, f, 16)) {
				go_together(o, f, 0);
				add_heat(o, 12);
				do_move(o, MV_STRONG_A + dir_of(o));
				sub_banner("REVERSAL!");
				break;
			}
			go_together(f, o, 0);
			do_move(f, MV_RUNNING);
			break;
		}
		run_step(f, 0);
		break;
	case S_WHIPPED:
		run_step(f, 1);
		if (f->timer > 1000 + 45) { f->vx = f->vz = 0; go(f, S_IDLE, A_IDLE); }
		break;
	case S_STRIKE: case S_GROUND_ATK: {
		int k = f->strike_kind;
		if (!f->hit_done && f->anim.key == strike_tab[k].key) land_strike(f);
		if (f->anim.done) go(f, S_IDLE, A_IDLE);
		break;
	}
	case S_REACH:
		if (f->anim.key == 1 && f->timer < 30 && same_level(f, o) && dist_to(f, o) < 300 && guarding(o, f, 16)) {
			/* he saw it coming */
			go_together(o, f, 0);
			add_heat(o, 10); add_heat(f, -6);
			do_move(o, MV_WEAK_A + dir_of(o));
			sub_banner("REVERSAL!");
			break;
		}
		if (f->anim.key == 1 && f->timer < 30 && upright(o) && o->state != S_RUN && o->state != S_WHIPPED && same_level(f, o) &&
		    dist_to(f, o) < 300 && facing_ok(f, o, 700) && facing_away(o, f)) {
			/* from behind: no struggle */
			go_together(f, o, 1);
			do_move(f, dir_of(f) ? MV_BACK_B : MV_BACK_A);
			break;
		}
		if (f->anim.key == 1 && f->timer < 30 && (upright(o) && o->state != S_RUN) && same_level(f, o) && dist_to(f, o) < 300 && facing_ok(f, o, 700)) {
			start_tieup(f, o);
			break;
		}
		if (o->state == S_WHIPPED && same_level(f, o) && f->anim.key == 1 && dist_to(f, o) < 320) {
			o->vx = o->vz = 0;
			f->yaw = angle_to(f, o);
			o->yaw = (f->yaw + 2048) & 4095;
			o->x = f->x + (isin(f->yaw) * 150 >> 12);
			o->z = f->z + (icos(f->yaw) * 150 >> 12);
			o->state = S_TIED;
			start_throw(f, T_SLAM);
			break;
		}
		if (f->anim.done) go(f, S_IDLE, A_IDLE);
		break;
	case S_TIEUP:
		/* the struggle: both mash; the last button each pressed is the move he wants */
		if (f->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK | K_TAUNT)) { f->mash++; f->ai_plan = wish_of(f); }
		if (o->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK | K_TAUNT)) { o->mash++; o->ai_plan = wish_of(o); }
		if (f->timer >= 26) resolve_tieup(f);
		break;
	case S_TIED:
		break;                   /* (the one who started the tie-up runs it) */
	case S_THROW:
		throw_step(f);
		break;
	case S_THROWN:
		break;
	case S_HIT:
		if (f->anim.done) { go(f, S_IDLE, A_IDLE); }
		break;
	case S_DIZZY:
		if (f->timer >= 0) go(f, S_IDLE, A_IDLE);
		break;
	case S_KNOCKDOWN:
		if (f->anim.done) {
			go(f, S_DOWN, A_LANDED);
			if (!f->outside) stage_impact(14);
			f->root.pitch = 1024;
			f->ai_plan = 1;
			f->timer = 40 + f->damage / 8;
			match.shake = 3;
			sfx(SFX_SLAM);
		}
		break;
	case S_DOWN:
		/* the timer counts down; mashing gets him up sooner */
		f->timer -= 2;
		if (f->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK)) f->timer -= 4;
		if (f->timer <= 0) {
			go(f, S_GETUP, A_GETUP);
			f->combo = 0;
		}
		break;
	case S_GETUP:
		if (f->anim.done || (f->anim.k == anims[A_IDLE].k && f->timer > 10)) {
			if (f->picked) { f->picked = 0; go(f, S_DIZZY, A_DIZZY); f->timer = -45; }
			else go(f, S_IDLE, A_IDLE);
		}
		break;
	case S_TAUNT:
		if (f->anim.done) { add_heat(f, 25); go(f, S_IDLE, A_IDLE); }
		break;
	case S_PIN:
		if (ref.ready) match.count_timer++;
		if (o->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK)) o->mash++;
		if (match.count_timer >= 40) {
			match.count_timer = 0;
			match.count++;
			sfx(SFX_COUNT);
			if (match.count >= 3) {
				match.over = 1;
				match.winner = f;
				match.method = "PINFALL";
				go(f, S_WIN, A_TAUNT);
				o->state = S_LOSE;
				break;
			}
		}
		{
			/* the kick-out: a human must mash past the bar; the CPU decided at the start */
			int need = 3 + o->damage / 70 + match.count * 3;
			int out = o->cpu ? (match.count >= o->ai_timer && match.count_timer > 10 + rnd(25))
			                 : (o->mash >= need);
			if (out) end_pin(f, 1);
		}
		break;
	case S_ROLL:
		roll_step(f);
		break;
	case S_GUARD:
		if (f->anim.done) go(f, S_IDLE, A_IDLE);
		break;
	case S_SUBMIT:
		ground_hold_step(f);
		break;
	case S_SUBMITTED:
		break;                   /* (the one holding him runs it) */
	case S_CLIMB:
		path_step(f, 0);
		if (f->timer >= f->tn) {
			f->yaw = iatan2(-f->x, -f->z);               /* turned to face the ring */
			go(f, S_PERCH, A_PERCH);
			add_heat(f, 6);
		}
		break;
	case S_PERCH:
		face_opp(f, 60);
		if (f->pressed & (K_STRIKE | K_KICK | K_GRAB)) { start_dive(f); break; }
		if ((f->pressed & K_RUN) || f->timer > 360) {
			/* back down */
			f->gy = 0;
			f->x = f->x > 0 ? EDGE - 40 : -(EDGE - 40);
			f->z = f->z > 0 ? EDGE - 40 : -(EDGE - 40);
			go(f, S_IDLE, A_IDLE);
		}
		break;
	case S_DIVE:
		path_step(f, 260);
		if (f->timer >= f->tn) land_dive(f);
		break;
	case S_PINNED: case S_WIN: case S_LOSE:
		break;
	}
	anim_step(&f->anim);
	if (f->state != S_THROWN && f->state != S_ROLL && f->state != S_CLIMB && f->state != S_DIVE) apply_fwd(f);
	/* momentum: slides and staggers, worn off by the mat */
	switch (f->state) {
	case S_IDLE: case S_WALK: case S_HIT: case S_KNOCKDOWN: case S_DOWN: case S_STRIKE: case S_GUARD: case S_DIZZY: case S_GETUP:
		if (f->mx || f->mz) {
			f->x += f->mx; f->z += f->mz;
			f->mx = f->mx * 13 / 16; f->mz = f->mz * 13 / 16;
			if (f->mx > -2 && f->mx < 2) f->mx = 0;
			if (f->mz > -2 && f->mz < 2) f->mz = 0;
		}
		break;
	default:
		f->mx = f->mz = 0;
	}
}

/* a body's radius, by his weight (a 240 lb man: 85) */
static int body_r(Fighter *f) { int r = 85 + (f->weight - 240) / 12; return r < 66 ? 66 : r > 104 ? 104 : r; }
#define WALL_R  60        /* (against the arena's solids: his trunk, not his reach) */

/* he hits something solid on the floor at speed: a crash */
static void crash(Fighter *f, const Contact *c, int speed) {
	static const char *const what[] = { 0, "INTO THE BARRICADE!", "INTO THE APRON!", "INTO THE RING POST!", "INTO THE STEEL STEPS!", "INTO THE TABLE!" };
	int hard = c->kind == HIT_POST || c->kind == HIT_STEPS;
	hurt(f, power(f->opp, (hard ? 46 : 32) + speed));
	add_heat(f->opp, hard ? 12 : 8);
	f->yaw = iatan2(-c->nx, -c->nz);                /* (facing what he hit: he falls back off it) */
	f->vx = f->vz = f->mx = f->mz = 0;
	go(f, S_KNOCKDOWN, A_KNOCKDOWN);
	banner(what[c->kind]);
	match.shake = hard ? 10 : 7;
	sfx(SFX_SLAM);
}

/* the floor: pushes him out of whatever he walked into, and takes away the part of his speed going into it (so he
 * slides along it); thrown into it hard, he crashes */
static void floor_collide(Fighter *f) {
	Contact c;
	if (!collide_body(&f->x, &f->z, f->gy, WALL_R, 690, &c)) return;
	int into = -((f->vx + f->mx) * c.nx + (f->vz + f->mz) * c.nz) >> 12;     /* (his speed into it) */
	if (into <= 0) return;
	if (f->state == S_WHIPPED && into >= 16) { crash(f, &c, into); return; }
	int v1 = -(f->vx * c.nx + f->vz * c.nz) >> 12, m1 = -(f->mx * c.nx + f->mz * c.nz) >> 12;
	if (v1 > 0) { f->vx += c.nx * v1 >> 12; f->vz += c.nz * v1 >> 12; }
	if (m1 > 0) { f->mx += c.nx * m1 >> 12; f->mz += c.nz * m1 >> 12; }
	if (f->state == S_WHIPPED) { f->vx = f->vz = 0; go(f, S_IDLE, A_IDLE); }
}

/* keeps them apart: inside the ropes, out of the arena's solids, and out of each other */
void fighters_separate(Fighter *a, Fighter *b) {
	for (int i = 0; i < 2; i++) {
		Fighter *f = i ? b : a;
		if (f->state == S_THROWN || f->state == S_ROLL || f->state == S_CLIMB || f->state == S_PERCH || f->state == S_DIVE) continue;
		if (!f->outside) {
			int e = f->rope_t ? EDGE + 110 : EDGE;
			if (f->x > e) f->x = e;
			if (f->x < -e) f->x = -e;
			if (f->z > e) f->z = e;
			if (f->z < -e) f->z = -e;
		} else {
			floor_collide(f);
		}
	}
	if (!upright(a) || !upright(b) || !same_level(a, b)) return;
	int dx = b->x - a->x, dz = b->z - a->z, gap = body_r(a) + body_r(b);
	if (dx >= gap || dx <= -gap || dz >= gap || dz <= -gap) return;
	int d = isqrt32(dx * dx + dz * dz);
	if (d >= gap) return;
	if (d == 0) { dx = 1; d = 1; }
	/* the overlap, shared by weight: the lighter man gives more ground */
	int over = gap - d + 1, wa = a->weight + 100, wb = b->weight + 100;
	int pa = over * wb / (wa + wb), pb = over - pa;
	a->x -= dx * pa / d; a->z -= dz * pa / d;
	b->x += dx * pb / d; b->z += dz * pb / d;
}

void fighter_pose_root(Fighter *f) {
	if (f->state == S_THROWN) return;               /* (throw_step placed him) */
	f->root.pos.vx = f->x;
	f->root.pos.vz = f->z;
	f->root.pos.vy = -f->model->stand_h + f->anim.drop + f->gy;
	f->root.yaw = f->yaw;
	f->root.pitch = (f->ai_plan < 0 && f->anim.pitch) ? -f->anim.pitch : f->anim.pitch;
	f->root.roll = 0;
	/* standing, he keeps his eyes on the other man (the head turns, the chest a little) */
	{
		int want = 0;
		if ((f->state == S_IDLE || f->state == S_WALK || f->state == S_GUARD || f->state == S_DIZZY) && f->opp) {
			want = angle_diff(iatan2(f->opp->x - f->x, f->opp->z - f->z), f->yaw);
			if (want > 640) want = 640;
			if (want < -640) want = -640;
		}
		f->look += (want - f->look) / 5;
		f->anim.cur.rot[B_HEAD].vy += f->look;
		f->anim.cur.rot[B_CHEST].vy += f->look / 4;
	}
	if (f->state == S_PINNED || f->state == S_SUBMITTED || (f->state == S_LOSE && f->opp->state == S_WIN && match.method && match.method[0] == 'S')) {
		f->root.pos.vy = -56 + f->gy;
		f->root.pitch = f->ai_plan < 0 ? -1024 : 1024;
	}
}

/* ---- the CPU -------------------------------------------------------------------------------------------------------- */
#define PLAN_TOP 30                         /* (ai_plan: heading for the turnbuckle) */
static void press(Fighter *f, uint16_t k) { f->pressed |= k; f->keys |= k; }

static void walk_toward(Fighter *f, int tx, int tz) {
	int dx = tx - f->x, dz = tz - f->z;
	int ax = dx < 0 ? -dx : dx, az = dz < 0 ? -dz : dz;
	if (ax > 40 && ax * 2 > az) f->keys |= dx > 0 ? K_RIGHT : K_LEFT;
	if (az > 40 && az * 2 > ax) f->keys |= dz > 0 ? K_UP : K_DOWN;
}

/* walks to the nearest side of the ring and pushes through: in from the floor, or out under the ropes */
static void cpu_to_ring(Fighter *f, int in) {
	Fighter *o = f->opp;
	int bx = in ? f->x : o->x, bz = in ? f->z : o->z;
	int ax = bx < 0 ? -bx : bx, az = bz < 0 ? -bz : bz;
	int axis = ax >= az ? 0 : 1, sign = (axis == 0 ? bx : bz) < 0 ? -1 : 1;
	int tx, tz;
	int lim = APRON_EDGE - 250;
	int edge = in ? APRON_EDGE + 60 : EDGE;
	if (axis == 0) { tx = sign * edge; tz = f->z > lim ? lim : f->z < -lim ? -lim : f->z; }
	else { tz = sign * edge; tx = f->x > lim ? lim : f->x < -lim ? -lim : f->x; }
	int dx = tx - f->x, dz = tz - f->z;
	if ((dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz) > 60) { walk_toward(f, tx, tz); return; }
	/* there: push through */
	int k = axis == 0 ? ((sign > 0) != in ? K_RIGHT : K_LEFT) : ((sign > 0) != in ? K_UP : K_DOWN);
	f->keys |= k;
}

void cpu_think(Fighter *f) {
	Fighter *o = f->opp;
	f->keys = 0; f->pressed = 0;
	if (f->ai_timer > 0 && f->state != S_PINNED) f->ai_timer--;
	switch (f->state) {
	case S_DOWN:
		if (rnd(5) == 0) press(f, K_STRIKE);
		return;
	case S_SUBMITTED: {
		/* crawl for the nearest rope */
		int ax = f->x < 0 ? -f->x : f->x, az = f->z < 0 ? -f->z : f->z;
		if (ax > az) f->keys |= f->x > 0 ? K_RIGHT : K_LEFT;
		else f->keys |= f->z > 0 ? K_UP : K_DOWN;
		return;
	}
	case S_PERCH:
		if (f->timer > 12 && (lying(o) || upright(o)) && !o->outside && dist_to(f, o) < 1300 && rnd(6) == 0) press(f, K_STRIKE);
		else if (f->timer > 120 || o->outside) press(f, K_RUN);
		return;
	case S_PINNED:
		return;                                     /* (decided at the pin's start) */
	case S_TIEUP: case S_TIED:
		if (rnd(4) == 0) {
			static const uint16_t picks[] = { K_GRAB, K_GRAB, K_STRIKE, K_STRIKE, K_RUN, K_GRAB, K_STRIKE };
			static const uint16_t dirs[] = { 0, K_UP, K_LEFT, K_DOWN };
			uint16_t k = picks[rnd(7)];
			if (f->heat >= 100 && rnd(3)) k = K_TAUNT;
			f->keys |= dirs[rnd(4)];
			press(f, k);
		}
		return;
	case S_IDLE: case S_WALK:
		/* see it coming: block / reverse */
		if (!f->guard_cd && same_level(f, o) && dist_to(f, o) < 380 &&
		    ((o->state == S_STRIKE && !o->hit_done && o->timer == 1) || (o->state == S_REACH && o->timer == 1) ||
		     (o->state == S_RUN && dist_to(f, o) < 300 && rnd(3) == 0))) {
			if (rnd(100) < 22) { press(f, K_COUNTER); return; }
		}
		break;
	case S_RUN:
		f->keys |= K_RUN;
		if (dist_to(f, o) < 300 && upright(o) && facing_ok(f, o, 500)) press(f, K_STRIKE);
		if (rnd(40) == 0) f->keys = 0;
		return;
	default:
		return;
	}
	if (f->outside != o->outside && o->state != S_ROLL) {
		if (f->outside) {
			/* back in before the count runs out (or chase him back in) */
			if (match.out_count < 3 && rnd(3) == 0 && !o->outside) return;
			cpu_to_ring(f, 1);
		} else if (match.out_count < 4 && f->ai_plan != 2 && rnd(90) == 0) {
			f->ai_plan = 2;                              /* (decides to follow him out) */
		} else if (f->ai_plan == 2) {
			cpu_to_ring(f, 0);
		} else if (rnd(8) == 0) press(f, K_TAUNT);
		return;
	}
	if (f->ai_plan == 2) f->ai_plan = 0;
	int d = dist_to(f, o);
	if (o->state == S_WHIPPED) {
		if (d < 340 && facing_ok(f, o, 600) && f->ai_timer == 0) { press(f, rnd(2) ? K_STRIKE : K_GRAB); f->ai_timer = 20; }
		return;
	}
	if (lying(o)) {
		if (f->ai_plan == PLAN_TOP) {
			/* going up top: to the nearest corner, then climb */
			if (o->timer < 30 || o->outside) { f->ai_plan = 0; return; }
			int cx = f->x < 0 ? -(EDGE - 120) : EDGE - 120, cz = f->z < 0 ? -(EDGE - 120) : EDGE - 120;
			if (in_corner(f)) { press(f, K_RUN); f->ai_plan = 0; return; }
			walk_toward(f, cx, cz);
			return;
		}
		if (f->ai_timer) return;
		if (!f->outside && o->timer > 70 && in_corner(o) == 0 && rnd(100) < 20 &&
		    ((f->x < 0 ? -f->x : f->x) > EDGE - 700) && ((f->z < 0 ? -f->z : f->z) > EDGE - 700)) {
			f->ai_plan = PLAN_TOP;
			return;
		}
		if (d > 300) { walk_toward(f, o->x + 200, o->z); return; }
		int r = rnd(100);
		static const uint16_t gdirs[] = { K_DOWN, K_LEFT, K_RIGHT };
		if (o->damage > 380 && r < 40) press(f, K_GRAB);
		else if (r < 56) { f->keys |= gdirs[rnd(3)]; press(f, K_GRAB); }
		else if (r < 62 && o->damage < 700) { f->keys |= K_UP; press(f, K_GRAB); }
		else if (r < 80) press(f, K_STRIKE);
		else if (r < 88) press(f, K_KICK);
		else if (r < 94 && f->heat < 100) press(f, K_TAUNT);
		f->ai_timer = 12 + rnd(20);
		return;
	}
	if (f->ai_plan == PLAN_TOP) f->ai_plan = 0;
	if (o->state == S_PERCH || o->state == S_CLIMB) {
		/* knock him off the top */
		if (d > 260) { walk_toward(f, o->x, o->z); return; }
		if (!f->ai_timer) { press(f, K_STRIKE); f->ai_timer = 10; }
		return;
	}
	if (o->state == S_DIZZY && d < 300 && !f->ai_timer) {
		press(f, K_GRAB);
		f->ai_timer = 20;
		return;
	}
	if (!upright(o)) return;
	if (d > 280) {
		walk_toward(f, o->x, o->z);
		if (d > 900 && rnd(60) == 0) { f->keys |= K_RUN; }
		return;
	}
	if (f->ai_timer) return;
	int r = rnd(100);
	if (r < 30) press(f, K_STRIKE);
	else if (r < 48) press(f, K_KICK);
	else if (r < 82) press(f, K_GRAB);
	else if (r < 92) { f->keys |= rnd(2) ? K_LEFT : K_RIGHT; }
	f->ai_timer = 18 + rnd(26);
}

/* ---- the rules: the count-out ---------------------------------------------------------------------------------------- */
void match_rules(Fighter *a, Fighter *b) {
	if (match.over) return;
	if (!a->outside && !b->outside && a->state != S_ROLL && b->state != S_ROLL) { match.out_count = 0; match.out_timer = 0; return; }
	if (a->state == S_PIN || b->state == S_PIN) return;
	if (++match.out_timer < 30) return;
	match.out_timer = 0;
	match.out_count++;
	sfx(SFX_COUNT);
	if (match.out_count < 10) return;
	match.over = 1;
	int ao = a->outside, bo = b->outside;
	if (ao && bo) { match.winner = 0; match.method = "DOUBLE COUNT-OUT"; return; }
	match.winner = ao ? b : a;
	match.method = "COUNT-OUT";
	go(match.winner, S_WIN, A_TAUNT);
}

/* ---- the referee ------------------------------------------------------------------------------------------------------ */
void referee_update(Fighter *a, Fighter *b) {
	Fighter *pinner = a->state == S_PIN ? a : b->state == S_PIN ? b : 0;
	Fighter *out = a->outside ? a : b->outside ? b : 0;
	int tx, tz, mode;
	if (pinner) {
		/* across the pinned man from the pinner */
		Fighter *p = pinner->opp;
		int dx = p->x - pinner->x, dz = p->z - pinner->z, d = isqrt32(dx * dx + dz * dz);
		if (!d) d = 1;
		tx = p->x + dx * 210 / d; tz = p->z + dz * 210 / d;
		mode = 1;
	} else if (out && !match.over) {
		/* at the ropes nearest the one outside */
		tx = out->x; tz = out->z;
		mode = 2;
	} else {
		/* off to the far side of the action */
		tx = (a->x + b->x) / 2 + 380; tz = (a->z + b->z) / 2 + 480;
		mode = 0;
	}
	const int lim = EDGE - 60;
	if (tx > lim) tx = lim;
	if (tx < -lim) tx = -lim;
	if (tz > lim) tz = lim;
	if (tz < -lim) tz = -lim;
	int dx = tx - ref.x, dz = tz - ref.z, d = isqrt32(dx * dx + dz * dz);
	int speed = mode == 1 ? 46 : 22;
	int moving = d > 40;
	if (mode != 1 || !ref.ready) {
		if (moving) {
			int step = d < speed ? d : speed;
			ref.x += dx * step / d; ref.z += dz * step / d;
			ref.yaw = iatan2(dx, dz);
		}
	}
	if (mode == 1) {
		if (!ref.ready && !moving) {
			ref.ready = 1;
			ref.yaw = iatan2(pinner->opp->x - ref.x, pinner->opp->z - ref.z);
		}
		if (ref.ready && match.count_timer == 1) anim_start(&ref.anim, &anims[A_REFSLAP]);
	} else {
		ref.ready = 0;
		if (mode == 2) {
			if (!moving) {
				ref.yaw = iatan2(out->x - ref.x, out->z - ref.z);
				if (ref.mode != 2 || ref.anim.k != anims[A_REFOUT].k) anim_start(&ref.anim, &anims[A_REFOUT]);
			} else if (ref.anim.k != anims[A_WALK].k) anim_start(&ref.anim, &anims[A_WALK]);
		} else {
			int want = moving ? A_WALK : A_IDLE;
			if (ref.anim.k != anims[want].k) anim_start(&ref.anim, &anims[want]);
			if (!moving) ref.yaw = iatan2((a->x + b->x) / 2 - ref.x, (a->z + b->z) / 2 - ref.z);
		}
	}
	/* the wrestlers shove him out of the way */
	if (mode != 1 || !ref.ready)
		for (int i = 0; i < 2; i++) {
			Fighter *f = i ? b : a;
			if (f->outside || f->state == S_CLIMB || f->state == S_PERCH || f->state == S_DIVE) continue;
			int ddx = ref.x - f->x, ddz = ref.z - f->z, dd = isqrt32(ddx * ddx + ddz * ddz);
			if (dd >= 170) continue;
			if (!dd) { ddx = 1; dd = 1; }
			ref.x += ddx * (170 - dd) / dd; ref.z += ddz * (170 - dd) / dd;
		}
	ref.mode = mode;
	anim_step(&ref.anim);
	ref.root.pos.vx = ref.x;
	ref.root.pos.vz = ref.z;
	ref.root.pos.vy = -ref.model->stand_h + ref.anim.drop;
	ref.root.yaw = ref.yaw;
	ref.root.pitch = ref.root.roll = 0;
}
