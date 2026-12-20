#include "dc_file_browser.h"
#include "dc_gamedata.h"

/* Virtual folders shown at the top of the ROM folder */
enum { VDIR_NONE = 0, VDIR_RECENT = 1, VDIR_FAVORITES = 2 };
static int vdir = VDIR_NONE;

static const char* path_basename(const char* p)
{
	const char* s = strrchr(p, '/');
	return s ? s + 1 : p;
}

DCFileBrowser::DCFileBrowser()
{
	strcpy(m_dir, "/cd");
	m_menu.user_data = this;
	m_found = false;
	m_deep = 0;
	m_file_path[0] = '\0';
	strcpy(m_highest_dir, "/cd");
	m_has_old_data = false;
	m_default_icon = NULL;
	m_folder_icon = NULL;
	directory_color = 0x11000000;
	favorite_color = 0xFFFFD040;
}

DCFileBrowser::~DCFileBrowser()
{
	for (uint32 k = 0; k < m_icons.size(); ++k)
		delete[] m_icons[k];
}

bool DCFileBrowser::Browse(bool use_last)
{
	m_found = false;
	bool on_highest;
	while (!m_found)
	{
		on_highest = (strcmp(m_highest_dir, m_dir) == 0) && vdir == VDIR_NONE;
		if (vdir != VDIR_NONE && (!m_has_old_data || !use_last))
		{
			/* Recent games / favourites: full paths kept in user_data */
			m_menu.RemoveAllItems();
			int n = vdir == VDIR_RECENT ? gamedata_recent_count() : gamedata_favorite_count();
			for (int i = 0; i < n; ++i)
			{
				const char* path = vdir == VDIR_RECENT ? gamedata_recent(i) : gamedata_favorite(i);
				DCMenuItem* it = m_menu.AddItem(path_basename(path), DCFileBrowser::OnChooseFile);
				it->user_data = (void*) path;
				if (m_default_icon)
					it->SetIcon(m_default_icon);
				if (gamedata_is_favorite(path))
					it->color = favorite_color;
			}
			m_has_old_data = true;
		}
		else if (!m_has_old_data || !use_last)
		{
			m_menu.RemoveAllItems();
			if (on_highest)
			{
				DCMenuItem* it;
				if (gamedata_recent_count())
				{
					it = m_menu.AddItem("[Recent]", DCFileBrowser::OnChooseVirtual);
					it->user_data = (void*) VDIR_RECENT;
					it->color = directory_color;
					if (m_folder_icon)
						it->SetIcon(m_folder_icon);
				}
				if (gamedata_favorite_count())
				{
					it = m_menu.AddItem("[Favorites]", DCFileBrowser::OnChooseVirtual);
					it->user_data = (void*) VDIR_FAVORITES;
					it->color = directory_color;
					if (m_folder_icon)
						it->SetIcon(m_folder_icon);
				}
			}
			++m_deep;
			file_t fpd = fs_open(m_dir, O_DIR | O_RDONLY);
			if (fpd == FILEHND_INVALID)
				return false;
			const dirent_t* dirinfo;
			DCMenuItem* itemtemp = NULL;
			char* dotpos = NULL;
			bool found_ext = false;
			while ((dirinfo = fs_readdir(fpd)))
			{
				/* "." is useless; ".." only makes sense below the top folder */
				if (strcmp(dirinfo->name, ".") == 0)
					continue;
				if (strcmp(dirinfo->name, "..") == 0 && on_highest)
					continue;
				if (dirinfo->size == -1)
				{
					itemtemp = m_menu.AddItem(dirinfo->name, DCFileBrowser::OnChooseDir);
					itemtemp->color = directory_color;
					if (m_folder_icon)
						itemtemp->SetIcon(m_folder_icon);
				}
				else
				{
					/* only game files (no readme, cover or save files) */
					const char* ext = strrchr(dirinfo->name, '.');
					if (!ext || !(stricmp(ext, ".gba") == 0 || stricmp(ext, ".agb") == 0
						|| stricmp(ext, ".bin") == 0 || stricmp(ext, ".mb") == 0
						|| stricmp(ext, ".zip") == 0))
						continue;
					itemtemp = m_menu.AddItem(dirinfo->name, DCFileBrowser::OnChooseFile);
					char full[0x200];
					snprintf(full, sizeof(full), "%s/%s", m_dir, dirinfo->name);
					if (gamedata_is_favorite(full))
						itemtemp->color = favorite_color;
				}
				dotpos = strrchr(dirinfo->name, '.');
				if (dotpos)
				{
					found_ext = false;
					for (uint32 k = 0; k < m_icon_extensions.size(); ++k)
					{
						if (stricmp(dotpos, m_icon_extensions[k]) == 0)
						{
							itemtemp->SetIcon(m_default_icon);
							found_ext = true;
							break;
						}
					}
					if (!found_ext && m_default_icon)
						itemtemp->SetIcon(m_default_icon);
				}
				else if (m_default_icon)
					itemtemp->SetIcon(m_default_icon);
			}
			fs_close(fpd);
			m_has_old_data = true;
		}
		use_last = false;
		if (!m_menu.Run())
		{
			if (vdir != VDIR_NONE)
			{
				/* B in Recent / Favorites: back to the ROM folder */
				vdir = VDIR_NONE;
				m_has_old_data = false;
				continue;
			}
			if (on_highest)
				break;
			char* pSlash = strrchr(m_dir, '/');
			if (pSlash == NULL)
				break;
			*pSlash = '\0';
		}
	}
	return m_found;
}

