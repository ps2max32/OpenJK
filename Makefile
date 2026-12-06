# OpenJK (Star Wars Jedi Knight: Jedi Academy, single player) on maxsdk: the
# PS2 port.
#
#   make [OUT=<dir>]     $(OUT)/jasp.elf
#   make run             jasp.elf in PCSX2, through the kernel's EMU build,
#                        with the game data in build/pcsx2-test/jediacademy
#                        (base/assets0.pk3 ...)
#
# The engine is C++: libc++ and libc++abi from the LLVM tree, without
# exceptions and threads, on a picolibc built with POSIX I/O (as games/doom3);
# code/ps2/ps2_posix.c puts open, read, stat, opendir ... on the IOP file
# server. SDL is not used: code/ps2 has the system layer (main loop, pad,
# timer, the GL window on libs/libgl, the sound on maxsdk's).
#
# The renderer (rd-vanilla) and the game (jagame) are linked in, each as one
# object whose symbols are local except its GetRefAPI / GetGameAPI (renamed
# rd_GetRefAPI, game_GetGameAPI): they have their own copies of q_shared,
# q_math ... (code/ps2/ps2_sys.cpp gives them to the engine's
# Sys_LoadDll / Sys_LoadSPGameDll). The game's object also keeps the cgame's
# dllEntry and vmMain.

HERE     := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PS2MAX   ?= $(abspath $(HERE)/../..)
MAXSDK   ?= $(PS2MAX)/libs/maxsdk
MAXSDK_OUT ?= $(PS2MAX)/build/libs/maxsdk
LIBOUT   := $(PS2MAX)/build/games/jediacademy
# REN: the renderer. vanilla: rd-vanilla on libgl. ps2: rd-vanilla's front end
# (models, Ghoul2, shaders, the scene) drawn by code/rd-ps2 (quake3's PS2
# renderer: the world from maps/<map>.pmap, beam racing), without libgl
REN      ?= vanilla
OUT      ?= $(LIBOUT)$(if $(filter ps2,$(REN)),-ps2)
all: $(OUT)/jasp.elf
MXGL     ?= $(PS2MAX)/libs/libgl
MXGL_ARENA_BYTES ?= 655360
MXGL_REC_BYTES ?= 524288
# 256: the cinematics (cl_cin.cpp, 256 x 256) and the menus; the world's
# textures are 128 (ps2tex.pk3)
MXGL_MAX_TEXTURE ?= 256
include $(MXGL)/mk/mxgl.mk
ifeq ($(REN),ps2)
# rd-ps2's VU1 programs (quake3's tools/ps2vu.py wrote them)
VSM_DIRS += $(HERE)/code/rd-ps2/vu
endif
include $(MAXSDK)/mk/maxsdk.mk
# an MXOS program (started by the kernel): the game in VM, libgl (or rd-ps2's
# drawing) in core
ifeq ($(REN),ps2)
GL_OBJS  = $(RP_OBJS) $(VU_OBJS)
MX_FAST_OBJS = $(RP_OBJS)
else
GL_OBJS  = $(MXGL_OBJS) $(HLSL_OBJS)
MX_FAST_OBJS = $(MXGL_OBJS)
endif

LLVM_SRC ?= $(PS2MAX_LLVM_SRC)
PICOLIBC_SRC ?= $(PS2MAX)/libs/picolibc
PICOLIBC := $(LIBOUT)/picolibc/install
LIBCXX   := $(LIBOUT)/libcxx/install
PICOLIBC_A := $(PICOLIBC)/lib/libc.a
LIBCXX_A   := $(LIBCXX)/lib/libc++.a
CXX      := $(LLVM)/clang++

LIBRT    = $(MAXSDK_OUT)/librt.a
# libmxc's malloc (TLSF), not picolibc's
LIBMXC_OBJS = $(OUT)/libc/glue.o $(MAXSDK_OUT)/libc/compat.c.o $(MAXSDK_OUT)/libc/atomic.c.o \
              $(MAXSDK_OUT)/libc/malloc.c.o
LIBC_LIBS = $(LIBMXC_OBJS) $(LIBCXX)/lib/libc++.a $(LIBCXX)/lib/libc++abi.a $(PICOLIBC_A) \
            $(MX_LIB) $(LIBRT)

TARGET   := --target=mips64el -mcpu=r5900 -mabi=n32 -fno-pic -mno-abicalls -G0
PS2DIR   := $(HERE)/code/ps2
SYSINC   := -isystem $(PS2DIR)/include -isystem $(PICOLIBC)/include
LIB_FLAGS := $(TARGET) -nostdlibinc $(SYSINC) -ffunction-sections -fdata-sections -D_GNU_SOURCE \
             -D_POSIX_TIMERS=1 -D_POSIX_MONOTONIC_CLOCK=200112L -Wno-c++11-narrowing

