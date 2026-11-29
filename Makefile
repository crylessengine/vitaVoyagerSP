TARGET		:= vitaVoyagerSP
TITLE		:= VOYAGERSP
GIT_VERSION := $(shell git describe --abbrev=6 --dirty --always --tags 2>/dev/null)

PREFIX  = arm-vita-eabi
CC      = $(PREFIX)-gcc
CXX     = $(PREFIX)-g++
LD      = $(PREFIX)-ld
OBJCOPY = $(PREFIX)-objcopy

# ---------------------------------------------------------------------------
# Engine (lilium-voyager + VoyagerSP SP integration + vitaVoyager psp2 layer)
# ---------------------------------------------------------------------------
E := code

CLIENT_SRC := $(addprefix $(E)/client/, cl_cgame.c cl_cin.c cl_console.c cl_input.c cl_keys.c \
	cl_main.c cl_net_chan.c cl_parse.c cl_scrn.c cl_ui.c cl_avi.c \
	snd_adpcm.c snd_dma.c snd_mem.c snd_mix.c snd_wavelet.c snd_main.c \
	snd_codec.c snd_codec_wav.c snd_codec_mp3.c snd_codec_ogg.c)

QCOMMON_SRC := $(addprefix $(E)/qcommon/, cm_load.c cm_patch.c cm_polylib.c cm_test.c cm_trace.c \
	cmd.c common.c cvar.c files.c md4.c md5.c msg.c net_chan.c huffman.c \
	q_math.c q_shared.c unzip.c ioapi.c puff.c vm.c vm_interpreted.c vm_armv7l.c)

SERVER_SRC := $(addprefix $(E)/server/, sv_bot.c sv_ccmds.c sv_client.c sv_game.c sv_init.c \
	sv_main.c sv_net_chan.c sv_snapshot.c sv_world.c)

