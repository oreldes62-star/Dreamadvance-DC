#ifndef DC_BOXART_H
#define DC_BOXART_H

/* Tell the box art module which ROM the cursor is on (NULL: none). */
void boxart_select(const char *rom_path);
/* Draw the cover inside the given box (inside an open TR list). */
void boxart_draw(float x, float y, float max_w, float max_h, float z);

#endif