OPT ?= -Os
HOT_OPT ?= -O2
HOT := code/rd-vanilla/% code/rd-common/% code/ghoul2/% code/qcommon/cm_% code/qcommon/q_math \
       code/game/bg_pmove code/game/g_main code/ps2/% code/rd-ps2/% shared/qcommon/q_math
# LOG=1: the engine's console on the PS2's console
LOG ?= 1

COMMONDEFS := -D__PS2__ -DARCH_STRING=\"r5900\" -DFINAL_BUILD -DNDEBUG -D_GNU_SOURCE -DPS2_LOG=$(LOG) \
              $(if $(filter ps2,$(REN)),-DJA_REN_PS2)
GENINC   := -I$(OUT)/gen -I$(OUT)/gen/qcommon
COMMONINC := -I$(HERE)/code -I$(HERE)/shared -I$(HERE)/lib/gsl-lite/include $(GENINC) -I$(PS2DIR) \
             -I$(MAXSDK)/ee/include
# The FPU has no doubles: unsuffixed literals are float
# (-cl-single-precision-constant) and math.h's functions float versions
# (code/ps2/ps2_math.h, quake3's)
COMMON   := $(TARGET) $(OPT) -G0 -fno-common -ffunction-sections -fdata-sections -MMD \
            -ffinite-math-only -fno-math-errno -ffast-math -fapprox-func -mvu0 \
            -cl-single-precision-constant -include $(PS2DIR)/ps2_math.h \
            -fno-strict-aliasing -w $(COMMONDEFS) $(COMMONINC)
JACXXFLAGS := $(COMMON) -std=gnu++14 -fno-exceptions -fno-threadsafe-statics -nostdinc++ -nostdlibinc \
              -isystem $(LIBCXX)/include/c++/v1 $(SYSINC)
JACFLAGS   := $(COMMON) -std=gnu11 -nostdlibinc $(SYSINC)

# ---- the sources (OpenJK's CMake lists: code/ps2/sources.mk) ---------------
include $(PS2DIR)/sources.mk
SDL_SYS  := shared/sdl/sdl_sound.cpp shared/sdl/sdl_input.cpp shared/sdl/sdl_window.cpp \
            shared/sys/con_tty.cpp
