/* Writable storage for save states and screenshots.

   Preferred: an SD card on the serial port adapter, FAT formatted
   (MBR, first partition), mounted on /sd. Everything goes in
   /sd/dreamadvance/{states,screens}.

   Fallback: the KOS ramdisk (/ram). Works everywhere (emulators too)
   but is lost when the console is switched off. */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "dc_kos.h"
#include <dc/sd.h>
#include <fat/fs_fat.h>

#include "dc_storage.h"

static char storage_root_dir[64] = "/ram/dreamadvance";
static bool storage_on_sd = false;

static void make_dir(const char *path)
{
	/* Fails harmlessly when the directory already exists. */
	fs_mkdir(path);
}

static bool try_mount_sd()
{
	kos_blockdev_t sd_dev;
	uint8_t partition_type;

	if (sd_init())
		return false;
	if (sd_blockdev_for_partition(0, &sd_dev, &partition_type)) {
		sd_shutdown();
		return false;
	}
	fs_fat_init();
	if (fs_fat_mount("/sd", &sd_dev, FS_FAT_MOUNT_READWRITE)) {
		dbglog(DBG_WARNING, "storage: SD card found but not FAT (type %02x)\n", partition_type);
		fs_fat_shutdown();
		sd_shutdown();
		return false;
	}
	return true;
}

void storage_init()
{
	if (try_mount_sd()) {
		storage_on_sd = true;
		strcpy(storage_root_dir, "/sd/dreamadvance");
	} else {
		/* The KOS ramdisk has no subdirectories: files go flat in /ram
		   with the subdirectory as a name prefix (see storage_path). */
		storage_on_sd = false;
		strcpy(storage_root_dir, "/ram");
		dbglog(DBG_INFO, "storage: no SD card, using /ram\n");
		return;
	}
	make_dir(storage_root_dir);
	char path[128];
	snprintf(path, sizeof(path), "%s/states", storage_root_dir);
	make_dir(path);
	snprintf(path, sizeof(path), "%s/screens", storage_root_dir);
	make_dir(path);
	dbglog(DBG_INFO, "storage: using %s\n", storage_root_dir);
}

void storage_sync()
{
	if (storage_on_sd)
		fs_fat_sync("/sd");
}

bool storage_is_sd()
{
	return storage_on_sd;
}

const char *storage_name()
{
	return storage_on_sd ? "SD" : "RAM";
}

void storage_rom_basename(const char *rom_path, char *out, size_t out_size)
{
	const char *base = strrchr(rom_path, '/');
	base = base ? base + 1 : rom_path;
	snprintf(out, out_size, "%s", base);
	char *dot = strrchr(out, '.');
	if (dot && dot != out)
		*dot = '\0';
}

void storage_path(char *out, size_t out_size, const char *subdir, const char *name)
{
	if (storage_on_sd)
		snprintf(out, out_size, "%s/%s/%s", storage_root_dir, subdir, name);
	else
		snprintf(out, out_size, "%s/%s-%s", storage_root_dir, subdir, name);
}

bool storage_file_exists(const char *path)
{
	file_t f = fs_open(path, O_RDONLY);
	if (f == FILEHND_INVALID)
		return false;
	fs_close(f);
	return true;
}
