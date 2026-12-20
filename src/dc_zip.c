/* Reading a ROM out of a .zip file.

   The first entry that looks like a GBA ROM (.gba .agb .bin .mb), or the
   first entry of the archive, is streamed: stored or deflated (zlib raw
   inflate), read from the disc in 32 KB blocks into a 32-byte aligned
   buffer (KallistiOS then reads the disc by DMA). Nothing but the
   inflate window is kept in memory, so the ROM goes straight into gpSP's
   ROM buffers. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <malloc.h>
#include <zlib.h>

#include "dc_zip.h"

#define IN_SIZE (32 * 1024)

static FILE *zf = NULL;
static uint8_t *in_buf = NULL;
static z_stream zs;
static int method = 0;
static uint32_t comp_left = 0;     /* compressed bytes not read yet */
static uint32_t out_left = 0;      /* uncompressed bytes not given yet */
static int inflating = 0;

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

int dc_zip_is_zip(const char *path)
{
	const char *ext = strrchr(path, '.');
	return ext && strcasecmp(ext, ".zip") == 0;
}

static int rom_name(const char *n, int len)
{
	static const char *const exts[] = { ".gba", ".agb", ".bin", ".mb" };
	for (unsigned k = 0; k < sizeof(exts) / sizeof(exts[0]); ++k) {
		int el = (int) strlen(exts[k]);
		if (len > el && strncasecmp(n + len - el, exts[k], el) == 0)
			return 1;
	}
	return 0;
}

/* Find the entry: offset of its local header, sizes, method. */
static int find_entry(FILE *f, uint32_t *local_off, uint32_t *csize, uint32_t *usize, int *meth)
{
	if (fseek(f, 0, SEEK_END) != 0)
		return 0;
	long fsize = ftell(f);
	if (fsize < 22)
		return 0;
	/* end of central directory: in the last 64 KB + 22 bytes */
	long scan = fsize < 65557 ? fsize : 65557;
	uint8_t *tail = (uint8_t *) malloc(scan);
	if (!tail)
		return 0;
	fseek(f, fsize - scan, SEEK_SET);
	int ok = fread(tail, 1, scan, f) == (size_t) scan;
	long eocd = -1;
	for (long i = scan - 22; ok && i >= 0; --i)
		if (rd32(tail + i) == 0x06054b50) {
			eocd = i;
			break;
		}
	if (eocd < 0) {
		free(tail);
		return 0;
	}
	uint32_t entries = rd16(tail + eocd + 10);
	uint32_t cd_size = rd32(tail + eocd + 12);
	uint32_t cd_off = rd32(tail + eocd + 16);
	free(tail);
	if (cd_size == 0 || cd_size > 4 * 1024 * 1024)
		return 0;
	uint8_t *cd = (uint8_t *) malloc(cd_size);
	if (!cd)
		return 0;
	fseek(f, cd_off, SEEK_SET);
	int found = 0;
	if (fread(cd, 1, cd_size, f) == cd_size) {
		uint32_t p = 0;
		for (uint32_t e = 0; e < entries && p + 46 <= cd_size; ++e) {
			if (rd32(cd + p) != 0x02014b50)
				break;
			int m = rd16(cd + p + 10);
			uint32_t cs = rd32(cd + p + 20), us = rd32(cd + p + 24);
			int nl = rd16(cd + p + 28), xl = rd16(cd + p + 30), cl = rd16(cd + p + 32);
			uint32_t lo = rd32(cd + p + 42);
			const char *name = (const char *) cd + p + 46;
			int is_dir = nl > 0 && name[nl - 1] == '/';
			if (!is_dir && (m == 0 || m == 8) && us > 0) {
				int better = rom_name(name, nl);
				if (!found || better) {
					*local_off = lo; *csize = cs; *usize = us; *meth = m;
					found = 1;
					if (better)
						break;
				}
			}
			p += 46 + nl + xl + cl;
		}
	}
	free(cd);
	return found;
}

int64_t dc_zip_open(const char *path)
{
	dc_zip_close();
	uint32_t lo, cs, us;
	int m;
	zf = fopen(path, "rb");
	if (!zf)
		return -1;
	if (!find_entry(zf, &lo, &cs, &us, &m))
		goto fail;
	/* local header: its name / extra lengths can differ from the central one */
	uint8_t lh[30];
	if (fseek(zf, lo, SEEK_SET) != 0 || fread(lh, 1, 30, zf) != 30 || rd32(lh) != 0x04034b50)
		goto fail;
	if (fseek(zf, lo + 30 + rd16(lh + 26) + rd16(lh + 28), SEEK_SET) != 0)
		goto fail;
	/* the data is read in big blocks from now on: no stdio buffer, so that
	   the disc can be read by DMA into the aligned buffer */
	setvbuf(zf, NULL, _IONBF, 0);
	in_buf = (uint8_t *) memalign(32, IN_SIZE);
	if (!in_buf)
		goto fail;
	method = m;
	comp_left = cs;
	out_left = us;
	if (method == 8) {
		memset(&zs, 0, sizeof(zs));
		if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
			goto fail;
		inflating = 1;
	}
	return us;
fail:
	dc_zip_close();
	return -1;
}

static int fill_input()
{
	uint32_t n = comp_left < IN_SIZE ? comp_left : IN_SIZE;
	if (n == 0)
		return 0;
	if (fread(in_buf, 1, n, zf) != n)
		return -1;
	comp_left -= n;
	zs.next_in = in_buf;
	zs.avail_in = n;
	return (int) n;
}

uint32_t dc_zip_read(void *dst, uint32_t size)
{
	if (!zf)
		return 0;
	if (size > out_left)
		size = out_left;
	uint32_t done = 0;
	if (method == 0) {
		/* stored: read straight into the destination */
		if (size)
			done = (uint32_t) fread(dst, 1, size, zf);
	} else {
		zs.next_out = (Bytef *) dst;
		zs.avail_out = size;
		while (zs.avail_out > 0) {
			if (zs.avail_in == 0 && fill_input() <= 0)
				break;
			int r = inflate(&zs, Z_NO_FLUSH);
			if (r == Z_STREAM_END)
				break;
			if (r != Z_OK && r != Z_BUF_ERROR)
				break;
		}
		done = size - zs.avail_out;
	}
	out_left -= done;
	return done;
}

void dc_zip_close(void)
{
	if (inflating) {
		inflateEnd(&zs);
		inflating = 0;
	}
	if (zf) {
		fclose(zf);
		zf = NULL;
	}
	free(in_buf);
	in_buf = NULL;
	comp_left = out_left = 0;
}

int dc_zip_extract(const char *zip_path, const char *out_path, void (*progress)(uint32_t done, uint32_t total))
{
	int64_t total = dc_zip_open(zip_path);
	if (total < 0)
		return 0;
	FILE *out = fopen(out_path, "wb");
	uint8_t *buf = (uint8_t *) memalign(32, IN_SIZE);
	int ok = out && buf;
	uint32_t done = 0;
	while (ok && done < (uint32_t) total) {
		uint32_t n = dc_zip_read(buf, IN_SIZE);
		if (n == 0 || fwrite(buf, 1, n, out) != n)
			ok = 0;
		done += n;
		if (progress && (done & 0xFFFFF) < IN_SIZE)
			progress(done, (uint32_t) total);
	}
	free(buf);
	if (out && fclose(out) != 0)
		ok = 0;
	dc_zip_close();
	if (!ok)
		remove(out_path);
	return ok;
}
