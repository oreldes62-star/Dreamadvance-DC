/* DreamAdvance - Game Boy Advance emulator for the Sega Dreamcast.

   Emulation core: gpSP (libretro version, interpreter for now), driven
   through its libretro API by this KallistiOS frontend. The frontend
   (themes, menu music, ROM list with box art, recent/favourites, in-game
   menu, save states, screenshots, SD card / VMU storage) comes from
   snes-dc. */

#include "dc_screen.h"
#include "dc_kos.h"
#include <sys/time.h>
#include <plx/font.h>
#include <vorbis/vorbisfile.h>
#include <math.h>
#include <ctype.h>
#include <zlib.h>
#include <stdarg.h>

#include "dc_menu.h"
#include "dc_utils.h"
#include "pvr_texture.h"
#include "XML.h"
#include "dc_controller.h"
#include "dc_file_browser.h"
#include "scherzo_snd_stream.h"
#include "utils.h"
#include "dc_storage.h"
#include "dc_gamedata.h"
#include "dc_vmustate.h"
#include "dc_boxart.h"

extern "C" {
#include "libretro.h"
	/* gpSP globals used by the frontend */
	extern uint32_t backup_type, flash_bank_cnt, eeprom_size, gamepak_size;
	extern uint8_t gamepak_backup[1024 * 128];
	extern uint32_t gamepak_buffer_count;
	extern uint8_t *gamepak_buffers[32];
	int dc_skip_this_frame = 0;
	void retro_set_input_state(retro_input_state_t cb);
}

#define SCREEN_WIDTH	640
#define SCREEN_HEIGHT	480
#define GBA_W 240
#define GBA_H 160
#define GBA_PITCH 256          /* core built with GBA_SCREEN_PITCH=256 */
#define GBA_FRAME_US 16743     /* 280896 cycles at 16.78 MHz: 59.727 Hz */
#define SOUND_RATE 32768

#define ANALOG_THRESHOLD	(128 / 2)
#define IN_GAME_COLOR	PVR_PACK_COLOR(1.0, 0.4, 0.4, 0.6)
#define COLOR_255_TO_FLOAT(base255)	(((float) base255) / ((float) 0xFF))

char rom_filename[0x100];
const char *progname = "DreamAdvance";

/* ---------------------------------------------------------------------
   Settings */

char theme_dir[0x100];
plx_font_t* fnt;
plx_fcxt_t* cxt;

DCMenu main_menu;
DCMenu options_menu;
DCMenu controller_menu;
DCMenu theme_menu;
DCFileBrowser rom_browser;

CPVRTexture background_texture;
CPVRTexture* rom_icon = NULL;
CPVRTexture* folder_icon = NULL;

int32 main_texture_index = -1;
int32 options_texture_index = -1;
int32 roms_texture_index = -1;
int32 controllers_texture_index = -1;
int32 theme_texture_index = -1;
int32 load_rom_texture_index = -1;

bool game_loaded = false;
bool paused = true;            /* in the main menu */
bool bilinear_filtering = true;
bool use_analog = false;
bool auto_save_sram = true;
bool sound_enabled = true;
bool show_fps = false;
bool menu_music = true;
uint8 scanlines_level = 0;
uint8 frameskip_setting = 0;   /* 0 auto, n: draw 1 frame out of n */
uint8 aspect_mode = 0;         /* 0: 3:2 (letterbox), 1: full 4:3, 2: 2x */
bool frame_mix = false;
bool color_fix = false;
uint8 button_layout = 0;       /* 0 positional (A=B), 1 letters (A=A) */
bool opt_sprite_limit = true;
uint8 bios_choice = 0;         /* 0 auto, 1 built-in, 2 official */
bool boot_bios_intro = false;
bool use_dynarec = true;       /* ARM -> SH4 recompiler (else interpreter) */

/* global values kept aside while a game uses its own settings */
static bool game_override = false;
static GameSettings global_gs;

bool has_little = false;
float little_x = -1, little_y = -1, little_x2 = -1, little_y2 = -1;
float adj_little_x = -1, adj_little_y = -1, adj_little_x2 = -1, adj_little_y2 = -1;
bool just_entered_game = false;
bool in_main_menu_system = false;

static int boxart_x = 395, boxart_y = 80, boxart_w = 230, boxart_h = 300;
static bool boxart_enabled = true;
static int last_state_slot = 1;

static uint32 rom_crc = 0;     /* key for per-game data (VMU saves...) */

ScreenAdjustments screen_adjustments = {0, 27, SCREEN_WIDTH, 453, 1.0f, 426.0f / 480.0f};

void ShowMsg(const char* str);
void InitTheme();
void ShowSplashIndex(int32 my_index, uint16 duration, uint16 fade_duration, void (*work_func)() = NULL);
void ShowSplash(const char* filename, uint16 duration, uint16 fade_duration, void (*work_func)() = NULL);

#define SETTINGS_VERSION 1
#define SETTINGS_FILE "dadv01.cfg"

struct SDreamAdvanceSettings
{
	uint16 version;
	int32 screen_x1, screen_y1, screen_x2, screen_y2;
	float screen_xscale, screen_yscale;
	uint8 bilinear_filtering;
	uint8 use_analog;
	uint8 frameskip;
	uint8 show_fps;
	char theme_dir[0x100];
	uint8 auto_save_sram;
	uint8 sound_enabled;
	uint8 menu_music;
	uint8 scanlines;
	uint8 aspect;
	uint8 frame_mix;
	uint8 color_fix;
	uint8 layout;
	uint8 sprite_limit;
	uint8 bios;
	uint8 boot_intro;
	uint8 interpreter;   /* 1 = interpreter instead of the recompiler */
	uint8 pad[4];
};

static void set_aspect(uint8 mode)
{
	aspect_mode = mode;
	switch (mode)
	{
	case 1:  /* fill the 4:3 screen */
		screen_adjustments.x1 = 0; screen_adjustments.y1 = 0;
		screen_adjustments.x2 = 640; screen_adjustments.y2 = 480;
		break;
	case 2:  /* exact 2x: 480x320, sharpest */
		screen_adjustments.x1 = 80; screen_adjustments.y1 = 80;
		screen_adjustments.x2 = 560; screen_adjustments.y2 = 400;
		break;
	default: /* GBA proportions 3:2 on the full width */
		screen_adjustments.x1 = 0; screen_adjustments.y1 = 27;
		screen_adjustments.x2 = 640; screen_adjustments.y2 = 453;
		break;
	}
	screen_adjustments.xscale = (screen_adjustments.x2 - screen_adjustments.x1) / 640.0f;
	screen_adjustments.yscale = (screen_adjustments.y2 - screen_adjustments.y1) / 480.0f;
}

/* ---------------------------------------------------------------------
   Menu music (OGG in the theme folder) */

bool music_is_playing = false;
FILE* ogg_fp = NULL;
OggVorbis_File vf;
#define OGG_BUF_SIZE 65536
uint8 ogg_sound_buf[OGG_BUF_SIZE] __attribute__ ((aligned (32)));
uint8* pcm_ptr = ogg_sound_buf;
int32 pcm_count = 0;
int32 last_read = 0;
static int current_section;
void* interfaceGetSound(int samples_requested, int* samples_returned);

#define SD_THEME_PREFIX "SD: "
#define SD_ROOT "/sd/dreamadvance"

static const char* theme_root()
{
	static char root[0x180];
	size_t n = strlen(SD_THEME_PREFIX);
	if (strncmp(theme_dir, SD_THEME_PREFIX, n) == 0)
		snprintf(root, sizeof(root), SD_ROOT "/themes/%s", theme_dir + n);
	else
		snprintf(root, sizeof(root), "/cd/themes/%s", theme_dir);
	return root;
}

void StartMusic()
{
	if (music_is_playing || !menu_music)
		return;
	char ctemp[0x200];
	sprintf(ctemp, "%s/music.ogg", theme_root());
	ogg_fp = fopen(ctemp, "rb");
	if (!ogg_fp)
		return;
	if (ov_open(ogg_fp, &vf, NULL, 0) < 0)
	{
		fclose(ogg_fp);
		ogg_fp = NULL;
		return;
	}
	memset(ogg_sound_buf, 0, OGG_BUF_SIZE);
	pcm_count = 0;
	last_read = 0;
	pcm_ptr = ogg_sound_buf;
	vorbis_info* vi = ov_info(&vf, -1);
	scherzo_snd_stream_init(interfaceGetSound);
	scherzo_snd_stream_start(vi->rate, vi->channels - 1);
	music_is_playing = true;
}

void StopMusic()
{
	if (!music_is_playing)
		return;
	scherzo_snd_stream_stop();
	scherzo_snd_stream_shutdown();
	pcm_count = 0;
	last_read = 0;
	pcm_ptr = ogg_sound_buf;
	ov_clear(&vf);   /* closes ogg_fp */
	ogg_fp = NULL;
	music_is_playing = false;
}

void* interfaceGetSound(int samples_requested, int* samples_returned)
{
	if (samples_requested > OGG_BUF_SIZE)
		samples_requested = OGG_BUF_SIZE;
	if (last_read > 0)
	{
		pcm_count -= last_read;
		if (pcm_count < 0)
			pcm_count = 0;
		memmove(ogg_sound_buf, ogg_sound_buf + last_read, pcm_count);
		pcm_ptr = ogg_sound_buf + pcm_count;
	}
	long pcm_decoded = 0;
	while (pcm_count < samples_requested)
	{
		int room = OGG_BUF_SIZE - pcm_count;
		if (room > 4096)
			room = 4096;
		pcm_decoded = ov_read(&vf, (char*) pcm_ptr, room, 0, 2, 1, &current_section);
		if (pcm_decoded == 0)
		{
			if (ov_raw_seek(&vf, 0) >= 0)
				pcm_decoded = ov_read(&vf, (char*) pcm_ptr, room, 0, 2, 1, &current_section);
		}
		if (pcm_decoded <= 0)
			break;
		pcm_count += pcm_decoded;
		pcm_ptr += pcm_decoded;
	}
	*samples_returned = pcm_count > samples_requested ? samples_requested : pcm_count;
	last_read = *samples_returned;
	return *samples_returned ? ogg_sound_buf : NULL;
}

/* ---------------------------------------------------------------------
   Settings on the VMU */

bool FindFirstVMU(char* outPath)
{
	file_t fpd = fs_open("/vmu", O_DIR | O_RDONLY);
	if (fpd == FILEHND_INVALID)
		return false;
	const dirent_t* dirinfo;
	while ((dirinfo = fs_readdir(fpd)) && dirinfo->name[0] == '.')
		;
	bool ok = false;
	if (dirinfo)
	{
		sprintf(outPath, "/vmu/%s", dirinfo->name);
		ok = true;
	}
	fs_close(fpd);
	return ok;
}

static void restore_global_settings();

