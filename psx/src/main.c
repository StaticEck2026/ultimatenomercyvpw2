/* main.c: Ultimate No Mercy PS1 -- the screens (title, wrestler select, the match, the result) and the frame loop.
 *
 * The match: one fall, pinfall only. Controls (either pad):
 *   d-pad move   SQUARE strike / stomp a downed man   TRIANGLE kick / elbow drop   CIRCLE grapple / pin   CROSS (held) run
 *   L1 / R1 taunt (fills HEAT; with HEAT full, L1 / R1 in a tie-up is the finisher)
 *   In a tie-up: mash; the last button you pressed is your move (CIRCLE slam, CIRCLE + direction suplex, TRIANGLE DDT,
 *   SQUARE headbutt, CROSS Irish whip). Down or pinned: mash to get up / kick out. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <psxgpu.h>
#include <psxgte.h>
#include <psxpad.h>
#include <psxapi.h>
#include <inline_c.h>
#include "model.h"
#include "anim.h"
#include "fighter.h"
#include "stage.h"
#include "collide.h"
#include "roster.h"
#include "sound.h"
#include "mathx.h"
#include "builtin.h"

#define SCREEN_W 320
#define SCREEN_H 240
#define OT_LEN   1024
#define PRI_LEN  (160 * 1024)

typedef struct {
	DISPENV disp;
	DRAWENV draw;
	uint32_t ot[OT_LEN];
	char pri[PRI_LEN];
} Buffer;

static Buffer buf[2];
static int cur;
static char *pri;

static uint8_t pad_buff[2][34];
static uint16_t pad_keys[2], pad_prev[2];
static int pad_present[2];

static Model models[2], ref_model;
static Fighter fighters[2];
static int frame;


/* ---- video ---------------------------------------------------------------------------------------------------------- */
static void video_init(void) {
	ResetGraph(0);
	for (int i = 0; i < 2; i++) {
		SetDefDispEnv(&buf[i].disp, 0, i ? 0 : SCREEN_H, SCREEN_W, SCREEN_H);
		SetDefDrawEnv(&buf[i].draw, 0, i ? SCREEN_H : 0, SCREEN_W, SCREEN_H);
		setRGB0(&buf[i].draw, 8, 8, 16);
		buf[i].draw.isbg = 1;
		buf[i].draw.dtd = 1;
	}
	cur = 0;
	PutDispEnv(&buf[0].disp);
	PutDrawEnv(&buf[0].draw);
	ClearOTagR(buf[0].ot, OT_LEN);
	pri = buf[0].pri;
	InitGeom();
	gte_SetGeomOffset(SCREEN_W / 2, SCREEN_H / 2);
	gte_SetGeomScreen(SCREEN_W / 2 + 40);
	FntLoad(960, 0);
	stage_init();
	collide_init();
	SetDispMask(1);
}

static void frame_end(void) {
	DrawSync(0);
	VSync(2);                                       /* (30 frames a second, steady) */
	PutDispEnv(&buf[cur].disp);
	PutDrawEnv(&buf[cur].draw);
	DrawOTag(buf[cur].ot + OT_LEN - 1);
	cur ^= 1;
	ClearOTagR(buf[cur].ot, OT_LEN);
	pri = buf[cur].pri;
	frame++;
}

static void text(int x, int y, const char *s) {
	pri = FntSort(buf[cur].ot, pri, x, y, s);
}

static void text_c(int y, const char *s) {
	text((SCREEN_W - (int)strlen(s) * 8) / 2, y, s);
}

static void rect(int x, int y, int w, int h, int r, int g, int b, int depth) {
	TILE *t = (TILE *)pri;
	setTile(t);
	setXY0(t, x, y);
	setWH(t, w, h);
	setRGB0(t, r, g, b);
	addPrim(buf[cur].ot + depth, t);
	pri += sizeof(TILE);
}

