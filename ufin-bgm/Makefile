# Ufin Background Music (WUPS plugin) -> ufin_background_music.wps
#
# It compiles the SAME Ufin sources the app uses (config loader, Jellyfin client, networking + TLS, stream reader,
# decoder) straight from ../src -- nothing is copied -- and links the same FFmpeg libraries Ufin links.
#
#   make                      builds the plugin (links the local ../audiobridge/sdk/libaudiobridge.a; FFmpeg for Wii U is required in portlibs)
#   make BGM_NO_UI=1          builds without the settings menu (edit bgmusic_plugin.json by hand instead)
#   make SDROOT=\"/vol/external01\"   if your plugin sandbox mounts the SD card without the "fs:" prefix (see BUILDING.md)
#
# VERIFY: WUPS flags follow wiiu-env/WiiUPluginSystem's example plugin Makefile; the FFmpeg/mbedtls part mirrors
# Ufin's CMakeLists.txt. Compare both if linking fails.
.SUFFIXES:
# Host-only targets must remain usable without a devkitPro installation.
HOST_ONLY_GOALS := clean help test
ifeq ($(strip $(MAKECMDGOALS)),)
NEEDS_WIIU_TOOLCHAIN := yes
else ifneq ($(strip $(filter-out $(HOST_ONLY_GOALS),$(MAKECMDGOALS))),)
NEEDS_WIIU_TOOLCHAIN := yes
else
NEEDS_WIIU_TOOLCHAIN :=
endif
ifeq ($(NEEDS_WIIU_TOOLCHAIN),yes)
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=/opt/devkitpro")
endif
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
export DEVKITPPC
# wups_rules (installed with WUPS) provides WUPSSPECS and the "%.wps: %.elf" conversion, and includes wut_rules.
include $(DEVKITPRO)/wups/share/wups_rules
endif
CC  := $(DEVKITPPC)/bin/powerpc-eabi-gcc
CXX := $(DEVKITPPC)/bin/powerpc-eabi-g++
WUT_ROOT  := $(DEVKITPRO)/wut
WUMS_ROOT := $(DEVKITPRO)/wums
WUPS_ROOT := $(DEVKITPRO)/wups
PORTLIBS_WIIU := $(DEVKITPRO)/portlibs/wiiu
# where Ufin's FFmpeg build installs (see ../CMakeLists.txt). No trailing comment on the next line: spaces would end up in the path.
PORTLIBS_PPC := $(DEVKITPRO)/portlibs/ppc
UFIN := ../src
AB   := ../audiobridge

TARGET := ufin_background_music
BUILD  := build
MACHDEP ?= -DESPRESSO -mcpu=750 -meabi -mhard-float

PLUGIN_SRC := src/main.cpp src/bgm_player.cpp src/bgm_core.cpp src/bgm_config.cpp src/bgm_account.cpp src/bgm_favorites.cpp
# Only the AAC decoder and the MP4 demuxer are needed: this keeps the rest of FFmpeg (H.264, MPEG-4, MP3, AC-3 ... and
# their tables) out of the plugin. `make BGM_FULL_FFMPEG=1` builds without it.
ifndef BGM_FULL_FFMPEG
PLUGIN_SRC += src/bgm_ffmpeg_min.cpp
endif
ifndef BGM_NO_UI
PLUGIN_SRC += src/bgm_ui.cpp src/bgm_picker_ui.cpp src/bgm_player_ui.cpp src/bgm_shortcuts_ui.cpp src/bgm_library.cpp
endif
UFIN_CPP := $(UFIN)/ufin_log.cpp $(UFIN)/config_loader.cpp $(UFIN)/bgm_handoff.cpp $(UFIN)/http_client.cpp $(UFIN)/https_client.cpp \
            $(UFIN)/tls_conn.cpp $(UFIN)/net_conn.cpp $(UFIN)/dns_client.cpp $(UFIN)/tls_roots.cpp \
            $(UFIN)/http_stream_reader.cpp $(UFIN)/jellyfin_client.cpp \
            $(UFIN)/media/http_stream_io.cpp $(UFIN)/media/decoder.cpp
