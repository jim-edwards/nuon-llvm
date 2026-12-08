# cctest: build the test program with the VM Labs compiler (mgcc, mg++) and
# with clang. utils/nuon-cctest.py drives this; see README.md.
#
#   make mgcc       cctest-mgcc.cof: mgcc and mg++, with clang's copy of the
#                   C benchmarks
#   make clang      cctest-clang.cof: clang and clang++, with mgcc's copy
#   make cds        NUON.CD images for each, in cd-mgcc/ and cd-clang/
#
# Variables: VMLABS (the SDK's vmlabs directory, needed for both builds:
# clang uses its headers and libraries), CLANG (nuon-llvm's clang), OPT (the
# optimisation options of both compilers, default -O2), O (where the build
# goes, default here).

OPT ?= -O2
CLANG ?= clang
NUON_TOOLS ?= $(dir $(CLANG))
O ?= .
MGCC = $(VMLABS)/bin/linux/mgcc
MGXX = $(VMLABS)/bin/linux/mg++

C_SRCS = main.c t_int.c t_float.c t_data.c t_flow.c t_lib.c bench.c
HEADERS = cctest.h expected.h font.h
LIBS = -lmml2d -lm

MGCC_NAME = mgcc $(OPT)
CLANG_NAME = clang $(OPT)
CLANG_CC = $(CLANG) --target=nuon
CLANG_CXX = $(CLANG)++ --target=nuon
# clang's helper functions, for the SDK linker: compiler-rt's builtins,
# converted to COFF. They go after libgcc, to supply only what it lacks
# (clang links the same way).
CLANG_RT = $(shell $(CLANG_CC) -print-file-name=libclang_rt.builtins.a 2>/dev/null)

all: mgcc clang

mgcc: $(O)/cctest-mgcc.cof
clang: $(O)/cctest-clang.cof

$(O)/cctest-mgcc.cof: $(C_SRCS) t_cxx.cpp $(HEADERS)
	rm -rf $(O)/obj-mgcc && mkdir -p $(O)/obj-mgcc
	for f in $(C_SRCS); do \
	  $(MGCC) $(OPT) -DBUILD='"$(MGCC_NAME)"' -DALT_BUILD='"$(CLANG_NAME)"' \
	    -DHAVE_ALT -c $$f -o $(O)/obj-mgcc/$${f%.c}.o || exit 1; done
	$(MGXX) $(OPT) -c t_cxx.cpp -o $(O)/obj-mgcc/t_cxx.o
	$(CLANG_CC) $(OPT) -DCCTEST_ALT -c bench.c -o $(O)/obj-mgcc/alt_bench.elf
	$(NUON_TOOLS)nuon-elf2cof -o $(O)/obj-mgcc/alt_bench.o \
	  $(O)/obj-mgcc/alt_bench.elf
	rm -rf $(O)/obj-mgcc/rt && mkdir -p $(O)/obj-mgcc/rt
	cd $(O)/obj-mgcc/rt && $(NUON_TOOLS)llvm-ar x $(abspath $(CLANG_RT)) && \
	  for f in *.o; do $(NUON_TOOLS)nuon-elf2cof -o c_$$f $$f || exit 1; done && \
	  $(VMLABS)/bin/linux/vmar rc ../librt.a c_*.o
	$(MGXX) -o $@ $(O)/obj-mgcc/*.o $(LIBS) -lgcc -lc $(O)/obj-mgcc/librt.a

$(O)/cctest-clang.cof: $(C_SRCS) t_cxx.cpp $(HEADERS)
	rm -rf $(O)/obj-clang && mkdir -p $(O)/obj-clang
	for f in $(C_SRCS); do \
	  $(CLANG_CC) $(OPT) -DBUILD='"$(CLANG_NAME)"' \
	    -DALT_BUILD='"$(MGCC_NAME)"' -DHAVE_ALT -c $$f \
	    -o $(O)/obj-clang/$${f%.c}.o || exit 1; done
	$(CLANG_CXX) $(OPT) -c t_cxx.cpp -o $(O)/obj-clang/t_cxx.o
	$(MGCC) $(OPT) -DCCTEST_ALT -c bench.c -o $(O)/obj-clang/alt_bench.o
	$(CLANG_CXX) -o $@ $(O)/obj-clang/*.o $(LIBS)

cds: $(O)/cd-mgcc/NUON.CD $(O)/cd-clang/NUON.CD

$(O)/cd-%/NUON.CD: $(O)/cctest-%.cof
	rm -rf $(O)/cd-$* && mkdir -p $(O)/cd-$*
	$(NUON_TOOLS)nuon-coffpack -o $(O)/cd-$*/cd_app.cof $<
	cd $(O)/cd-$* && $(NUON_TOOLS)nuon-createcd cd_app.cof

clean:
	rm -rf $(O)/obj-mgcc $(O)/obj-clang $(O)/cd-mgcc $(O)/cd-clang \
	  $(O)/cctest-mgcc.cof $(O)/cctest-clang.cof

.PHONY: all mgcc clang cds clean
