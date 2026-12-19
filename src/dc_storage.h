#ifndef DC_STORAGE_H
#define DC_STORAGE_H

#include <stddef.h>

/* Mount the SD card if present, otherwise fall back to /ram. */
void storage_init();
/* Flush pending writes to the SD card (no-op on /ram). */
void storage_sync();
bool storage_is_sd();
/* Human readable description of where files go. */
const char *storage_name();

/* "/cd/roms/Foo (Europe).sfc" -> "Foo (Europe)" */
void storage_rom_basename(const char *rom_path, char *out, size_t out_size);
/* <root>/<subdir>/<name> */
void storage_path(char *out, size_t out_size, const char *subdir, const char *name);
bool storage_file_exists(const char *path);

#endif