UFIN_C   := $(UFIN)/vendor/cJSON.c $(wildcard $(UFIN)/vendor/mbedtls/library/*.c)

OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(subst /,_,$(PLUGIN_SRC) $(UFIN_CPP) $(UFIN_C))))

DEFS := -D__WIIU__ -D__WUT__ -D__WUPS__
ifdef BGM_NO_UI
DEFS += -DBGM_NO_UI
endif
ifdef SDROOT
DEFS += -DBGM_SD_ROOT=$(SDROOT)
endif
INCLUDE := -Isrc -I$(UFIN) -I$(UFIN)/vendor -I$(UFIN)/vendor/mbedtls/include -I$(AB)/include \
           -I$(WUPS_ROOT)/include -I$(WUT_ROOT)/include -I$(WUMS_ROOT)/include -I$(PORTLIBS_WIIU)/include -I$(PORTLIBS_PPC)/include
# Ufin's own flags for its vendored mbedtls: see ../CMakeLists.txt (UFIN_TLS_MBEDTLS)
# A private FFmpeg (tools/build-small-ffmpeg.sh), searched before the shared one.
# Always the small private FFmpeg. `make FFMPEG_DIR=` (empty) uses the shared one on purpose.
FFMPEG_DIR ?= $(HOME)/ffmpeg-bgm
ifneq ($(FFMPEG_DIR),)
ifeq ($(filter clean,$(MAKECMDGOALS))$(wildcard $(FFMPEG_DIR)/lib/libavcodec.a),)
$(error No small FFmpeg in $(FFMPEG_DIR): run tools/build-small-ffmpeg.sh first)
endif
endif
ifneq ($(FFMPEG_DIR),)
INCLUDE := -I$(FFMPEG_DIR)/include $(INCLUDE)
endif
CFLAGS   := -g -Wall -O2 -ffunction-sections -fdata-sections $(MACHDEP) $(INCLUDE) $(DEFS) -DUFIN_TLS_MBEDTLS
CXXFLAGS := $(CFLAGS) -std=c++20
# The C code (Mbed TLS, cJSON) is not on the audio path: smaller beats faster there, and it needs no unwind tables.
CFLAGS_C := $(subst -O2,-Os,$(CFLAGS)) -fno-asynchronous-unwind-tables
LDFLAGS  := -g $(MACHDEP) $(RPXSPECS) $(WUPSSPECS) -Wl,-Map,$(BUILD)/$(TARGET).map -Wl,--gc-sections
LIBDIRS  := -L$(PORTLIBS_WIIU)/lib -L$(PORTLIBS_PPC)/lib -L$(AB)/sdk -L$(WUPS_ROOT)/lib -L$(WUT_ROOT)/lib -L$(WUMS_ROOT)/lib
# order matters for static linking (same as Ufin's CMakeLists.txt): avformat > avcodec > swresample > avutil
ifneq ($(FFMPEG_DIR),)
LIBDIRS := -L$(FFMPEG_DIR)/lib $(LIBDIRS)
endif
LIBS     := -laudiobridge -lnotifications -lavformat -lavcodec -lswresample -lavutil -lwups -lwut

# HELP.md: the help text (src/bgm_help.h) as a Markdown file for the repository. Made with the PC's own compiler on every
# build (the menu has no help screen: it would not fit in the Aroma menu's memory). If there is no PC compiler this only
# prints a note: it can never break the plugin build.
HOSTCXX ?= g++
HELP_MD := HELP.md
all: $(TARGET).wps $(HELP_MD)
help: $(HELP_MD)
test:
	bash ../tests/host/run_bgm_tests.sh
$(HELP_MD): tools/gen_help.cpp src/bgm_help.h src/bgm_shortcuts.h src/bgm_config.h | $(BUILD)
	@$(HOSTCXX) -std=c++17 -Isrc tools/gen_help.cpp -o $(BUILD)/gen_help && $(BUILD)/gen_help $@ && echo "wrote $@" || echo "note: $@ was not generated (no PC compiler: set HOSTCXX=...)"
$(BUILD):
	@mkdir -p $@
define cxxrule
$(BUILD)/$(subst /,_,$(1)).o: $(1) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $$< -o $$@
endef
define crule
$(BUILD)/$(subst /,_,$(1)).o: $(1) | $(BUILD)
	$(CC) $(CFLAGS_C) -c $$< -o $$@
endef
$(foreach f,$(PLUGIN_SRC) $(UFIN_CPP),$(eval $(call cxxrule,$(f))))
$(foreach f,$(UFIN_C),$(eval $(call crule,$(f))))
$(TARGET).elf: $(OBJS)
	$(CXX) $(OBJS) $(LDFLAGS) $(LIBDIRS) $(LIBS) -o $@
clean:
	rm -rf $(BUILD) $(TARGET).wps $(TARGET).elf
.PHONY: all clean help