/* ---- pads ----------------------------------------------------------------------------------------------------------- */
static uint16_t map_keys(uint16_t b) {
	uint16_t k = 0;
	if (b & PAD_UP) k |= K_UP;
	if (b & PAD_DOWN) k |= K_DOWN;
	if (b & PAD_LEFT) k |= K_LEFT;
	if (b & PAD_RIGHT) k |= K_RIGHT;
	if (b & PAD_SQUARE) k |= K_STRIKE;
	if (b & PAD_CIRCLE) k |= K_GRAB;
	if (b & PAD_CROSS) k |= K_RUN;
	if (b & PAD_TRIANGLE) k |= K_KICK;
	if (b & (PAD_L1 | PAD_L2)) k |= K_TAUNT;
	if (b & (PAD_R1 | PAD_R2)) k |= K_COUNTER;
	if (b & PAD_START) k |= K_START;
	return k;
}

static void pads_read(void) {
	for (int i = 0; i < 2; i++) {
		PADTYPE *p = (PADTYPE *)pad_buff[i];
		pad_prev[i] = pad_keys[i];
		if (p->stat == 0 && (p->type == PAD_ID_DIGITAL || p->type == PAD_ID_ANALOG || p->type == PAD_ID_ANALOG_STICK)) {
			pad_present[i] = 1;
			pad_keys[i] = map_keys(~p->btn);
		} else {
			pad_present[i] = 0;
			pad_keys[i] = 0;
		}
	}
}

static int pressed(int i, uint16_t k) { return (pad_keys[i] & k) && !(pad_prev[i] & k); }
static int any_pressed(uint16_t k) { return pressed(0, k) || pressed(1, k); }

/* ---- the camera ----------------------------------------------------------------------------------------------------- */
static int cam_x, cam_z;

static void camera_update(int snap) {
	int mx = (fighters[0].x + fighters[1].x) / 2, mz = (fighters[0].z + fighters[1].z) / 2;
	int dx = fighters[0].x - fighters[1].x, dz = fighters[0].z - fighters[1].z;
	int spread = isqrt32(dx * dx + dz * dz);
	int tx = mx * 3 / 4, tz = mz * 3 / 4 - 1650 - spread / 3;
	if (snap) { cam_x = tx; cam_z = tz; }
	cam_x += (tx - cam_x) / 8;
	cam_z += (tz - cam_z) / 8;
	int sx = 0, sy = 0;
	if (match.shake) { sx = rnd(match.shake * 6) - match.shake * 3; sy = rnd(match.shake * 6) - match.shake * 3; match.shake--; }
	VECTOR eye = { cam_x + sx, -1300 + sy, cam_z };
#ifdef UNM_TEST_CAM
	/* (a test build: fixed views of the ring) */
	static const int tv[][5] = {
		{ -2300, -800, -2300, 512, -260 },     /* a corner, from outside */
		{ 0, 200, -2500, 0, -60 },              /* the apron side, from the floor */
		{ 2000, -300, -1700, -600, -150 },      /* the far corner, steps and posts */
		{ -500, -560, -500, 2560, -120 },        /* close on a corner's turnbuckles, from inside */
	};
	const int *v = tv[UNM_TEST_CAM];
	eye = (VECTOR){ v[0], v[1], v[2] };
	cam_set(&eye, v[3], v[4]);
	return;
#endif
	cam_set(&eye, 0, -400);
}

