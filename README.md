# nuon-llvm

An open-source toolchain for the VM Labs NUON media processor (the MPE), built
on LLVM. The aim is a maintained replacement for the original NUON SDK tools,
which are closed-source 1990s binaries.

So far there is a **C and C++ compiler** (clang, with LLVM's C++ runtime),
an **assembler and disassembler**,
a **linker**, a **debugger** (LLDB), and converters between ELF and the COFF
format used by the NUON SDK, the NUON BIOS and the
[Nuance](https://github.com/andkrau/NuanceResurrection) emulator.

## Status

| Piece | State |
|---|---|
| C compiler (`clang --target=nuon`) | Compiles C with the calling convention, structure layout and symbol names of the VM Labs compiler (`mgcc`, GCC 2.95), so its objects link with the SDK's libraries and with `mgcc` objects. The driver takes `mgcc`'s NUON options (`-mpe0`..`-mpe3`, `-mrom`, `-mbl`, `-mnopatch`) and links as `mgcc` does. The code generator packs instructions into packets, fills branch delay slots, uses the short encodings and counts loops in `rc0`; over the [performance tests](https://github.com/jim-edwards/nuon-llvm/wiki/Performance) its code is faster and smaller than `mgcc`'s at every optimisation level, running 1.3 to 1.7 times as fast while `mgcc`'s is 16 to 28% bigger, and VM Labs' port of Doom runs 1.10 to 1.28 times as fast (its code is 4 to 13% smaller at every level but `-O2`, where it is 1% bigger). `-mlocal` builds code for an MPE's local instruction memory, and `-mcache-line=64` code for 64-byte instruction cache lines, which the BIOS sets up. |
| C++ (`clang++ --target=nuon`) | C++ with clang's usual (Itanium) C++ ABI and LLVM's libc++, libc++abi and libunwind: exceptions, RTTI, static constructors, and the standard library without iostreams, threads, files or clocks. It is not the ABI of the VM Labs C++ compiler (`mg++`, GCC 2.95), so it cannot link with `mg++`'s C++ objects or the SDK's C++ libraries (AGL, Impulse); C functions can be called both ways. |
| Assembler (`llvm-mc -triple=nuon`) | Accepts the syntax of the VM Labs assembler, llama: packets, local labels, equates, macros, `.origin` and the llama data directives. Picks the same encodings as llama. |
| Disassembler (`llvm-objdump`, `llvm-mc --disassemble`) | Decodes every encoding llama produces and prints llama syntax that reassembles to the same bytes. |
| Debugger (`lldb`) | LLDB knows the NUON: it reads programs built with `-g`, disassembles, and debugs them over the GDB remote protocol with source lines, variables, breakpoints, stepping and backtraces (from the DWARF call frame information, or from the frame layout both compilers use). In Nuance (`--gdb PORT`) the four MPEs are its threads; on a real player (Samsung DVD-N501) it debugs the program on MPE3 through a USB adapter in controller port 1 and a debug monitor disc (`debugger/`). |
| `nuon-elf2cof` | Writes relocatable COFF that the VM Labs linker (`vmld`) links, and executable COFF that Nuance loads. |
| Linker (`ld.lld`, `nuon-ld`) | `ld.lld` applies every NUON relocation. `nuon-ld` takes `vmld`'s options and lays programs out as `vmld` does, linking ELF objects and the SDK's COFF objects and libraries. |
| `nuon-cof2elf` | Converts the SDK's COFF objects and libraries to ELF (`nuon-ld` does this itself), and a linked COFF program to ELF with its `mgcc -g` debugging information as DWARF, for LLDB. |
| `nuon-coffpack` | Replaces the SDK's `coffpack`: merges a program's sections for loading from a disc. Same options and output. |
| `nuon-vmstrip` | Replaces the SDK's `vmstrip`: removes symbols and debugging information from objects and programs. Same options (except `-D`, for drivers) and output. |
| `nuon-makeapp` | Replaces the SDK's `vmmakeapp`, which signs a program for DVD (`nuon.run`): same arguments and output, with the SDK's signing key. It makes the GnuPG 1.x ElGamal signature itself, which current GnuPG cannot. |
| `nuon-blessdriver` | Replaces the SDK's `blessdriver`: writes a driver's 32-byte blessing (`<driver>.bless`), the MD5 of the whole file. Same output. |
| `nuon-blessdisk` | Replaces the SDK's `blessdisk`: writes a disc's blessing (`<program>.bless`) — the 112-byte block, the empty hash list sized to the image, and the signature area — reading `nuon.dat` for its size. Same output. |
| `nuon-hash-image` | Replaces the SDK's `hash-image`: writes the MD5 of each 128 KiB block of a disc image (`<image>.hash`). Same output. |
| `nuon-authinfo` | Replaces the SDK's Windows-only `authinfo`: prints a signed program's blessing (version, app type, program offset, and for version 2 the media and the lead-in string's offset) and takes the COFF program back out. Same switches and output, with its bugs fixed. |
| `nuon-h2i` | Replaces the SDK's `h2i`, which writes the layouts of C structures, unions and enums as llama symbols for assembly code. It reads the C with clang's front end, laid out as `mgcc` lays it out: the same output for all 278 of the SDK's headers. |
| `nuon-datatool` | Replaces the SDK's `DataTool`, a Windows-only GUI program, with a command line: joins a program's data files into the disc's `NUON.DAT` and writes where each one is (`-dat.h`, `-dat.i`, `-dat.c`, `-dat.s`), or reads a DataTool project (`-list`). Same data file and exports, with its bugs fixed. |
| `nuon-createcd` | Replaces the SDK's `CreateNuonCD`, which is Windows-only: writes the `NUON.CD` image for a CD-R. Same command line and output; it takes the signed CD loader from the SDK. |
| Graphics converters | `nuon-bmp2mbm`, `nuon-mbminfo`, `nuon-mbmpos`, `nuon-mergembm` and `nuon-tfn2mbm` replace the SDK's Windows-only M3DL texture tools (`BMP2MBM`, `MBMINFO`, `MBMPOS`, `MERGEMBM`, `TFN2MBM`), `nuon-m3dinfo` its model lister (`M3DINFO`), and `nuon-rgb2ycrcb` its `rgb2ycrcb`: same options, messages and output, down to the colour quantizer's choices. `nuon-mbm2bmp` and `nuon-ycrcb2bmp` go the other way, back to BMP files. |
| `nuon-mergemf` | Replaces the SDK's Windows-only `mergemf`, which merges the tracks of a MIDI file into one for the SDK's MIDI player, with `-StripText` and `-Karaoke`. Same output. `nuon-splitmf` goes the other way: a track for each channel, for editing in a sequencer, or a .KAR file with `-Karaoke`. |
| C and media libraries | The SDK's, for now. `runtime/c99` adds the parts of C99 that its C library lacks and libc++ needs (`snprintf`, `strtoll`, `<inttypes.h>`, the C99 math functions). `runtime/c` keeps the SDK's `<stdbool.h>` in front of clang's, so `bool` is its 4-byte enum, as in `mgcc`. |

How this was checked:

- `bench/cctest`, a test and benchmark program, runs 42 feature tests and 22 benchmarks built by `mgcc`/`mg++` and by clang, at every optimisation level, in Nuance or on a NUON: both builds compute the same, and each build also runs the other compiler's copy of the C benchmarks, so their speed is compared on the same machine. Results come back from the screen; `utils/nuon-cctest.py` builds, runs and reads them.
- `perf`, 27 performance tests, builds each with `mgcc` and with clang at every optimisation level, runs them in Nuance's cycle model and checks every result against the same program built for the host; it also builds VM Labs' port of Doom from the homebrew collection's source and plays a demo, whose checksums every build must match; `perf/nuon-fuzz.py` builds random C programs at every level and compares their results with the host's.
- C test programs (integer and floating-point arithmetic, memory, calls, control flow) print the same results when built by clang at every optimisation level as when built by `mgcc`. An ABI test is built from two files compiled by each compiler and linked in all four combinations.
- All the SDK's C sample programs that `mgcc` builds on Linux also build with clang standing in for it. Run in Nuance, 37 of the 53 programs give screenshots identical to the `mgcc` builds'. The other 15 that draw a screen depend on timing (clocks, animations, random seeds), and their screens were checked by eye. (Two SDK samples are C++ and use the SDK's C++ libraries, so they need `mg++`.)
- A C++ test program using what `mg++` supports (classes, multiple and virtual inheritance, templates, RTTI, exceptions, static construction) prints the same built by `mg++` and by clang at every optimisation level. A second one uses libc++ (containers, strings, algorithms, smart pointers, `std::function`, `<variant>`, library exceptions) and prints what it prints built natively on the host.

- Every 16-bit word, and a dense sample of 32-, 48- and 64-bit words, was decoded and the result reassembled by llama to the same bytes.
- The hand-written assembly in Nuance (its BIOS and minibios) assembles to output identical to llama's.
- Objects converted with `nuon-elf2cof` link with `vmld` to the same executable as llama's.
- `nuon-coffpack`, `nuon-createcd` and `nuon-vmstrip` write the same bytes and messages as `coffpack`, `CreateNuonCD` and `vmstrip` for every SDK sample program (and, for `vmstrip`, every object, with random option sets), and for test files made to try each rule and error case.
- `nuon-blessdriver`, `nuon-blessdisk` and `nuon-hash-image` write the same `.bless` and `.hash` files as the SDK's `blessdriver`, `blessdisk` and `hash-image`, checked next to them on programs and images of many sizes, with and without a `nuon.dat`, and at the block boundaries.
- The graphics converters were run next to the SDK's (under Wine) on the SDK samples' images, which they convert to identical files, and on about a thousand random images and option sets: `nuon-bmp2mbm` writes the same files and messages for all of them. The differences that remain are listed in each tool's header comment.
- All 55 SDK sample programs that build on Linux, relinked with `nuon-ld` from the same objects and libraries, are identical to `vmld`'s output: every section's load and run address and contents, and every global symbol.

The [wiki](https://github.com/jim-edwards/nuon-llvm/wiki) tracks how the
disassembler and assembler do on commercial NUON software, and how the
compiler's code compares with `mgcc`'s.

## Bugs in the original SDK

Bugs found in the VM Labs SDK while building and testing nuon-llvm, and what
nuon-llvm does about them. Most were found by `bench/cctest`, which runs the
same tests built with both toolchains, or by comparing the replacement tools
with the originals.

| Where | The SDK's bug | nuon-llvm |
|---|---|---|
| libgcc, `__moddi3` | Signed 64-bit remainder is wrong for negative operands (`-1 % 1` gives `0xffffffff00000000`) and crashes on some (`LLONG_MIN % -3`). | Fixed: clang uses compiler-rt's, which is right. |
| `mgcc`, `unsigned` to `float` | Wrong from 2^31 up (`0xffffffff` becomes 2^33), and truncates instead of rounding. | Fixed: clang calls compiler-rt's `__floatunsisf`, correctly rounded. |
| libgcc, `int` to `float` | Truncates instead of rounding to nearest (`123456789` gives `123456784.0f`, not `123456792.0f`). | Fixed: clang converts through compiler-rt, correctly rounded. |
| libgcc, soft float | `float` and `double` addition, subtraction, multiplication and division, and `double` to `float`, truncate where IEEE 754 rounds to nearest: about half of all `double` results are one unit in the last place off. | Opt-in fix: link with `-lieeefp` for compiler-rt's correctly rounded versions. They are two to three times slower, so by default clang still uses the SDK's (and its results match `mgcc`'s). |
| libm | Uses `signgam` but never defines it, so `lgamma` does not link. | Fixed: `libc99` defines it. |
| libgcc, `__mulsf3` (the 2024 rounding fix in the SDK's repository) | Assembled without llama's `-c`, so it is not padded for the cache and asks for 8-byte alignment where VM Labs' original asks for 32. Linked, its packets cross 32-byte cache lines, and on a real NUON every `float` multiplication raises an address exception or returns garbage. Emulators don't model cache lines, so only hardware shows it; `bench/cctest` failed its `float` and `libm` tests and crashed on an N501, with both compilers. | Fixed: clang links `libsdkfix.a` first, whose `__mulsf3` gives the same results and is laid out for the cache; `nuon-ld` warns about code like it. The SDK fix (`llama -c`) is proposed in [cubanismo/nuon-sdk#2](https://github.com/cubanismo/nuon-sdk/pull/2). |
| `mg++` runtime | A failing `dynamic_cast` to a reference aborts the program instead of throwing `std::bad_cast`. | Fixed: clang++ uses libc++abi. |
| `mgcc` | In an initializer, the value after an unnamed zero-width bit-field goes astray: `struct { char c; int :0; char d; char e; } s = { 1, 2, 3 };` leaves `d` 0. | Fixed: clang skips unnamed bit-fields, as C requires. |
| `mgcc` (SDK release 2) | Assigning a structure to a member of a local structure goes wrong from `-O1` up: after `box.min = p; box.max = p;`, `box.min` reads as zero, and `r.min = f(r.min, d);` in a function that returns `r` gives wrong values. | Fixed: clang copies them. |
| `mgcc` (SDK release 2) | `box.min = vmin(box.min, p); box.max = vmax(box.max, p);` in a loop, with `vmin` and `vmax` returning structures, stops the compiler at `-O2` and `-Os`: "Internal compiler error in `schedule_region', at haifa-sched.c:7777". | Fixed: clang compiles it. |
| `llama -O` (SDK release 2; `mgcc -mreopt`) | Packing the compiler's output, it can form a packet with two instructions that have 32-bit operands, then rejects its own result: "More than one instruction in packet uses a 32 bit operand" (here at a `jsr` whose next instruction moves an address). Chomp 14E (homebrew) fails to build at `-Os -mreopt` and `-mreopt-more` this way; plain `-Os` and `-O2 -mreopt` build. | Fixed: clang's packets keep to one 32-bit operand. |
| `mg++` | A member already built when a constructor throws is not destroyed, and the program crashes afterwards. | Fixed: clang++ destroys it. |
| `vmld` | The 48-bit branch relocation writes the absolute target address into the branch; the addr/mvr immediate relocation is not supported ("Unknown relocation mvr48"); 8- and 16-bit data relocations come out wrong. | Fixed: `nuon-ld` (`ld.lld`) applies all of them. |
| `MBMPOS` | In a file from `MERGEMBM` or `TFN2MBM` whose texture table is padded, it writes the load addresses to the wrong places, corrupting the file. | Fixed: `nuon-mbmpos` finds the bitmaps. |
| `MBMINFO`, `MBMPOS` | A name with an extension other than `.MBM` is garbled or replaced, so `.MBI` images cannot be listed or placed. | Fixed: any name works. |
| `authinfo` | `-l` (`--leadin`) prints nothing; only `-v` shows the lead-in offset. A byte 0xFF in the version, app type or an offset is taken for the end of the file, so such a file cannot be read, and bytes from 0x80 are sign-extended (version 0x0180 prints as 128, offsets from 2 GiB as negative numbers). Unknown long switches are silently ignored. | Fixed: `nuon-authinfo` reads and prints them all, and rejects unknown switches. |
| `h2i` | Exits with 0 and writes nothing when a file does not compile; its default compiler, `merlin-local-gcc`, is not in the SDK, so it fails that way unless given `-C mgcc`. A definition met again in a second file (from a header both include) is written again without its members, and tagless ones restart at `$0fake` in each file, so their names clash. Switches after a file name are compiled as files. | Fixed: `nuon-h2i` stops on errors, writes each definition once, numbers tagless ones on and takes switches anywhere. |
| `DataTool` | `NUMBLOCKS` is the size divided by the block size, one short for a file that does not start on a block and crosses one more, so reading that many blocks misses its end. The `.c` table has no commas between its entries and does not compile, and the FILENAME field writes nothing. Names keep characters that cannot be in a C name (`A+B(C)!_X`, `9LIVES_BIN`). Its "simple file system directory" is little-endian, its data starts 16 bytes per file later than the directory says, and the exports ignore it. | Fixed in `nuon-datatool`. |
| `M3DINFO` | Prints each vertex's x coordinate three times instead of x, y and z. | Fixed: `nuon-m3dinfo` prints all three. |
| M3DL manual | Gives the magic number of a version 2 model (with a bounding box) as `0x4d444411`; the library and `M3DINFO` use `0x4d334411` ("M3D", 0x11). | `nuon-m3dinfo` reads `0x4d334411`, as the SDK's tools do. |
| `rgb2ycrcb` | BMP files with a palette give no output or pixels from the wrong places, and every source after the first comes out short or empty. | Fixed: `nuon-rgb2ycrcb` converts them all. |

Bugs that change what a program or a file contains are otherwise kept where
compatibility needs them: `nuon-bmp2mbm` writes exactly what `BMP2MBM` writes,
including the colour table entries it leaves over from earlier
quantizations, and nothing changes the ABI.

## SDK tools and their replacements

Every program in the SDK's `bin` and `bless` directories that something
here, or a standard tool, takes the place of:

| SDK tool | What it does | Replacement |
|---|---|---|
| `mgcc`, `mg++` (`mgcc-real`, `mg++-real`, `mgcc-wrapper`, `cc1`, `cc1plus`, `collect2`) | C and C++ compilers | `clang`, `clang++` with `--target=nuon` |
| `vmcpp` | C preprocessor | `clang -E` |
| `llama`, `merlin-local-as` | Assembler | `llvm-mc` (llama syntax) |
| `vmld` | Linker | `nuon-ld` (`vmld`'s options), `ld.lld` |
| `vmar`, `merlin-local-ranlib` | Archiver | `llvm-ar`, `llvm-ranlib` |
| `vmstrip` | Removes symbols | `nuon-vmstrip` |
| `coffpack` | Merges a program's sections | `nuon-coffpack` |
| `CreateNuonCD` | Makes the `NUON.CD` image for a CD-R | `nuon-createcd` |
| `vmmakeapp` (`blessapp`, `padapp`, `gpg`) | Signs a program for DVD | `nuon-makeapp` |
| `vmmakedisk`, `vmmakedisktemplate` (`blessdisk`, `hash-image`) | Blesses a disc | `nuon-blessdisk`, `nuon-hash-image`; the signing step needs a key nobody has (see below) |
| `vmmakedriver` (`blessdriver`, `paddriver`) | Blesses a driver | `nuon-blessdriver`; signing as for discs |
| `authinfo` | Prints a signed program's blessing | `nuon-authinfo` |
| `h2i` | C structure layouts as llama symbols | `nuon-h2i` |
| `DataTool` | Builds `NUON.DAT` from data files | `nuon-datatool` |
| `bmp2mbm`, `mbminfo`, `mbmpos`, `mergembm`, `tfn2mbm` | M3DL texture tools | `nuon-bmp2mbm`, `nuon-mbminfo`, `nuon-mbmpos`, `nuon-mergembm`, `nuon-tfn2mbm` |
| `rgb2ycrcb` | Converts images to YCrCb | `nuon-rgb2ycrcb` |
| `m3dinfo` | Lists an M3D model | `nuon-m3dinfo` |
| `mergemf` | Merges the tracks of a MIDI file | `nuon-mergemf` |
| `vmnm` | Lists symbols | `llvm-objdump -t`, `llvm-readobj --symbols` (on ELF; `nuon-cof2elf` converts the SDK's COFF) |
| `vmdisasm` | Disassembles | `llvm-objdump -d` |
| `coffdump`, `vmdump` | Dump object files and programs | `llvm-readobj`, `llvm-objdump` (as for `vmnm`) |
| `c++filt` | Demangles C++ names | Any LLVM's `llvm-cxxfilt`, for clang's (Itanium) names; `mg++`'s GCC 2 names have none |
| `vmocopy` | GNU objcopy for COFF (no SDK makefile uses it) | Any LLVM's `llvm-objcopy`, on the ELF file before `nuon-elf2cof` |
| `gmake` | GNU make | GNU make |
| `vmcrlf` | Converts line ends between DOS and Unix | `dos2unix`, `unix2dos` |

nuon-llvm also has tools the SDK lacks: `nuon-elf2cof` and `nuon-cof2elf`
convert between ELF and COFF, `nuon-mbm2bmp` and `nuon-ycrcb2bmp` turn NUON
images back into BMP files, and `nuon-splitmf` splits a merged MIDI file
into tracks again.

## SDK tools without a replacement

These have nothing yet; any of them could be added later.

| SDK tool | What it does |
|---|---|
| Disc and driver signing (`gpg` in `vmmakedisk`, `vmmakedriver`) | Signs a disc's or driver's blessing. The tools that write the blessings are replaced; the signing keys are protected by passphrases that were never released. |
| `createrom` | Builds flash images for development hardware |
| `zcoff` | Compresses a COFF file |
| `genhooks`, `vmexpr` | VM Labs' internal build helpers |
| `mload` | Loads and runs programs on development hardware (Nuance runs them on a PC; a CD-R made with `nuon-createcd` runs them on a player) |
| `puffin`, `puffin2k`, `puffin5`, `xlisp`, `xlisptk`, `mtrace` | Debugging and tracing on development hardware (LLDB debugs programs in Nuance) |
| `gcov`, `gprof` | GCC coverage and profiling |
| `vmupdate` | Updates the SDK (not needed) |

## Using it

Compile and link a C program against the SDK (`--sysroot`, or `$VMLABS` as
set up for the VM Labs tools, names the SDK):

```sh
clang --target=nuon -O2 -c game.c -o game.o
clang --target=nuon -mpe3 -mrom -o game.cof game.o -lmml2d -lnise
```

C++ is the same with `clang++`, which adds libc++ and links `-lc++ -lc++abi
-lunwind -lc99 -lm`:

```sh
clang++ --target=nuon -O2 -o game.cof game.cpp -lmml2d
```

The driver passes `nuon-ld` the same layout, start files and libraries as
`mgcc`, then `libclang_rt.builtins.a`, which supplies the few helpers (such as
`__floatunsidf`) that the SDK's `libgcc` lacks.

To build existing SDK code, put a script named `mgcc` ahead of the SDK on
`PATH`. Code of that era is C89 and leans on things modern compilers reject
by default:

```sh
#!/bin/sh
exec clang --target=nuon -std=gnu89 -Wno-error=int-conversion \
  -Wno-error=incompatible-pointer-types -Wno-error=implicit-int \
  -Wno-error=implicit-function-declaration -Wno-error=return-mismatch "$@"
```

Assemble llama source to an ELF object, then convert it:

```sh
llvm-mc -triple=nuon -filetype=obj game.s -o game.o
nuon-elf2cof game.o -o game.cof                 # relocatable, for vmld
nuon-elf2cof --executable bios.o -o bios.cof    # every section has an .origin
```

Link, with the same options as `vmld`:

```sh
nuon-ld -e __start -B 0x80010000 -o game.cof crt0.o game.o -lc -lrombios
```

`nuon-ld` runs `ld.lld`, `nuon-cof2elf` and `nuon-elf2cof` from its own
directory. It finds `-l` libraries in `-L` directories, `$VMLD_LIBRARY_PATH`
and `$VMLABS/lib`, as `vmld` does, so it can stand in for `vmld` under `mgcc`
and the SDK makefiles. `--elf` writes an ELF executable instead of COFF. It
warns about code that a real NUON would run wrongly from its instruction cache
(packets that cross a 32-byte cache line, from code assembled with `llama`
without `-c`; see the design notes).

Make a CD-R image, as the SDK's makefiles do (`$VMLABS` names the SDK, whose
`CreateNuonCD.exe` holds the loader that the player runs from the disc):

```sh
nuon-coffpack -o cd_app.cof game.cof
nuon-createcd cd_app.cof                        # writes NUON.CD
```

Both take the same arguments as `coffpack` and `CreateNuonCD`, so copies
named after those can stand in for them in SDK makefiles. `nuon-vmstrip`
does the same for `vmstrip` (`nuon-vmstrip -F -o small.cof game.cof` removes
all symbols). `nuon-createcd
--nuon-run=FILE` takes the loader from a file instead.

Sign a program for a DVD-R, as `vmmakeapp` does (`$VMBLESSDIR` names the
SDK's `bless` directory, whose keyring holds the signing key):

```sh
nuon-makeapp cd_app.cof 0                       # writes cd_app.cof.app; rename it nuon.run
```

Convert images for M3DL, as the SDK's samples do, and back:

```sh
nuon-bmp2mbm -YCRCB -4 -T255,255,255 -M4096 sprite.bmp   # writes sprite.MBM
nuon-bmp2mbm -IMG -YCRCB -16 bg.bmp                      # writes bg.MBI
nuon-mergembm '*.mbm' all                                # writes all.MBM
nuon-rgb2ycrcb -f_e888Alpha -a2 -o logo.ycrcb logo.raw
nuon-mbm2bmp -mips sprite.MBM                            # sprite_0.bmp, ...
nuon-ycrcb2bmp -w 64 -o logo.bmp logo.ycrcb
```

Test the compiler against the SDK's, in Nuance or on a NUON (see
`bench/cctest/README.md`):

```sh
utils/nuon-cctest.py run --tools build/bin --nuance-cli /path/to/nuance-cli
utils/nuon-cctest.py decode capture-*.png     # frames captured from a NUON
```

Disassemble:

```sh
llvm-objdump -d game.o
echo "0x9c 0x83 0xa0 0x90 0x48 0xa6 0x00 0x22" | llvm-mc -triple=nuon --disassemble
```

Packets are printed and written as llama writes them:

```
{	mul	r3,r4,>>#16,r4
	ld_s	(r5),r6
	add	r1,r2
}
```

### Debugging

Build with `-g`, and link the program a second time as ELF for the debugger
(`-Wl,--elf`; the layout is the same):

```sh
clang --target=nuon -g -O0 -c game.c -o game.o
clang --target=nuon -g -o game.cof game.o
clang --target=nuon -g -o game.elf game.o -Wl,--elf
```

Run the COFF program in Nuance with its debug server (`--gdb PORT`: in the
headless runner `nuance-cli`, the Windows and Linux builds, or the libretro
core's core option), which stops before the first instruction and waits for a
debugger, then attach LLDB with the ELF file:

```sh
nuance-cli --gdb 5555 game.cof &
lldb game.elf -o "gdb-remote 5555"
(lldb) breakpoint set -n main
(lldb) continue
(lldb) bt
(lldb) frame variable
```

`lldb-dap` is LLDB for editors that speak the Debug Adapter Protocol. In
Visual Studio Code, install the [LLDB DAP](https://marketplace.visualstudio.com/items?itemName=llvm-vs-code-extensions.lldb-dap)
extension, set `lldb-dap.executable-path` to nuon-llvm's `lldb-dap`, and
attach to the debug server with a configuration in `.vscode/launch.json`:

```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Nuance",
      "type": "lldb-dap",
      "request": "attach",
      "program": "${workspaceFolder}/game.elf",
      "gdb-remote-port": 5555
    }
  ]
}
```

Nuance's debug server can also stop the program for crashes, watchpoints
(`watchpoint set variable score`), BIOS calls, interrupts, comm bus packets,
DMA and video fields, passes the program's `kprintf` output to the debugger,
and has monitor commands (`process plugin packet monitor help` in LLDB; in VS
Code's Debug Console the same after a backquote), among them one that writes
the BIOS's symbols for LLDB. The
[Debugging](https://github.com/jim-edwards/nuon-llvm/wiki/Debugging#more-than-breakpoints)
wiki page has them all, with VS Code screenshots.

On a real NUON player (tested on the Samsung DVD-N501): a USB adapter in
controller port 1, a debug monitor disc that carries the program, and
`debugger/host/nuondbg.py` as the debug server, then the same `gdb-remote`.
See `debugger/README.md` and the
[Debugging](https://github.com/jim-edwards/nuon-llvm/wiki/Debugging) wiki
page.

Programs built by `mgcc` can be debugged at the instruction level: link
their objects again with `clang --target=nuon ... -Wl,--elf`, which lays them
out as `vmld` does, for an ELF file with their symbols. LLDB does not read
`mgcc`'s own (stabs) debugging information.

By default the assembler chooses encodings the way llama does, so llama
source produces llama's bytes. With `-nuon-exact-encoding` it keeps each
instruction in the form written, which lets disassembled code that llama
would not have produced reassemble byte for byte. `-nuon-cache` corresponds
to llama's `-c` (code runs from the instruction cache, so packets may not
cross a cache line), which the SDK makefiles and `mgcc` use.

## Building

You need CMake, Ninja, Python 3.12 or later, git and a C++17 compiler.

```sh
python3 utils/setup-llvm.py            # fetch LLVM 23.1.7 (with clang, lld and LLDB), patch it, add the NUON sources
cmake -G Ninja -S build/llvm-project/llvm -B build/llvm \
  -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_PROJECTS="clang;lld;lldb" \
  -DLLVM_TARGETS_TO_BUILD="" -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD=NUON \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF \
  -DCLANG_INCLUDE_TESTS=OFF -DCLANG_INCLUDE_DOCS=OFF \
  -DLLDB_INCLUDE_TESTS=OFF -DLLDB_ENABLE_PYTHON=OFF -DLLDB_ENABLE_LUA=OFF
cmake --build build/llvm --target clang lldb lldb-dap clang-resource-headers llc llvm-ar llvm-ranlib llvm-mc llvm-objdump llvm-readobj nuon-elf2cof nuon-cof2elf nuon-ld nuon-createcd nuon-coffpack nuon-vmstrip nuon-makeapp nuon-blessdriver nuon-blessdisk nuon-hash-image nuon-authinfo nuon-h2i nuon-datatool nuon-bmp2mbm nuon-mbminfo nuon-mbmpos nuon-mergembm nuon-tfn2mbm nuon-rgb2ycrcb nuon-mbm2bmp nuon-ycrcb2bmp nuon-m3dinfo nuon-mergemf nuon-splitmf lld FileCheck not count
python3 utils/build-runtime.py --tools build/llvm/bin --llvm-src build/llvm-project --sdk path/to/nuon-sdk/vmlabs
python3 build/llvm-project/llvm/utils/lit/lit.py -v test --param llvm_tools_dir=build/llvm/bin
```

`build-runtime.py` builds compiler-rt's builtins and `libsdkfix.a` (our
own versions of SDK library members that fail on real hardware), and, given
the SDK (whose C headers it needs), the C++ runtime: `libc99.a`, libunwind, libc++abi and
libc++, installed next to the tools. The SDK is
[public on GitHub](https://github.com/cubanismo/nuon-sdk); the headers in
`vmlabs/include` are all it uses.

`setup-llvm.py --link` links the NUON sources into the tree instead of copying
them, so edits in this repository are picked up by the next build.

`utils/nuon-run-tests.py` compiles the C and C++ programs in `test/run`, runs
them in Nuance's headless `nuance-cli` and compares what they print with the
output of `mgcc` and `mg++` builds (`--mgcc` rebuilds that with the VM Labs
compilers too):

```sh
python3 utils/nuon-run-tests.py --tools build/llvm/bin --nuance-cli path/to/nuance-cli --mgcc
```

`--player` runs them on a real NUON player instead, through the debugger
(`debugger/host/nuondbg.py run`, with the player at the debug monitor and
nuonstub 22): the expected output is what the player prints too.

Every push is built and tested on Linux and Windows. The workflow's artifacts
contain the tools and the runtime libraries.

## Matching decompilation

The tools for rebuilding original NUON programs and SDK libraries byte for
byte with the original SDK tools (finding library code in programs,
splitting programs into assembly and data, matching decompiled C) live in
[nuon-sdk-decomp](https://github.com/jim-edwards/nuon-sdk-decomp)'s
`tools`. They use this project's `llvm-mc`, `llvm-objdump` and
`nuon-cof2elf`.

## Layout

- `llvm/lib/Target/NUON`: the LLVM target (TableGen description, code generator, assembler parser, disassembler, encoder, ELF writer).
- `clang/lib/Basic/Targets/NUON.*`, `clang/lib/CodeGen/Targets/NUON.cpp`, `clang/lib/Driver/ToolChains/NUON.*`: clang's NUON target, ABI and driver.
- `llvm/tools/nuon-elf2cof`, `llvm/tools/nuon-cof2elf`: the converters between ELF and COFF.
- `llvm/tools/nuon-ld`: the `vmld`-compatible linker front end.
- `llvm/tools/nuon-coffpack`, `llvm/tools/nuon-createcd`, `llvm/tools/nuon-vmstrip`, `llvm/tools/nuon-makeapp`, `llvm/tools/nuon-blessdriver`, `llvm/tools/nuon-blessdisk`, `llvm/tools/nuon-hash-image`: replacements for the SDK's program tools.
- `llvm/tools/nuon-gfx`: the graphics converters and MBM tools, and the tools that convert back to BMP.
- `lld/ELF/Arch/NUON.cpp`: the NUON port of `ld.lld`.
- `lldb/source/Plugins/ABI/NUON`: LLDB's NUON calling convention and unwinding rules.
- `patches/llvm-nuon.patch`: the changes to LLVM, clang, lld and the C++ runtime themselves (a new architecture in `Triple` and its data layout, the ELF machine and relocation numbers, three assembler-parser options for llama syntax, registering the clang target and lld port, the NUON port of libunwind, and LLDB's `nuon` architecture, breakpoint instruction and one-line packets in disassembly).
- `runtime/c99`: C99 additions to the SDK's C library, for libc++. `runtime/builtins`: compiler helpers of our own. `runtime/sdkfix`: replacements for SDK `libgcc` members that fail on real hardware.
- `utils/build-runtime.py`: builds compiler-rt's builtins into `libclang_rt.builtins.a`, `libsdkfix.a`, and the C++ runtime.
- `test`: the lit test suite; `test/run`: C and C++ programs run in Nuance by `utils/nuon-run-tests.py`.
- `bench/cctest`: the test and benchmark program; `utils/nuon-cctest.py` builds, runs and reads it.
- `perf`: the compiler performance tests, the harness that builds and times games from their source (Doom), their results over the compiler work, and the random differential tester (`perf/README.md`).
- `debugger`: debugging on a real NUON player: the debug monitor disc and stub, and `nuondbg.py`, the GDB server for LLDB.
- `docs/design.md`: how it fits together and why.

## License

Apache License v2.0 with LLVM Exceptions, the same as LLVM. See `LICENSE`.
`debugger` is under the BSD 3-Clause license (`debugger/LICENSE`).

NUON is a trademark of its owners. This project is not affiliated with VM Labs
or its successors, and contains no VM Labs code or documentation.
