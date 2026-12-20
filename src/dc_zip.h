#ifndef DC_ZIP_H
#define DC_ZIP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 if the path ends with .zip */
int dc_zip_is_zip(const char *path);
/* Open the ROM inside the zip; returns its size, or -1. One zip at a time. */
int64_t dc_zip_open(const char *path);
/* Next bytes of the ROM (sequential only); returns the number read. */
uint32_t dc_zip_read(void *dst, uint32_t size);
void dc_zip_close(void);
/* Unpack the ROM to a file (for ROMs bigger than the ROM buffer). */
int dc_zip_extract(const char *zip_path, const char *out_path,
                   void (*progress)(uint32_t done, uint32_t total));

#ifdef __cplusplus
}
#endif

#endif