/* ---- drawing the match ---------------------------------------------------------------------------------------------- */
static void draw_world(int crowd_flash) {
	{
		int bx[2], bz[2], n = 0;
		for (int i = 0; i < 2; i++)
			if (!fighters[i].outside && fighters[i].state != S_ROLL) { bx[n] = fighters[i].x; bz[n] = fighters[i].z; n++; }
		stage_bodies(n, bx, bz);
	}
	pri = stage_draw(buf[cur].ot, OT_LEN, pri, crowd_flash);
	for (int i = 0; i < 2; i++) {
		Fighter *f = &fighters[i];
		pri = shadow_draw(buf[cur].ot, OT_LEN, pri, f->root.pos.vx, f->root.pos.vz, 110, f->gy > 0 ? f->gy : 0);
	}
	pri = shadow_draw(buf[cur].ot, OT_LEN, pri, ref.x, ref.z, 90, 0);
	pri = model_draw(&ref_model, &ref.root, &ref.anim.cur, buf[cur].ot, OT_LEN, pri, 0);
	for (int i = 0; i < 2; i++) {
		Fighter *f = &fighters[i];
		fighter_pose_root(f);
		pri = model_draw(f->model, &f->root, &f->anim.cur, buf[cur].ot, OT_LEN, pri, f->flash > 0);
	}
}

static void bar(int x, int y, int w, int v, int vmax, int r, int g, int b, int right) {
	int fill = w * v / vmax;
	rect(x - 1, y - 1, w + 2, 8, 0, 0, 0, 1);
	if (right) rect(x + w - fill, y, fill, 6, r, g, b, 0);
	else rect(x, y, fill, 6, r, g, b, 0);
}

static void draw_hud(void) {
	char s[48];
	Fighter *a = &fighters[0], *b = &fighters[1];
	text(12, 12, a->name);
	text(SCREEN_W - 12 - (int)strlen(b->name) * 8, 12, b->name);
	bar(12, 24, 120, 1000 - a->damage, 1000, 230, 200, 40, 0);
	bar(SCREEN_W - 132, 24, 120, 1000 - b->damage, 1000, 230, 200, 40, 1);
	bar(12, 34, 80, a->heat, 100, a->heat >= 100 && (frame & 4) ? 255 : 220, 60, 30, 0);
	bar(SCREEN_W - 92, 34, 80, b->heat, 100, b->heat >= 100 && (frame & 4) ? 255 : 220, 60, 30, 1);
	if (a->heat >= 100) text(96, 34, "HEAT!");
	if (b->heat >= 100) text(SCREEN_W - 136, 34, "HEAT!");
	text(12, 44, a->cpu ? "CPU" : "1P");
	text(SCREEN_W - 36, 44, b->cpu ? "CPU" : "2P");
	if (match.banner_timer > 0) {
		match.banner_timer--;
		text_c(64, match.banner);
	}
	if (match.sub_timer > 0) {
		match.sub_timer--;
		text_c(76, match.sub);
	}
	if (match.count > 0 || fighters[0].state == S_PIN || fighters[1].state == S_PIN) {
		static const char *const n[] = { "", "ONE", "TWO", "THREE" };
		if (match.count) {
			sprintf(s, "- %s -", n[match.count]);
			text_c(96, s);
		}
		Fighter *p = fighters[0].state == S_PINNED ? &fighters[0] : fighters[1].state == S_PINNED ? &fighters[1] : 0;
		if (p && !p->cpu) text_c(200, "MASH TO KICK OUT!");
	}
	if (match.out_count > 0 && !match.over) {
		sprintf(s, "COUNT-OUT: %d", match.out_count);
		text_c(84, s);
	}
	for (int i = 0; i < 2; i++)
		if (fighters[i].state == S_DOWN && !fighters[i].cpu && fighters[i].timer > 40) text_c(200, "MASH TO GET UP!");
}

/* ---- screens -------------------------------------------------------------------------------------------------------- */
enum { SC_TITLE, SC_SELECT, SC_MATCH, SC_RESULT };
static int scene = SC_TITLE, scene_t = 0;
static int pick[2] = { 0, 1 }, picking = 0, loaded[2] = { -1, -1 }, p2_human = 0;
static int demo = 0;

static void ensure_loaded(int slot, int who) {
	if (loaded[slot] == who) return;
	if (!roster_load(who, &models[slot], slot)) roster_load(slot, &models[slot], slot);   /* (a built-in if it fails) */
	loaded[slot] = who;
}

