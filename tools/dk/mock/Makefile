# host build of the GL trace replayer on the deko3d GL layer against the hazard-checking deko3d stand-in:
#   make -f tools/dk/mock/Makefile && ~/warband-nx-out/dkmock/glplay_dkmock <trace> ~/warband-nx-out/dkshaders
OUT  ?= $(HOME)/warband-nx-out/dkmock
SRC  := $(dir $(lastword $(MAKEFILE_LIST)))
DK3D ?= $(HOME)/warband-nx-out
TOP  := $(SRC)../../..
CFLAGS = -O1 -g -fsanitize=address,undefined -Wall -DGLPLAY_DK -DDKGL_MOCK -I$(SRC) -I$(DK3D) -I$(TOP)/runtime/nx/dkgl

$(OUT)/glplay_dkmock: $(TOP)/tools/gltrace/glplay.c $(TOP)/tools/gltrace/glrec.h $(TOP)/runtime/nx/dkgl/wn_dkgl.c $(SRC)dkmock.c $(SRC)dkmock.h $(SRC)switch.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ $(TOP)/tools/gltrace/glplay.c $(TOP)/runtime/nx/dkgl/wn_dkgl.c $(SRC)dkmock.c -lm
