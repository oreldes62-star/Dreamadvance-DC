/* Save states on the VMU (when there is no SD card).

   A Snes9x state is written to a temporary file in /ram (gzip, typically
   30-90 KB), then wrapped in a VMU package (header + icon, so the
   Dreamcast BIOS file manager shows "GBA state") and written to the
   first VMU as S<CRC32>_<slot>. Loading does the reverse. A standard VMU
   has 200 blocks of 512 bytes (100 KB), so it usually holds one or two
   states. */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "dc_kos.h"
#include <dc/vmu_pkg.h>

#include "dc_vmustate.h"

static bool first_vmu(char *out)
{
	file_t d = fs_open("/vmu", O_DIR | O_RDONLY);
	if (d == FILEHND_INVALID)
		return false;
	const dirent_t *e;
	bool ok = false;
	while ((e = fs_readdir(d)))
	{
		if (e->name[0] == '.')
			continue;
		sprintf(out, "/vmu/%s", e->name);
		ok = true;
		break;
	}
	fs_close(d);
	return ok;
}

bool vmustate_available()
{
	char v[32];
	return first_vmu(v);
}

static bool vmu_name(uint32 crc, int slot, char *out)
{
	char v[32];
	if (!first_vmu(v))
		return false;
	sprintf(out, "%s/A%08X_%d", v, (unsigned) crc, slot);
	return true;
}

bool vmustate_exists(uint32 crc, int slot)
{
	char p[64];
	if (!vmu_name(crc, slot, p))
		return false;
	file_t f = fs_open(p, O_RDONLY);
	if (f == FILEHND_INVALID)
		return false;
	fs_close(f);
	return true;
}

static void make_icon(uint16 *pal, uint8 *icon)
{
	/* 32x32, 4bpp: a grey cartridge with a purple "A" */
	pal[0] = 0x0000;          /* transparent */
	pal[1] = 0xf888;          /* grey */
	pal[2] = 0xf444;          /* dark grey */
	pal[3] = 0xf64c;          /* purple */
	pal[4] = 0xffff;          /* white */
	for (int i = 5; i < 16; ++i)
		pal[i] = 0xf000;
	static const char *S[8] = {
		"  XX  ", " X  X ", "X    X", "XXXXXX", "X    X", "X    X", "X    X", "      " };
	for (int y = 0; y < 32; ++y)
		for (int x = 0; x < 32; ++x)
		{
			int c = 0;
			if (x >= 3 && x < 29 && y >= 4 && y < 28)
				c = (x == 3 || x == 28 || y == 4 || y == 27) ? 2 : 1;
			if (x >= 8 && x < 24 && y >= 8 && y < 22)
				c = 4;
			int sx = (x - 10) / 2, sy = (y - 8) / 2 + 0;
			if (x >= 10 && x < 22 && y >= 8 && y < 22 && sy < 7 && S[sy][sx] == 'X')
				c = 3;
			int idx = y * 32 + x;
			if (idx & 1)
				icon[idx >> 1] |= c;
			else
				icon[idx >> 1] = c << 4;
		}
}

bool vmustate_save_mem(const uint8 *data, uint32 size, uint32 crc, int slot, const char *game_name)
{
	char dst[64];
	if (!vmu_name(crc, slot, dst))
		return false;
	vmu_pkg_t pkg;
	memset(&pkg, 0, sizeof(pkg));
	snprintf(pkg.desc_short, sizeof(pkg.desc_short), "GBA state %d", slot);
	snprintf(pkg.desc_long, sizeof(pkg.desc_long), "%.31s", game_name);
	strcpy(pkg.app_id, "DREAMADV");
	static uint8 icon[512];
	make_icon(pkg.icon_pal, icon);
	pkg.icon_cnt = 1;
	pkg.icon_anim_speed = 0;
	pkg.eyecatch_type = VMUPKG_EC_NONE;
	pkg.icon_data = icon;
	pkg.data_len = size;
	pkg.data = data;
	uint8 *out = NULL;
	int out_size = 0;
	bool ok = false;
	if (vmu_pkg_build(&pkg, &out, &out_size) == 0)
	{
		fs_unlink(dst);        /* replace an older state of this slot */
		FILE *o = fopen(dst, "wb");
		ok = o && fwrite(out, 1, out_size, o) == (size_t) out_size;
		if (o)
			ok = (fclose(o) == 0) && ok;
		if (!ok)
			fs_unlink(dst);   /* VMU full: do not leave half a file */
		free(out);
	}
	return ok;
}

bool vmustate_save(const char *tmp_path, uint32 crc, int slot, const char *game_name)
{
	FILE *fp = fopen(tmp_path, "rb");
	if (!fp)
		return false;
	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	uint8 *data = (uint8 *) malloc(size);
	if (!data)
	{
		fclose(fp);
		return false;
	}
	bool ok = fread(data, 1, size, fp) == (size_t) size;
	fclose(fp);
	ok = ok && vmustate_save_mem(data, size, crc, slot, game_name);
	free(data);
	return ok;
}

int vmustate_load_mem(uint32 crc, int slot, uint8 *out, uint32 cap)
{
	char src[64];
	if (!vmu_name(crc, slot, src))
		return -1;
	FILE *fp = fopen(src, "rb");
	if (!fp)
		return -1;
	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	bool ok = size > 0 && (uint32) size <= cap && fread(out, 1, size, fp) == (size_t) size;
	fclose(fp);
	if (!ok)
		return -1;
	/* KOS's VMU file system already strips a valid package header when
	   reading; parse it ourselves only if it is still there. */
	vmu_pkg_t pkg;
	if (vmu_pkg_parse(out, size, &pkg) == 0)
	{
		memmove(out, pkg.data, pkg.data_len);
		return pkg.data_len;
	}
	return (int) size;
}

bool vmustate_load(uint32 crc, int slot, const char *tmp_path)
{
	char src[64];
	if (!vmu_name(crc, slot, src))
		return false;
	FILE *fp = fopen(src, "rb");
	if (!fp)
		return false;
	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	uint8 *buf = (uint8 *) malloc(size);
	if (!buf)
	{
		fclose(fp);
		return false;
	}
	bool ok = fread(buf, 1, size, fp) == (size_t) size;
	fclose(fp);
	/* KOS's VMU file system already strips a valid package header when
	   reading; parse it ourselves only if it is still there. */
	vmu_pkg_t pkg;
	const uint8 *payload = buf;
	long payload_len = size;
	if (ok && vmu_pkg_parse(buf, size, &pkg) == 0)
	{
		payload = pkg.data;
		payload_len = pkg.data_len;
	}
	if (ok)
	{
		FILE *o = fopen(tmp_path, "wb");
		ok = o && fwrite(payload, 1, payload_len, o) == (size_t) payload_len;
		if (o)
			fclose(o);
	}
	free(buf);
	return ok;
}
