/* roster.c: the built-in wrestlers, and ROSTER.BIN's from the disc when it has one. */
#include <stdint.h>
#include <string.h>
#include <psxcd.h>
#include "roster.h"
#include "builtin.h"

#define SECTOR 2048
#define MAX_ROM 72
#define BLOB_MAX (64 * 1024)

typedef struct { char name[20]; uint32_t sector, size; } Entry;

static uint32_t header[SECTOR / 4];
static int lba0 = -1, nrom = 0, version = 1;
static Entry rom[MAX_ROM];
static char names[MAX_ROM][21];
static uint32_t blob[2][BLOB_MAX / 4];

static int read_sectors(int lba, int n, uint32_t *buf) {
	CdlLOC loc;
	CdIntToPos(lba, &loc);
	if (!CdControl(CdlSetloc, &loc, 0)) return 0;
	if (!CdRead(n, buf, CdlModeSpeed)) return 0;
	return CdReadSync(0, 0) >= 0;
}

void roster_init(void) {
	CdlFILE f;
	nrom = 0;
	if (!CdInit()) return;
	if (!CdSearchFile(&f, "\\ROSTER.BIN;1")) return;
	lba0 = CdPosToInt(&f.pos);
	if (!read_sectors(lba0, 1, header)) return;
	uint8_t *h = (uint8_t *)header;
	if (memcmp(h, "UNMR", 4)) return;
	int n = h[4] | (h[5] << 8);
	version = h[6] | (h[7] << 8);
	if (n > MAX_ROM) n = MAX_ROM;
	memcpy(rom, h + 8, n * sizeof(Entry));
	for (int i = 0; i < n; i++) {
		memcpy(names[i], rom[i].name, 20);
		names[i][20] = 0;
	}
	nrom = n;
}

int roster_count(void) { return builtin_count() + nrom; }
int roster_is_builtin(int i) { return i < builtin_count(); }

const char *roster_name(int i) {
	if (i < builtin_count()) return builtin_name(i);
	return names[i - builtin_count()];
}

int roster_load(int i, Model *m, int slot) {
	if (i < builtin_count()) { builtin_model(m, i, slot); return 1; }
	Entry *e = &rom[i - builtin_count()];
	if (e->size > BLOB_MAX) return 0;
	int n = (e->size + SECTOR - 1) / SECTOR;
	if (!read_sectors(lba0 + e->sector, n, blob[slot])) return 0;
	memset(m, 0, sizeof *m);
	return model_from_blob(m, (uint8_t *)blob[slot], e->size, slot, version);
}