void SaveSettings()
{
	char vmu[64], path[128];
	if (!FindFirstVMU(vmu))
	{
		ShowMsg("No VMU found");
		return;
	}
	bool had_game = game_override;
	GameSettings keep;
	if (had_game)
	{
		/* save the global values, not the ones of the running game */
		keep.skip = frameskip_setting; keep.frame_mix = frame_mix;
		keep.color_fix = color_fix; keep.layout = button_layout;
		keep.sprite_limit = opt_sprite_limit;
		frameskip_setting = global_gs.skip; frame_mix = global_gs.frame_mix;
		color_fix = global_gs.color_fix; button_layout = global_gs.layout;
		opt_sprite_limit = global_gs.sprite_limit;
	}
	SDreamAdvanceSettings s;
	memset(&s, 0, sizeof(s));
	s.version = SETTINGS_VERSION;
	s.screen_x1 = screen_adjustments.x1; s.screen_y1 = screen_adjustments.y1;
	s.screen_x2 = screen_adjustments.x2; s.screen_y2 = screen_adjustments.y2;
	s.screen_xscale = screen_adjustments.xscale; s.screen_yscale = screen_adjustments.yscale;
	s.bilinear_filtering = bilinear_filtering;
	s.use_analog = use_analog;
	s.frameskip = frameskip_setting;
	s.show_fps = show_fps;
	strcpy(s.theme_dir, theme_dir);
	s.auto_save_sram = auto_save_sram;
	s.sound_enabled = sound_enabled;
	s.menu_music = menu_music;
	s.scanlines = scanlines_level;
	s.aspect = aspect_mode;
	s.frame_mix = frame_mix;
	s.color_fix = color_fix;
	s.layout = button_layout;
	s.sprite_limit = opt_sprite_limit;
	s.bios = bios_choice;
	s.boot_intro = boot_bios_intro;
	s.interpreter = use_dynarec ? 0 : 1;
	if (had_game)
	{
		frameskip_setting = keep.skip; frame_mix = keep.frame_mix;
		color_fix = keep.color_fix; button_layout = keep.layout;
		opt_sprite_limit = keep.sprite_limit;
	}
	sprintf(path, "%s/" SETTINGS_FILE, vmu);
	FILE* fp = fopen(path, "wb");
	if (!fp || fwrite(&s, sizeof(s), 1, fp) != 1)
	{
		if (fp)
			fclose(fp);
		ShowMsg("Error writing settings on the VMU");
		return;
	}
	fclose(fp);
	ShowMsg("Settings saved to the VMU");
}

void LoadSettings()
{
	char vmu[64], path[128];
	if (!FindFirstVMU(vmu))
		return;
	sprintf(path, "%s/" SETTINGS_FILE, vmu);
	FILE* fp = fopen(path, "rb");
	if (!fp)
		return;
	SDreamAdvanceSettings s;
	memset(&s, 0, sizeof(s));
	size_t n = fread(&s, 1, sizeof(s), fp);
	fclose(fp);
	if (n < sizeof(s) || s.version != SETTINGS_VERSION)
		return;
	screen_adjustments.x1 = s.screen_x1; screen_adjustments.y1 = s.screen_y1;
	screen_adjustments.x2 = s.screen_x2; screen_adjustments.y2 = s.screen_y2;
	screen_adjustments.xscale = s.screen_xscale; screen_adjustments.yscale = s.screen_yscale;
	aspect_mode = s.aspect <= 2 ? s.aspect : 0;
	bilinear_filtering = s.bilinear_filtering;
	use_analog = s.use_analog;
	frameskip_setting = s.frameskip <= 5 ? s.frameskip : 0;
	show_fps = s.show_fps;
	s.theme_dir[sizeof(s.theme_dir) - 1] = 0;
	strcpy(theme_dir, s.theme_dir);
	auto_save_sram = s.auto_save_sram;
	sound_enabled = s.sound_enabled;
	menu_music = s.menu_music;
	scanlines_level = s.scanlines <= 3 ? s.scanlines : 0;
	frame_mix = s.frame_mix;
	color_fix = s.color_fix;
	button_layout = s.layout ? 1 : 0;
	opt_sprite_limit = s.sprite_limit;
	bios_choice = s.bios <= 2 ? s.bios : 0;
	boot_bios_intro = s.boot_intro;
	use_dynarec = !s.interpreter;
}

/* ---------------------------------------------------------------------
   Video: the GBA picture (240x160 RGB565, pitch 256) goes into a ring of
   256x256 textures, drawn as one quad. */

static pvr_init_params_t pvr_params =
{
	{ PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0 },
	512 * 1024,
	0, 0, 0
};

#define TEX_RING 4
static pvr_ptr_t gba_tex[TEX_RING];
static pvr_poly_hdr_t hdr_op[2][TEX_RING];     /* [bilinear][i] opaque */
static pvr_poly_hdr_t hdr_tr[2][TEX_RING];     /* translucent (menus) */
static pvr_poly_hdr_t hdr_blend[2][TEX_RING];  /* vertex alpha (frame mix) */
int texture_index = 0;
static bool have_picture = false;

static void texture_init()
{
	pvr_poly_cxt_t poly;
	for (int i = 0; i < TEX_RING; ++i)
	{
		gba_tex[i] = pvr_mem_malloc(256 * 256 * 2);
		memset((void*) gba_tex[i], 0, 256 * 256 * 2);
		for (int f = 0; f < 2; ++f)
		{
			pvr_filter_mode_t filt = f ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE;
			pvr_poly_cxt_txr(&poly, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 256, 256, gba_tex[i], filt);
			pvr_poly_compile(&hdr_op[f][i], &poly);
			pvr_poly_cxt_txr(&poly, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 256, 256, gba_tex[i], filt);
			pvr_poly_compile(&hdr_tr[f][i], &poly);
			poly.txr.env = PVR_TXRENV_MODULATEALPHA;
			pvr_poly_compile(&hdr_blend[f][i], &poly);
		}
	}
}

static void commit_quad(pvr_poly_hdr_t* hdr, float x1, float y1, float x2, float y2, uint32 color, float z)
{
	pvr_vertex_t v;
	const float u2 = (float) GBA_W / 256.0f, v2 = (float) GBA_H / 256.0f;
	pvr_prim(hdr, sizeof(pvr_poly_hdr_t));
	v.argb = color; v.oargb = 0; v.z = z;
	v.flags = PVR_CMD_VERTEX; v.x = x1; v.y = y2; v.u = 0; v.v = v2; pvr_prim(&v, sizeof(v));
	v.x = x1; v.y = y1; v.u = 0; v.v = 0; pvr_prim(&v, sizeof(v));
	v.x = x2; v.y = y2; v.u = u2; v.v = v2; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL; v.x = x2; v.y = y1; v.u = u2; v.v = 0; pvr_prim(&v, sizeof(v));
}

static void commit_screen(pvr_poly_hdr_t* hdr, uint32 color = 0xffffffff, float z = 10.0f)
{
	commit_quad(hdr, screen_adjustments.x1, screen_adjustments.y1,
		screen_adjustments.x2, screen_adjustments.y2, color, z);
}

static int last_tex() { return (texture_index - 1) & (TEX_RING - 1); }

/* Scanlines: translucent quad with a tiny repeating texture, one dark
   line per GBA line. */
static pvr_ptr_t scan_tex = NULL;
static pvr_poly_hdr_t scan_hdr;

static void scanlines_draw()
{
	if (!scanlines_level)
		return;
	if (!scan_tex)
	{
		scan_tex = pvr_mem_malloc(8 * 8 * 2);
		if (!scan_tex)
			return;
		uint16 px[64];
		for (int y = 0; y < 8; ++y)
			for (int x = 0; x < 8; ++x)
				px[y * 8 + x] = (y & 1) ? 0xf000 : 0x0000;
		pvr_txr_load_ex(px, scan_tex, 8, 8, PVR_TXRLOAD_16BPP);
		pvr_poly_cxt_t c;
		pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444, 8, 8, scan_tex, PVR_FILTER_BILINEAR);
		c.gen.culling = PVR_CULLING_NONE;
		c.txr.env = PVR_TXRENV_MODULATEALPHA;
		c.txr.uv_clamp = PVR_UVCLAMP_NONE;
		pvr_poly_compile(&scan_hdr, &c);
	}
	static const uint8 alpha[4] = { 0, 0x50, 0x80, 0xb8 };
	uint32 argb = ((uint32) alpha[scanlines_level & 3] << 24) | 0xffffff;
	float x0 = screen_adjustments.x1, x1 = screen_adjustments.x2;
	float y0 = screen_adjustments.y1, y1 = screen_adjustments.y2;
	float vmax = GBA_H * 2.0f / 8.0f;
	pvr_prim(&scan_hdr, sizeof(scan_hdr));
	pvr_vertex_t v;
	v.oargb = 0; v.argb = argb; v.z = 30.0f;
	v.flags = PVR_CMD_VERTEX; v.x = x0; v.y = y1; v.u = 0; v.v = vmax; pvr_prim(&v, sizeof(v));
	v.x = x0; v.y = y0; v.u = 0; v.v = 0; pvr_prim(&v, sizeof(v));
	v.x = x1; v.y = y1; v.u = 1; v.v = vmax; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL; v.x = x1; v.y = y0; v.u = 1; v.v = 0; pvr_prim(&v, sizeof(v));
}

/* FPS counter: pictures shown, GBA frames emulated, sound on time */
static uint32 fps_frames_shown = 0, fps_frames_emulated = 0;
static uint32 fps_snd_req = 0, fps_snd_under = 0;
static uint64 fps_window_start = 0;
static char fps_text[48] = "";

static void fps_update()
{
	uint64 now = timer_ms_gettime64();
	if (fps_window_start == 0)
		fps_window_start = now;
	uint64 elapsed = now - fps_window_start;
	if (elapsed >= 1000)
	{
		unsigned shown = (unsigned) (fps_frames_shown * 1000ull / elapsed);
		unsigned emu = (unsigned) (fps_frames_emulated * 1000ull / elapsed);
		unsigned snd = fps_snd_req ? (unsigned) (100ull * (fps_snd_req - fps_snd_under) / fps_snd_req) : 100;
		sprintf(fps_text, "%u fps  emu %u/60  snd %u%%", shown, emu, snd);
		fps_snd_req = fps_snd_under = 0;
		fps_frames_shown = fps_frames_emulated = 0;
		fps_window_start = now;
	}
}

static void fps_draw()
{
	if (!fps_text[0])
		return;
	float oldsize = cxt->size;
	cxt->size = 24.0f;
	point_t pos;
	pos.x = 12; pos.y = 470; pos.z = 50;
	DrawStringWithBorder(fps_text, cxt, pos, 0xffffff00, PVR_PACK_COLOR(1.0f, 0, 0, 0));
	cxt->size = oldsize;
}

/* libretro video callback: data NULL = frame skipped by request */
static void video_refresh(const void* data, unsigned width, unsigned height, size_t pitch)
{
	++fps_frames_emulated;
	if (show_fps)
		fps_update();
	if (!data)
		return;
	/* The PVR takes a new scene only once the previous one has started
	   rendering: drop the picture rather than stall the emulation. */
	if (pvr_check_ready() != 0)
		return;
	++fps_frames_shown;
	/* pitch is 512 bytes, the texture is 256 pixels wide: one copy */
	sq_cpy(gba_tex[texture_index], (void*) data, 256 * 2 * GBA_H);
	have_picture = true;
	int f = bilinear_filtering ? 1 : 0;
	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	commit_screen(&hdr_op[f][texture_index]);
	pvr_list_finish();
	if (show_fps || scanlines_level || frame_mix)
	{
		pvr_list_begin(PVR_LIST_TR_POLY);
		if (frame_mix)
			commit_screen(&hdr_blend[f][last_tex()], 0x80ffffff, 11.0f);
		scanlines_draw();
		if (show_fps)
			fps_draw();
		pvr_list_finish();
	}
	pvr_scene_finish();
	texture_index = (texture_index + 1) & (TEX_RING - 1);
}

/* ---------------------------------------------------------------------
   Sound: the core gives one frame of samples at the end of each
   emulated frame; they go into a ring that the AICA stream reads. A
   small thread keeps the AICA buffer filled while a frame is emulated
   (a slow frame would otherwise run it dry). */

