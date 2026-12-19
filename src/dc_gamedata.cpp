/* Recent games, favourites and per-game settings (see dc_gamedata.h). */

#include <string.h>
#include <stdio.h>

#include "dc_kos.h"
#include "dc_storage.h"
#include "dc_gamedata.h"

struct Lists {
	uint32 magic;
	char recent[GD_RECENT][GD_PATH_LEN];
	char fav[GD_FAVORITES][GD_PATH_LEN];
};

struct Games {
	uint32 magic;
	GameSettings g[GD_GAMES];
};

#define LISTS_MAGIC 0x44414c31   /* "DAL1" */
#define GAMES_MAGIC 0x44414731   /* "DAG1" */

static Lists lists;
static Games games;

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

static bool persist_path(const char *name, char *out)
{
	if (storage_is_sd())
	{
		sprintf(out, "/sd/dreamadvance/%s", name);
		return true;
	}
	char vmu[64];
	if (!first_vmu(vmu))
		return false;
	sprintf(out, "%s/%s", vmu, name);
	return true;
}

bool persist_write(const char *name, const void *data, int size)
{
	char path[128];
	if (!persist_path(name, path))
		return false;
	FILE *fp = fopen(path, "wb");
	if (!fp)
		return false;
	bool ok = fwrite(data, 1, size, fp) == (size_t) size;
	fclose(fp);
	storage_sync();
	return ok;
}

int persist_read(const char *name, void *data, int size)
{
	char path[128];
	if (!persist_path(name, path))
		return -1;
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return -1;
	int n = (int) fread(data, 1, size, fp);
	fclose(fp);
	return n;
}

void gamedata_load()
{
	memset(&lists, 0, sizeof(lists));
	memset(&games, 0, sizeof(games));
	if (persist_read("DADLISTS", &lists, sizeof(lists)) != (int) sizeof(lists) || lists.magic != LISTS_MAGIC)
	{
		memset(&lists, 0, sizeof(lists));
		lists.magic = LISTS_MAGIC;
	}
	if (persist_read("DADGAMES", &games, sizeof(games)) != (int) sizeof(games) || games.magic != GAMES_MAGIC)
	{
		memset(&games, 0, sizeof(games));
		games.magic = GAMES_MAGIC;
	}
}

static void save_lists() { persist_write("DADLISTS", &lists, sizeof(lists)); }
static void save_games() { persist_write("DADGAMES", &games, sizeof(games)); }

void gamedata_add_recent(const char *rom_path)
{
	if (strlen(rom_path) >= GD_PATH_LEN)
		return;
	int found = GD_RECENT - 1;
	for (int i = 0; i < GD_RECENT; ++i)
		if (strcmp(lists.recent[i], rom_path) == 0)
		{
			found = i;
			break;
		}
	if (found == 0 && strcmp(lists.recent[0], rom_path) == 0)
		return;   /* already first: nothing to write */
	for (int i = found; i > 0; --i)
		strcpy(lists.recent[i], lists.recent[i - 1]);
	strcpy(lists.recent[0], rom_path);
	save_lists();
}

int gamedata_recent_count()
{
	int n = 0;
	while (n < GD_RECENT && lists.recent[n][0])
		++n;
	return n;
}

const char *gamedata_recent(int i) { return lists.recent[i]; }

static int fav_index(const char *rom_path)
{
	for (int i = 0; i < GD_FAVORITES; ++i)
		if (lists.fav[i][0] && strcmp(lists.fav[i], rom_path) == 0)
			return i;
	return -1;
}

bool gamedata_is_favorite(const char *rom_path) { return fav_index(rom_path) >= 0; }

bool gamedata_toggle_favorite(const char *rom_path)
{
	int i = fav_index(rom_path);
	if (i >= 0)
	{
		for (int k = i; k < GD_FAVORITES - 1; ++k)
			strcpy(lists.fav[k], lists.fav[k + 1]);
		lists.fav[GD_FAVORITES - 1][0] = 0;
		save_lists();
		return false;
	}
	if (strlen(rom_path) >= GD_PATH_LEN)
		return false;
	int n = gamedata_favorite_count();
	if (n >= GD_FAVORITES)
		return false;
	strcpy(lists.fav[n], rom_path);
	save_lists();
	return true;
}

int gamedata_favorite_count()
{
	int n = 0;
	while (n < GD_FAVORITES && lists.fav[n][0])
		++n;
	return n;
}

const char *gamedata_favorite(int i) { return lists.fav[i]; }

bool gamedata_get_game(uint32 crc, GameSettings *out)
{
	for (int i = 0; i < GD_GAMES; ++i)
		if (games.g[i].crc == crc && crc)
		{
			*out = games.g[i];
			return true;
		}
	return false;
}

void gamedata_set_game(const GameSettings &g)
{
	int slot = -1;
	for (int i = 0; i < GD_GAMES; ++i)
		if (games.g[i].crc == g.crc)
		{
			slot = i;
			break;
		}
	if (slot < 0)
	{
		/* move everything down, drop the oldest */
		for (int i = GD_GAMES - 1; i > 0; --i)
			games.g[i] = games.g[i - 1];
		slot = 0;
	}
	if (memcmp(&games.g[slot], &g, sizeof(g)) == 0)
		return;
	games.g[slot] = g;
	save_games();
}