BOTLIB_SRC   := $(wildcard $(E)/botlib/*.c)
RCOMMON_SRC  := $(wildcard $(E)/renderercommon/*.c)
RGL1_SRC     := $(wildcard $(E)/renderergl1/*.c)
PSP2_SRC     := $(filter-out $(E)/psp2/psp2_dll_hacks.c,$(wildcard $(E)/psp2/*.c))
SYS_SRC      := $(E)/sys/con_log.c

SPENG_SRC := sp/sp_integration.c sp/sp_vita_module.c sp/sp_vita_loader.c

# Bink cutscenes: minimal FFmpeg built by tools/build_ffmpeg_bink.sh (run once; the build
# helper does it automatically). `make BINK=0` builds without video support.
FFMPEG_DIR := build/ffmpeg
BINK ?= 1
ifeq ($(BINK),1)
SPENG_SRC  += sp/bink_ff.c sp/vita_movie.c
FFMPEG_LIBS := -L$(FFMPEG_DIR)/lib -lavformat -lavcodec -lswscale -lavutil
BINK_DEF   := -DEFSP_BINK
endif

# libmad built from source with the engine flags (-fno-short-enums): the vitasdk libmad.a uses
# short enums, so struct mad_header layouts disagreed and every MP3 (voice, music) failed to open.
# (decoder.c is libmad's high-level async decoder, uses fork/waitpid; the codec doesn't need it)
LIBMAD_SRC := $(addprefix $(E)/libmad-0.15.1b/, bit.c fixed.c frame.c huffman.c \
	layer12.c layer3.c stream.c synth.c timer.c version.c)

ENGINE_C := $(CLIENT_SRC) $(QCOMMON_SRC) $(SERVER_SRC) $(BOTLIB_SRC) $(RCOMMON_SRC) \
	$(RGL1_SRC) $(PSP2_SRC) $(SYS_SRC) $(SPENG_SRC) $(LIBMAD_SRC)

INCLUDES := build/obj $(E)/renderercommon $(E)/qcommon $(E)/botlib $(E)/client $(E)/server \
	$(E)/renderergl1 $(E)/psp2 $(E)/sys sp $(E)/libmad-0.15.1b $(E)/libmad-0.15.1b/include \
	$(FFMPEG_DIR)/include

ARCHFLAGS := -mfpu=neon -mcpu=cortex-a9 -mthumb-interwork -fsigned-char -fno-short-enums

CFLAGS  = $(foreach d,$(INCLUDES),-I$(d)) -D__PSP2__ -D__FLOAT_WORD_ORDER=1 -D__GNU__ -DRELEASE \
	-DUSE_ICON -DARCH_STRING=\"arm\" -DBOTLIB -DUSE_CODEC_VORBIS -DUSE_CODEC_MP3 -DUSE_INTERNAL_MP3 -DFPM_64BIT $(BINK_DEF) \
	-DPRODUCT_VERSION=\"1.1-vitasp\" -DHAVE_VM_COMPILED=true -DELITEFORCE -DEFSP_VITA \
	$(ARCHFLAGS) -Wl,-q,--no-enum-size-warning -O3 -g -ffast-math -fno-strict-aliasing \
	-Wno-old-style-definition

# ---------------------------------------------------------------------------
# EF1 SP game modules (Raven STEF SP source, NOT GPL). They are not linked into
# the GPL eboot: each is partially linked into one relocatable object, all
# symbols except its entry points are made local, debug info is stripped, and
# the result ships as a separate file in the VPK (modules/efgame.mod,
# modules/efui.mod), loaded at run time by sp/sp_vita_loader.c.
# ---------------------------------------------------------------------------
G := efgame/src
GA := efgame/android

EFG_INCLUDES := $(GA) $(G)/game $(G)/cgame $(G)/ui $(G)/icarus $(G)/qcommon $(G)/client \
	$(G)/renderer $(G)/speedrun $(G)/speedrun/strafe_helper $(G)/speedrun/overbounce_prediction

EFG_CXXFLAGS = $(foreach d,$(EFG_INCLUDES),-I$(d)) -include $(GA)/ef_android_compat.h \
	-DNDEBUG -DEFSP_VITA -D__PSP2__ $(ARCHFLAGS) -O2 -g -fno-strict-aliasing \
	-fno-threadsafe-statics -fcommon -w -Wno-narrowing -std=gnu++17
EFG_CFLAGS = $(filter-out -std=gnu++17 -fno-threadsafe-statics,$(EFG_CXXFLAGS))

EFGAME_CPP := $(filter-out $(G)/game/bg_lib.cpp $(G)/icarus/Interface.cpp $(G)/icarus/Interpreter.cpp \
	$(G)/icarus/Tokenizer.cpp, $(wildcard $(G)/game/*.cpp $(G)/cgame/*.cpp $(G)/icarus/*.cpp \
	$(G)/speedrun/*.cpp $(G)/speedrun/overbounce_prediction/*.cpp)) $(G)/ui/gameinfo.cpp
EFGAME_C   := $(wildcard $(G)/speedrun/*.c $(G)/speedrun/strafe_helper/*.c)

EFUI_CPP   := $(wildcard $(G)/ui/*.cpp) $(G)/game/g_weaponLoad.cpp \
	$(G)/game/q_math.cpp $(G)/game/q_shared.cpp $(wildcard $(G)/game/q_color.cpp)

EFGAME_OBJS := $(patsubst %.cpp,build/obj/efgame/%.o,$(EFGAME_CPP)) $(patsubst %.c,build/obj/efgame/%.o,$(EFGAME_C))
EFUI_OBJS   := $(patsubst %.cpp,build/obj/efui/%.o,$(EFUI_CPP))

EFGAME_KEEP := _Z10GetGameAPIP13game_import_t _Z6vmMainiiiiiiiii _Z8dllEntryPFiizE
EFUI_KEEP   := GetUIAPI _Z8GetUIAPIv

# bridge (C++ side, compiled against the SP game headers)
BRIDGE_CPP  := sp/sp_bridge.cpp sp/sp_ui_bridge.cpp
BRIDGE_C    := sp/sp_clink.c
BRIDGE_OBJS := $(patsubst %.cpp,build/obj/bridge/%.o,$(BRIDGE_CPP)) $(patsubst %.c,build/obj/bridge/%.o,$(BRIDGE_C))

ENGINE_OBJS := $(patsubst %.c,build/obj/engine/%.o,$(ENGINE_C))

MODULES := build/efgame.mod build/efui.mod

# the eboot only gets the table of runtime symbols the modules import
OBJS := $(ENGINE_OBJS) $(BRIDGE_OBJS) build/obj/spmod_syms.o

PKG_CONFIG ?= arm-vita-eabi-pkg-config

LIBS = $(FFMPEG_LIBS) -Wl,--whole-archive -lSceSysmodule_stub -Wl,--no-whole-archive -Wl,--start-group \
	-lvitaGL -lvitashark -lvorbisfile -lvorbis -logg -lspeexdsp -lSceAppMgr_stub \
	-lstdc++ -lc -lSceCommonDialog_stub -lSceAudio_stub -lSceLibKernel_stub -lSceShaccCgExt -ltaihen_stub \
	-lSceNet_stub -lSceNetCtl_stub -lpng -lzstd -lz -lSceDisplay_stub -lSceGxm_stub \
	-lSceCtrl_stub -lSceTouch_stub -lSceMotion_stub -lm \
	-lSceAppUtil_stub -lScePgf_stub -ljpeg -lSceRtc_stub -lScePower_stub \
	-lSceIme_stub -lSceAvPlayer_stub -lmathneon -lSceShaccCg_stub -lSceKernelDmacMgr_stub -Wl,--end-group

all: $(TARGET).vpk

$(TARGET).vpk: $(TARGET).velf $(MODULES)
	vita-make-fself -c -s $< build/eboot.bin
	vita-mksfoex -s TITLE_ID=$(TITLE) -s APP_VER=01.10 -d ATTRIBUTE2=12 "Elite Force SP" param.sfo
	vita-pack-vpk -s param.sfo -b build/eboot.bin $(TARGET).vpk \
		-a build/efgame.mod=modules/efgame.mod \
		-a build/efui.mod=modules/efui.mod \
		$(foreach f,$(VPK_DOCS),-a $(f)=licenses/$(notdir $(f))) \
		-a build/sce_sys/icon0.png=sce_sys/icon0.png \
		-a build/sce_sys/livearea/contents/bg.png=sce_sys/livearea/contents/bg.png \
		-a build/sce_sys/livearea/contents/startup.png=sce_sys/livearea/contents/startup.png \
		-a build/sce_sys/livearea/contents/template.xml=sce_sys/livearea/contents/template.xml

%.velf: %.elf
	cp $< $<.unstripped.elf
	$(PREFIX)-strip -g $<
	vita-elf-create $< $@

$(TARGET).elf: $(OBJS)
	$(CXX) $(ARCHFLAGS) -Wl,-q,--no-enum-size-warning -pthread $^ $(LIBS) -o $@

# ---- engine objects ----
# libmad: ARM-mode build with its ARM assembly fixed-point math (FPM_ARM), much faster than
# the portable FPM_64BIT C version for decoding the MP3 voice lines at level load.
build/obj/engine/code/libmad-0.15.1b/%.o: code/libmad-0.15.1b/%.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -DFPM_64BIT,$(CFLAGS)) -DFPM_ARM -marm -c $< -o $@

build/obj/engine/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# ---- bridge objects ----
build/obj/bridge/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(EFG_CXXFLAGS) -Isp -c $< -o $@
build/obj/bridge/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# ---- SP module objects ----
build/obj/efgame/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(EFG_CXXFLAGS) -c $< -o $@
build/obj/efgame/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(EFG_CFLAGS) -c $< -o $@
build/obj/efui/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(EFG_CXXFLAGS) -D_USRDLL -DUI_EXPORTS -c $< -o $@

# Partial link (-d: allocate common symbols) -> keep only the entry points global.
# build/obj/<mod>_mod.o keeps debug info for addr2line; build/<mod>.mod is the stripped
# file that ships in the VPK.
define MODULE_RULE
build/obj/$(1)_mod.o: $(2)
	$(LD) -r -d -o build/obj/$(1)_rel.o $(2)
	$(OBJCOPY) $(foreach s,$(3),--keep-global-symbol=$(s)) build/obj/$(1)_rel.o $$@
build/$(1).mod: build/obj/$(1)_mod.o
	$(OBJCOPY) --strip-debug --remove-section=.comment $$< $$@
endef
$(eval $(call MODULE_RULE,efgame,$(EFGAME_OBJS),$(EFGAME_KEEP)))
$(eval $(call MODULE_RULE,efui,$(EFUI_OBJS),$(EFUI_KEEP)))

# Runtime symbols the modules import (libc/libm/libstdc++/libgcc/pthread), as a table
# for the loader. Only names and addresses of library functions end up in the eboot.
build/obj/spmod_syms.S: $(MODULES) tools/gen_spmod_syms.awk
	$(PREFIX)-nm -u $(MODULES) | awk -f tools/gen_spmod_syms.awk > $@
build/obj/spmod_syms.o: build/obj/spmod_syms.S
	$(CC) $(ARCHFLAGS) -c $< -o $@

# license texts shipped inside the VPK (licenses/)
VPK_DOCS := $(wildcard LICENSES/GPL-2.0.txt LICENSES/STEF-Game-Source-License.txt LICENSES/README.md CREDITS.md)

# Build version shown in the perf overlay. GIT_VERSION can be passed on the make command line
# (the build helper does, because the WSL build copy has no .git); rewritten only when it changes.
build/obj/vita_version.h: FORCE
	@mkdir -p build/obj
	@echo '#define VITA_BUILD "$(GIT_VERSION)"' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@; rm -f $@.tmp
build/obj/engine/code/psp2/psp2_perf.o: build/obj/vita_version.h
FORCE:

clean:
	@rm -rf build/obj $(TARGET).velf $(TARGET).elf $(TARGET).elf.unstripped.elf $(TARGET).vpk build/eboot.bin ./param.sfo

.PHONY: all clean FORCE