#define SND_RING_FRAMES 8192
static int16 snd_ring[SND_RING_FRAMES * 2] __attribute__ ((aligned (32)));
static volatile uint32 snd_wr = 0, snd_rd = 0;
#define SND_OUT_SIZE (16 * 1024)
static uint8 snd_out[SND_OUT_SIZE] __attribute__ ((aligned (32)));
static int16 snd_last_l = 0, snd_last_r = 0;
static volatile bool snd_thread_run = false;
static kthread_t* snd_thread = NULL;
static bool game_sound_on = false;

static inline uint32 snd_level() { return snd_wr - snd_rd; }
static inline uint32 snd_frame_samples() { return SOUND_RATE * GBA_FRAME_US / 1000000; }
static inline uint32 snd_target() { return 3 * snd_frame_samples(); }

static size_t audio_batch(const int16_t* data, size_t frames)
{
	size_t n = frames;
	/* never overwrite what has not been played yet */
	if (snd_level() + n > SND_RING_FRAMES)
		n = SND_RING_FRAMES - snd_level();
	uint32 w = snd_wr;
	for (size_t k = 0; k < n; ++k)
	{
		uint32 i = (w + k) & (SND_RING_FRAMES - 1);
		snd_ring[i * 2] = data[k * 2];
		snd_ring[i * 2 + 1] = data[k * 2 + 1];
	}
	snd_wr = w + n;
	return frames;
}

static void audio_sample(int16_t l, int16_t r)
{
	int16_t s[2] = { l, r };
	audio_batch(s, 1);
}

static void* game_get_sound(int bytes_requested, int* bytes_returned)
{
	int frames = bytes_requested / 4;
	if (frames > SND_OUT_SIZE / 4)
		frames = SND_OUT_SIZE / 4;
	int16* out = (int16*) snd_out;
	/* latency guard: far too much waiting, jump back to the target */
	if (snd_level() > 3 * snd_target() + (uint32) frames)
		snd_rd = snd_wr - (snd_target() + frames);
	int avail = (int) snd_level();
	int n = avail < frames ? avail : frames;
	uint32 r = snd_rd;
	for (int k = 0; k < n; ++k)
	{
		uint32 i = (r + k) & (SND_RING_FRAMES - 1);
		out[k * 2] = snd_ring[i * 2];
		out[k * 2 + 1] = snd_ring[i * 2 + 1];
	}
	snd_rd = r + n;
	if (n > 0)
	{
		snd_last_l = out[n * 2 - 2];
		snd_last_r = out[n * 2 - 1];
	}
	fps_snd_req += frames;
	if (n < frames)
		fps_snd_under += frames - n;
	for (int k = n; k < frames; ++k)   /* underrun: hold, click-free */
	{
		out[k * 2] = snd_last_l;
		out[k * 2 + 1] = snd_last_r;
	}
	*bytes_returned = frames * 4;
	return snd_out;
}

static void* snd_thread_fn(void*)
{
	while (snd_thread_run)
	{
		scherzo_snd_stream_poll();
		thd_sleep(4);
	}
	return NULL;
}

static void game_sound_start()
{
	snd_wr = snd_rd = 0;
	snd_last_l = snd_last_r = 0;
	memset(snd_out, 0, sizeof(snd_out));
	if (!sound_enabled)
		return;
	scherzo_snd_stream_init(game_get_sound);
	scherzo_snd_stream_start(SOUND_RATE, 1);
	game_sound_on = true;
	snd_thread_run = true;
	snd_thread = thd_create(0, snd_thread_fn, NULL);
	if (snd_thread)
		thd_set_prio(snd_thread, PRIO_DEFAULT - 1);
}

static void game_sound_stop()
{
	if (snd_thread)
	{
		snd_thread_run = false;
		thd_join(snd_thread, NULL);
		snd_thread = NULL;
	}
	if (game_sound_on)
	{
		scherzo_snd_stream_stop();
		scherzo_snd_stream_shutdown();
		game_sound_on = false;
	}
}

/* ---------------------------------------------------------------------
   Frame pacing. With sound, the AICA clock is the master: after each
   frame we wait while more than the target is queued. Emulation behind
   (ring low) means the next frame is not drawn (auto frameskip). Without
   sound, the SH4 timer paces at 59.73 Hz. */

static uint64 next_frame_us = 0;
static uint32 skipped_in_row = 0;
static uint32 fixed_skip_counter = 0;

static void pace_frame()
{
	bool behind;
	if (game_sound_on)
	{
		uint32 target = snd_target();
		while (snd_level() > target)
			thd_sleep(1);
		behind = snd_level() < snd_frame_samples();
	}
	else
	{
		uint64 now = timer_us_gettime64();
		if (next_frame_us == 0 || now > next_frame_us + 200000)
			next_frame_us = now;     /* far behind: don't try to catch up */
		next_frame_us += GBA_FRAME_US;
		behind = now > next_frame_us;
		while (timer_us_gettime64() < next_frame_us)
			thd_sleep(1);
	}
	if (frameskip_setting)
	{
		/* fixed: draw 1 frame out of frameskip_setting + 1 */
		dc_skip_this_frame = (fixed_skip_counter++ % (frameskip_setting + 1)) != 0;
	}
	else if (behind && skipped_in_row < 4)
	{
		dc_skip_this_frame = 1;
		++skipped_in_row;
	}
	else
	{
		dc_skip_this_frame = 0;
		skipped_in_row = 0;
	}
}

/* ---------------------------------------------------------------------
   Input */

static uint32 pad_mask = 0;   /* libretro joypad bitmask */
static void input_poll() { }

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (port != 0 || device != RETRO_DEVICE_JOYPAD)
		return 0;
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		return (int16_t) pad_mask;
	return (pad_mask >> id) & 1;
}

/* ---------------------------------------------------------------------
   libretro environment: core options are answered from our settings */

static bool options_changed = true;

static const char* option_value(const char* key)
{
	if (!strcmp(key, "gpsp_drc")) return use_dynarec ? "enabled" : "disabled";
	if (!strcmp(key, "gpsp_bios")) return bios_choice == 1 ? "builtin" : bios_choice == 2 ? "official" : "auto";
	if (!strcmp(key, "gpsp_boot_mode")) return boot_bios_intro ? "bios" : "game";
	if (!strcmp(key, "gpsp_frameskip")) return "disabled";
	if (!strcmp(key, "gpsp_color_correction")) return color_fix ? "enabled" : "disabled";
	if (!strcmp(key, "gpsp_frame_mixing")) return "disabled";   /* done by the PVR */
	if (!strcmp(key, "gpsp_sprlim")) return opt_sprite_limit ? "disabled" : "enabled";
	if (!strcmp(key, "gpsp_sound_rate")) return "32768";
	if (!strcmp(key, "gpsp_rtc")) return "auto";
	if (!strcmp(key, "gpsp_rumble")) return "disabled";
	if (!strcmp(key, "gpsp_serial")) return "disabled";
	if (!strcmp(key, "gpsp_rtc_time_source")) return "system";
	return NULL;
}

static char system_dir[64] = "/cd/bios";

static void core_log(enum retro_log_level level, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
}

static bool environment(unsigned cmd, void* data)
{
	switch (cmd)
	{
	case RETRO_ENVIRONMENT_GET_VARIABLE:
	{
		struct retro_variable* var = (struct retro_variable*) data;
		var->value = option_value(var->key);
		return var->value != NULL;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool*) data = options_changed;
		options_changed = false;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return *(enum retro_pixel_format*) data == RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char**) data = system_dir;
		return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback*) data)->log = core_log;
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
	case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
	{
		const struct retro_message* m = (const struct retro_message*) data;
		printf("core: %s\n", m->msg);
		return true;
	}
	default:
		return false;
	}
}

/* BIOS: gba_bios.bin on the SD card (dreamadvance/bios) or the disc
   (/cd/bios). Without it gpSP uses its built-in open-source BIOS. */
static void choose_system_dir()
{
	strcpy(system_dir, "/cd/bios");
	if (storage_is_sd() && storage_file_exists(SD_ROOT "/bios/gba_bios.bin"))
		strcpy(system_dir, SD_ROOT "/bios");
}

/* ---------------------------------------------------------------------
   Game cartridge saves (SRAM / Flash / EEPROM) */

static uint32 backup_size()
{
	switch (backup_type)
	{
	case 0: return 32 * 1024;                                  /* SRAM */
	case 1: return (flash_bank_cnt >= 2 ? 128 : 64) * 1024;    /* Flash */
	case 2: return eeprom_size ? eeprom_size * 512 : 512;  /* EEPROM */
	default: return 0;    /* not used yet by the game */
	}
}

static uint32 backup_checksum = 0;

static uint32 backup_sum()
{
	uint32 n = backup_size();
	return n ? crc32(0L, gamepak_backup, n) : 0;
}

static void backup_path(char* out, size_t out_size)
{
	char base[200], name[240];
	storage_rom_basename(rom_filename, base, sizeof(base));
	snprintf(name, sizeof(name), "%s.sav", base);
	storage_path(out, out_size, "saves", name);
}

/* gzip a buffer to a file */
static bool write_gz(const char* path, const void* data, uint32 size, int level)
{
	char mode[4] = { 'w', 'b', (char) ('0' + level), 0 };
	gzFile f = gzopen(path, mode);
	if (!f)
		return false;
	bool ok = gzwrite(f, data, size) == (int) size;
	return (gzclose(f) == Z_OK) && ok;
}

static int read_gz(const char* path, void* data, uint32 size)
{
	gzFile f = gzopen(path, "rb");
	if (!f)
		return -1;
	int n = gzread(f, data, size);
	gzclose(f);
	return n;
}

/* SD card: <root>/saves/<game>.sav (raw, like other emulators).
   No SD card: the first VMU, compressed (name A<crc>.SAV). */
static bool save_backup(bool quiet)
{
	uint32 n = backup_size();
	if (!game_loaded || !n)
		return false;
	bool ok;
	if (storage_is_sd())
	{
		char path[0x200];
		backup_path(path, sizeof(path));
		FILE* fp = fopen(path, "wb");
		ok = fp && fwrite(gamepak_backup, 1, n, fp) == n;
		if (fp)
			fclose(fp);
		storage_sync();
	}
	else
	{
		char vmu[64], path[128];
		if (!FindFirstVMU(vmu))
			return false;
		sprintf(path, "/ram/backup.tmp");
		ok = write_gz(path, gamepak_backup, n, 9);
		if (ok)
		{
			char base[200];
			storage_rom_basename(rom_filename, base, sizeof(base));
			ok = vmustate_save(path, rom_crc, 0, base);
		}
		fs_unlink(path);
	}
	if (ok)
		backup_checksum = backup_sum();
	if (!quiet)
		ShowMsg(ok ? "Game save written" : "Could not write the game save");
	return ok;
}

static void load_backup()
{
	if (storage_is_sd())
	{
		char path[0x200];
		backup_path(path, sizeof(path));
		FILE* fp = fopen(path, "rb");
		if (fp)
		{
			fread(gamepak_backup, 1, sizeof(gamepak_backup), fp);
			fclose(fp);
			return;
		}
	}
	if (vmustate_exists(rom_crc, 0))
	{
		const char* tmp = "/ram/backup.tmp";
		if (vmustate_load(rom_crc, 0, tmp))
			read_gz(tmp, gamepak_backup, sizeof(gamepak_backup));
		fs_unlink(tmp);
	}
}

