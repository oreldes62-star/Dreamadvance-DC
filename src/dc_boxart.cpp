/* Box art shown next to the ROM list.

   Images live on the disc as /cd/boxart/<rom name without extension>.bmp
   (24-bit BMP, at most 256x256; tools/fetch_boxart.py makes them).
   One 256x256 RGB565 texture in video RAM is reused for every cover, and
   a cover is only read from the disc once the cursor has rested on a ROM
   for a few frames, so scrolling through the list stays smooth. */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

#include "dc_kos.h"
#include <dc/sq.h>

#include "dc_boxart.h"
#include "dc_storage.h"

#define BOXART_TEX_SIZE   256
#define BOXART_SETTLE     12   /* frames the cursor must rest before loading */

static pvr_ptr_t tex = NULL;
static pvr_poly_hdr_t hdr;
static uint16_t *staging = NULL;       /* 256x256 RGB565, 32-byte aligned */
static uint8_t row_buf[BOXART_TEX_SIZE * 3 + 4];

static char wanted[256];               /* ROM the cursor is on */
static char loaded[256];               /* ROM whose cover is in tex */
static int settle = 0;
static bool have_image = false;
static int img_w = 0, img_h = 0;
static int mode = 0;                   /* 0: box art, 1: title screen */

static const char *const dirs[2] = { "/cd/boxart", "/cd/titles" };

void boxart_set_mode(int m)
{
	if (m != mode) {
		mode = m;
		loaded[0] = '\0';         /* reload for the cursor's ROM */
		settle = BOXART_SETTLE;   /* at once */
	}
}

int boxart_get_mode() { return mode; }

static bool boxart_init()
{
	if (tex)
		return true;
	tex = pvr_mem_malloc(BOXART_TEX_SIZE * BOXART_TEX_SIZE * 2);
	staging = (uint16_t *) memalign(32, BOXART_TEX_SIZE * BOXART_TEX_SIZE * 2);
	if (!tex || !staging)
		return false;
	pvr_poly_cxt_t cxt;
	pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
	                 BOXART_TEX_SIZE, BOXART_TEX_SIZE, tex, PVR_FILTER_BILINEAR);
	pvr_poly_compile(&hdr, &cxt);
	return true;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

/* Load a 24-bit uncompressed BMP into the staging buffer. */
static bool load_cover(const char *path)
{
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return false;
	uint8_t head[54];
	bool ok = false;
	if (fread(head, 1, 54, fp) == 54 && head[0] == 'B' && head[1] == 'M'
	    && rd16(head + 28) == 24 && rd32(head + 30) == 0) {
		uint32_t offset = rd32(head + 10);
		int32_t w = (int32_t) rd32(head + 18);
		int32_t h = (int32_t) rd32(head + 22);
		bool top_down = h < 0;
		if (top_down)
			h = -h;
		if (w > 0 && h > 0 && w <= BOXART_TEX_SIZE && h <= BOXART_TEX_SIZE) {
			uint32_t stride = (w * 3 + 3) & ~3u;
			memset(staging, 0, BOXART_TEX_SIZE * BOXART_TEX_SIZE * 2);
			fseek(fp, offset, SEEK_SET);
			ok = true;
			for (int32_t r = 0; r < h; ++r) {
				if (fread(row_buf, 1, stride, fp) != stride) {
					ok = false;
					break;
				}
				int32_t y = top_down ? r : (h - 1 - r);
				uint16_t *dst = staging + y * BOXART_TEX_SIZE;
				const uint8_t *src = row_buf;
				for (int32_t x = 0; x < w; ++x, src += 3)
					dst[x] = ((src[2] >> 3) << 11) | ((src[1] >> 2) << 5) | (src[0] >> 3);
			}
			if (ok) {
				img_w = w;
				img_h = h;
			}
		}
	}
	fclose(fp);
	return ok;
}

void boxart_select(const char *rom_path)
{
	if (!rom_path) {
		wanted[0] = '\0';
		return;
	}
	if (strcmp(wanted, rom_path) != 0) {
		snprintf(wanted, sizeof(wanted), "%s", rom_path);
		settle = 0;
	}
}

void boxart_draw(float x, float y, float max_w, float max_h, float z)
{
	if (!wanted[0] || !boxart_init())
		return;

	if (strcmp(wanted, loaded) != 0) {
		/* Cursor moved: hide the old cover, load the new one once settled. */
		have_image = false;
		if (++settle < BOXART_SETTLE)
			return;
		snprintf(loaded, sizeof(loaded), "%s", wanted);
		char name[200], path[300];
		storage_rom_basename(wanted, name, sizeof(name));
		/* the picture asked for, else the other one */
		snprintf(path, sizeof(path), "%s/%s.bmp", dirs[mode], name);
		bool found = load_cover(path);
		if (!found) {
			snprintf(path, sizeof(path), "%s/%s.bmp", dirs[mode ^ 1], name);
			found = load_cover(path);
		}
		if (found) {
			/* We are inside an open display list, where the store queues
			   feed the TA: upload with plain 32-bit writes instead of sq_cpy. */
			volatile uint32_t *dst = (volatile uint32_t *) tex;
			const uint32_t *src = (const uint32_t *) staging;
			for (int i = 0; i < BOXART_TEX_SIZE * BOXART_TEX_SIZE / 2; ++i)
				dst[i] = src[i];
			have_image = true;
		}
	}
	if (!have_image)
		return;

	/* Fit inside the box, keep the aspect ratio, centre it. */
	float scale = max_w / img_w;
	if (img_h * scale > max_h)
		scale = max_h / img_h;
	float w = img_w * scale, h = img_h * scale;
	float x1 = x + (max_w - w) / 2, y1 = y + (max_h - h) / 2;
	float x2 = x1 + w, y2 = y1 + h;
	float u2 = (float) img_w / BOXART_TEX_SIZE, v2 = (float) img_h / BOXART_TEX_SIZE;

	pvr_vertex_t v;
	pvr_prim(&hdr, sizeof(hdr));
	v.argb = 0xffffffff;
	v.oargb = 0;
	v.z = z;
	v.flags = PVR_CMD_VERTEX;
	v.x = x1; v.y = y2; v.u = 0;  v.v = v2; pvr_prim(&v, sizeof(v));
	v.x = x1; v.y = y1; v.u = 0;  v.v = 0;  pvr_prim(&v, sizeof(v));
	v.x = x2; v.y = y2; v.u = u2; v.v = v2; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = x2; v.y = y1; v.u = u2; v.v = 0;  pvr_prim(&v, sizeof(v));
}