void DCFileBrowser::SetDirectory(const char* szdir)
{
	strcpy(m_dir, szdir);
}

const char* DCFileBrowser::GetDirectory()
{
	if (strlen(m_dir) == 0)
		return NULL;
	return m_dir;
}

void DCFileBrowser::SetHighestDirecty(const char* szdir)
{
	strcpy(m_highest_dir, szdir);
}

const char* DCFileBrowser::GetHighestDirecty()
{
	if (strlen(m_highest_dir) == 0)
		return NULL;
	return m_highest_dir;
}

const char* DCFileBrowser::GetChosenFilePath()
{
	if (strlen(m_file_path) == 0)
		return NULL;
	return m_file_path;
}

void DCFileBrowser::SetIcon(CPVRTexture* icon, const char* extension)
{
	for (uint32 k = 0; k < m_icon_extensions.size(); ++k)
	{
		if (stricmp(m_icon_extensions[k], extension) == 0)
		{
			m_icons[k] = icon;
			return;
		}
	}
	m_icons.push(icon);
	char* sztemp = new char[strlen(extension) + 1];
	strcpy(sztemp, extension);
	m_icon_extensions.push(sztemp);
}

void DCFileBrowser::OnChooseDir(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCFileBrowser* pBrowser = (DCFileBrowser*) pMenu->user_data;
	if (strcmp(pMenuItem->GetText(), "..") == 0)
	{
		char* pSlash = strrchr(pBrowser->m_dir, '/');
		if (pSlash && strcmp(pBrowser->m_dir, pBrowser->m_highest_dir) != 0)
			*pSlash = '\0';
		pBrowser->m_menu.Stop();
		return;
	}
	strcat(pBrowser->m_dir, "/");
	strcat(pBrowser->m_dir, pMenuItem->GetText());
	pBrowser->m_menu.Stop();
}

void DCFileBrowser::ItemPath(DCMenuItem* item, char* out, int out_size)
{
	if (vdir != VDIR_NONE && item->user_data)
		snprintf(out, out_size, "%s", (const char*) item->user_data);
	else
		snprintf(out, out_size, "%s/%s", m_dir, item->GetText());
}

void DCFileBrowser::OnChooseVirtual(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCFileBrowser* pBrowser = (DCFileBrowser*) pMenu->user_data;
	vdir = (int) (intptr_t) pMenuItem->user_data;
	pBrowser->m_has_old_data = false;
	pBrowser->m_menu.Stop();
}

void DCFileBrowser::OnChooseFile(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCFileBrowser* pBrowser = (DCFileBrowser*) pMenu->user_data;
	pBrowser->ItemPath(pMenuItem, pBrowser->m_file_path, sizeof(pBrowser->m_file_path));
	pBrowser->m_found = true;
	pBrowser->m_menu.Stop();
}