/* Auto save: once a second, look whether the game changed its save and
   write it (SD card at once; VMU only from the menus, it is slow). */
static uint32 autosave_counter = 0;
static bool backup_dirty = false;

static void autosave_check()
{
	if (!auto_save_sram || ++autosave_counter < 60)
		return;
	autosave_counter = 0;
	uint32 s = backup_sum();
	if (s == backup_checksum)
		return;
	if (storage_is_sd())
	{
		save_backup(true);
		backup_dirty = false;
	}
	else
		backup_dirty = true;
}

static void flush_backup_if_dirty()
{
	if (game_loaded && (backup_dirty || (auto_save_sram && backup_sum() != backup_checksum)))
	{
		save_backup(true);
		backup_dirty = false;
	}
}

/* ---------------------------------------------------------------------
   Save states (gpSP state, gzip): SD card or VMU */

static uint8* state_buf = NULL;
static size_t state_size = 0;

static bool state_alloc()
{
	if (state_buf)
		return true;
	state_size = retro_serialize_size();
	state_buf = (uint8*) malloc(state_size);
	return state_buf != NULL;
}

static void state_free()
{
	free(state_buf);
	state_buf = NULL;
}

static void state_path(int slot, char* out, size_t out_size)
{
	char base[200], name[240];
	storage_rom_basename(rom_filename, base, sizeof(base));
	snprintf(name, sizeof(name), "%s.st%d", base, slot);
	storage_path(out, out_size, "states", name);
}

static bool states_on_vmu() { return !storage_is_sd() && vmustate_available(); }
#define VMU_STATE_TMP "/ram/vmustate.tmp"

static bool slot_used(int k)
{
	if (states_on_vmu())
		return vmustate_exists(rom_crc, k);
	char path[0x200];
	state_path(k, path, sizeof(path));
	return storage_file_exists(path);
}

static const char* states_place() { return states_on_vmu() ? "VMU" : storage_name(); }

static void fill_slot_choices(DCMenuItem* item)
{
	char ctemp[0x40];
	for (int k = 1; k <= 9; ++k)
	{
		sprintf(ctemp, slot_used(k) ? "%i*" : "%i", k);
		item->AddChoice(ctemp, k, k == last_state_slot);
	}
}

void OnChooseSaveSlot(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	char path[0x200], ctemp[0x300];
	last_state_slot = value;
	if (!state_alloc() || !retro_serialize(state_buf, state_size))
	{
		state_free();
		ShowMsg("Not enough memory for the state");
		return;
	}
	bool vmu = states_on_vmu();
	if (vmu)
		strcpy(path, VMU_STATE_TMP);
	else
		state_path(value, path, sizeof(path));
	bool ok = write_gz(path, state_buf, state_size, vmu ? 9 : 3);
	state_free();
	if (ok && vmu)
	{
		char base[200];
		storage_rom_basename(rom_filename, base, sizeof(base));
		ok = vmustate_save(path, rom_crc, value, base);
		fs_unlink(path);
		if (!ok)
		{
			ShowMsg("Not enough space on the VMU");
			return;
		}
	}
	if (ok)
	{
		storage_sync();
		sprintf(ctemp, "State %i saved (%s)", value, states_place());
		ShowMsg(ctemp);
		pMenu->Stop(true);
	}
	else
	{
		sprintf(ctemp, "Could not save state %i", value);
		ShowMsg(ctemp);
	}
}

void OnSaveState(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCMenu m(cxt, pMenu);
	m.force_callback_on_select = true;
	DCMenuItem* it = m.AddItem("Save to slot:", OnChooseSaveSlot);
	it->choice_style = CHOICE_STYLE_BELOW;
	fill_slot_choices(it);
	m.Run();
}

void OnChooseLoadSlot(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	char path[0x200], ctemp[0x300];
	last_state_slot = value;
	if (!slot_used(value))
	{
		sprintf(ctemp, "Slot %i is empty", value);
		ShowMsg(ctemp);
		return;
	}
	bool vmu = states_on_vmu();
	if (vmu)
	{
		strcpy(path, VMU_STATE_TMP);
		if (!vmustate_load(rom_crc, value, path))
		{
			ShowMsg("Could not read the state from the VMU");
			return;
		}
	}
	else
		state_path(value, path, sizeof(path));
	bool ok = state_alloc() && read_gz(path, state_buf, state_size) == (int) state_size
		&& retro_unserialize(state_buf, state_size);
	state_free();
	if (vmu)
		fs_unlink(path);
	sprintf(ctemp, ok ? "State %i loaded" : "Could not load state %i", value);
	ShowMsg(ctemp);
	if (ok)
		pMenu->Stop(true);
}

void OnLoadState(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCMenu m(cxt, pMenu);
	m.force_callback_on_select = true;
	DCMenuItem* it = m.AddItem("Load from slot:", OnChooseLoadSlot);
	it->choice_style = CHOICE_STYLE_BELOW;
	fill_slot_choices(it);
	m.Run();
}

/* ---------------------------------------------------------------------
   Screenshots and "Make Theme From Screen" (picture read back from the
   last texture) */

static void read_game_picture(uint16* out)   /* 240x160 RGB565 */
{
	const volatile uint16* t = (const volatile uint16*) gba_tex[last_tex()];
	for (int y = 0; y < GBA_H; ++y)
		for (int x = 0; x < GBA_W; ++x)
			out[y * GBA_W + x] = t[y * 256 + x];
}

static bool write_bmp(const char* path, const uint8* bgr, int w, int h)
{
	FILE* fp = fopen(path, "wb");
	if (!fp)
		return false;
	uint32 stride = (w * 3 + 3) & ~3, data = stride * h, v;
	uint8 head[54];
	memset(head, 0, sizeof(head));
	head[0] = 'B'; head[1] = 'M';
	v = 54 + data; memcpy(head + 2, &v, 4);
	v = 54; memcpy(head + 10, &v, 4);
	v = 40; memcpy(head + 14, &v, 4);
	v = w; memcpy(head + 18, &v, 4);
	v = h; memcpy(head + 22, &v, 4);
	head[26] = 1; head[28] = 24;
	v = data; memcpy(head + 34, &v, 4);
	bool ok = fwrite(head, 1, 54, fp) == 54;
	static uint8 pad[4] = { 0, 0, 0, 0 };
	for (int y = h - 1; y >= 0 && ok; --y)
	{
		ok = fwrite(bgr + y * w * 3, 1, w * 3, fp) == (size_t) (w * 3);
		if (ok && stride > (uint32) w * 3)
			ok = fwrite(pad, 1, stride - w * 3, fp) == stride - w * 3;
	}
	return (fclose(fp) == 0) && ok;
}

static inline void rgb565_to_bgr(uint16 c, uint8* p)
{
	p[0] = ((c & 0x1f) << 3) | ((c & 0x1f) >> 2);
	p[1] = (((c >> 5) & 0x3f) << 2) | (((c >> 5) & 0x3f) >> 4);
	p[2] = ((c >> 11) << 3) | ((c >> 11) >> 2);
}

void OnScreenshot(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	/* buffers taken only while saving: RAM is short with a big ROM */
	uint16* pic = (uint16*) malloc(GBA_W * GBA_H * 2);
	uint8* bgr = (uint8*) malloc(GBA_W * GBA_H * 3);
	if (!pic || !bgr)
	{
		free(pic);
		free(bgr);
		ShowMsg("Not enough memory");
		return;
	}
	read_game_picture(pic);
	for (int i = 0; i < GBA_W * GBA_H; ++i)
		rgb565_to_bgr(pic[i], bgr + i * 3);
	free(pic);
	char base[200], name[240], path[0x200], ctemp[0x300];
	storage_rom_basename(rom_filename, base, sizeof(base));
	for (int n = 1; n <= 999; ++n)
	{
		snprintf(name, sizeof(name), "%s-%03d.bmp", base, n);
		storage_path(path, sizeof(path), "screens", name);
		if (storage_file_exists(path))
			continue;
		bool ok = write_bmp(path, bgr, GBA_W, GBA_H);
		free(bgr);
		bgr = NULL;
		if (ok)
		{
			storage_sync();
			sprintf(ctemp, "Screenshot %03d saved (%s)", n, storage_name());
		}
		else
			sprintf(ctemp, "Could not save screenshot");
		ShowMsg(ctemp);
		if (ok)
			pMenu->Stop(true);
		return;
	}
	free(bgr);
	ShowMsg("Too many screenshots for this game");
}

static const char* screen_theme_xml =
	"<THEME>\n"
	"	<LOAD_ROM_IMAGE file=\"Loading.bmp\"/>\n"
	"	<MAIN_SCREEN background=\"Main.bmp\">\n"
	"		<TITLE text=\"MAIN MENU\" x=\"56\" y=\"34\" color=\"FFD23C\" border=\"000000\" size=\"34\"/>\n"
	"		<MENU x=\"60\" y=\"106\" max_width=\"264\" max_height=\"328\" color=\"FFFFFF\" selected_color=\"FFD23C\" border=\"000000\" font_size=\"28\"/>\n"
	"		<PAUSED_MINI x=\"372\" y=\"170\" width=\"224\" height=\"150\"/>\n"
	"	</MAIN_SCREEN>\n"
	"	<OPTIONS_SCREEN background=\"Options.bmp\">\n"
	"		<TITLE text=\"OPTIONS\" x=\"56\" y=\"34\" color=\"FFD23C\" border=\"000000\" size=\"34\"/>\n"
	"		<MENU x=\"60\" y=\"102\" max_width=\"524\" max_height=\"332\" color=\"FFFFFF\" selected_color=\"FFD23C\" border=\"000000\" font_size=\"26\"/>\n"
	"	</OPTIONS_SCREEN>\n"
	"	<CONTROLLER_SCREEN background=\"Options.bmp\">\n"
	"		<TITLE text=\"CONTROLLERS\" x=\"56\" y=\"34\" color=\"FFD23C\" border=\"000000\" size=\"34\"/>\n"
	"		<MENU x=\"60\" y=\"102\" max_width=\"524\" max_height=\"332\" color=\"FFFFFF\" selected_color=\"FFD23C\" border=\"000000\" font_size=\"26\"/>\n"
	"	</CONTROLLER_SCREEN>\n"
	"	<THEME_SCREEN background=\"Options.bmp\">\n"
	"		<TITLE text=\"THEMES\" x=\"56\" y=\"34\" color=\"FFD23C\" border=\"000000\" size=\"34\"/>\n"
	"		<MENU x=\"60\" y=\"102\" max_width=\"524\" max_height=\"332\" color=\"FFFFFF\" selected_color=\"FFD23C\" border=\"000000\" font_size=\"26\"/>\n"
	"	</THEME_SCREEN>\n"
	"	<ROM_SCREEN background=\"RomSelect.bmp\" folder_color=\"FFD23C\">\n"
	"		<TITLE text=\"LOAD GAME\" x=\"56\" y=\"34\" color=\"FFD23C\" border=\"000000\" size=\"34\"/>\n"
	"		<MENU x=\"48\" y=\"100\" max_width=\"288\" max_height=\"338\" color=\"FFFFFF\" selected_color=\"FFD23C\" border=\"000000\" font_size=\"22\"/>\n"
	"		<BOXART x=\"372\" y=\"96\" width=\"224\" height=\"344\"/>\n"
	"	</ROM_SCREEN>\n"
	"</THEME>\n";

