/* retro_run.c: a headless libretro frontend for testing the PS1 build -- runs a disc image in a libretro PS1 core
 * (PCSX ReARMed, with its built-in HLE BIOS: no BIOS file needed), presses scripted buttons, saves screenshots.
 *
 *   cc -O2 -o retro_run retro_run.c -ldl -I<libretro-common>/include
 *   ./retro_run <core.so> <disc.cue> <script>
 *
 * The script, one command a line:
 *   press <from> <to> <port> <buttons...>   hold buttons (cross square circle triangle l1 r1 start select up down left right)
 *                                           from frame <from> to <to> (inclusive) on pad <port> (0 / 1)
 *   tap <frame> <port> <buttons...>         press for 2 frames
 *   mash <from> <to> <port> <every> <button> tap every <every> frames
 *   shot <frame> <file.ppm>                 save the screen
 *   end <frame>                             stop
 */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libretro.h"

#define MAXCMD 4096
typedef struct { int kind, a, b, port, every; unsigned mask; char path[256]; } Cmd;
static Cmd cmds[MAXCMD];
static int ncmd, frame_no, end_frame = 600;

static unsigned vw, vh;
static size_t vpitch;
static uint8_t *vbuf;
static enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_0RGB1555;

static unsigned mask_of(const char *s) {
	static const char *names[] = { "cross", "square", "select", "start", "up", "down", "left", "right", "circle", "triangle", "l1", "r1" };
	for (unsigned i = 0; i < sizeof names / sizeof *names; i++) if (!strcmp(s, names[i])) return 1u << i;
	fprintf(stderr, "unknown button %s\n", s);
	exit(2);
}

static void load_script(const char *p) {
	FILE *f = fopen(p, "r");
	char line[512];
	if (!f) { perror(p); exit(2); }
	while (fgets(line, sizeof line, f)) {
		char *tok[16]; int n = 0;
		for (char *t = strtok(line, " \t\r\n"); t && n < 16; t = strtok(0, " \t\r\n")) tok[n++] = t;
		if (!n || tok[0][0] == '#') continue;
		Cmd *c = &cmds[ncmd++];
		memset(c, 0, sizeof *c);
		if (!strcmp(tok[0], "press")) { c->kind = 1; c->a = atoi(tok[1]); c->b = atoi(tok[2]); c->port = atoi(tok[3]); for (int i = 4; i < n; i++) c->mask |= mask_of(tok[i]); }
		else if (!strcmp(tok[0], "tap")) { c->kind = 1; c->a = atoi(tok[1]); c->b = c->a + 1; c->port = atoi(tok[2]); for (int i = 3; i < n; i++) c->mask |= mask_of(tok[i]); }
		else if (!strcmp(tok[0], "mash")) { c->kind = 2; c->a = atoi(tok[1]); c->b = atoi(tok[2]); c->port = atoi(tok[3]); c->every = atoi(tok[4]); c->mask = mask_of(tok[5]); }
		else if (!strcmp(tok[0], "shot")) { c->kind = 3; c->a = atoi(tok[1]); snprintf(c->path, sizeof c->path, "%s", tok[2]); }
		else if (!strcmp(tok[0], "end")) { end_frame = atoi(tok[1]); ncmd--; }
		else { fprintf(stderr, "bad line: %s\n", tok[0]); exit(2); }
	}
	fclose(f);
}

static unsigned buttons(int port) {
	unsigned m = 0;
	for (int i = 0; i < ncmd; i++) {
		Cmd *c = &cmds[i];
		if (c->port != port || frame_no < c->a || frame_no > c->b) continue;
		if (c->kind == 1) m |= c->mask;
		if (c->kind == 2 && ((frame_no - c->a) % c->every) < 2) m |= c->mask;
	}
	return m;
}

