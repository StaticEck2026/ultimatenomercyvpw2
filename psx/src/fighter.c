/* fighter.c: the match rules -- moving, strikes, the tie-up, throws, ground attacks, pins -- and the CPU wrestler. */
#include <stdint.h>
#include <string.h>
#include <psxgte.h>
#include "fighter.h"
#include "mathx.h"
#include "sound.h"

MatchState match;

#define WALK_SPEED   15
#define RUN_SPEED    40
#define BODY_GAP     170
#define EDGE         (RING_HALF - 90)

static int dist_to(Fighter *f, Fighter *o) {
	int dx = o->x - f->x, dz = o->z - f->z;
	return isqrt32(dx * dx + dz * dz);
}

static int angle_to(Fighter *f, Fighter *o) {
	return iatan2(o->x - f->x, o->z - f->z);    /* yaw convention: forward = (sin, cos) */
}

static int facing_ok(Fighter *f, Fighter *o, int tol) {
	int d = angle_diff(angle_to(f, o), f->yaw);
	return d > -tol && d < tol;
}

static int upright(Fighter *f) {
	switch (f->state) {
	case S_IDLE: case S_WALK: case S_RUN: case S_STRIKE: case S_REACH: case S_HIT: case S_TAUNT: case S_WHIPPED: case S_DIZZY:
		return 1;
	}
	return 0;
}

static int lying(Fighter *f) { return f->state == S_DOWN; }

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

void fighter_init(Fighter *f, int id, Model *m, const char *name, int x, int cpu) {
	memset(f, 0, sizeof *f);
	f->id = id; f->model = m; f->name = name; f->cpu = cpu;
	f->x = x; f->z = 0;
	f->yaw = x < 0 ? 1024 : 3072;
	f->anim.cur = poses[P_STAND];
	go(f, S_IDLE, A_IDLE);
}

/* ---- strikes -------------------------------------------------------------------------------------------------------- */
enum { SK_PUNCH, SK_KICK, SK_CLOTHES, SK_STOMP, SK_ELBOW, SK_HEADBUTT };
static const struct { int16_t range, dmg, heat, key, knock; } strike_tab[] = {
	[SK_PUNCH]    = { 250, 22, 6, 1, 0 },
	[SK_KICK]     = { 300, 34, 8, 1, 0 },
	[SK_CLOTHES]  = { 280, 60, 12, 1, 1 },
	[SK_STOMP]    = { 330, 24, 5, 1, 0 },
	[SK_ELBOW]    = { 460, 60, 14, 2, 0 },
	[SK_HEADBUTT] = { 300, 40, 9, 1, 0 },
};

static void start_strike(Fighter *f, int kind) {
	static const uint8_t an[] = { A_PUNCH, A_KICK, A_CLOTHES, A_STOMP, A_ELBOWDROP, A_HEADBUTT };
	f->strike_kind = kind;
	f->hit_done = 0;
	go(f, (kind == SK_STOMP || kind == SK_ELBOW) ? S_GROUND_ATK : S_STRIKE, an[kind]);
	sfx(SFX_WHOOSH);
}

static void land_strike(Fighter *f) {
	Fighter *o = f->opp;
	int k = f->strike_kind;
	int ground = k == SK_STOMP || k == SK_ELBOW;
	if (ground) {
		if (!lying(o)) return;
		/* anywhere along his body */
		if (dist_to(f, o) > strike_tab[k].range) return;
	} else {
		if (!upright(o)) return;
		if (dist_to(f, o) > strike_tab[k].range || !facing_ok(f, o, 600)) return;
	}
	f->hit_done = 1;
	hurt(o, strike_tab[k].dmg);
	add_heat(f, strike_tab[k].heat);
	match.shake = ground ? 4 : 2;
	sfx(k == SK_PUNCH ? SFX_PUNCH : SFX_SLAM);
	if (ground) {
		o->timer = o->timer < 24 ? 24 : o->timer;
		return;
	}
	o->combo++;
	o->yaw = (angle_to(o, f)) & 4095;
	if (strike_tab[k].knock || o->state == S_WHIPPED || o->state == S_RUN || o->combo >= 4 ||
	    (k == SK_KICK && o->damage > 400 && rnd(3) == 0)) {
		o->combo = 0;
		go(o, S_KNOCKDOWN, A_KNOCKDOWN);
		if (k == SK_CLOTHES) banner("CLOTHESLINE");
	} else if (k == SK_HEADBUTT) {
		go(o, S_DIZZY, A_DIZZY);
		o->timer = -50;
	} else {
		go(o, S_HIT, A_HIT);
	}
}

