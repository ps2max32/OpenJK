# jaview: the PS2 renderer (rd-ps2, from Quake III's renderer_ps2)'s world of a map, flown along a recorded camera
# (jaview.c's head; PLAN-PS2.md, phase 1).
#
#   make [OUT=<dir>]     $(OUT)/jaview.elf (build/games/jaview), an MXOS program
#   make map MAP=t1_sour JADATA/maps/$(MAP).pmap from the paks in JADATA

HERE     := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
JA       := $(abspath $(HERE)/../../../..)
PS2MAX   ?= $(abspath $(JA)/../..)
MAXSDK   ?= $(PS2MAX)/libs/maxsdk
OUT      ?= $(PS2MAX)/build/games/jaview
REN      := $(JA)/code/rd-ps2
VSM_DIRS := $(REN)/vu
all: $(OUT)/jaview.elf
include $(MAXSDK)/mk/maxsdk.mk

# rp_world.c takes malloc from <stdlib.h>: picolibc's headers (the game's build makes them)
CFLAGS += -isystem $(PS2MAX)/build/games/jediacademy/picolibc/install/include
CFLAGS += -I$(REN) -mvu0 -ffast-math -cl-single-precision-constant
# the renderer's files but the game's side of it (rp_main, rp_shader)
OBJS   := $(OUT)/jaview.o $(patsubst %,$(OUT)/rp_%.o,list tex world poly bin)
REN_H  := $(wildcard $(REN)/*.h) $(REN)/vu/q3vu.h

$(OUT)/jaview.o: $(HERE)/jaview.c $(REN_H) $(MX_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/rp_%.o: $(REN)/rp_%.c $(REN_H) $(MX_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/jaview.elf: $(OBJS) $(VU_OBJS) $(MX_LIB) $(MX_CRT0) $(MX_LD)
	$(call link,$@,$(MX_CRT0) $(OBJS) $(VU_OBJS) $(MX_LIB))

JADATA ?= $(PS2MAX)/build/games/jediacademy/data/base
MAP    ?= t1_sour
map:
	@mkdir -p $(JADATA)/maps
	python3 $(JA)/code/ps2/tools/ps2map.py $(JADATA)/maps/$(MAP).pmap "$(JADATA)" $(MAP) --tex $(JADATA)/ps2tex.pk3 --stats

clean:
	rm -rf $(OUT)/jaview.elf $(OBJS) $(OUT)/vu

.PHONY: all map clean