static void theme_panel(uint8* img, int x0, int y0, int x1, int y1, int keep256)
{
	x0 /= 2; y0 /= 2; x1 /= 2; y1 /= 2;
	for (int y = y0; y <= y1 && y < 240; ++y)
		for (int x = x0; x <= x1 && x < 320; ++x)
		{
			uint8* p = img + (y * 320 + x) * 3;
			bool edge = x == x0 || x == x1 || y == y0 || y == y1;
			for (int c = 0; c < 3; ++c)
				p[c] = edge ? 255 : (uint8) (p[c] * keep256 >> 8);
		}
}

static void darken_title(uint8* img)
{
	for (int i = 0; i < 37 * 320 * 3; ++i)
		img[i] = img[i] * 90 >> 8;
	for (int x = 0; x < 320; ++x)
	{
		uint8* p = img + (37 * 320 + x) * 3;
		p[0] = 255; p[1] = 120; p[2] = 90;
	}
}

static void copy_file(const char* src, const char* dst)
{
	FILE* a = fopen(src, "rb");
	if (!a)
		return;
	FILE* b = fopen(dst, "wb");
	if (b)
	{
		char buf[512];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), a)) > 0)
			fwrite(buf, 1, n, b);
		fclose(b);
	}
	fclose(a);
}

void OnMakeTheme(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	if (!storage_is_sd())
	{
		ShowMsg("Needs an SD card");
		return;
	}
	const int img_size = 320 * 240 * 3;
	uint16* pic = (uint16*) malloc(GBA_W * GBA_H * 2);
	uint8* base = (uint8*) malloc(img_size);
	uint8* img = (uint8*) malloc(img_size);
	if (!pic || !base || !img)
	{
		free(pic); free(base); free(img);
		ShowMsg("Not enough memory");
		return;
	}
	read_game_picture(pic);
	for (int y = 0; y < 240; ++y)
		for (int x = 0; x < 320; ++x)
			rgb565_to_bgr(pic[(y * GBA_H / 240) * GBA_W + x * GBA_W / 320], base + (y * 320 + x) * 3);
	free(pic);
	char game[200], name[64], dir[160], path[220];
	storage_rom_basename(rom_filename, game, sizeof(game));
	int n = 0;
	for (const char* g = game; *g && n < 40; ++g)
		name[n++] = (isalnum((unsigned char) *g) || *g == ' ' || *g == '-') ? *g : '_';
	name[n] = 0;
	fs_mkdir(SD_ROOT "/themes");
	snprintf(dir, sizeof(dir), SD_ROOT "/themes/%s", name);
	fs_mkdir(dir);
	bool ok = true;
	memcpy(img, base, img_size);
	darken_title(img);
	theme_panel(img, 40, 84, 340, 452, 100);
	theme_panel(img, 364, 162, 604, 334, 60);
	snprintf(path, sizeof(path), "%s/Main.bmp", dir);
	ok = write_bmp(path, img, 320, 240) && ok;
	memcpy(img, base, img_size);
	darken_title(img);
	theme_panel(img, 40, 84, 600, 452, 100);
	snprintf(path, sizeof(path), "%s/Options.bmp", dir);
	ok = write_bmp(path, img, 320, 240) && ok;
	memcpy(img, base, img_size);
	darken_title(img);
	theme_panel(img, 32, 84, 348, 452, 100);
	theme_panel(img, 360, 84, 608, 452, 100);
	snprintf(path, sizeof(path), "%s/RomSelect.bmp", dir);
	ok = write_bmp(path, img, 320, 240) && ok;
	snprintf(path, sizeof(path), "%s/splash.bmp", dir);
	ok = write_bmp(path, base, 320, 240) && ok;
	for (int i = 0; i < 320 * 240 * 3; ++i)
		img[i] = base[i] * 150 >> 8;
	snprintf(path, sizeof(path), "%s/Loading.bmp", dir);
	ok = write_bmp(path, img, 320, 240) && ok;
	snprintf(path, sizeof(path), "%s/theme.xml", dir);
	FILE* fp = fopen(path, "wb");
	ok = fp && fputs(screen_theme_xml, fp) >= 0 && ok;
	if (fp)
		fclose(fp);
	snprintf(path, sizeof(path), "%s/folder.bmp", dir);
	copy_file("/cd/themes/default/folder.bmp", path);
	snprintf(path, sizeof(path), "%s/rom.bmp", dir);
	copy_file("/cd/themes/default/rom.bmp", path);
	char music[0x200];
	snprintf(music, sizeof(music), "%s/music.ogg", theme_root());
	snprintf(path, sizeof(path), "%s/music.ogg", dir);
	if (strcmp(music, path) != 0)
		copy_file(music, path);
	free(base);
	free(img);
	storage_sync();
	ShowMsg(ok ? "Theme saved: Main Menu > Change Theme" : "Could not write the theme");
}

/* ---------------------------------------------------------------------
   Per-game settings (frameskip, frame mixing, colours, buttons, sprite
   limit), saved by ROM key. */

static void restore_global_settings()
{
	if (!game_override)
		return;
	frameskip_setting = global_gs.skip;
	frame_mix = global_gs.frame_mix;
	color_fix = global_gs.color_fix;
	button_layout = global_gs.layout;
	opt_sprite_limit = global_gs.sprite_limit;
	game_override = false;
	options_changed = true;
}

static void keep_global_settings()
{
	if (game_override)
		return;
	global_gs.skip = frameskip_setting;
	global_gs.frame_mix = frame_mix;
	global_gs.color_fix = color_fix;
	global_gs.layout = button_layout;
	global_gs.sprite_limit = opt_sprite_limit;
	game_override = true;
}

static void apply_game_settings()
{
	restore_global_settings();
	GameSettings g;
	if (!gamedata_get_game(rom_crc, &g) || !g.used)
		return;
	keep_global_settings();
	frameskip_setting = g.skip <= 5 ? g.skip : 0;
	frame_mix = g.frame_mix;
	color_fix = g.color_fix;
	button_layout = g.layout ? 1 : 0;
	opt_sprite_limit = g.sprite_limit;
	options_changed = true;
}

static void save_game_settings()
{
	keep_global_settings();
	GameSettings g;
	memset(&g, 0, sizeof(g));
	g.crc = rom_crc;
	g.skip = frameskip_setting;
	g.frame_mix = frame_mix;
	g.color_fix = color_fix;
	g.layout = button_layout;
	g.sprite_limit = opt_sprite_limit;
	g.used = 1;
	gamedata_set_game(g);
	options_changed = true;
}

void OnGameSkip(DCMenu* m, DCMenuItem* i, int v) { frameskip_setting = v; save_game_settings(); }
void OnGameMix(DCMenu* m, DCMenuItem* i, int v) { frame_mix = v; save_game_settings(); }
void OnGameColor(DCMenu* m, DCMenuItem* i, int v) { color_fix = v; save_game_settings(); }
void OnGameLayout(DCMenu* m, DCMenuItem* i, int v) { button_layout = v; save_game_settings(); }
void OnGameSprites(DCMenu* m, DCMenuItem* i, int v) { opt_sprite_limit = v; save_game_settings(); }

static void add_skip_choices(DCMenuItem* it)
{
	it->AddChoice("Auto", 0, frameskip_setting == 0);
	for (int k = 1; k <= 5; ++k)
	{
		char t[4];
		sprintf(t, "%d", k);
		it->AddChoice(t, k, frameskip_setting == k);
	}
}

void OnGameSettings(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	DCMenu m(cxt, pMenu);
	DCMenuItem* it = m.AddItem("Frameskip (this game)", OnGameSkip);
	add_skip_choices(it);
	it = m.AddItem("Frame Mixing (this game)", OnGameMix);
	it->AddChoice("Off", 0, !frame_mix);
	it->AddChoice("On", 1, frame_mix);
	it = m.AddItem("LCD Colours (this game)", OnGameColor);
	it->AddChoice("Raw", 0, !color_fix);
	it->AddChoice("GBA screen", 1, color_fix);
	it = m.AddItem("Buttons (this game)", OnGameLayout);
	it->AddChoice("By position", 0, button_layout == 0);
	it->AddChoice("By letter", 1, button_layout == 1);
	it = m.AddItem("Sprite Limit (this game)", OnGameSprites);
	it->AddChoice("GBA", 1, opt_sprite_limit);
	it->AddChoice("None", 0, !opt_sprite_limit);
	m.footer = "Saved automatically for this game";
	m.Run();
}

/* ---------------------------------------------------------------------
   In-game menu (L + R + Start) */

void InGameMenuDrawExtra(DCMenu* pMenu)
{
	if (have_picture)
		commit_screen(&hdr_tr[bilinear_filtering ? 1 : 0][last_tex()], IN_GAME_COLOR);
}

#define SCREEN_ADJUST_ANALOG_THRESHOLD		10
#define SCREEN_ADJUST_DIGITAL_THRESHOLD		3

void OnAdjustScreen(DCMenu* pMenu, DCMenuItem* pItem, int value)
{
	float x_accum = 0.0f, y_accum = 0.0f;
	int up_accum = 0, down_accum = 0, left_accum = 0, right_accum = 0;
	bool ingame = pItem->user_data != NULL && have_picture;
	const char* szAdjustMsg = "* Adjust Screen *";
	const char* szDPadMsg = "Move With D-Pad";
	const char* szAnalogMsg = "Resize With Analog Stick";
	float outleft, outup, outright, outdown;
	while (true)
	{
		pvr_wait_ready();
		pvr_scene_begin();
		if (ingame)
		{
			pvr_list_begin(PVR_LIST_OP_POLY);
			commit_screen(&hdr_op[bilinear_filtering ? 1 : 0][last_tex()]);
			pvr_list_finish();
		}
		float oldfontsize = cxt->size;
		cxt->size = cxt->size * screen_adjustments.yscale;
		point_t a, b, c;
		plx_fcxt_str_metrics(cxt, szAdjustMsg, &outleft, &outup, &outright, &outdown);
		a.x = ((640.0f * screen_adjustments.xscale) - outright) / 2 + screen_adjustments.x1;
		a.y = (((480.0f * screen_adjustments.yscale) - outup) / 2) - (outup + 10) + screen_adjustments.y1;
		a.z = 15;
		plx_fcxt_str_metrics(cxt, szDPadMsg, &outleft, &outup, &outright, &outdown);
		b.x = ((640.0f * screen_adjustments.xscale) - outright) / 2 + screen_adjustments.x1;
		b.y = (((480.0f * screen_adjustments.yscale) - outup) / 2) + screen_adjustments.y1;
		b.z = 15;
		plx_fcxt_str_metrics(cxt, szAnalogMsg, &outleft, &outup, &outright, &outdown);
		c.x = ((640.0f * screen_adjustments.xscale) - outright) / 2 + screen_adjustments.x1;
		c.y = (((480.0f * screen_adjustments.yscale) - outup) / 2) + (outup + 10) + screen_adjustments.y1;
		c.z = 15;
		cxt->size = oldfontsize;
		pvr_list_begin(PVR_LIST_TR_POLY);
		if (!ingame)
			background_texture.DrawFullscreen(10);
		/* frame around the picture area */
		uint32 white = 0xffffffff;
		DrawStringWithBorder(szAdjustMsg, cxt, a, white, PVR_PACK_COLOR(1.0f, 0, 0, 0));
		DrawStringWithBorder(szDPadMsg, cxt, b, white, PVR_PACK_COLOR(1.0f, 0, 0, 0));
		DrawStringWithBorder(szAnalogMsg, cxt, c, white, PVR_PACK_COLOR(1.0f, 0, 0, 0));
		pvr_list_finish();
		pvr_scene_finish();
		if (in_main_menu_system)
			scherzo_snd_stream_poll();
		DCController* controller = g_controllers;
		controller->Poll();
		if (controller->GetJoyX() < -SCREEN_ADJUST_ANALOG_THRESHOLD || controller->GetJoyX() > SCREEN_ADJUST_ANALOG_THRESHOLD)
			x_accum += ((float) controller->GetJoyX()) / 100;
		if (controller->GetJoyY() < -SCREEN_ADJUST_ANALOG_THRESHOLD || controller->GetJoyY() > SCREEN_ADJUST_ANALOG_THRESHOLD)
			y_accum += ((float) controller->GetJoyY()) / 100;
		if (x_accum > 1.0f) { ++screen_adjustments.x2; x_accum = 0.0f; }
		if (x_accum < -1.0f) { --screen_adjustments.x2; x_accum = 0.0f; }
		if (y_accum > 1.0f) { ++screen_adjustments.y2; y_accum = 0.0f; }
		if (y_accum < -1.0f) { --screen_adjustments.y2; y_accum = 0.0f; }
		if (controller->IsPressed(CONT_DPAD_UP) && ++up_accum > SCREEN_ADJUST_DIGITAL_THRESHOLD)
			{ --screen_adjustments.y1; --screen_adjustments.y2; up_accum = 0; }
		if (controller->IsPressed(CONT_DPAD_DOWN) && ++down_accum > SCREEN_ADJUST_DIGITAL_THRESHOLD)
			{ ++screen_adjustments.y1; ++screen_adjustments.y2; down_accum = 0; }
		if (controller->IsPressed(CONT_DPAD_LEFT) && ++left_accum > SCREEN_ADJUST_DIGITAL_THRESHOLD)
			{ --screen_adjustments.x1; --screen_adjustments.x2; left_accum = 0; }
		if (controller->IsPressed(CONT_DPAD_RIGHT) && ++right_accum > SCREEN_ADJUST_DIGITAL_THRESHOLD)
			{ ++screen_adjustments.x1; ++screen_adjustments.x2; right_accum = 0; }
		screen_adjustments.xscale = (((float) screen_adjustments.x2) - ((float) screen_adjustments.x1)) / 640.0f;
		screen_adjustments.yscale = (((float) screen_adjustments.y2) - ((float) screen_adjustments.y1)) / 480.0f;
		if (controller->JustPressed(CONT_A) || controller->JustPressed(CONT_B))
			break;
	}
	if (has_little)
	{
		adj_little_x = little_x; adj_little_y = little_y;
		adj_little_x2 = little_x2; adj_little_y2 = little_y2;
	}
}