/* ---- the tie-up and throws ------------------------------------------------------------------------------------------ */
enum { W_NONE, W_SLAM, W_SUPLEX, W_DDT, W_HEADBUTT, W_WHIP, W_FINISH };

static int wish_of(Fighter *f) {
	/* the move this wrestler asked for (his last button) */
	if (f->pressed & K_TAUNT) return W_FINISH;
	if (f->pressed & K_RUN) return W_WHIP;
	if (f->pressed & K_STRIKE) return W_HEADBUTT;
	if (f->pressed & K_KICK) return W_DDT;
	if (f->pressed & K_GRAB) return (f->keys & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) ? W_SUPLEX : W_SLAM;
	return W_NONE;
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
	sfx(SFX_GRAB);
}

static void start_throw(Fighter *a, int t) {
	Fighter *d = a->opp;
	a->throw_ = &throws[t];
	a->throw_key = -1;
	a->throw_t = 0;
	a->state = S_THROW; a->timer = 0;
	d->state = S_THROWN; d->timer = 0;
	banner(throws[t].name);
}

static void throw_root(Fighter *a, int key, int t, int n, int *dx, int *dy, int *dz, int *dyaw) {
	const PairKey *pk = &a->throw_->k[key];
	const PairKey *pp = key > 0 ? &a->throw_->k[key - 1] : pk;
	*dx = pp->dx + (pk->dx - pp->dx) * t / n;
	*dy = pp->dy + (pk->dy - pp->dy) * t / n;
	*dz = pp->dz + (pk->dz - pp->dz) * t / n;
	int ya = pp->dyaw, yb = pk->dyaw;
	*dyaw = ya + angle_diff(yb, ya) * t / n;
}