static void save_ppm(const char *path) {
	FILE *f = fopen(path, "wb");
	if (!f || !vbuf) { fprintf(stderr, "no frame for %s\n", path); if (f) fclose(f); return; }
	fprintf(f, "P6\n%u %u\n255\n", vw, vh);
	for (unsigned y = 0; y < vh; y++) for (unsigned x = 0; x < vw; x++) {
		uint8_t px[3];
		if (fmt == RETRO_PIXEL_FORMAT_XRGB8888) {
			uint32_t c = ((uint32_t *)(vbuf + y * vpitch))[x];
			px[0] = c >> 16; px[1] = c >> 8; px[2] = c;
		} else if (fmt == RETRO_PIXEL_FORMAT_RGB565) {
			uint16_t c = ((uint16_t *)(vbuf + y * vpitch))[x];
			px[0] = (c >> 11) << 3; px[1] = ((c >> 5) & 63) << 2; px[2] = (c & 31) << 3;
		} else {
			uint16_t c = ((uint16_t *)(vbuf + y * vpitch))[x];
			px[0] = ((c >> 10) & 31) << 3; px[1] = ((c >> 5) & 31) << 3; px[2] = (c & 31) << 3;
		}
		fwrite(px, 1, 3, f);
	}
	fclose(f);
	printf("frame %d -> %s (%ux%u)\n", frame_no, path, vw, vh);
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch) {
	if (!data) return;
	vw = w; vh = h; vpitch = pitch;
	vbuf = realloc(vbuf, pitch * h);
	memcpy(vbuf, data, pitch * h);
}
static void audio_cb(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audio_batch_cb(const int16_t *d, size_t n) { (void)d; return n; }
static void poll_cb(void) {}
static int16_t input_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
	(void)index;
	if (device != RETRO_DEVICE_JOYPAD || port > 1) return 0;
	unsigned m = buttons(port);
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)m;
	return (m >> id) & 1;
}
static void log_cb(enum retro_log_level level, const char *fmt_, ...) {
	if (level < RETRO_LOG_WARN) return;
	va_list ap; va_start(ap, fmt_); vfprintf(stderr, fmt_, ap); va_end(ap);
}
static const char *sysdir = ".";
static bool env_cb(unsigned cmd, void *data) {
	switch (cmd) {
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(enum retro_pixel_format *)data; return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = sysdir; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = log_cb; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;
		v->value = NULL;
		if (!strcmp(v->key, "pcsx_rearmed_bios")) v->value = "HLE";
		if (!strcmp(v->key, "pcsx_rearmed_rgb32_output")) v->value = "enabled";
		return v->value != NULL;
	}
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
	default: return false;
	}
}

int main(int argc, char **argv) {
	if (argc < 4) { fprintf(stderr, "usage: retro_run core.so disc.cue script\n"); return 2; }
	load_script(argv[3]);
	void *h = dlopen(argv[1], RTLD_NOW);
	if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
	#define SYM(n) __typeof__(&n) p_##n = (__typeof__(&n))dlsym(h, #n)
	SYM(retro_set_environment); SYM(retro_set_video_refresh); SYM(retro_set_audio_sample); SYM(retro_set_audio_sample_batch);
	SYM(retro_set_input_poll); SYM(retro_set_input_state); SYM(retro_init); SYM(retro_load_game); SYM(retro_run);
	SYM(retro_set_controller_port_device);
	p_retro_set_environment(env_cb);
	p_retro_set_video_refresh(video_cb);
	p_retro_set_audio_sample(audio_cb);
	p_retro_set_audio_sample_batch(audio_batch_cb);
	p_retro_set_input_poll(poll_cb);
	p_retro_set_input_state(input_cb);
	p_retro_init();
	struct retro_game_info gi = { argv[2], NULL, 0, NULL };
	if (!p_retro_load_game(&gi)) { fprintf(stderr, "load failed\n"); return 1; }
	p_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
	p_retro_set_controller_port_device(1, RETRO_DEVICE_JOYPAD);
	for (frame_no = 0; frame_no <= end_frame; frame_no++) {
		p_retro_run();
		for (int i = 0; i < ncmd; i++) if (cmds[i].kind == 3 && cmds[i].a == frame_no) save_ppm(cmds[i].path);
	}
	return 0;
}
