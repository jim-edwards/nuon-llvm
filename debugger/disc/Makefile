# Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
#
#   make          build/linkboot/NUON.CD (VM Labs SDK, nuon-llvm)
#   make iso      build/linkboot.iso, padded for the N501 (burn at 8x)
#   make smoke    run the disc in Nuance and keep a screenshot
#
# PROG=linktest builds the serial port test disc instead, and PROG=nuonmon
# the debug monitor (host/mkdebugdisc.py puts a program on it).
#
# Needs VMLABS set to the VM Labs SDK's vmlabs directory, and nuon-llvm's
# bin directory on PATH (or NUON_LLVM set to it): clang for the monitor's
# resident part, nuon-createcd for NUON.CD.

ifndef VMLABS
$(error set VMLABS to the VM Labs SDK's vmlabs directory)
endif
SDK ?= $(abspath $(VMLABS)/..)
NUON_LLVM ?= $(patsubst %/,%,$(dir $(shell command -v nuon-createcd)))
NUANCE_DIR ?= $(HOME)/NuanceResurrection

export NUONSDK := $(SDK)
export VMLABS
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
ifeq ($(PROG),nuonmon)
OBJ += $(O)/resident.o
endif

.PHONY: all iso smoke clean
all: $(B)/NUON.CD

$(B)/NUON.CD: $(B)/cd_app.cof
	cd $(B) && rm -f NUON.CD && $(NUON_LLVM)/nuon-createcd cd_app.cof

$(B)/cd_app.cof: $(B)/$(PROG).cof
	vmstrip -F -o $(B)/$(PROG).stripped.cof $<
	coffpack -o $@ $(B)/$(PROG).stripped.cof

$(B)/$(PROG).cof: $(OBJ)
	$(CC) -o $@ $(OBJ) $(LIBS)

$(O)/%.o: src/%.c src/*.h | $(O)
	$(CC) $(CFLAGS) -c $< -o $@

# The monitor's resident part: nuonstub, built with nuon-llvm's clang and
# linked at MON_BASE (payload/monitor.h), as a C array for the boot part to copy.
$(O)/nuonmon.o: ../payload/monitor.h
$(O)/resident.c: ../payload/nuonstub.c ../payload/hallink.h ../payload/monitor.h ../host/elf2c.py | $(O)
	$(NUON_LLVM)/clang --target=nuon -O2 -Wall -I$(VMLABS)/include -c ../payload/nuonstub.c -o $(O)/resident-stub.o
	$(NUON_LLVM)/clang --target=nuon -nostartfiles -Wl,--elf -Wl,-B,0x80740000 -Wl,-e,_mon_entry \
		$(O)/resident-stub.o -o $(O)/resident.elf
	python3 ../host/elf2c.py $(O)/resident.elf 0x80740000 0x10000 > $@
$(O)/resident.o: $(O)/resident.c
	$(CC) -O0 -c $< -o $@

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
