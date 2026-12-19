#ifndef DC_VMUSTATE_H
#define DC_VMUSTATE_H

#include "dc_types.h"

/* Save states stored on the first VMU (see dc_vmustate.cpp). */
bool vmustate_available();
bool vmustate_exists(uint32 crc, int slot);
/* tmp_path: the state file just written by S9xFreezeGame */
bool vmustate_save(const char *tmp_path, uint32 crc, int slot, const char *game_name);
/* writes the state into tmp_path for S9xUnfreezeGame */
bool vmustate_load(uint32 crc, int slot, const char *tmp_path);

#endif