void OnResume(DCMenu* pMenu, DCMenuItem* pMenuItem, int value) { pMenu->Stop(); }

void OnReset(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	retro_reset();
	pMenu->Stop();
}

void OnSaveSRAM(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	if (!backup_size())
		ShowMsg("This game has not saved yet");
	else
		save_backup(false);
}

void OnQuitToMainMenu(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	paused = true;
	pMenu->Stop(true);
}

void InGameMenu()
{
	DCMenu m(cxt);
	m.x = 50;
	m.y = 36;
	m.depth = 15;
	m.max_width = SCREEN_WIDTH;
	m.max_height = SCREEN_HEIGHT - MIN_Y;
	m.SetDrawExtraCallback(InGameMenuDrawExtra);
	m.AddItem("Resume Game", OnResume);
	m.AddItem("Save State", OnSaveState);
	m.AddItem("Load State", OnLoadState);
	m.AddItem("Screenshot", OnScreenshot);
	m.AddItem("Write Game Save", OnSaveSRAM);
	DCMenuItem* adjust_item = m.AddItem("Adjust Screen", OnAdjustScreen);
	adjust_item->user_data = (void*) 1;
	if (storage_is_sd())
		m.AddItem("Make Theme From Screen", OnMakeTheme);
	m.AddItem("Game Settings", OnGameSettings);
	m.AddItem("Reset Game", OnReset);
	m.AddItem("Quit to Main Menu", OnQuitToMainMenu);
	m.Run();
}

static bool combo_menu_pressed(DCController* c)
{
	return c->GetLTrig() > 128 && c->GetRTrig() > 128 && c->IsPressed(CONT_START);
}

static void wait_buttons_released(DCController* c)
{
	for (int n = 0; n < 120; ++n)
	{
		c->Poll();
		if (c->GetLTrig() < 64 && c->GetRTrig() < 64 && !c->IsPressed(CONT_START)
			&& !c->IsPressed(CONT_A) && !c->IsPressed(CONT_B))
			break;
		thd_sleep(16);
	}
}

static void OpenInGameMenu(DCController* c)
{
	game_sound_stop();
	wait_buttons_released(c);
	InGameMenu();
	flush_backup_if_dirty();
	wait_buttons_released(c);
	if (!paused)
		game_sound_start();
	next_frame_us = 0;
	just_entered_game = true;
}