static void throw_step(Fighter *a) {
	Fighter *d = a->opp;
	const Throw *th = a->throw_;
	if (a->throw_key < 0 || a->throw_t >= th->k[a->throw_key].att.frames) {
		if (a->throw_key >= 0 && a->throw_key == th->hit_key) {
			hurt(d, th->damage);
			add_heat(a, th->heat);
			match.shake = 8;
			sfx(SFX_SLAM);
			if (th == &throws[T_DRIVER]) a->heat = 0;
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
			int p = last->def.pitch & 4095;
			go(d, S_DOWN, -1);
			d->anim.pitch = 1024; d->anim.drop = 296;
			d->root.pitch = p;
			d->timer = 60 + d->damage / 6;
			d->flash = 0;
			anim_start(&d->anim, &anims[A_DOWN]);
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
	d->root.pos.vy = dy;
	d->root.yaw = (a->yaw + dyaw) & 4095;
	d->root.pitch = d->anim.pitch;
	d->root.roll = 0;
}

static void resolve_tieup(Fighter *f) {
	Fighter *o = f->opp;
	int gf = f->mash * 4 + f->heat / 5 + rnd(24) - f->damage / 40 + 6;
	int go_ = o->mash * 4 + o->heat / 5 + rnd(24) - o->damage / 40;
	Fighter *w = gf >= go_ ? f : o, *l = w->opp;
	int wish = w->ai_plan;
	if (wish == W_FINISH && w->heat < 100) wish = W_SLAM;
	if (wish == W_NONE) wish = W_SLAM;
	/* the winner is the attacker from here */
	w->yaw = angle_to(w, l);
	switch (wish) {
	case W_SUPLEX: start_throw(w, T_SUPLEX); break;
	case W_DDT: start_throw(w, T_DDT); break;
	case W_FINISH: start_throw(w, T_DRIVER); break;
	case W_HEADBUTT:
		go(l, S_IDLE, A_IDLE);
		start_strike(w, SK_HEADBUTT);
		break;
	case W_WHIP: {
		go(w, S_IDLE, A_IDLE);
		l->yaw = w->yaw;
		l->vx = isin(w->yaw) * RUN_SPEED >> 12;
		l->vz = icos(w->yaw) * RUN_SPEED >> 12;
		go(l, S_WHIPPED, A_RUN);
		l->timer = 0;
		banner("IRISH WHIP");
		break;
	}
	default: start_throw(w, T_SLAM); break;
	}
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

static void control(Fighter *f) {
	Fighter *o = f->opp;
	int dir = f->keys & (K_UP | K_DOWN | K_LEFT | K_RIGHT);
	int d = dist_to(f, o);
	if (f->pressed & K_TAUNT) { go(f, S_TAUNT, A_TAUNT); return; }
	if (f->pressed & K_GRAB) {
		if (lying(o) && d < 360) { start_pin(f); return; }
		go(f, S_REACH, A_REACH);
		sfx(SFX_WHOOSH);
		return;
	}
	if (f->pressed & K_STRIKE) {
		if (lying(o) && d < 380) { f->yaw = angle_to(f, o); start_strike(f, SK_STOMP); }
		else start_strike(f, SK_PUNCH);
		return;
	}
	if (f->pressed & K_KICK) {
		if (lying(o) && d < 520) { f->yaw = angle_to(f, o); start_strike(f, SK_ELBOW); }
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
		f->vx = isin(f->yaw) * RUN_SPEED >> 12;
		f->vz = icos(f->yaw) * RUN_SPEED >> 12;
		go(f, S_RUN, A_RUN);
		return;
	}
	if (dir) {
		if (f->state != S_WALK) go(f, S_WALK, A_WALK);
		move_by_input(f, WALK_SPEED);
	} else if (f->state != S_IDLE) {
		go(f, S_IDLE, A_IDLE);
	}
	face_opp(f, 160);
}

static void run_step(Fighter *f, int forced) {
	f->x += f->vx; f->z += f->vz;
	int bounced = 0;
	if (f->x > EDGE || f->x < -EDGE) { f->vx = -f->vx; f->x = f->x > 0 ? EDGE : -EDGE; bounced = 1; }
	if (f->z > EDGE || f->z < -EDGE) { f->vz = -f->vz; f->z = f->z > 0 ? EDGE : -EDGE; bounced = 1; }
	if (bounced) { f->yaw = iatan2(f->vx, f->vz); sfx(SFX_ROPE); if (forced) f->timer = 1000; }
}

void fighter_update(Fighter *f) {
	Fighter *o = f->opp;
	if (f->flash) f->flash--;
	f->timer++;
	switch (f->state) {
	case S_IDLE: case S_WALK:
		control(f);
		break;
	case S_RUN:
		if (!(f->keys & K_RUN)) { go(f, S_IDLE, A_IDLE); break; }
		if (f->pressed & (K_STRIKE | K_KICK)) { start_strike(f, SK_CLOTHES); break; }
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
		if (f->anim.key == 1 && f->timer < 30 && (upright(o) && o->state != S_RUN) && dist_to(f, o) < 300 && facing_ok(f, o, 700)) {
			start_tieup(f, o);
			break;
		}
		if (o->state == S_WHIPPED && f->anim.key == 1 && dist_to(f, o) < 320) {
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
			go(f, S_DOWN, A_DOWN);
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
		if (f->anim.done || (f->anim.k == anims[A_IDLE].k && f->timer > 10)) go(f, S_IDLE, A_IDLE);
		break;
	case S_TAUNT:
		if (f->anim.done) { add_heat(f, 25); go(f, S_IDLE, A_IDLE); }
		break;
	case S_PIN:
		match.count_timer++;
		if (o->pressed & (K_STRIKE | K_GRAB | K_RUN | K_KICK)) o->mash++;
		if (match.count_timer >= 40) {
			match.count_timer = 0;
			match.count++;
			sfx(SFX_COUNT);
			if (match.count >= 3) {
				match.over = 1;
				match.winner = f;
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
	case S_PINNED: case S_WIN: case S_LOSE:
		break;
	}
	anim_step(&f->anim);
	if (f->state != S_THROWN) apply_fwd(f);
}

/* keeps them apart, inside the ropes */
void fighters_separate(Fighter *a, Fighter *b) {
	for (int i = 0; i < 2; i++) {
		Fighter *f = i ? b : a;
		if (f->state == S_THROWN) continue;
		if (f->x > EDGE) f->x = EDGE;
		if (f->x < -EDGE) f->x = -EDGE;
		if (f->z > EDGE) f->z = EDGE;
		if (f->z < -EDGE) f->z = -EDGE;
	}
	if (!upright(a) || !upright(b)) return;
	int dx = b->x - a->x, dz = b->z - a->z;
	int d = isqrt32(dx * dx + dz * dz);
	if (d >= BODY_GAP) return;
	if (d == 0) { dx = 1; d = 1; }
	int push = (BODY_GAP - d) / 2 + 1;
	a->x -= dx * push / d; a->z -= dz * push / d;
	b->x += dx * push / d; b->z += dz * push / d;
}

void fighter_pose_root(Fighter *f) {
	if (f->state == S_THROWN) return;               /* (throw_step placed him) */
	f->root.pos.vx = f->x;
	f->root.pos.vz = f->z;
	f->root.pos.vy = -f->model->stand_h + f->anim.drop;
	f->root.yaw = f->yaw;
	f->root.pitch = (f->ai_plan < 0 && f->anim.pitch) ? -f->anim.pitch : f->anim.pitch;
	f->root.roll = 0;
	if (f->state == S_PINNED) {
		f->root.pos.vy = -56;
		f->root.pitch = f->ai_plan < 0 ? -1024 : 1024;
	}
}

/* ---- the CPU -------------------------------------------------------------------------------------------------------- */
static void press(Fighter *f, uint16_t k) { f->pressed |= k; f->keys |= k; }

static void walk_toward(Fighter *f, int tx, int tz) {
	int dx = tx - f->x, dz = tz - f->z;
	int ax = dx < 0 ? -dx : dx, az = dz < 0 ? -dz : dz;
	if (ax > 40 && ax * 2 > az) f->keys |= dx > 0 ? K_RIGHT : K_LEFT;
	if (az > 40 && az * 2 > ax) f->keys |= dz > 0 ? K_UP : K_DOWN;
}

void cpu_think(Fighter *f) {
	Fighter *o = f->opp;
	f->keys = 0; f->pressed = 0;
	if (f->ai_timer > 0 && f->state != S_PINNED) f->ai_timer--;
	switch (f->state) {
	case S_DOWN:
		if (rnd(5) == 0) press(f, K_STRIKE);
		return;
	case S_PINNED:
		return;                                     /* (decided at the pin's start) */
	case S_TIEUP: case S_TIED:
		if (rnd(4) == 0) {
			static const uint16_t picks[] = { K_GRAB, K_GRAB, K_KICK, K_STRIKE, K_RUN, K_GRAB };
			uint16_t k = picks[rnd(6)];
			if (f->heat >= 100 && rnd(2)) k = K_TAUNT;
			press(f, k);
			if (k == K_GRAB && rnd(2)) f->keys |= K_UP;
		}
		return;
	case S_IDLE: case S_WALK:
		break;
	case S_RUN:
		f->keys |= K_RUN;
		if (dist_to(f, o) < 300 && upright(o) && facing_ok(f, o, 500)) press(f, K_STRIKE);
		if (rnd(40) == 0) f->keys = 0;
		return;
	default:
		return;
	}
	int d = dist_to(f, o);
	if (o->state == S_WHIPPED) {
		if (d < 340 && facing_ok(f, o, 600) && f->ai_timer == 0) { press(f, rnd(2) ? K_STRIKE : K_GRAB); f->ai_timer = 20; }
		return;
	}
	if (lying(o)) {
		if (f->ai_timer) return;
		if (d > 300) { walk_toward(f, o->x + 200, o->z); return; }
		int r = rnd(100);
		if (o->damage > 380 && r < 45) press(f, K_GRAB);
		else if (r < 70) press(f, K_STRIKE);
		else if (r < 82) press(f, K_KICK);
		else if (r < 90 && f->heat < 100) press(f, K_TAUNT);
		f->ai_timer = 12 + rnd(20);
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