static void start_match(void) {
	ensure_loaded(0, pick[0]);
	ensure_loaded(1, pick[1]);
	memset(&match, 0, sizeof match);
	fighter_init(&fighters[0], 0, &models[0], roster_name(pick[0]), -500, demo, models[0].weight);
	fighter_init(&fighters[1], 1, &models[1], roster_name(pick[1]), 500, demo || !p2_human, models[1].weight);
#ifdef UNM_TEST_FLOOR
	/* (a test build: both start on the floor by the steel steps, player one west of the CPU, facing him) */
	for (int i = 0; i < 2; i++) {
		fighters[i].outside = 1; fighters[i].gy = FLOOR_Y;
		fighters[i].x = i ? -1960 : -2160; fighters[i].z = -1080;
		fighters[i].yaw = i ? 3072 : 1024;
	}
#endif
	memset(&ref, 0, sizeof ref);
	ref.model = &ref_model;
	ref.x = 0; ref.z = 700;
	ref.anim.cur = poses[P_STAND];
	anim_start(&ref.anim, &anims[A_IDLE]);
	fighters[0].opp = &fighters[1];
	fighters[1].opp = &fighters[0];
	match.banner = "RING THE BELL!";
	match.banner_timer = 50;
	camera_update(1);
	sfx(SFX_BELL);
	scene = SC_MATCH; scene_t = 0;
}

static void title_frame(void) {
	/* behind the title: two CPU wrestlers in the ring */
	if (scene_t == 0) {
		demo = 1;
		pick[0] = rnd(roster_count()); pick[1] = (pick[0] + 1 + rnd(roster_count() - 1)) % roster_count();
		start_match();
		scene = SC_TITLE;
	}
	for (int i = 0; i < 2; i++) { cpu_think(&fighters[i]); }
	for (int i = 0; i < 2; i++) fighter_update(&fighters[i]);
	fighters_separate(&fighters[0], &fighters[1]);
	match_rules(&fighters[0], &fighters[1]);
	referee_update(&fighters[0], &fighters[1]);
	camera_update(0);
	draw_world(0);
	rect(0, 64, SCREEN_W, 64, 0, 0, 0, 2);
	text_c(76, "ULTIMATE NO MERCY");
	text_c(92, "PS1 EDITION");
	text_c(110, "A WRESTLING ENGINE FOR THE PLAYSTATION");
	if ((frame >> 4) & 1) text_c(190, "PRESS START");
	text_c(222, roster_count() > 6 ? "ROSTER.BIN LOADED" : "BUILT-IN ROSTER");
	if (match.over || scene_t > 30 * 60) scene_t = -1;     /* (a new pair) */
	if (any_pressed(K_START)) {
		demo = 0;
		sfx(SFX_MENU);
		scene = SC_SELECT; scene_t = -1; picking = 0;
		p2_human = 0;
	}
}

