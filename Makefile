# DreamAdvance - Game Boy Advance emulator for the Sega Dreamcast
# Core: gpSP (libretro), frontend: KallistiOS (from snes-dc).
# Build with KallistiOS 2.x: source /opt/toolchains/dc/kos/environ.sh, then `make`.

TARGET = dreamadvance.elf

CORE = core/gpsp
LRC  = $(CORE)/libretro/libretro-common

CORE_C = $(CORE)/main.c $(CORE)/gba_memory.c $(CORE)/savestate.c $(CORE)/input.c \
         $(CORE)/sound.c $(CORE)/cheats.c $(CORE)/memmap.c $(CORE)/serial.c \
         $(CORE)/gbp.c $(CORE)/rfu.c $(CORE)/serial_proto.c $(CORE)/gba_cc_lut.c \
         $(CORE)/libretro/libretro.c \
         $(LRC)/compat/compat_posix_string.c $(LRC)/compat/compat_strl.c \
         $(LRC)/compat/fopen_utf8.c $(LRC)/encodings/encoding_utf.c \
         $(LRC)/file/file_path.c $(LRC)/file/file_path_io.c \
         $(LRC)/streams/file_stream.c $(LRC)/string/stdstring.c \
         $(LRC)/time/rtime.c $(LRC)/vfs/vfs_implementation.c
CORE_C += $(CORE)/cpu_threaded.c
CORE_CC = $(CORE)/video.cc $(CORE)/cpu.cc
CORE_S  = $(CORE)/bios_data.S $(CORE)/sh4/sh4_stub.S

FRONT_CPP = src/dc_main.cpp src/dc_utils.cpp src/dc_vmu.cpp src/dc_menu.cpp \
            src/dc_controller.cpp src/dc_file_browser.cpp src/pvr_texture.cpp \
            src/scherzo_snd_stream.cpp src/XML.cpp src/dc_storage.cpp src/dc_boxart.cpp \
            src/dc_gamedata.cpp src/dc_vmustate.cpp
FRONT_C = src/utils.c src/dc_zip.c src/dc_romcache.c

OBJS = $(CORE_C:.c=.o) $(CORE_CC:.cc=.o) $(CORE_S:.S=.o) \
       $(FRONT_CPP:.cpp=.o) $(FRONT_C:.c=.o) romdisk.o
KOS_ROMDISK_DIR = src/romdisk

# ROM_BUFFER_SIZE: MB of RAM for the cartridge; bigger ROMs are paged in
# from the disc / SD card in 32 KB blocks (gpSP's LRU cache).
ROM_MB ?= 8
GBA_DEFS = -DDREAMCAST -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 \
           -DGBA_SCREEN_PITCH=256 -DROM_BUFFER_SIZE=$(ROM_MB) \
           -Ddma_transfer=gba_dma_transfer \
           -DHAVE_DYNAREC -DSH4_ARCH -DSMALL_TRANSLATION_CACHE \
           -I$(CORE) -I$(CORE)/libretro -I$(LRC)/include

OPT ?= -O2
CFLAGS   += $(OPT) $(GBA_DEFS) -Wno-unused -fno-strict-aliasing
CXXFLAGS += $(OPT) $(GBA_DEFS) -Wno-unused -Wno-write-strings -fno-strict-aliasing -fpermissive -Isrc

LIBS = -lparallax -lkmg -lvorbisfile -lvorbis -logg -lz -lm -lkosfat -lkosutils

all: rm-elf $(TARGET)

include $(KOS_BASE)/Makefile.rules

%.o: %.cc
	kos-c++ $(CXXFLAGS) $(KOS_CPPFLAGS) -c $< -o $@

# menus: size first
src/%.o: src/%.cpp
	kos-c++ $(CXXFLAGS) $(KOS_CPPFLAGS) -Os -c $< -o $@

# the renderer is the hottest C code: more aggressive optimisation
VIDEO_OPT ?= -O3
$(CORE)/video.o: $(CORE)/video.cc
	kos-c++ $(CXXFLAGS) $(KOS_CPPFLAGS) $(VIDEO_OPT) -c $< -o $@

$(CORE)/bios_data.o: $(CORE)/bios_data.S $(CORE)/bios/open_gba_bios.bin
	kos-cc $(KOS_CFLAGS) -I$(CORE) -c $< -o $@

$(CORE)/sh4/sh4_stub.o: $(CORE)/sh4/sh4_stub.S $(CORE)/gpsp_config.h
	kos-cc $(KOS_CFLAGS) $(GBA_DEFS) -c $< -o $@

$(TARGET): $(OBJS)
	kos-c++ -o $(TARGET) $(OBJS) $(LIBS)

1ST_READ.BIN: $(TARGET)
	kos-objcopy -R .stack -O binary $(TARGET) dreamadvance.bin
	$(KOS_BASE)/utils/scramble/scramble dreamadvance.bin 1ST_READ.BIN

# Self-boot CDI for flycast / redream / CD-R / GDEMU. Put ROMs in cd/roms/
# first. Needs genisoimage (or mkisofs) and cdi4dc (img4dc).
cdi: 1ST_READ.BIN
	python3 tools/make_cdi.py cd cd/IP.BIN 1ST_READ.BIN dreamadvance.cdi

rm-elf:
	-rm -f $(TARGET)

clean: rm-elf
	-rm -f $(OBJS) romdisk.* dreamadvance.bin 1ST_READ.BIN dreamadvance.cdi

run: $(TARGET)
	$(KOS_LOADER) $(TARGET)

.PHONY: all clean rm-elf run cdi
