/* sound.c: synthesised effects on the SPU -- its noise generator for impacts and the crowd, a looping square wave
 * (built here as SPU ADPCM) for the bell, the count and the menus. No samples from anywhere. */
#include <stdint.h>
#include <psxspu.h>
#include <hwregs_c.h>
#include "sound.h"

#define SQUARE_ADDR 0x1010      /* (SPU RAM: after the reserved start; in 8-byte units it is ADDR / 8) */

/* two 16-byte ADPCM blocks: a square wave, looping; filter 0, shift 0 -> nibble x 4096 */
static uint32_t square[8] __attribute__((aligned(4)));

static void build_square(void) {
	uint8_t *b = (uint8_t *)square;
	for (int blk = 0; blk < 2; blk++) {
		uint8_t *q = b + blk * 16;
		q[0] = 0x00;                                  /* shift 0, filter 0 */
		q[1] = blk == 0 ? 0x04 : 0x03;               /* loop start / loop end + repeat */
		for (int i = 0; i < 14; i++) q[2 + i] = (i < 7) ? 0x55 : 0xBB;   /* +5 then -5: half a period each */
	}
}

static void voice(int ch, int freq, int addr, int vol, int adsr1, int adsr2, int noise) {
	SPU_CH_VOL_L(ch) = vol;
	SPU_CH_VOL_R(ch) = vol;
	SPU_CH_FREQ(ch) = freq;
	SPU_CH_ADDR(ch) = addr >> 3;
	SPU_CH_ADSR1(ch) = adsr1;
	SPU_CH_ADSR2(ch) = adsr2;
	if (noise) SPU_NOISE_MODE1 |= 1 << ch; else SPU_NOISE_MODE1 &= ~(1 << ch);
	SPU_KEY_ON1 = 1 << ch;
}

void sound_init(void) {
	SpuInit();
	build_square();
	SpuSetTransferStartAddr(SQUARE_ADDR);
	SpuWrite(square, sizeof square);
	SpuIsTransferCompleted(1);
	SPU_MASTER_VOL_L = 0x3FFF;
	SPU_MASTER_VOL_R = 0x3FFF;
}

static int noise_clock(int c) {
	/* SPU_CTRL bits 8-13: the noise generator's rate */
	SPU_CTRL = (SPU_CTRL & ~0x3F00) | ((c & 0x3F) << 8);
	return 0;
}

void sfx(int which) {
	switch (which) {
	case SFX_PUNCH:  noise_clock(0x3A); voice(0, 0x1000, SQUARE_ADDR, 0x3000, 0x00FF, 0x0006 | (0x1F << 6), 1); break;
	case SFX_SLAM:   noise_clock(0x2C); voice(1, 0x1000, SQUARE_ADDR, 0x3FFF, 0x00FF, 0x0008 | (0x1F << 6), 1); break;
	case SFX_WHOOSH: noise_clock(0x3E); voice(2, 0x1000, SQUARE_ADDR, 0x0800, 0x00FF, 0x0005 | (0x1F << 6), 1); break;
	case SFX_GRAB:   noise_clock(0x34); voice(2, 0x1000, SQUARE_ADDR, 0x1800, 0x00FF, 0x0004 | (0x1F << 6), 1); break;
	case SFX_ROPE:   voice(3, 0x0300, SQUARE_ADDR, 0x1800, 0x00FF, 0x0008 | (0x1F << 6), 0); break;
	case SFX_COUNT:  voice(4, 0x0C00, SQUARE_ADDR, 0x2400, 0x00FF, 0x0009 | (0x1F << 6), 0); break;
	case SFX_BELL:   voice(5, 0x1400, SQUARE_ADDR, 0x2800, 0x00FF, 0x000C | (0x1F << 6), 0);
	                 voice(6, 0x1A00, SQUARE_ADDR, 0x1400, 0x00FF, 0x000C | (0x1F << 6), 0); break;
	case SFX_MENU:   voice(4, 0x1000, SQUARE_ADDR, 0x1200, 0x00FF, 0x0004 | (0x1F << 6), 0); break;
	}
}

void sound_crowd(int level) {
	static int on = 0;
	if (!on) {
		noise_clock(0x30);
		voice(8, 0x1000, SQUARE_ADDR, 0, 0x00FF, 0x1FC0 | 0x0000, 1);
		on = 1;
	}
	SPU_CH_VOL_L(8) = level * 24;
	SPU_CH_VOL_R(8) = level * 24;
}