static void select_frame(void) {
	char s[48];
	int n = roster_count();
	int who = picking;
	int padn = picking == 1 && p2_human ? 1 : 0;
	if (pressed(1, K_START) && !p2_human) { p2_human = 1; sfx(SFX_MENU); }
	if (pressed(padn, K_DOWN)) { pick[who] = (pick[who] + 1) % n; sfx(SFX_MENU); }
	if (pressed(padn, K_UP)) { pick[who] = (pick[who] + n - 1) % n; sfx(SFX_MENU); }
	if (pressed(padn, K_RIGHT)) { pick[who] = (pick[who] + 8) % n; sfx(SFX_MENU); }
	if (pressed(padn, K_LEFT)) { pick[who] = (pick[who] + n - 8) % n; sfx(SFX_MENU); }
	if (pressed(padn, K_GRAB | K_RUN | K_START)) {
		sfx(SFX_MENU);
		if (picking == 0) picking = 1;
		else { start_match(); return; }
	}
	if (pressed(padn, K_KICK) && picking == 1) picking = 0;
	/* the preview: the wrestler under the cursor, turning, loaded once the cursor rests */
	static int rest = 0, last = -1;
	if (pick[who] != last) { last = pick[who]; rest = 0; }
	if (++rest == 6) ensure_loaded(who, pick[who]);
	VECTOR eye = { 0, -260, -1300 };
	cam_set(&eye, 0, 0);
	if (loaded[who] == pick[who]) {
		Root r = { { 300, 0, 0 }, frame * 24, 0, 0 };
		r.pos.vy = -models[who].stand_h + 280;
		Pose p = poses[P_STAND];
		pri = model_draw(&models[who], &r, &p, buf[cur].ot, OT_LEN, pri, 0);
	}
	sprintf(s, "SELECT %s WRESTLER", who == 0 ? "1P" : (p2_human ? "2P" : "CPU"));
	text(16, 16, s);
	int top = pick[who] - 8;
	if (top > n - 18) top = n - 18;
	if (top < 0) top = 0;
	for (int i = top; i < n && i < top + 18; i++) {
		sprintf(s, "%c %s", i == pick[who] ? '>' : ' ', roster_name(i));
		text(16, 36 + (i - top) * 10, s);
	}
	if (picking == 1) { sprintf(s, "1P: %s", roster_name(pick[0])); text(16, 222, s); }
	text(196, 212, p2_human ? "2P JOINED" : "2P: START TO JOIN");
	text(196, 222, "O / X: PICK");
}

static void match_frame(void) {
	for (int i = 0; i < 2; i++) {
		Fighter *f = &fighters[i];
		if (f->cpu) cpu_think(f);
		else {
			int padn = i;
			f->keys = pad_keys[padn];
			f->pressed = pad_keys[padn] & ~pad_prev[padn];
		}
	}
	if (!match.over) {
		for (int i = 0; i < 2; i++) fighter_update(&fighters[i]);
		fighters_separate(&fighters[0], &fighters[1]);
		match_rules(&fighters[0], &fighters[1]);
		referee_update(&fighters[0], &fighters[1]);
	} else {
		referee_update(&fighters[0], &fighters[1]);
		for (int i = 0; i < 2; i++) anim_step(&fighters[i].anim);
		if (scene_t > 0 && match.count_timer++ == 0) sfx(SFX_BELL);
		if (match.count_timer > 90) { scene = SC_RESULT; scene_t = -1; }
	}
	sound_crowd(40 + (match.shake ? 60 : 0));
	camera_update(0);
	draw_world(match.over && (frame & 8));
	draw_hud();
	if (match.over) text_c(128, match.method ? match.method : "");
}

static void result_frame(void) {
	char s[48];
	camera_update(0);
	for (int i = 0; i < 2; i++) anim_step(&fighters[i].anim);
	draw_world(frame & 8);
	rect(0, 80, SCREEN_W, 72, 0, 0, 0, 2);
	if (match.winner) {
		text_c(96, match.winner->name);
		sprintf(s, "WINS BY %s!", match.method ? match.method : "PINFALL");
		text_c(112, s);
	} else {
		text_c(96, "NO CONTEST");
		text_c(112, match.method ? match.method : "");
	}
	if ((frame >> 4) & 1) text_c(136, "PRESS START");
	if (any_pressed(K_START)) { scene = SC_SELECT; scene_t = -1; picking = 0; sfx(SFX_MENU); }
}

int main(void) {
	video_init();
	InitPAD(pad_buff[0], 34, pad_buff[1], 34);
	StartPAD();
	ChangeClearPAD(0);
	sound_init();
	roster_init();
	builtin_model(&ref_model, -1, 2);
	scene = SC_TITLE; scene_t = 0;
	for (;;) {
		pads_read();
		switch (scene) {
		case SC_TITLE: title_frame(); break;
		case SC_SELECT: select_frame(); break;
		case SC_MATCH: match_frame(); break;
		case SC_RESULT: result_frame(); break;
		}
		scene_t++;
		frame_end();
	}
	return 0;
}
