#ifndef DC_VMUSTATE_H
#define DC_VMUSTATE_H

#include "dc_types.h"

/* Save states stored on the first VMU (see dc_vmustate.cpp). */
bool vmustate_available();
bool vmustate_exists(uint32 crc, int slot);
/* tmp_path: the state file just written by S9xFreezeGame */
bool vmustate_save(const char *tmp_path, uint32 crc, int slot, const char *game_name);
/* same, from memory */
bool vmustate_save_mem(const uint8 *data, uint32 size, uint32 crc, int slot, const char *game_name);
/* reads the state (gzip data) into out; returns its size, -1 on failure */
int vmustate_load_mem(uint32 crc, int slot, uint8 *out, uint32 cap);
/* writes the state into tmp_path for S9xUnfreezeGame */
bool vmustate_load(uint32 crc, int slot, const char *tmp_path);

#endif
