/* DreamAdvance - second-level cache for big ROMs (see dc_romcache.h). */
#include <kos.h>
#include <dc/pvr.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <string.h>
#include <stdint.h>
#include "dc_romcache.h"

#define RC_PAGE     0x8000
#define RC_MAXROM   1024              /* 32 MB of ROM */
#define RC_MAXSLOT  320
#define RC_PADDING  0xFFFF            /* rc_map value: page full of 0xFF */

/* Room left to the rest of the program: textures of the in-game menu,
   and the sound streams (game sound, menu music). */
#define RC_VRAM_KEEP   (1536 * 1024)
#define RC_ARAM_KEEP   (512 * 1024)

static uint16_t rc_map[RC_MAXROM];    /* 0: not here, slot + 1, or padding */
static int16_t rc_slot_phy[RC_MAXSLOT];
static uint16_t rc_free[RC_MAXSLOT];
static unsigned rc_nfree, rc_nslots, rc_nvram, rc_clock;
static pvr_ptr_t rc_vram;
static uint32_t rc_aram;
unsigned romcache_stats[5];

void romcache_shutdown(void)
{
	if (rc_vram)
		pvr_mem_free(rc_vram);
	if (rc_aram)
		snd_mem_free(rc_aram);
	rc_vram = NULL;
	rc_aram = 0;
	rc_nslots = rc_nvram = rc_nfree = rc_clock = 0;
	memset(rc_map, 0, sizeof(rc_map));
	memset(romcache_stats, 0, sizeof(romcache_stats));
}

unsigned romcache_init(unsigned want)
{
	unsigned nv = 0, na = 0, i;
	size_t av;

	romcache_shutdown();
	if (want > RC_MAXSLOT)
		want = RC_MAXSLOT;
	if (!want)
		return 0;

	/* video RAM first: the faster of the two */
	av = pvr_mem_available();
	if (av > RC_VRAM_KEEP)
		nv = (av - RC_VRAM_KEEP) / RC_PAGE;
	if (nv > want)
		nv = want;
	while (nv && !(rc_vram = pvr_mem_malloc(nv * RC_PAGE)))
		nv = nv > 8 ? nv - 8 : 0;

	/* then the sound RAM */
	if (nv < want)
	{
		av = snd_mem_available();     /* largest free block, 0 if no sound */
		if (av > RC_ARAM_KEEP)
			na = (av - RC_ARAM_KEEP) / RC_PAGE;
		if (na > want - nv)
			na = want - nv;
		while (na && !(rc_aram = snd_mem_malloc(na * RC_PAGE)))
			na = na > 4 ? na - 4 : 0;
	}

	rc_nvram = nv;
	rc_nslots = nv + na;
	for (i = 0; i < rc_nslots; i++)
	{
		rc_slot_phy[i] = -1;
		rc_free[i] = (uint16_t) (rc_nslots - 1 - i);
	}
	rc_nfree = rc_nslots;
	dbglog(DBG_INFO, "DreamAdvance: ROM cache %u KB video RAM + %u KB sound RAM\n",
		nv * 32, na * 32);
	return rc_nslots;
}

unsigned romcache_free_slots(void)
{
	return rc_nfree;
}

static void slot_write(unsigned s, const unsigned char *src)
{
	if (s < rc_nvram)
		pvr_txr_load(src, (uint8_t *) rc_vram + s * RC_PAGE, RC_PAGE);
	else
		spu_memload(rc_aram + (s - rc_nvram) * RC_PAGE, src, RC_PAGE);
}

static void slot_read(unsigned s, unsigned char *dst)
{
	if (s < rc_nvram)
	{
		/* 64-bit reads: half the bus cycles of 32-bit ones */
		const uint64_t *p = (const uint64_t *) ((uint8_t *) rc_vram + s * RC_PAGE);
		uint64_t *d = (uint64_t *) dst;
		unsigned n;
		for (n = 0; n < RC_PAGE / 8; n += 4)
		{
			uint64_t a = p[n], b = p[n + 1], c = p[n + 2], e = p[n + 3];
			d[n] = a; d[n + 1] = b; d[n + 2] = c; d[n + 3] = e;
		}
	}
	else
		spu_memread(dst, rc_aram + (s - rc_nvram) * RC_PAGE, RC_PAGE);
}

static int is_padding(const unsigned char *src)
{
	const uint32_t *p = (const uint32_t *) src;
	unsigned n;
	for (n = 0; n < RC_PAGE / 4; n++)
		if (p[n] != 0xFFFFFFFFu)
			return 0;
	return 1;
}

int romcache_get(unsigned phy, unsigned char *dst)
{
	unsigned v, s;
	if (phy >= RC_MAXROM || !(v = rc_map[phy]))
		return 0;
	if (v == RC_PADDING)
	{
		/* the page stays known as padding */
		memset(dst, 0xFF, RC_PAGE);
		romcache_stats[2]++;
		return 1;
	}
	s = v - 1;
	slot_read(s, dst);
	romcache_stats[s < rc_nvram ? 0 : 1]++;
	/* exclusive cache: the page is in RAM now, free the slot */
	rc_map[phy] = 0;
	rc_slot_phy[s] = -1;
	rc_free[rc_nfree++] = (uint16_t) s;
	return 1;
}

void romcache_put(unsigned phy, const unsigned char *src)
{
	unsigned s;
	if (phy >= RC_MAXROM || rc_map[phy])
		return;
	if (is_padding(src))
	{
		rc_map[phy] = RC_PADDING;
		return;
	}
	if (!rc_nslots)
		return;
	if (rc_nfree)
		s = rc_free[--rc_nfree];
	else
	{
		/* full: the oldest page goes (it will come from the disc again) */
		s = rc_clock;
		rc_clock = (rc_clock + 1) % rc_nslots;
		if (rc_slot_phy[s] >= 0)
			rc_map[rc_slot_phy[s]] = 0;
		romcache_stats[4]++;
	}
	slot_write(s, src);
	rc_slot_phy[s] = (int16_t) phy;
	rc_map[phy] = (uint16_t) (s + 1);
	romcache_stats[3]++;
}
