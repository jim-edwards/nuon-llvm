# Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
#
#   make          build/linkboot/NUON.CD with the VM Labs SDK
#   make iso      build/linkboot.iso, padded for the N501 (burn at 8x)
#   make smoke    run the disc in Nuance and keep a screenshot
#
# PROG=linktest builds the serial port test disc instead.

SDK ?= $(HOME)/nuance-playtest/sdk/nuon-sdk
NUANCE_DIR ?= $(HOME)/NuanceResurrection

export NUONSDK := $(SDK)
export VMLABS := $(SDK)/vmlabs
export VMBLESSDIR := $(SDK)/bless
export VMHOSTARCH := i386
export BUILDHOST := LINUX
export PATH := $(PATH):$(SDK)/bin/linux:$(VMLABS)/bin/linux

include $(VMLABS)/util/nuon_build_tools.mk

PROG ?= linkboot
B ?= ../build/$(PROG)
O := $(B)/obj

CFLAGS = -O2 -g -mreopt -Wall
LIBS = -lmml2d -lmutil

OBJ := $(O)/$(PROG).o $(O)/console.o

.PHONY: all iso smoke clean
all: $(B)/NUON.CD

$(B)/NUON.CD: $(B)/cd_app.cof
	cd $(B) && rm -f NUON.CD && CreateNuonCD

$(B)/cd_app.cof: $(B)/$(PROG).cof
	vmstrip -F -o $(B)/$(PROG).stripped.cof $<
	coffpack -o $@ $(B)/$(PROG).stripped.cof

$(B)/$(PROG).cof: $(OBJ)
	$(CC) -o $@ $(OBJ) $(LIBS)

$(O)/%.o: src/%.c src/*.h | $(O)
	$(CC) $(CFLAGS) -c $< -o $@

$(O):
	mkdir -p $@

# About 300 MB of padding before NUON.CD and some after: without it the
# N501 ejected the disc (see nuon-probe docs/burning.md).
iso: $(B)/NUON.CD
	rm -rf $(B)/iso && mkdir -p $(B)/iso
	cp $(B)/NUON.CD $(B)/iso/
	for n in AAPAD1 AAPAD2 AAPAD3 ZZPAD1; do head -c 104857600 /dev/urandom > $(B)/iso/$$n.DAT; done
	genisoimage -quiet -o ../build/$(PROG).iso -V NUON_$(shell echo $(PROG) | tr a-z A-Z) -iso-level 1 $(B)/iso
	rm -rf $(B)/iso

smoke: $(B)/NUON.CD
	mkdir -p $(B)/smoke
	$(NUANCE_DIR)/build-testing/nuance-cli --frames 240 --shot-every 240 \
		--out $(B)/smoke --timeout 120 $(B)/NUON.CD

clean:
	rm -rf $(B)