/* Read the first pad into the libretro bitmask. */
static void ReadJoystick()
{
	pad_mask = 0;
	DCController* c = &g_controllers[0];
	if (!c->GetDevice())
	{
		/* pad plugged later */
		c->SetDevice(maple_enum_type(0, MAPLE_FUNC_CONTROLLER));
		if (!c->GetDevice())
			return;
	}
	c->Poll();
	if (combo_menu_pressed(c))
	{
		OpenInGameMenu(c);
		return;
	}
	if (just_entered_game && (c->IsPressed(CONT_A) || c->IsPressed(CONT_B)))
		return;
	just_entered_game = false;

	uint32 m = 0;
	bool up = c->IsPressed(CONT_DPAD_UP), down = c->IsPressed(CONT_DPAD_DOWN);
	bool left = c->IsPressed(CONT_DPAD_LEFT), right = c->IsPressed(CONT_DPAD_RIGHT);
	if (use_analog || true)
	{
		/* the stick always works too */
		up |= c->GetJoyY() < -ANALOG_THRESHOLD;
		down |= c->GetJoyY() > ANALOG_THRESHOLD;
		left |= c->GetJoyX() < -ANALOG_THRESHOLD;
		right |= c->GetJoyX() > ANALOG_THRESHOLD;
	}
	if (up) m |= 1 << RETRO_DEVICE_ID_JOYPAD_UP;
	if (down) m |= 1 << RETRO_DEVICE_ID_JOYPAD_DOWN;
	if (left) m |= 1 << RETRO_DEVICE_ID_JOYPAD_LEFT;
	if (right) m |= 1 << RETRO_DEVICE_ID_JOYPAD_RIGHT;
	if (button_layout == 0)
	{
		/* by position: Dreamcast A (bottom) = GBA B, B (right) = GBA A */
		if (c->IsPressed(CONT_A)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_B;
		if (c->IsPressed(CONT_B)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_A;
		if (c->IsPressed(CONT_X)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_Y;     /* turbo B */
	}
	else
	{
		/* by letter: A = GBA A, X = GBA B */
		if (c->IsPressed(CONT_A)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_A;
		if (c->IsPressed(CONT_X)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_B;
		if (c->IsPressed(CONT_B)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_X;     /* turbo A */
	}
	if (c->IsPressed(CONT_Y)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_SELECT;
	if (c->IsPressed(CONT_START)) m |= 1 << RETRO_DEVICE_ID_JOYPAD_START;
	if (c->GetLTrig() > 128) m |= 1 << RETRO_DEVICE_ID_JOYPAD_L;
	if (c->GetRTrig() > 128) m |= 1 << RETRO_DEVICE_ID_JOYPAD_R;
	pad_mask = m;
}

/* ---------------------------------------------------------------------
   Splash, theme and main menu */

void ShowSplashIndex(int32 my_index, uint16 duration, uint16 fade_duration, void (*work_func)())
{
	pvr_wait_ready();
	background_texture.SetCurrentIndex(my_index);
	uint16 fade_step = fade_duration / 60;
	if (fade_step == 0)
		fade_step = 1;
	float alpha_step = 1.0f / ((float) fade_step);
	float cur_alpha = 0.0f;
	for (uint16 f = 0; f < (fade_step + 4); ++f)
	{
		if (f < fade_step)
		{
			cur_alpha = (f == fade_step - 1) ? 1.0f : cur_alpha + alpha_step;
			if (cur_alpha > 1.0f)
				cur_alpha = 1.0f;
		}
		pvr_wait_ready();
		pvr_scene_begin();
		pvr_list_begin(PVR_LIST_TR_POLY);
		background_texture.DrawFullscreen(10, cur_alpha);
		pvr_list_finish();
		pvr_scene_finish();
	}
	if (work_func)
		work_func();
	else
		thd_sleep(duration);
	for (uint16 f = 0; f < (fade_step + 4); ++f)
	{
		if (f < fade_step)
		{
			cur_alpha = (f == fade_step - 1) ? 0.0f : cur_alpha - alpha_step;
			if (cur_alpha < 0.0f)
				cur_alpha = 0.0f;
		}
		pvr_wait_ready();
		pvr_scene_begin();
		pvr_list_begin(PVR_LIST_TR_POLY);
		background_texture.DrawFullscreen(10, cur_alpha);
		pvr_list_finish();
		pvr_scene_finish();
	}
}

void ShowSplash(const char* filename, uint16 duration, uint16 fade_duration, void (*work_func)())
{
	int32 my_index = background_texture.LoadBMP(filename);
	ShowSplashIndex(my_index, duration, fade_duration, work_func);
	background_texture.FreeBMP(my_index);
}

void MainMenuDrawExtra(DCMenu* pMenu)
{
	if (main_texture_index >= 0 && background_texture.GetCurrentIndex() != main_texture_index)
		background_texture.SetCurrentIndex(main_texture_index);
	if (has_little && game_loaded && have_picture)
	{
		/* paused game in the theme's frame, GBA proportions */
		float w = little_x2 - little_x, h = little_y2 - little_y;
		float x1 = little_x, y1 = little_y, x2 = little_x2, y2 = little_y2;
		if (w * 2.0f > h * 3.0f)
		{
			float nw = h * 1.5f;
			x1 += (w - nw) / 2; x2 = x1 + nw;
		}
		else
		{
			float nh = w / 1.5f;
			y1 += (h - nh) / 2; y2 = y1 + nh;
		}
		commit_quad(&hdr_tr[bilinear_filtering ? 1 : 0][last_tex()], x1, y1, x2, y2, 0xffffffff, 20.0f);
	}
}

void OptionsMenuDrawExtra(DCMenu* pMenu)
{
	if (options_texture_index >= 0 && background_texture.GetCurrentIndex() != options_texture_index)
		background_texture.SetCurrentIndex(options_texture_index);
}

void ControllerMenuDrawExtra(DCMenu* pMenu)
{
	if (controllers_texture_index >= 0 && background_texture.GetCurrentIndex() != controllers_texture_index)
		background_texture.SetCurrentIndex(controllers_texture_index);
}

void ThemeMenuDrawExtra(DCMenu* pMenu)
{
	if (theme_texture_index >= 0 && background_texture.GetCurrentIndex() != theme_texture_index)
		background_texture.SetCurrentIndex(theme_texture_index);
}

void RomMenuButton(DCMenu* pMenu, DCMenuItem* item, int button)
{
	if (button != CONT_Y || item->GetSelectCallback() != DCFileBrowser::OnChooseFile)
		return;
	char path[0x300];
	rom_browser.ItemPath(item, path, sizeof(path));
	bool fav = gamedata_toggle_favorite(path);
	item->color = fav ? rom_browser.favorite_color : pMenu->GetColor();
	rom_browser.Invalidate();
}

void RomMenuDrawExtra(DCMenu* pMenu)
{
	if (roms_texture_index >= 0 && background_texture.GetCurrentIndex() != roms_texture_index)
		background_texture.SetCurrentIndex(roms_texture_index);
	if (!boxart_enabled)
		return;
	DCMenuItem* item = pMenu->GetItem(pMenu->GetCurrentIndex());
	if (item && item->GetSelectCallback() == DCFileBrowser::OnChooseFile && rom_browser.GetDirectory())
	{
		char path[0x300];
		rom_browser.ItemPath(item, path, sizeof(path));
		boxart_select(path);
		boxart_draw(screen_adjustments.x1 + boxart_x * screen_adjustments.xscale,
			screen_adjustments.y1 + boxart_y * screen_adjustments.yscale,
			boxart_w * screen_adjustments.xscale, boxart_h * screen_adjustments.yscale,
			pMenu->depth + 1);
	}
	else
		boxart_select(NULL);
}

/* ROM key: CRC of the cartridge header (game title, code, maker,
   version, checksum) and size: unique enough, and instant. */
static uint32 compute_rom_key()
{
	if (!gamepak_buffer_count || !gamepak_buffers[0])
		return 0;
	uint32 c = crc32(0L, gamepak_buffers[0], 0xC0);
	return crc32(c, (const Bytef*) &gamepak_size, 4);
}

static bool load_success = false;

void LoadROMWorker()
{
	if (game_loaded)
		retro_unload_game();
	game_loaded = false;
	have_picture = false;
	choose_system_dir();
	options_changed = true;
	struct retro_game_info info;
	memset(&info, 0, sizeof(info));
	info.path = rom_filename;
	dbglog(DBG_INFO, "DreamAdvance: loading %s\n", rom_filename);
	load_success = retro_load_game(&info);
	dbglog(DBG_INFO, "DreamAdvance: load %s\n", load_success ? "ok" : "failed");
}

void OnLoadGame(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	pvr_wait_ready();
	background_texture.SetCurrentIndex(roms_texture_index);
	if (!rom_browser.Browse(true))
		return;
	flush_backup_if_dirty();
	strcpy(rom_filename, rom_browser.GetChosenFilePath());
	StopMusic();
	ShowSplashIndex(load_rom_texture_index, 0, 0, LoadROMWorker);
	if (!load_success)
	{
		StartMusic();
		char ctemp[0x200];
		sprintf(ctemp, "Could not load rom: %s", rom_filename);
		ShowMsg(ctemp);
		pMenu->Stop();
		return;
	}
	game_loaded = true;
	rom_crc = compute_rom_key();
	gamedata_add_recent(rom_filename);
	rom_browser.Invalidate();
	apply_game_settings();
	/* the save is read after load (gpSP fills the buffer with 0xFF) and
	   the game restarted so that it sees it */
	load_backup();
	retro_reset();
	backup_checksum = backup_sum();
	backup_dirty = false;
	pMenu->Stop(true);
}

/* Options */

void OnChangeBilinear(DCMenu* m, DCMenuItem* i, int v) { bilinear_filtering = v ? true : false; }
void OnChangeFrameskip(DCMenu* m, DCMenuItem* i, int v) { frameskip_setting = v; if (game_override) global_gs.skip = v; }
void OnChangeAspect(DCMenu* m, DCMenuItem* i, int v) { set_aspect(v); }
void OnChangeScanlines(DCMenu* m, DCMenuItem* i, int v) { scanlines_level = v; }
void OnChangeFrameMix(DCMenu* m, DCMenuItem* i, int v) { frame_mix = v; if (game_override) global_gs.frame_mix = v; }
void OnChangeColorFix(DCMenu* m, DCMenuItem* i, int v) { color_fix = v; if (game_override) global_gs.color_fix = v; options_changed = true; }
void OnChangeSprites(DCMenu* m, DCMenuItem* i, int v) { opt_sprite_limit = v; if (game_override) global_gs.sprite_limit = v; options_changed = true; }
void OnChangeShowFps(DCMenu* m, DCMenuItem* i, int v) { show_fps = v; fps_text[0] = 0; fps_window_start = 0; }
void OnChangeAutoSRAM(DCMenu* m, DCMenuItem* i, int v) { auto_save_sram = v ? true : false; }
void OnChangeSound(DCMenu* m, DCMenuItem* i, int v) { sound_enabled = v ? true : false; }
void OnChangeBios(DCMenu* m, DCMenuItem* i, int v) { bios_choice = v; }
void OnChangeBoot(DCMenu* m, DCMenuItem* i, int v) { boot_bios_intro = v ? true : false; }
void OnChangeCpu(DCMenu* m, DCMenuItem* i, int v) { use_dynarec = v ? true : false; }

void OnChangeMenuMusic(DCMenu* m, DCMenuItem* i, int v)
{
	menu_music = v != 0;
	if (menu_music)
		StartMusic();
	else
		StopMusic();
}

void OnOptions(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	pvr_wait_ready();
	background_texture.SetCurrentIndex(options_texture_index);
	options_menu.RemoveAllItems();
	DCMenuItem* it = options_menu.AddItem("Bilinear Filtering", OnChangeBilinear);
	it->AddChoice("On", 1, bilinear_filtering);
	it->AddChoice("Off", 0, !bilinear_filtering);
	it = options_menu.AddItem("Picture", OnChangeAspect);
	it->AddChoice("3:2 (GBA)", 0, aspect_mode == 0);
	it->AddChoice("Full Screen", 1, aspect_mode == 1);
	it->AddChoice("Sharp 2x", 2, aspect_mode == 2);
	it = options_menu.AddItem("Frameskip", OnChangeFrameskip);
	add_skip_choices(it);
	it = options_menu.AddItem("Frame Mixing (anti-flicker)", OnChangeFrameMix);
	it->AddChoice("Off", 0, !frame_mix);
	it->AddChoice("On", 1, frame_mix);
	it = options_menu.AddItem("LCD Colours", OnChangeColorFix);
	it->AddChoice("Raw", 0, !color_fix);
	it->AddChoice("GBA screen", 1, color_fix);
	it = options_menu.AddItem("Scanlines", OnChangeScanlines);
	it->AddChoice("Off", 0, scanlines_level == 0);
	it->AddChoice("Light", 1, scanlines_level == 1);
	it->AddChoice("Medium", 2, scanlines_level == 2);
	it->AddChoice("Strong", 3, scanlines_level == 3);
	it = options_menu.AddItem("Sprite Limit", OnChangeSprites);
	it->AddChoice("GBA", 1, opt_sprite_limit);
	it->AddChoice("None", 0, !opt_sprite_limit);
	it = options_menu.AddItem("Sound", OnChangeSound);
	it->AddChoice("On", 1, sound_enabled);
	it->AddChoice("Off", 0, !sound_enabled);
	it = options_menu.AddItem("Menu Music", OnChangeMenuMusic);
	it->AddChoice("On", 1, menu_music);
	it->AddChoice("Off", 0, !menu_music);
	it = options_menu.AddItem("Show FPS", OnChangeShowFps);
	it->AddChoice("On", 1, show_fps);
	it->AddChoice("Off", 0, !show_fps);
	it = options_menu.AddItem("Auto Save Game", OnChangeAutoSRAM);
	it->AddChoice("On", 1, auto_save_sram);
	it->AddChoice("Off", 0, !auto_save_sram);
	it = options_menu.AddItem("BIOS", OnChangeBios);
	it->AddChoice("Auto", 0, bios_choice == 0);
	it->AddChoice("Built-in", 1, bios_choice == 1);
	it->AddChoice("gba_bios.bin", 2, bios_choice == 2);
	it = options_menu.AddItem("Boot", OnChangeBoot);
	it->AddChoice("Game", 0, !boot_bios_intro);
	it->AddChoice("BIOS Intro", 1, boot_bios_intro);
	it = options_menu.AddItem("CPU (next game)", OnChangeCpu);
	it->AddChoice("Recompiler", 1, use_dynarec);
	it->AddChoice("Interpreter", 0, !use_dynarec);
	DCMenuItem* adjust_item = options_menu.AddItem("Adjust Screen", OnAdjustScreen);
	adjust_item->user_data = (void*) 0;
	options_menu.Run();
	options_changed = true;
}

void OnChangeLayout(DCMenu* m, DCMenuItem* i, int v) { button_layout = v; if (game_override) global_gs.layout = v; }
void OnChangeAnalog(DCMenu* m, DCMenuItem* i, int v) { use_analog = v ? true : false; }

static const char* layout_help = "Position: A is B, B is A.  Letter: A is A, X is B.  Y is Select";

void OnConfigureControllers(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	pvr_wait_ready();
	background_texture.SetCurrentIndex(controllers_texture_index);
	controller_menu.RemoveAllItems();
	DCMenuItem* it = controller_menu.AddItem("Buttons", OnChangeLayout);
	it->AddChoice("By position", 0, button_layout == 0);
	it->AddChoice("By letter", 1, button_layout == 1);
	controller_menu.footer = layout_help;
	controller_menu.Run();
}

void OnSaveSettings(DCMenu* pMenu, DCMenuItem* pMenuItem, int value) { SaveSettings(); }

static bool main_menu_leave_to_game = true;
DCMenu* main_menu_ptr = &main_menu;

void OnSelectTheme(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	StopMusic();
	strcpy(theme_dir, pMenuItem->GetText());
	char* cur = strstr(theme_dir, " (current)");
	if (cur)
		*cur = '\0';
	background_texture.FreeAll();
	char ctemp[0x200];
	sprintf(ctemp, "%s/splash.bmp", theme_root());
	ShowSplash(ctemp, 2500, 1500, InitTheme);
	pMenu->Stop();
	main_menu_leave_to_game = false;
	main_menu.Stop();
	StartMusic();
}

static void list_themes(const char* dir, const char* prefix)
{
	file_t fpd = fs_open(dir, O_DIR | O_RDONLY);
	if (fpd == FILEHND_INVALID)
		return;
	const dirent_t* d;
	while ((d = fs_readdir(fpd)))
	{
		if (d->name[0] == '.')
			continue;
		char name[0x100], ctemp[0x120];
		snprintf(name, sizeof(name), "%s%s", prefix, d->name);
		if (strcmp(name, theme_dir) == 0)
		{
			snprintf(ctemp, sizeof(ctemp), "%s (current)", name);
			theme_menu.AddItem(ctemp, OnSelectTheme);
		}
		else
			theme_menu.AddItem(name, OnSelectTheme);
	}
	fs_close(fpd);
}

void OnChangeTheme(DCMenu* pMenu, DCMenuItem* pMenuItem, int value)
{
	pvr_wait_ready();
	background_texture.SetCurrentIndex(theme_texture_index);
	theme_menu.RemoveAllItems();
	list_themes("/cd/themes", "");
	if (storage_is_sd())
		list_themes(SD_ROOT "/themes", SD_THEME_PREFIX);
	theme_menu.Run();
}

void ShowMainMenu()
{
	do
	{
		main_menu_leave_to_game = true;
		pvr_wait_ready();
		background_texture.SetCurrentIndex(main_texture_index);
		main_menu.RemoveAllItems();
		if (game_loaded)
			main_menu.AddItem("Resume Play", OnResume);
		main_menu.AddItem("Select Game", OnLoadGame);
		main_menu.AddItem("Options", OnOptions);
		main_menu.AddItem("Controller", OnConfigureControllers);
		main_menu.AddItem("Save Settings", OnSaveSettings);
		main_menu.AddItem("Change Theme", OnChangeTheme);
		main_menu.Run();
	} while (!game_loaded || !main_menu_leave_to_game);
	just_entered_game = true;
}

void ShowMsg(const char* str)
{
	float oldsize = cxt->size;
	cxt->size = screen_adjustments.yscale * cxt->size;
	float outleft, outup, outright, outdown;
	plx_fcxt_str_metrics(cxt, str, &outleft, &outup, &outright, &outdown);
	point_t pos;
	pos.x = (640.0f - outright) / 2;
	pos.y = ((480.0f - outup) / 2) + (outup + 10);
	pos.z = 15;
	while (true)
	{
		pvr_wait_ready();
		pvr_scene_begin();
		pvr_list_begin(PVR_LIST_TR_POLY);
		DrawStringWithBorder(str, cxt, pos, 0xffffffff, PVR_PACK_COLOR(1.0f, 0, 0, 0));
		pvr_list_finish();
		pvr_scene_finish();
		if (in_main_menu_system)
			scherzo_snd_stream_poll();
		g_controllers[0].Poll();
		if (g_controllers[0].JustPressed(CONT_A) || g_controllers[0].JustPressed(CONT_B))
			break;
	}
	cxt->size = oldsize;
}

static uint32 theme_border(const char* sz)
{
	if (!strcasecmp(sz, "none"))
		return 0;
	uint32 c;
	if (hexstr_to_uint32(sz, &c))
		return c + 0xFF000000;
	return 0xFF000000;
}

void ScreenInit(DCMenu* pMenu, CXML* pXML)
{
	const char* sztemp = NULL;
	char ctemp[0x200];
	if (!pXML)
		return;
	sztemp = pXML->GetAttribute("background");
	if (sztemp)
	{
		sprintf(ctemp, "%s/%s", theme_root(), sztemp);
		int32 idx = background_texture.LoadBMP(ctemp);
		pMenu->SetBackground(&background_texture);
		if (pMenu == &main_menu) main_texture_index = idx;
		else if (pMenu == rom_browser.GetMenu()) roms_texture_index = idx;
		else if (pMenu == &options_menu) options_texture_index = idx;
		else if (pMenu == &controller_menu) controllers_texture_index = idx;
		else if (pMenu == &theme_menu) theme_texture_index = idx;
	}
	CXML* x = pXML->Find("MENU");
	if (x)
	{
		uint32 c;
		if ((sztemp = x->GetAttribute("x"))) pMenu->x = atoi(sztemp);
		if ((sztemp = x->GetAttribute("y"))) pMenu->y = atoi(sztemp);
		if ((sztemp = x->GetAttribute("max_width"))) pMenu->max_width = atoi(sztemp);
		if ((sztemp = x->GetAttribute("max_height"))) pMenu->max_height = atoi(sztemp);
		if ((sztemp = x->GetAttribute("color")) && hexstr_to_uint32(sztemp, &c)) pMenu->SetColor(c + 0xFF000000);
		if ((sztemp = x->GetAttribute("selected_color")) && hexstr_to_uint32(sztemp, &c)) pMenu->SetSelectedColor(c + 0xFF000000);
		if ((sztemp = x->GetAttribute("font_size"))) pMenu->SetFontSize(atoi(sztemp));
		if ((sztemp = x->GetAttribute("border"))) pMenu->border_color = theme_border(sztemp);
	}
	x = pXML->Find("TITLE");
	if (x)
	{
		uint32 c;
		if ((sztemp = x->GetAttribute("x"))) pMenu->title_x = atoi(sztemp);
		if ((sztemp = x->GetAttribute("y"))) pMenu->title_y = atoi(sztemp);
		if ((sztemp = x->GetAttribute("slant"))) pMenu->title_slant = atoi(sztemp);
		if ((sztemp = x->GetAttribute("size"))) pMenu->title_size = atoi(sztemp);
		if ((sztemp = x->GetAttribute("color")) && hexstr_to_uint32(sztemp, &c)) pMenu->title_color = c + 0xFF000000;
		if ((sztemp = x->GetAttribute("border"))) pMenu->title_border_color = theme_border(sztemp);
		if ((sztemp = x->GetAttribute("text"))) pMenu->SetTitle(sztemp);
	}
}

static void menu_defaults(DCMenu* m, DC_MENU_DRAW_EXTRA_CALLBACK draw)
{
	m->SetFontContext(cxt);
	m->poll_sound_stream = true;
	m->SetTitle(NULL);
	m->SetDrawExtraCallback(draw);
	m->SetSelectedColor(PVR_PACK_COLOR(1.0f, 1.0f, COLOR_255_TO_FLOAT(0xA1), COLOR_255_TO_FLOAT(0x47)));
	m->title_slant = 0;
	m->x = 20;
	m->y = MIN_Y + 20;
	m->depth = 15;
	m->max_width = SCREEN_WIDTH;
	m->max_height = SCREEN_HEIGHT - MIN_Y;
}

void InitTheme()
{
	char ctemp[0x200];
	sprintf(ctemp, "%s/theme.xml", theme_root());
	char* szDoc = read_text_file(ctemp);
	if (!szDoc && strcmp(theme_dir, "default") != 0)
	{
		strcpy(theme_dir, "default");
		sprintf(ctemp, "%s/theme.xml", theme_root());
		szDoc = read_text_file(ctemp);
	}
	if (!szDoc)
	{
		ShowMsg("theme.xml not found");
		return;
	}
	CXML* root = CXML::Parse(szDoc);
	delete[] szDoc;
	if (!root)
	{
		ShowMsg("Error reading theme XML file");
		return;
	}
	const char* sztemp = NULL;

	menu_defaults(&main_menu, MainMenuDrawExtra);
	has_little = false;
	CXML* main_xml = root->Find("MAIN_SCREEN");
	if (main_xml)
	{
		ScreenInit(&main_menu, main_xml);
		CXML* mini = main_xml->Find("PAUSED_MINI");
		if (mini)
		{
			int w = -1, h = -1;
			if ((sztemp = mini->GetAttribute("x"))) little_x = atoi(sztemp);
			if ((sztemp = mini->GetAttribute("y"))) little_y = atoi(sztemp);
			if ((sztemp = mini->GetAttribute("width"))) w = atoi(sztemp);
			if ((sztemp = mini->GetAttribute("height"))) h = atoi(sztemp);
			if (little_x >= 0 && little_y >= 0 && w > 0 && h > 0)
			{
				little_x2 = little_x + w;
				little_y2 = little_y + h;
				has_little = true;
			}
		}
	}

	DCMenu* bm = rom_browser.GetMenu();
	bm->poll_sound_stream = true;
	bm->SetTitle(NULL);
	bm->SetDrawExtraCallback(RomMenuDrawExtra);
	bm->button_callback = RomMenuButton;
	bm->footer = "Y: add / remove favorite";
	bm->SetFontContext(cxt);
	bm->SetFontSize(36.0f);
	bm->title_slant = 0;
	bm->x = 20;
	bm->y = 36;
	bm->depth = 15;
	bm->max_width = 464;
	CXML* rom_xml = root->Find("ROM_SCREEN");
	if (rom_xml)
	{
		ScreenInit(bm, rom_xml);
		CXML* box = rom_xml->Find("BOXART");
		if (box)
		{
			const char* att;
			if ((att = box->GetAttribute("x"))) boxart_x = atoi(att);
			if ((att = box->GetAttribute("y"))) boxart_y = atoi(att);
			if ((att = box->GetAttribute("width"))) boxart_w = atoi(att);
			if ((att = box->GetAttribute("height"))) boxart_h = atoi(att);
			att = box->GetAttribute("enabled");
			boxart_enabled = !(att && atoi(att) == 0);
		}
		if ((sztemp = rom_xml->GetAttribute("folder_icon")))
		{
			sprintf(ctemp, "%s/%s", theme_root(), sztemp);
			delete folder_icon;
			folder_icon = new CPVRTexture();
			folder_icon->LoadBMP(ctemp);
			rom_browser.SetFolderIcon(folder_icon);
		}
		if ((sztemp = rom_xml->GetAttribute("rom_icon")))
		{
			sprintf(ctemp, "%s/%s", theme_root(), sztemp);
			delete rom_icon;
			rom_icon = new CPVRTexture();
			rom_icon->LoadBMP(ctemp);
			rom_browser.SetDefaultIcon(rom_icon);
		}
		uint32 c;
		if ((sztemp = rom_xml->GetAttribute("folder_color")) && hexstr_to_uint32(sztemp, &c))
			rom_browser.directory_color = c + 0xFF000000;
	}

	menu_defaults(&options_menu, OptionsMenuDrawExtra);
	options_menu.double_height = true;
	if (CXML* x = root->Find("OPTIONS_SCREEN"))
		ScreenInit(&options_menu, x);
	menu_defaults(&controller_menu, ControllerMenuDrawExtra);
	if (CXML* x = root->Find("CONTROLLER_SCREEN"))
		ScreenInit(&controller_menu, x);
	menu_defaults(&theme_menu, ThemeMenuDrawExtra);
	if (CXML* x = root->Find("THEME_SCREEN"))
		ScreenInit(&theme_menu, x);
	CXML* load_rom_xml = root->Find("LOAD_ROM_IMAGE");
	if (load_rom_xml && (sztemp = load_rom_xml->GetAttribute("file")))
	{
		sprintf(ctemp, "%s/%s", theme_root(), sztemp);
		load_rom_texture_index = background_texture.LoadBMP(ctemp);
	}
	delete root;
}

/* ---------------------------------------------------------------------
   Main */

extern "C" int main(int argc, char** argv)
{
	strcpy(theme_dir, "default");
	vid_init(DM_640x480, PM_RGB565);
	pvr_init(&pvr_params);
	texture_init();
	dc_maple_init();
	storage_init();
	gamedata_load();
	set_aspect(0);

	{
		file_t d = fs_open("/cd/roms", O_DIR | O_RDONLY);
		if (d != FILEHND_INVALID)
		{
			fs_close(d);
			rom_browser.SetDirectory("/cd/roms");
			rom_browser.SetHighestDirecty("/cd/roms");
		}
	}
	for (int k = 0; k < 4; ++k)
		g_controllers[k].SetDevice(dc_maple_controller_info[k].dev);

	fnt = plx_font_load("/rd/fonts/handelgothic.txf");
	cxt = plx_fcxt_create(fnt, PVR_LIST_TR_POLY);
	cxt->size = cxt->size * 2.0f;
	rom_filename[0] = '\0';

	LoadSettings();

	/* core */
	retro_set_environment(environment);
	retro_set_video_refresh(video_refresh);
	retro_set_audio_sample(audio_sample);
	retro_set_audio_sample_batch(audio_batch);
	retro_set_input_poll(input_poll);
	retro_set_input_state(input_state);
	retro_init();
	printf("DreamAdvance: %u MB of ROM buffer\n", (unsigned) gamepak_buffer_count);

	char ctemp[0x200];
	sprintf(ctemp, "%s/splash.bmp", theme_root());
	ShowSplash(ctemp, 2500, 1500, InitTheme);

	while (1)
	{
		if (paused)
		{
			game_sound_stop();
			flush_backup_if_dirty();
			in_main_menu_system = true;
			StartMusic();
			ShowMainMenu();
			StopMusic();
			in_main_menu_system = false;
			paused = false;
			next_frame_us = 0;
			dc_skip_this_frame = 0;
			game_sound_start();
		}
		ReadJoystick();
		if (paused)
			continue;
		retro_run();
		autosave_check();
		pace_frame();
	}
	return 0;
}
