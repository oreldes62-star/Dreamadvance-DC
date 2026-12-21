/* DreamAdvance - second-level cache for big ROMs.
   ROMs bigger than the RAM buffer are paged from the disc in 32 KB pages.
   A disc read costs a seek (often 100 ms or more on a real GD-ROM), so the
   pages that leave the RAM buffer are kept in the free video RAM and sound
   RAM, and the cache is filled while the game loads. */
#ifndef DC_ROMCACHE_H
#define DC_ROMCACHE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Sets up the cache for up to want_pages pages (0: frees it).
   Returns the number of pages it can hold. */
unsigned romcache_init(unsigned want_pages);
void romcache_shutdown(void);

/* Copies page phy into dst if the cache has it (the cache then forgets
   it: it lives in RAM now).  Returns 1 on a hit. */
int romcache_get(unsigned phy, unsigned char *dst);

/* Keeps a page that leaves the RAM buffer.  Pages full of 0xFF (padding)
   take no room. */
void romcache_put(unsigned phy, const unsigned char *src);

/* Room left without evicting (for the fill at load time). */
unsigned romcache_free_slots(void);

/* hits (video RAM, sound RAM, padding), stores, evictions */
extern unsigned romcache_stats[5];

#ifdef __cplusplus
}
#endif

#endif