# the console: printf (con_passive.cpp, not con_tty.cpp)
ENG_SRC  := $(filter-out $(SDL_SYS),$(src_engine)) shared/sys/con_passive.cpp $(src_minizip) \
            $(patsubst $(HERE)/%,%,$(wildcard $(PS2DIR)/*.cpp $(PS2DIR)/*.c)) \
            $(addprefix lib/zlib/,adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c \
              gzwrite.c infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)
RD_SRC   := $(src_renderer) $(src_jpeg) $(src_png)
GAME_SRC := $(src_game)
# REN=ps2: rd-vanilla with RD_PS2 and the glue (rp_ja.cpp), and the PS2
# renderer's own files (C, outside the module: they name nothing of it)
RP_SRC   := $(addprefix code/rd-ps2/,rp_bin.c rp_list.c rp_tex.c rp_world.c rp_poly.c rp_sky.c rp_gl.c)
ifeq ($(REN),ps2)
RD_SRC   += code/rd-ps2/rp_ja.cpp
endif

objs = $(patsubst %,$(OUT)/$(1)/%.o,$(basename $(2)))
ENG_OBJS  := $(call objs,eng,$(ENG_SRC))
RD_OBJS   := $(call objs,rd,$(RD_SRC))
GAME_OBJS := $(call objs,game,$(GAME_SRC))
RP_OBJS   := $(call objs,rp,$(RP_SRC))

ENG_DEFS  := -D_JK2EXE -DIOAPI_NO_64 -I$(HERE)/lib/minizip/include -I$(HERE)/lib/minizip/include/minizip -I$(HERE)/lib/zlib/include \
             -I$(MXGL_INC) -I$(MXGL_INC)/GL
RD_DEFS   := -DRENDERER -D_JK2EXE -I$(HERE)/code/rd-common -I$(HERE)/code/rd-vanilla -I$(HERE)/lib \
             -I$(HERE)/lib/jpeg-9a -I$(HERE)/lib/jpeg-9a/include -I$(HERE)/lib/libpng/include -I$(HERE)/lib/minizip/include \
             -I$(HERE)/lib/zlib/include -I$(MXGL_INC) -I$(MXGL_INC)/GL
GAME_DEFS := -DSP_GAME -I$(HERE)/code/game
ifeq ($(REN),ps2)
RD_DEFS   += -DRD_PS2 -I$(HERE)/code/rd-ps2
endif
RP_DEFS   := -I$(HERE)/code/rd-ps2 -I$(MXGL_INC)

GEN      := $(OUT)/gen/qcommon/q_version.h
$(GEN):
	@mkdir -p $(dir $@)
	printf '#define GIT_TAG "ps2"\n#define BUILD_PORTABLE\n#define SOURCE_DATE __DATE__\n' > $@

# FRAMES: end after that many frames with a picture (SHOT); ARGS: more of the
# engine's command line ("+map t1_sour"); DIR: the game's directory on the file
# server. They go into $(OUT)/gen/runcfg.h, rewritten only when they change.
RUNCFG := $(OUT)/gen/runcfg.h
$(shell mkdir -p $(OUT)/gen; printf '#define PS2_FRAMES %s\n#define PS2_ARGS "%s"\n#define PS2_SHOT "%s"\n#define PS2_DIR "%s"\n' \
  '$(or $(FRAMES),0)' '$(ARGS)' '$(or $(SHOT),host:jasp.tga)' '$(or $(DIR),/jediacademy)' > $(RUNCFG).new; \
  cmp -s $(RUNCFG).new $(RUNCFG) || mv $(RUNCFG).new $(RUNCFG); rm -f $(RUNCFG).new)

DEPS := $(GEN) $(LIBCXX_A) $(HERE)/Makefile
# $(call rules,dir,defs)
define rules
$(OUT)/$(1)/%.o: $(HERE)/%.cpp $(DEPS)
	@mkdir -p $$(dir $$@)
	$(CXX) $(JACXXFLAGS) $(2) $$(if $$(filter $(HOT),$$*),$(HOT_OPT)) -c $$< -o $$@
$(OUT)/$(1)/%.o: $(HERE)/%.c $(DEPS)
	@mkdir -p $$(dir $$@)
	$(CC) $(JACFLAGS) $(2) $$(if $$(filter $(HOT),$$*),$(HOT_OPT)) -c $$< -o $$@
endef
$(eval $(call rules,eng,$(ENG_DEFS)))
$(eval $(call rules,rd,$(RD_DEFS)))
$(eval $(call rules,game,$(GAME_DEFS)))
$(eval $(call rules,rp,$(RP_DEFS)))
# zlib's gz* files call read, write, close, lseek without unistd.h
$(OUT)/eng/lib/zlib/%.o: JACFLAGS += -include unistd.h

# HOT_CORE: the functions a frame of play runs most (code/ps2/hot-core.txt,
# made from a profile by code/ps2/tools/hotcore.py) in the core's fast text:
# their sections renamed .text.mx.fast.<name>, which maxsdk's linker script
# keeps core, under its large TLB entries (no TLB refills: a frame touches
# far more code than the VM's TLB entries cover). HOT_CORE= for none.
# HOT_DATA_CORE: the variables of ORDER's list (hot-data.txt) too, data,
# zeroed data and constants (their pages had the most refills of the data).
# The renames go to llvm-objcopy in a file of its arguments (too many for a
# command line).
HOT_CORE ?= $(HERE)/code/ps2/hot-core.txt
HOT_DATA_CORE ?= $(HERE)/code/ps2/hot-data.txt
# CORE_DATA: large variables a frame goes through all of (g_entities: 1.25
# MB, every entity every server frame: 15 % of the TLB refills in VM)
CORE_DATA ?= g_entities
HOT_DEP := $(wildcard $(HOT_CORE) $(HOT_DATA_CORE))
HOT_RSP := $(OUT)/gen/hot-rename.rsp
$(HOT_RSP): $(HOT_DEP) $(HERE)/Makefile
	@mkdir -p $(dir $@)
	{ $(if $(wildcard $(HOT_CORE)),awk 'NF { print "--rename-section .text." $$1 "=.text.mx.fast." $$1 }' $(HOT_CORE);) \
	  $(if $(wildcard $(HOT_DATA_CORE)),awk 'NF { for (k = 1; k <= 3; k++) { s = k == 1 ? "data" : k == 2 ? "bss" : "rodata"; \
	    print "--rename-section ." s "." $$1 "=." s ".mx.fast." $$1 } }' $(HOT_DATA_CORE);) \
	  for v in $(CORE_DATA); do for s in data bss; do echo "--rename-section .$$s.$$v=.$$s.mx.fast.$$v"; done; done; true; } | awk '!seen[$$0]++' > $@
HOT_RENAME := @$(HOT_RSP)
HOT_DEP += $(HOT_RSP)

# $(call module,name,entries,objects): one object, only its entries global
# (renamed <name>_<entry>)
define module
$(OUT)/$(1).o: $(3) $(HOT_DEP)
	$(LLVM)/ld.lld -m elf32ltsmipn32 -r -o $$@.r $(3)
	$(LLVM)/llvm-objcopy $(foreach e,$(2),--keep-global-symbol=$(e)) $$@.r $$@.l
	$(LLVM)/llvm-objcopy $(foreach e,$(2),--redefine-sym=$(e)=$(1)_$(e)) $(HOT_RENAME) $$@.l $$@
	rm -f $$@.r $$@.l
endef
$(eval $(call module,rd,GetRefAPI,$(RD_OBJS)))
# the game: also the cgame's dllEntry and vmMain (cl_cgame.cpp)
$(eval $(call module,game,GetGameAPI dllEntry vmMain,$(GAME_OBJS)))
MODULES := $(OUT)/rd.o $(OUT)/game.o

# the engine as one object, for HOT_CORE's renames
$(OUT)/eng.o: $(ENG_OBJS) $(HOT_DEP)
	$(LLVM)/ld.lld -m elf32ltsmipn32 -r -o $@.r $(ENG_OBJS)
	$(LLVM)/llvm-objcopy $(HOT_RENAME) $@.r $@
	rm -f $@.r

# maxsdk's libc glue with its read, write and _exit renamed: ps2_posix.c has
# them (files), and passes the console's on
$(OUT)/libc/glue.o: $(MAXSDK)/ee/libc/glue.c $(PICOLIBC_A) $(HERE)/Makefile
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -ffreestanding,$(CFLAGS)) -nostdlibinc $(SYSINC) -Dread=mx_glue_read \
	  -Dwrite=mx_glue_write -D_exit=mx_glue_exit -c $< -o $@

# the variables a frame touches next to each other, in as few pages of VM as
# can be (a variable a section; ld.lld --symbol-ordering-file): code/ps2/hot-data.txt,
# made from a level's pages (code/ps2/tools/hotdata.py)
ORDER ?= $(HERE)/code/ps2/hot-data.txt
JA_ORDER := $(if $(wildcard $(ORDER)),--symbol-ordering-file=$(ORDER) --no-warn-symbol-ordering)

$(OUT)/jasp.elf: $(OUT)/eng.o $(MODULES) $(GL_OBJS) $(MX_LIB) $(MX_CRT0) $(MX_LD) $(LIBC_LIBS) $(wildcard $(ORDER))
	$(call link,$@,$(JA_ORDER) --error-limit=0 --wrap=malloc --wrap=free --wrap=realloc --wrap=calloc \
	  --defsym=__mx_stack_size=0x80000 $(MX_CRT0) $(OUT)/eng.o $(MODULES) \
	  $(GL_OBJS) --start-group $(LIBC_LIBS) --end-group)

# ---- picolibc and libc++ ------------------------------------------------------
cxxlib: $(LIBCXX_A)
$(LIBCXX)/lib/libc++abi.a: $(LIBCXX_A) ;
$(MXGL_OBJS): $(PICOLIBC_A)

$(PICOLIBC_A):
	@mkdir -p $(LIBOUT)/picolibc
	sed "s|@LLVM@|$(LLVM)|g" $(MAXSDK)/ee/libc/cross-r5900.txt.in > $(LIBOUT)/picolibc/cross.txt
	meson setup --wipe $(LIBOUT)/picolibc/build-meson $(PICOLIBC_SRC) \
	  --cross-file $(LIBOUT)/picolibc/cross.txt --prefix=$(PICOLIBC) -Dmultilib=false \
	  -Dpicocrt=false -Dsemihost=false -Dtests=false -Dthread-local-storage=false \
	  -Dposix-io=true -Dspecsdir=none -Dio-long-long=true -Dbuildtype=release
	ninja -C $(LIBOUT)/picolibc/build-meson install

$(LIBCXX_A): $(PICOLIBC_A)
	cmake -G Ninja -S $(LLVM_SRC)/runtimes -B $(LIBOUT)/libcxx/build \
	  -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" -DCMAKE_BUILD_TYPE=Release \
	  -DCMAKE_INSTALL_PREFIX=$(LIBCXX) -DCMAKE_C_COMPILER=$(LLVM)/clang \
	  -DCMAKE_CXX_COMPILER=$(LLVM)/clang++ -DCMAKE_AR=$(LLVM)/llvm-ar \
	  -DCMAKE_RANLIB=$(LLVM)/llvm-ranlib -DCMAKE_C_FLAGS="$(LIB_FLAGS)" \
	  -DCMAKE_CXX_FLAGS="$(LIB_FLAGS)" -DCMAKE_SYSTEM_NAME=Generic \
	  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DRUNTIMES_USE_LIBC=picolibc \
	  -DLIBCXXABI_BAREMETAL=ON -DLIBCXXABI_ENABLE_ASSERTIONS=OFF \
	  -DLIBCXXABI_ENABLE_EXCEPTIONS=OFF -DLIBCXXABI_ENABLE_SHARED=OFF \
	  -DLIBCXXABI_ENABLE_THREADS=OFF -DLIBCXXABI_USE_LLVM_UNWINDER=OFF \
	  -DLIBCXXABI_USE_COMPILER_RT=ON -DLIBCXXABI_INCLUDE_TESTS=OFF \
	  -DLIBCXX_ENABLE_EXCEPTIONS=OFF -DLIBCXX_ENABLE_FILESYSTEM=OFF \
	  -DLIBCXX_ENABLE_MONOTONIC_CLOCK=ON -DLIBCXX_ENABLE_RANDOM_DEVICE=OFF \
	  -DLIBCXX_ENABLE_RTTI=ON -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXX_ENABLE_THREADS=OFF \
	  -DLIBCXX_ENABLE_WIDE_CHARACTERS=OFF -DLIBCXX_ENABLE_LOCALIZATION=ON \
	  -DLIBCXX_ENABLE_TIME_ZONE_DATABASE=OFF -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
	  -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXX_USE_COMPILER_RT=ON -DLIBCXX_CXX_ABI=libcxxabi \
	  -DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON -DLIBCXX_SHARED_OUTPUT_NAME=c++-shared \
	  -DLIBCXXABI_SHARED_OUTPUT_NAME=c++abi-shared
	ninja -C $(LIBOUT)/libcxx/build install-cxx install-cxxabi

# ---- running --------------------------------------------------------------------
# JADATA: a directory with the game's base/ (the demo's or the full game's),
# linked once to build/pcsx2-test/jediacademy
JADATA   ?=
RUNDIR   := $(PS2MAX)/build/pcsx2-test
run: $(OUT)/jasp.elf
	@[ -z "$(JADATA)" ] || [ -e $(RUNDIR)/jediacademy ] || ln -s "$(JADATA)" $(RUNDIR)/jediacademy
	cp $(OUT)/jasp.elf $(RUNDIR)/jasp.elf
	MXLOAD="host:jasp.elf" PCSX2_EE=interp $(PCSX2_RUN) $(PS2MAX)/build/apps/mxos-emu/mxkernel.elf $(or $(TIMEOUT),60)

# ---- the PS2's data -------------------------------------------------------------
# made from JADATA's base/ into it (needs ffmpeg and quake3's ps2conv):
# ps2tex.pk3 (paletted textures), ps2snd.pk3 (the sounds as SPU ADPCM) and
# ps2raw.pk3 (animations and music where they lie, the music also as ADPCM
# streams); the game maps the last two into VM
PS2CONV  ?= $(PS2MAX)/build/games/quake3/ps2conv/ps2conv
TOOLS    := $(HERE)/code/ps2/tools
data:
	@[ -n "$(JADATA)" ] || { echo "data: set JADATA to the directory with the game's base/"; exit 2; }
	$(TOOLS)/mkps2tex.sh "$(JADATA)/base" "$(JADATA)/base/ps2tex.pk3" $(PS2CONV)
	python3 $(TOOLS)/mkps2snd.py "$(JADATA)/base" "$(JADATA)/base/ps2snd.pk3" $(PS2CONV)
	python3 $(TOOLS)/mkps2raw.py "$(JADATA)/base" "$(JADATA)/base/ps2raw.pk3" $(PS2CONV)

clean:
	rm -rf $(OUT)/eng $(OUT)/rd $(OUT)/game $(OUT)/rp $(OUT)/vu $(OUT)/libc $(OUT)/gen $(OUT)/*.o $(OUT)/*.elf $(OUT)/*.map

.PHONY: all cxxlib run data clean
-include $(shell find $(OUT)/eng $(OUT)/rd $(OUT)/game $(OUT)/rp -name '*.d' 2>/dev/null)
