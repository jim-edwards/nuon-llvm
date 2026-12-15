# nuon-llvm design

This document describes nuon-llvm so far: a C and C++ compiler (clang with an
LLVM code generator for the NUON media processor, the MPE, and the LLVM C++
runtime libraries), an assembler and
disassembler, a linker (`ld.lld` with a NUON port and `nuon-ld`, a front end
that works like the VM Labs linker), and converters between ELF and the VM
Labs COFF format. It records the decisions made and the
facts about the hardware and the VM Labs tools they rest on.

## Goals

1. Replace the NUON SDK's closed assembler (llama) with an open one. Existing
   llama source should assemble to the same bytes.
2. Disassemble NUON code so that the text reassembles to the same bytes. This
   is what tools that study or patch existing software need.
3. Fit into the existing tool chain while the rest of the SDK is replaced. The
   output can be linked by the SDK linker (`vmld`) or loaded directly by the
   NUON BIOS and the Nuance emulator.
4. Build on LLVM, so that later phases (a linker, a C compiler, debug
   information) extend the same target instead of starting again.

Not yet done: the GCC 2.95 C++ ABI, open C and media libraries, and llama's
optimizer (`-O`).

## Repository layout and LLVM version

The repository is not an LLVM fork. It holds:

- the NUON target (`llvm/lib/Target/NUON`), clang's NUON files, the lld
  port, LLDB's NUON ABI and the tools (`llvm/tools/nuon-*`), as files and
  directories to drop into an LLVM tree;
- `patches/llvm-nuon.patch`, the changes to LLVM's own files;
- `llvm-version.txt`, the LLVM release they apply to and its checksum.

`utils/setup-llvm.py` downloads that release, applies the patch and copies (or
links) the NUON directories in. Pinning a release keeps the patch small and
the build reproducible. Moving to a new LLVM release means updating
`llvm-version.txt` and refreshing the patch.

The core patch is kept to what a new target cannot do on its own:

| Change | Why |
|---|---|
| `Triple::nuon`, big-endian, 32-bit, ELF by default | Every target needs an architecture. |
| `EM_NUON` (0x4E55) and `ELFRelocs/NUON.def` | ELF objects need a machine number and relocation types. 0x4E55 ("NU") is not assigned by the gABI registry. |
| `MCAsmInfo::AllowBackquoteAtStartOfIdentifier` and local scopes in `MCContext::parseSymbol` | llama's local labels (`` `loop``) start with a backquote and are scoped between ordinary labels. |
| `MCAsmInfo::UseLlamaStyleMacros` | llama macros use bare parameter names (LLVM's `.altmacro` behaviour), end with `.mend`, and llama closes `.if` with `.end`. |
| `llvm-mc` honours `MCAsmInfo::UseMotorolaIntegers` | llama writes hexadecimal as `$1F`. |
| lld: register the NUON port and the `nuonelf` emulation | lld has no way to add a target from outside. |
| The NUON data layout, and a runtime library entry in `RuntimeLibcalls.td` | Both are tables in LLVM's own sources. |
| clang: register the target, its ABI and its driver, and add `mgcc`'s `-m` options | clang has no way to add a target from outside either. |
| clang: `TargetInfo::MinRecordAlign` | `mgcc` aligns every structure and union to at least 4 bytes (see below), which no existing clang setting expresses. |
| clang: `TargetInfo::ZeroLengthBitfieldNextAlign` and `AlignedModeBitfieldsAreFields` | `mgcc`'s bit-field layout (see below): a zero-width bit-field moves the next field to a word without aligning the structure, and a bit-field as wide as an integer type, on that type's boundary, is an ordinary field. Clang's settings for zero-width bit-fields also align to the type and align the structure. |
| `.eh_frame` addresses are absolute for NUON (`MCObjectFileInfo`) | The choice of pointer encoding is a table in LLVM's own sources, and NUON has no PC-relative data relocation. |
| libunwind: the NUON registers, and saving and restoring them | Like lld, libunwind has a list of architectures and no way to add one from outside. |
| libc++: `__padding` in `<string>` is packed | With every structure padded to 4 bytes, the short string's layout check fails otherwise. |
| LLDB: the `nuon` architecture (`ArchSpec`), its breakpoint instruction (`Platform`), the ABI plugin in the list of plugin directories, and instructions printed on several lines joined into one (`DisassemblerLLVMC`) | LLDB keeps its architectures in a table and lists its ABI plugins by name. Its disassembly listing has one line per instruction, and the NUON printer puts each instruction of a packet on a line of its own. The NUON ABI plugin itself (`lldb/source/Plugins/ABI/NUON`: calling convention, unwinding without call frame information, and a DWARF number for the pc, which the unwinder needs to fall back on `rz`) is added like the other NUON directories. |

All of these are off unless a target asks for them, so the patch is a
candidate for upstreaming along with the target.

## The MPE instruction set

An MPE issues one *packet* per cycle. A packet holds up to one instruction for
each function unit: ECU (branches), MEM (loads, stores, moves), ALU, MUL and
RCU (index registers). It may also hold "dec rc0"/"dec rc1" requests and pad
words.

Encoding facts the target relies on:

- Instructions are big-endian 16- or 32-bit words. A 32-bit word has `1001` in
  bits 31-28, the unit in bits 27-26, and `101` in bits 15-13 (the VM Labs
  disassembler decodes other values as different instructions).
- A 32-bit *extension prefix* (top bits `10001`) carries the upper bits of an
  immediate for the word after it, making 48- and 64-bit instructions. How
  the bits are split between the prefix and the word depends on the
  instruction.
- Each word except a 16-bit ALU instruction has a stop bit that ends the
  packet: bit 15 of a 16-bit word, bit 12 of a 32-bit word, bit 8 of the
  pad/nop/breakpoint word. A 16-bit ALU instruction always ends the packet,
  so it must come last.
- "dec" requests are the low two bits of the packet's RCU instruction. With no
  RCU instruction they are a word of their own (`$F904` with the mask).
- Branch offsets are counted in halfwords from the start of the packet, pad
  words included, not from the branch instruction.
- A packet may not span more than two aligned 64-bit blocks (start mod 8 plus
  size at most 16 bytes).

## The target

### Instructions and packets

Each encoding is a separate TableGen instruction with its exact bits. The 48-
and 64-bit forms include the prefix word, so the generated decoder and encoder
handle them like any other instruction. The stop bit is left undefined in the
description: the decoder ignores it and the packet encoder sets it. The low two
bits of RCU instructions are handled the same way.

A packet is an `MCInst` with the generic `BUNDLE` opcode (as in the Hexagon
target). Its first operands count pad words and say how the packet may be
split (below), and the rest are the instructions in encoding order. Shared code in `MCTargetDesc/NUONPacket.cpp`
checks packets: one instruction per unit, at most one prefix, at most 16
bytes. It also orders them the way llama does, keeping the written order but
moving a 16-bit ALU instruction to the end.

### Choosing encodings

Most operations have several encodings: 16- and 32-bit forms, immediate forms
of different widths, shifted and rotated immediates, and 48/64-bit extended
forms. The parser matches what was written and then
`NUONAsmParser::selectEncoding` picks the encoding llama would. The rules were
measured from llama rather than taken from its manual, and they depend on how
the instruction was written:

- `op #imm,Sk` uses the smallest of the 16-bit, `#nn`, shifted (add/sub only)
  and rotated (and/or/eor only) forms, then the extended form.
- `op #imm,Sj,Sk` keeps a three-operand encoding. The exception is add/sub
  with Sj = Sk, which uses the 16-bit form or its 48-bit extension.
- add/sub of a negative constant become sub/add when that gives the 16-bit
  or `#nn` form, not the shifted one (the carry then differs from what was
  written, as llama has it).
- Three-register forms with a repeated register become 16-bit forms,
  swapping the operands of commutative operations.
- `bset`, `bclr`, `not` and `lsl` are aliases. `mul_sv` never uses its 16-bit
  form.

`-nuon-exact-encoding` turns the rewriting off and keeps the written form,
choosing only the smallest encoding of that form. That is what reassembling
disassembled code needs.

### Layout: branch relaxation and pad words

Every packet is a relaxable fragment, so the assembler revisits it on each
layout pass:

- Branches start in the shortest form their condition allows and grow to 32
  and 48 bits when the target is out of range. 32-bit `jmp`/`jsr` become 64-bit
  when the target is outside local instruction memory.
- llama puts the pad words a packet needs at the *start of the previous
  packet*, so that a label on the packet keeps its address. When data comes
  before the packet, llama emits a separate `{pad..., nop}` packet instead. The
  backend does the same. While a packet is laid out, it looks at the next
  fragment and pads itself so that the next packet fits. A marker fixup on
  every packet makes LLVM's relaxation loop call the backend for it.
- The pads are part of the packet that holds them, which must fit too. A
  packet with no room for the pads where it stands is moved by the packet
  before it, as llama does; pads no packet can hold (a packet whose body and
  pads together pass 16 bytes) become nop packets in front of the packet that
  needs them, ending on an 8-byte boundary (16 bytes at most each, 8 in
  cached code, so that none crosses a line). They never go in a branch's
  delay slots, where a nop packet would take the slot: the branch's packet
  moves instead. After a few layout
  rounds pads only grow, so that layout settles, and each grows to the next
  place where its packet fits. Without these limits pads piled up from
  packet to packet into runs longer than any packet may be.

Pads depend on absolute addresses, so a section with a run address (below)
uses it in the calculation.

The compiler may allow a packet to be split in two, the second part a cycle
later (see "Packets, hazards and delay slots"). When the next packet needs
pads, the backend tries each allowed split and splits it if its first part
fits where it stands and both parts together need fewer pads. A split packet
holds the pads for its second part at the start of its first. A packet stays
split once it is, so layout still settles. Only the compiler's integrated
assembler splits: `-S` output does not record which packets may split, and
llama has no such notion.

Code that runs from the instruction cache has a second rule: a packet may not
cross a cache line, so it is moved to the start of the next line the same way.
llama does this with its `-c` option (`-c#` for lines of # bytes), which the
SDK makefiles and `mgcc` always give, and between `.cache` and `.nocache`.
`llvm-mc -nuon-cache[=N]` is the equivalent. A section holding cached code is
aligned to the line length, as llama records it.

A branch to a label in another section or object is left to the linker in the
48-bit form, which reaches anywhere (llama rejects such branches). A branch to
a label in its own section is resolved by the assembler even if the label is
exported: NUON symbols cannot be preempted, so ELF's usual relocation is not
needed, and the branch is relaxed as llama does.

### Fixed addresses: `.origin`

llama code places sections at run addresses with `.origin`. The assembler
records the address as an absolute symbol `__nuon_origin.<section>`. The
backend resolves references into such sections to absolute values instead of
leaving relocations, as llama's executable output does. `nuon-elf2cof` reads
the same symbols to set COFF section addresses. Without an `.origin`, a
section is relocatable and references become ELF relocations.

As in llama, code before any section directive goes to `iram` at $20300000.
Objects list llama's predefined sections first, in llama's order (text, data,
bss, iram, irom, dtram, dtrom, sdram), and the others in the order they are
first used; the linker lays sections out in that order.

One difference remains: llama gives iram, irom, dtram and dtrom their default
origins only in its executable output formats, while the assembler always
does. A program that relies on the default origins is better given explicit
`.origin` directives.

### ELF relocations

There is one ELF relocation type per bit layout. Each instruction relocation
applies at the start of the instruction, which is the prefix word for 48/64-bit
forms. The data and instruction types correspond one-to-one with the COFF
relocation kinds of the VM Labs tools, so `nuon-elf2cof` converts them
directly. The branch types and the `st_s #imm,<addr>` address have no COFF
equivalent: the assembler must resolve them, and `nuon-elf2cof` reports them
if it cannot. `vmld` has a 48-bit branch relocation, but it writes the absolute
target address into the branch, so it is not used. `vmld` also cannot apply
the addr/mvr immediate relocation (it reports "Unknown relocation mvr48"), and
it does not apply 8- and 16-bit data relocations correctly. `ld.lld` handles
all of these.

### Disassembler

`getInstruction` decodes a whole packet into a `BUNDLE`. It reads each word's
stop bit and splits the dec bits out of the RCU instruction. Only encodings
the assembler would produce are accepted. Words with don't-care bits set
(`vmdisasm` accepts about 3,900 such 16-bit words) are reported as unknown,
so everything printed reassembles to the same bytes. Branch targets are
printed as absolute addresses, and control registers by the names llama
predefines.

## llama syntax

Supported: packets in braces; `;` and `//` comments; `$` hexadecimal; local
labels; `name::` exports; `=` equates, including register equates; `addrof()`;
`.import`/`.export`; the `.dc.*`, `.duc.*`, `.ds.*` and `.align.*` families;
`.section`/`.segment`/`.overlay` with llama's names; `.origin`; `.include`;
`.binclude`; `.if`/`.else`/`.endif` and `.if` closed by `.end`; macros with
bare parameter names and `.mend`; `.cache`/`.nocache`.

Some llama behaviours that differ from its manual and are reproduced here:

- `.dc.sv` aligns to 4 bytes and `.dc.v` to 8.
- Section sizes are rounded up to whole words.
- The `#n,>>#m` immediate form takes m from -16 to 0.

Accepted and ignored: `.optimize`/`.nooptimize`, `.warnings`/`.nowarnings`,
`.linkbase`, `.start`, `.module`, and debugger `before`/`after` methods.

Not supported yet:

- `.while`;
- the floating-point and fixed-point expression functions (`fix()`,
  `float()`, `sin()` and so on);
- llama's operator precedence, where shifts bind tighter than `+` (LLVM uses
  C precedence);
- `.module` name spaces;
- llama's C-preprocessor directives;
- vector element operands (`v1[3]`) and the two-operand forms of `add_p`,
  `sub_p`, `addm` and `subm`;
- with `-c`, llama also pads around stores to absolute addresses (such as
  `st_s r0,odmacptr`) in a way that depends on the packets that follow. The
  rule is not known yet, so such code can be laid out differently.

## nuon-elf2cof

The VM Labs COFF variant, as llama writes it and `vmld` reads it:

- **Header:** 20 bytes, big-endian. The magic is $0121 for relocatable files
  and $0120 for executable ones. The flags are $4204 and $4006.
- **Section headers:** 44 bytes, with 32-bit relocation and line counts. The
  flags hold the type (text $20, data $40, bss $80) plus bit 16 + log2 of the
  alignment. In objects, sections that only reserve space (bss included) get
  no type bit; executables mark them bss. Sizes are rounded up to 4, and names
  are cut to 8 characters.
- **Relocations:** 14 bytes (address, symbol, type, addend). The type's high
  byte is the kind; the low byte is 1 for a section of this file (the symbol
  field then holds the section number and the addend the offset) or 2 for an
  imported symbol. The address counts from the section's load address, which
  is zero in an object, even in a section with an `.origin`.
- **Symbols:** 18 bytes. Every name goes in the string table, because `vmld`
  rejects names stored in the entry. Labels in fixed-address sections are
  absolute. Section symbols carry their length and relocation count in an
  auxiliary entry.
- `vmld` reads the file in order and requires the symbol table to follow the
  relocations (or line numbers) directly.
- **Executables** from a linker have an 8-byte optional header: the entry
  point and the MPE number. `nuon-elf2cof` writes it when converting a linked
  ELF executable, taking each section's load address from the program header
  that loads it.

## Linking

### ld.lld

`lld/ELF/Arch/NUON.cpp` applies the relocations described above. Each
instruction relocation clears its field and writes the value, so the result
does not depend on what the object had there. Branch relocations are
PC-relative: the assembler puts the distance from the start of the packet to
the branch into the addend, so S + A - P is the offset from the packet start.
There is no default program layout; programs are laid out by a linker script,
which `nuon-ld` writes.

### nuon-cof2elf

Converts VM Labs COFF objects, and archives of them, to ELF, so that `ld.lld`
can link the SDK's libraries; and a linked program to an ELF executable with
its debugging information as DWARF, for LLDB. Facts it relies on, learned
from llama's and `mgcc`'s output:

- Section addresses in an object are load addresses (zero). A section with an
  `.origin` has its run address in the virtual address field. Relocation
  addresses and symbol values count from the load address.
- A relocation's low type byte is 1 when it refers to a section of the object
  (the symbol field holds the section number and the addend the offset) and 2
  when it refers to a symbol.
- Kind 2 covers the 48- and 64-bit ALU immediates in the first word after the
  prefix; the size of that word tells which.
- The fields the tools relocate are zero, so the COFF addend is the whole
  addend.
- A common symbol's value is its size, with log2 of its alignment in the top
  four bits (zero means word alignment).
- A linked program (magic `0x0120`) keeps `mgcc -g`'s debugging information
  in the SysV COFF form: a `.file` symbol per source file; a function
  symbol whose auxiliary entry has its size and a pointer to its line
  numbers, then `.bf` (with the first line), its parameters (`C_REGPARM`
  value = register number, `C_ARG` = frame offset), blocks (`.bb`, `.eb`)
  with locals (`C_REG`, `C_AUTO` = offset from r30), and `.ef`; tags,
  members and typedefs with the usual classes, struct references through
  the auxiliary entry's tag index. Line number entries are 10 bytes
  (address, line, a halfword); a line of 0 starts a function (its symbol
  index), and the others count from the `.bf` line (1 = that line).
- A function's "end index" in a linked program is not relocated, so the
  converter walks to its `.ef`; a tag's is right.
- `mgcc`'s prologue is the one nuon-llvm writes: `ld_s rz,r29` unless the
  function is a leaf, `st_v v7` below the CFA, `mv_s r31,r30` (CFA = r30 +
  16), locals, then `st_v` of the other vector registers. The converter
  reads it for `.debug_frame`.

### nuon-ld

Takes `vmld`'s options (`-e`, `-B`, `-T`, `-R`, `-L`, `-l`, `-b`, `-p`, `-r`)
and lays the program out the way `vmld` does:

- Library members are loaded the classic way: each library in turn is scanned
  for members that define a symbol still undefined, again and again until it
  supplies nothing more. (lld itself loads members in a different order.)
- Sections are output in the order first seen; sections with the same name are
  concatenated.
- Each section has a location (load address) and a run-time address.
  Locations follow one another from `-B` (default $80000000), each aligned to
  its section's alignment, except for sections given a location with `-T`.
  The run-time address is the one given with `-R`, else the section's
  `.origin`, else its location.
- Sections that only reserve space are rounded up to 16 bytes.
- Common symbols are allocated in "comm", in the order first seen, with the
  largest size and alignment given. `vmld` always has a "comm" section.
- `-b file` adds the file as a section named after the file (up to seven
  letters, digits or underscores), its size rounded up to a word.
- For each section `foo` the linker defines `_foo_start` (location),
  `_foo_rta` (run-time address) and `_foo_size`, with at most eight characters
  of the name.
- The executable's optional header holds the entry point and the MPE the
  program is linked for (`-p`, default 3); Nuance starts the program there.

It runs in two steps. A relocatable `ld.lld -r` link of the selected objects
gives the sections, their order and their sizes. `nuon-ld` then assigns the
addresses and links again with a linker script that places every section and
defines the symbols. COFF inputs are converted with `nuon-cof2elf` first, and
the output with `nuon-elf2cof`.

Then it looks for packets that cross a 32-byte cache line in code in main
memory (below the BIOS at $80760000). A NUON runs code there through its
instruction cache and runs such packets wrongly, though emulators run them;
our assembler and `llama -c` pad packets so they don't cross, and `llama`
without `-c` does not. That is right for code that is copied to an MPE's local
memory before it runs (the SDK's 3D libraries are built that way) and wrong
for code that runs in place, so the warning comes only for a function that
code in main memory calls, directly or through a register it loaded the
address into (`jsr (r28)`): an overlay is only referred to by its address,
for the copy, and so is data. It found the SDK's fixed `__mulsf3`, which was
assembled without `-c`. `--no-warn-cache-lines` turns it off.

## The compiler

`clang --target=nuon` compiles C and C++. For C the goal is to be a drop-in
replacement for the VM Labs compiler, `mgcc` (GCC 2.95.3), so that its output
links with the SDK's libraries, which were built by `mgcc`, and with objects
`mgcc` builds. Every rule below was found by compiling test functions with
`mgcc` and reading the assembly it writes, and is checked by running programs
built by both compilers. C++ is described in its own section below.

### Types and layout

- Big-endian. `char` is signed. `short` 16 bits, `int`, `long` and pointers 32,
  `long long` 64. `float` and `double` are IEEE single and double;
  `long double` is `double`.
- `long long` and `double` are 8-byte aligned.
- Every structure and union is at least 4-byte aligned, whatever its members,
  so `struct { char c; }` has size 4. This is `MinRecordAlign`.
- Bit-fields are packed one after another from the most significant bit,
  across the boundaries of their types, and their types do not align the
  structure (GCC without `PCC_BITFIELD_TYPE_MATTERS`; clang's
  `UseBitFieldTypeAlignment` off): `struct { int a:30; int b:5; long long
  q:40; }` has size 12, with `b` in bits 30 to 34. A zero-width bit-field
  moves the next field to a 4-byte boundary whatever its type, and does not
  align the structure. A bit-field 8, 16, 32 or 64 bits wide that falls on a
  boundary of its width is laid out as an ordinary field, so a 64-bit one at
  an 8-byte offset makes the structure 8-byte aligned. These rules were
  checked on 2000 generated structures. One difference remains: a structure
  of nothing but zero-width bit-fields (size 0) takes their type's alignment
  in `mgcc` and 4 in clang.
- `bool` from `<stdbool.h>` is the SDK's: an enum of 4 bytes, not C99's
  1-byte `_Bool`, and a value converted to it is kept (`bool b = 2` stays
  2), as in `mgcc`. The driver looks in `include/nuon/c` (from
  `runtime/c/include`) before clang's own headers, whose `stdbool.h` would
  give `_Bool`. In C23 `bool` is a keyword and stays `_Bool`; C++ has its own
  `bool` (1 byte; `mg++`'s is 4, but clang++ uses another C++ ABI anyway).
- An enum is 4 bytes. One whose values do not all fit in an `int` or an
  `unsigned int` (such as -1 and 0x80000000) is 8 bytes in clang; `mgcc`
  keeps 4.
- `size_t` is `unsigned int`; `wchar_t` is `unsigned short`.
- C names get a leading underscore. In the data layout this is the Mach-O
  mangling mode (`m:o`), which also gives private labels an `L` prefix.
- `va_list` is a `char *`. Every variadic argument starts in a new 4-byte
  slot, doubles included.

### Calling convention

- Arguments go in `r0`..`r9`, a word at a time. A value of several words goes
  entirely in registers or entirely on the stack. A 64-bit value needs no
  even register.
- The rest go on the stack in 4-byte slots, starting at the stack pointer
  (`r31`) on entry, in order.
- In a variadic function the last named argument counts as anonymous, as in
  GCC 2.95 without `STRICT_ARGUMENT_NAMING`. The named arguments before it
  are passed in registers, and it and the anonymous ones go on the stack, so
  `va_start` finds them all in memory. For `printf(fmt, ...)` that puts every
  argument on the stack; `sprintf(buf, fmt, ...)` gets `buf` in `r0`.
- Structures and unions of up to 10 words are passed by value like arrays of
  words, in registers when they fit. Larger ones are copied to the stack.
- Results come back in `r0`, or `r0` and `r1` for 64-bit values, the high word
  in `r0`. Structures and unions are returned in memory: the caller passes
  the address as a hidden first argument, in `r0`.
- `char` and `short` arguments and results are passed extended to 32 bits.
  `mgcc` extends them both when it sends them and when it receives them;
  clang relies on the sender.
- `r12`..`r28` are preserved across calls (the callee saves those it uses);
  `r0`..`r11` and `r29` are not. `r30` is the frame pointer and `r31` the
  stack pointer, kept 16-byte aligned.

### Frames

Every function that calls another or needs stack space has a frame like
`mgcc`'s:

```
        caller's outgoing arguments     <- r31 on entry
FP ->   v7 (r28..r31), and the return address in r29
        saved vectors v3..v6, as used
        locals and spill slots
        outgoing arguments              <- r31
```

The prologue loads the return address (`rz`) into `r29`, saves the vector
`v7` (`r28`..`r31`) at entry minus 16, makes that the frame pointer, saves
the vectors of callee-saved registers the function uses and drops `r31` by
the frame size. The epilogue restores `r31` from the frame pointer. `mgcc` gives
every function a frame; clang leaves it out of a function that calls nothing
and needs no stack space. Local variables and spill slots are addressed from
the stack pointer, which stays put after the prologue (from the frame
pointer in a function that allocates on the stack). The spill slots are laid
out last, nearest the stack pointer, the most used nearest, so that their
offsets fit the short immediates; a reload computes the address in the
register it loads, with one ALU instruction (none at offset 0) when the
flags are dead there and with `mv_s` and the multiplier's `addm` when they
are not.

Functions that may be unwound through (C++ without `noexcept`, or with
`-funwind-tables`) describe their prologue in call frame information. The
canonical frame address (CFA) is `r31` on entry and `r30`+16 once the frame
pointer is set. DWARF registers 0 to 31 are `r0`..`r31` and 32 is `rz`, the
return address column; after the prologue the return address is at CFA-12,
in `r29`'s slot, `r28` at CFA-16, `r30` at CFA-8 and each saved vector below
those. A function that makes no calls keeps its return address in `rz`. Only
the prologue is described: exceptions are thrown by calls, so unwinding
starts at a call, never inside an epilogue.

### Packets, hazards and delay slots

The MPE does not interlock, so the compiler keeps the pipeline rules the VM
Labs documentation sets out:

- The result of a load, or of a multiply other than `addm`, `subm` and
  `buttm`, is not available in the next packet, and nothing else may write
  that register there.
- No MEM unit move (`mv_s`, `mv_v`, `mirror`) may follow a load, and no
  `addm`, `subm` or `buttm` may follow a multiply, because the register write
  port is busy.
- A branch tests the flags of the packets before it; an ALU result is
  available to the next packet.
- At most one instruction per unit, 16 bytes and one extension prefix per
  packet, and one user of the shared register port (`jmp`/`jsr` through a
  register, `addr`/`mvr` from a register, `and`/`or`/`eor`/`ftst` shifted or
  rotated by a register, `mul` shifted by a register).

`NUONPacketizer.cpp` schedules each basic block after register allocation
into such packets (a list scheduler by critical path) and bundles them; the
AsmPrinter writes a bundle as one packet. Every ALU instruction sets the
flags, but few of those values are read: only a compare and the
instructions that read its flags order the ALU instructions, and an
instruction whose flags are dead may go anywhere except between a compare
and its reader. Loads and stores keep their side of every change to `r31`,
because memory below the stack pointer is not safe from an interrupt
handler. At `-O0` no instruction moves ahead of an earlier source line, so
breakpoints and line tables stay where a debugger expects them.

Branches, calls and returns have two delay slots: the two packets after
them run before control moves; the `nop` forms leave those two cycles
empty instead. A block's branch (or a call) goes as early as its inputs
allow, so that the packets after it fill its slots, and keeps the nop form
when the slots would mostly stay empty (a conditional branch takes the delay
form with one filled slot only when it is usually taken). Since each ALU
instruction sets the flags, the compare a branch tests waits until the ALU
work left fits the branch's packet and its two slots. A block that ends in
two branches (`bra cc,T` then `bra F`) puts the first in the delay form on
the same terms, and the second follows its slots. The branch back to the
top of an innermost loop takes copies of the loop's first packets in slots
that would go empty and branches past them; for a conditional branch only
packets harmless on the way out of the loop qualify, among them the `dec
rc0` of a counted loop (the branch has read its flag, and `rc0` is dead
after the loop).

In a loop, a result that nothing reads (an ALU instruction kept for its
flags, such as `lsr #13` testing `k < 8192`) moves to a register the block
leaves alone, so that it no longer waits for the readers of the register
the allocator gave it and the branch can go early enough to fill its
slots. Outside loops the wider packets that allows would save a cycle once
and cost cache line pads.

The packet a block runs last (its last slot, or its last packet), and the
slots of a call, hold no load or two-cycle multiply, so a successor never
needs to look back. A register move may go out as the MEM unit's `mv_s` or
the ALU's `copy`, whichever unit is free.

Pads in front of wide packets are about six per cent of the code. So the
packetizer finally notes, for each packet the assembler may split, which
instructions must stay together: an instruction goes into the first part
with another when it reads or writes a register (flags included) that the
other writes, when the pair may not run in consecutive packets in that
order (a load then a MEM unit move, a multiply then `addm`), and when the
other moves the stack pointer and it reaches memory. Running the second part
a cycle later only gives earlier results more time. Packets in delay slots,
and those holding a `dec`, inline assembly or a control register access,
stay whole. So do those holding a branch, call or return, with or without
delay slots: the rest of the packet (a call's last argument, say) must run
before control leaves. In loops a split costs a cycle on every iteration, so
packets there stay whole unless the function is optimised for size
(`-nuon-split-packets`: 0 never, 1 this, 2 everywhere).

`NUONShrink.cpp` turns three-operand ALU instructions whose destination is a
source into the 16-bit (or 48-bit) two-operand forms, and gives a large
immediate in place the 32-bit form llama would choose: ten bits fit `#nn`,
five bits shifted left fit `#n,>>#-s`, an `and`, `or` or `eor` mask that is
a small number rotated fits `#n,<>#m`, and `add`/`sub` of a negative number
becomes `sub`/`add` of its magnitude when nothing reads the flags it sets
(the carry differs, and an `add` may be the low half of a 64-bit sum whose
`addwc` takes it); register allocation hints favour
those shapes. It also drops `cmp #0` after the ALU instruction that computed
the register, moving that instruction down to the compare when needed, when
only zero and sign are tested.

A scheduling model (in order, five units, loads and multiplies a packet
late) lets the machine scheduler separate loads and multiplies from their
uses before registers are assigned.

### Memory access

Byte and 16-bit loads use `ld_b` and `ld_w`, which put the value in the
high bits of the register and zero the rest; a shift moves it down, and the
combiner knows the low bits are zero, so a loaded byte shifted back up costs
nothing. Only a bare register addresses memory: no offsets, which the
optimizers are told. Scalar loads ignore the low two address bits, so when
the place of a byte or halfword in its word is certain it may be loaded as
the word, with the 16-bit `ld_s`, and taken out with a shift or `bits
#n,>>#m` (a shift and a mask, which also serves any mask too wide for
`and`'s short immediate). Certain means from the address's known bits or as
an offset into a global or a stack object, not from the type of a pointer:
programs read structures out of files and buffers through pointers whose
type says aligned and which are not (Doom does, for its textures in the
WAD), and `ld_b` and `ld_w` read those right. That pays when another load
reads the same word before the same stores: the fields of one word
(`g.type`, `g.flags`) share one load and one address. Alone, the word
is used only where it costs no more instructions than `ld_b` or `ld_w` and
a shift: not for a sign-extended field below the top of its word (two
shifts), nor for one at the top whose low bits are left as they come.
Volatile accesses keep their size. There is no narrow store to ordinary memory, so a byte
or 16-bit store reads the word that holds it, merges the new value in with a
mask, and writes the word back. When the place of the byte in its word is
known (from the alignment, the address's known bits, a constant offset from
a global or from a pointer whose words another access shows), the masks are
constants; otherwise they are rotated into place by eight times the address,
in `and Si,<>Sj,Sk` and `or Si,<>Sj,Sk` as `mgcc` does. It is not atomic, which matters for memory another
processor writes at the same time. A 16-bit store that may cross a word
boundary, such as part of an unaligned word that the compiler copies in
pieces, is done as two byte stores.

### Code placement

Compiled code runs from the instruction cache, so packets are placed as
llama `-c` places them: none crosses a 32-byte cache line, and code sections
are aligned to 32 bytes. The driver turns this on for the compiler and the
assembler (`-mllvm -nuon-cache=32`).

`-mcache-line=N` (16, 32, 64 or 128) lays code out for lines of N bytes,
as llama `-cN` does. Code laid out for a line length runs with any line at least
that long, not with shorter ones. The BIOS sets MPE 3's instruction cache to
64-byte blocks, but programs may set others: an SDK sample
(`mml2d/speedclut`) sets 32-byte blocks, and so does MML2D's
`execprim.c`. So 32 stays the default, and 64 is for programs that keep
the BIOS's setting. It saves about four
per cent of the code (Doom at `-Os` and `-O2`).

The assembler reads sections in the ELF form clang writes with `-S`
(`.section rodata,"a",@progbits`), so `-S` and `-save-temps` output
assembles to the same code.

`-mlocal` is for code that runs from an MPE's local instruction memory (the
4 KB of MPEs 1 to 3, or MPE 0's 8 KB): there are no lines to keep packets
off, only the rule that a packet spans at most two aligned 64-bit blocks,
and calls to functions of the same file take the 32-bit `jsr` form, which
reaches local memory (a function defined elsewhere may be anywhere). The
padding the cache lines need is about six per cent of the code; `-Os
-mlocal` code is about nine per cent smaller than `-Os`.

### Optimisation

Beyond the packets:

- **Loops counted in `rc0`.** Innermost loops with a known trip count of at
  most 65535, no calls and no count that takes a division are counted by
  the hardware (LLVM's hardware loop pass; the cost model chooses): the
  count goes into `rc0` before the loop, `dec rc0` goes in the RCU slot of
  any packet of the loop, and the branch tests `c0ne`, which leaves the ALU
  and its flags to the loop's own work. A call that instruction selection
  still puts in such a loop gets `rc0` saved around it (calls in the loops
  around it need not). (`rc0` is 16 bits in
  the control register description and in Nuance; the architecture
  overview says 12. The next hardware test disc should settle it;
  `-nuon-hardware-loop-max` lowers the limit.)
- **Jump tables** for dense switches.
- **Multiplication.** `mul Si,Sk,>>#32,Sk` gives the high word of a signed
  product; the unsigned one adds sign corrections, so division by a
  constant and 64-bit multiplication need no calls. Constants up to 31 are
  immediates. A plain product shifts by `acshift`, as mgcc's do: the SDK's
  libraries put `acshift` back to zero after they change it, so compiled
  code may count on that (`-nuon-acshift-zero=false` shifts by `#0`
  instead). `mul Si,Sk,>>acshift,Sk` has a 16-bit form, and a product of a
  register and a constant need not overwrite the register. A fixed-point
  product, `(int)((long long)a * b >> n)` with n below 32, is one `mul Si,Sk,>>#n,Sk`, and the factors may be swapped so
  that it multiplies into the register that is free. The SDK's `FixMul`
  (`nuon/mutil.h`) is that `mul` in inline assembly between two `nop`s,
  which the SDK's assembler drops (`mgcc -mreopt`); `NUONInlineAsm.cpp`
  turns exactly that assembly into the same multiply in IR, so that it is
  scheduled with the rest.
- **The carry.** A compare's carry is its first operand being below the
  second, unsigned, and `addwc`/`subwc` add or subtract it: so `a <u b` is
  `cmp` and `addwc #0` onto a zero, `a >=u b` `subwc #0` from a one, `x ==
  0` is `x <u 1`, and `a == b` is `(a ^ b) == 0`, all without a branch
  (signed comparisons with anything but zero still branch around a move).
  64-bit sums and differences are `add` then `addwc`, `sub` then `subwc`.
  The packetizer keeps other flag-setting instructions out from the
  compare to its `addwc`.
- **Clamps and selects.** A clamp to a signed n-bit range is `sat #n`, `abs`
  is `abs Sk`, and selects on the same compare share one branch, also when
  other instructions come between them: those that read no selected value
  and leave the flags alone move up before the branch (the constant a later
  select picks), and those that use a selected value and whose flags no one
  reads move down past it. A select
  costs four instructions in the cost model, since there is no conditional
  move, so the optimizers keep an `if`'s branch instead of a branch for each
  value it sets.
- **Size against the 4 KB instruction cache.** Loops are unrolled only a
  little, at `-O3` too (more made the tests both bigger and slower), and
  not at all when they call out (floating point and division by a variable
  are calls); the inliner's bonus for the last call of a static
  function is small (200, not 15000), since merging a large function into a
  loop raises the register pressure there; constants are rematerialized
  rather than kept in callee-saved registers, which cost a saved group.
- **Stack addresses are computed again.** The address of a local array or
  structure is an add to the stack pointer: the register allocator computes
  it again where it is needed rather than keep it in a register or spill it
  (an add where the flags are dead, else `mv_s` and `addm`, which leave
  them alone). It still counts as an instruction, not a move, so that
  MachineCSE shares it within a function (computing it at every use made
  programs bigger).
- **Bytes and halfwords carried around a loop** (a string's characters) are
  widened to 32 bits first (LLVM's TypePromotion), since instruction
  selection sees each block alone and would extend them again in every
  iteration.
- **Inlining counts the copies.** A call costs a few cycles, which count
  only where it is made over and over; each call inlined is another copy of
  the function in the program's share of the cache. So a call outside a
  busy loop (a cycle of the caller that calls nothing outside the file) to a
  function that is called from elsewhere too, or stays for its address or
  for other files, has the inlining threshold lowered by 50 for each other
  copy, down to zero (`-nuon-inline-copy-penalty`); GCC 2.95 inlines no
  such function before `-O3`. Functions declared `inline`, the only call of
  a static function and `-Os` keep LLVM's rules. (LLVM's `InlineCost.cpp`
  is patched to take a lowered threshold.) Doom's code shrinks by 5 to 9
  per cent; the tests do not change, but for one at 1 per cent slower.
- **Calls through a register.** `jsr` to an address is 64 bits and `jsr
  (Sn)` 32, so a function that calls another four times or more loads the
  callee's address once (a 48-bit `mv_s`, merged by MachineCSE) and calls
  through the register (`-nuon-call-reg-min`). Not with `-mlocal`, where
  `jsr` to a function of the same file is 32 bits.

`-ffunction-sections` puts each function in a section `.text.NAME`, which
`nuon-ld` gathers into `text`; `nuon-ld --symbol-ordering-file=FILE` then
places the functions it lists first, in its order, to keep a program's
hottest code together in the instruction cache (`perf/nuon-perf.py profile`
shows which functions those are).

`perf/` measures all this against the SDK's compiler and keeps the results;
the wiki's Performance page shows them.

### Startup and static constructors

As in `mgcc`, `main` begins by calling `__main` (in the SDK's `libgcc`),
which runs the static constructors. They are listed in a section named
`ctors`, between the `___CTOR_LIST__` of `crt0.o` and the terminating zero of
`crtend.o`, and `__main` runs the list from the end. Destructors are listed
in `dtors`, which `libgcc`'s `_exit` runs. clang
writes its constructor lists there, in that order, instead of in
`.init_array`, which the startup code does not know. So constructors run
whether `main` was compiled by clang or `mgcc`. Priorities are not
supported: the list has none.

### Driver

The NUON toolchain in clang's driver:

- finds the SDK through `--sysroot` or `$VMLABS`, and searches clang's own
  headers and then `<sdk>/include`. In C++ the SDK's headers are `extern
  "C"`, as GCC 2.95 treats system headers: many declare C functions without
  an `extern "C"` block;
- compiles with `-fcommon`, GCC 2.95's behaviour, which C code of that era
  relies on;
- links with `nuon-ld` the way `mgcc` does: the same entry point and
  sections for the chosen MPE (`-mpe0`..`-mpe3`), `crt0.o` (`crt0l.o` with
  `-mbl`), `-lgcc -lc -lrombios -lgcc` (`-lbios` with `-mbl`, and `-lg` with
  `-g`), then `crtend.o`;
- puts `libsdkfix.a` (from `runtime/sdkfix`, built by
  `utils/build-runtime.py`) before the SDK's libraries when it is installed.
  It replaces `libgcc` members that fail on real hardware with versions that
  give the same results: so far `__mulsf3`, whose fixed copy in the SDK's
  repository was assembled without cache padding and crosses cache lines;
- adds `libclang_rt.builtins.a` after the SDK's libraries. Built from
  compiler-rt by `utils/build-runtime.py`, it provides the integer and
  floating-point helpers that the SDK's `libgcc` lacks, such as
  `__floatunsidf`, while `libgcc`'s own come first.

### Not done yet

- `__builtin_frame_address` and `__builtin_return_address`.
- Debug information for variables kept in frame slots is approximate.

## C++

`clang++ --target=nuon` compiles C++ with clang's usual C++ ABI, the generic
Itanium ABI that GCC 3 and later use. That is not the ABI of the VM Labs C++
compiler, `mg++` (GCC 2.95), whose name mangling, class layout, virtual
tables, run-time type information and exceptions all differ. C++ code built
by clang therefore cannot call C++ code built by `mg++`, which includes the
SDK's C++ libraries (AGL, Impulse and their effects libraries). Everything
with C linkage still works across the two: the C ABI is the same.

### The runtime

The C++ runtime is LLVM's: libc++ (the standard library), libc++abi (the
language support: `new` and `delete`, RTTI, exceptions) and libunwind.
`utils/build-runtime.py` builds them with the NUON clang against the SDK's
headers and installs them next to the compiler, in `lib/nuon`,
`include/c++/v1` and `include/nuon/c++/v1`, where the driver finds them. The
driver links `-lc++ -lc++abi -lunwind -lc99 -lm` before the SDK's libraries.

libc++ is configured for what the SDK's C library offers: no threads, no
locales (so no iostreams), no wide characters, files or clocks, and static
libraries only. Containers, strings, algorithms, smart pointers,
`std::function`, `<optional>`, `<variant>` and the rest of the library that
does not need the operating system work.

The SDK's C library is C89 with a few extras. `runtime/c99` adds what libc++
needs from C99, as headers that extend the SDK's (with `#include_next`) and a
small library, `libc99.a`, built on the SDK's functions: `snprintf` and
`vsnprintf`, the `long long` functions (`strtoll`, `llabs`, `lldiv`),
`<inttypes.h>`, `<wchar.h>`'s types, `<fenv.h>` (soft float has no
exceptions or rounding modes), `aligned_alloc` up to `malloc`'s 8-byte
alignment, and the C99 math functions the SDK lacks, including every `float`
and `long double` form. In C++ these headers also remove the SDK's macros
for functions such as `isdigit` and `getc`, which C++ has as functions.

The SDK's `__main`, called from `main`, runs static constructors. clang
registers each static object's destructor with `atexit` as it is
constructed (`-fno-use-cxa-atexit`), since the C library has no
`__cxa_atexit`; `mg++` lists them in `dtors` instead. Both run at `exit`.

### Exceptions

Exceptions use DWARF call frame information and libunwind's zero-cost
unwinding, with libc++abi's personality routine:

- The frame lowering describes each prologue (see Frames above), and a
  landing pad receives the exception in `r0` and the selector in `r1`.
- `.eh_frame` holds absolute addresses, as NUON has no PC-relative data
  relocation, and the exception tables of a file share one
  `.gcc_except_table` section: COFF section names are eight characters, so
  per-function sections could not be told apart.
- libunwind's NUON port keeps `r0`..`r31`, `rz` and the pc.
  `__unw_getcontext` saves them and `jumpto` restores them and returns to the
  landing pad through `rz`. Both use word loads and stores: the context is
  not 16-byte aligned, and vector loads and stores ignore the low four bits
  of the address.
- `nuon-ld` marks the bounds of `.eh_frame` with `__eh_frame_start` and
  `__eh_frame_end`, where libunwind looks for it in a statically linked
  program. There is no `.eh_frame_hdr` index; libunwind searches the frame
  information.

`mg++` uses `setjmp`-based exceptions instead (`__sjthrow`).

### Layout

The C rule that every structure is at least 4-byte aligned applies to C++
classes too, as it did in `mg++`, so that C structures from the SDK's headers
have the same layout in C++. An empty class therefore has size 4. One libc++
layout check assumed otherwise, and its padding type is packed instead.

### Not done yet

- The GCC 2.95 C++ ABI, to link with `mg++` objects and the SDK's C++
  libraries.
- iostreams and locales, threads, `<filesystem>` and `<chrono>`'s clocks.
- `new` of a type aligned to more than 8 bytes fails: the SDK's `malloc`
  cannot align further.

## SDK program tools

The SDK prepares a program for a disc with `vmstrip`, which removes its
symbols, `coffpack`, which merges its sections, `CreateNuonCD`, which wraps
it in the image a NUON player runs from a CD-R, and `vmmakeapp`, which signs
it for a DVD, and `blessdisk`, `blessdriver` and `hash-image`, which bless
discs and drivers. `nuon-vmstrip`, `nuon-coffpack`, `nuon-createcd`,
`nuon-makeapp`, `nuon-blessdisk`, `nuon-blessdriver` and `nuon-hash-image`
replace them. They take the
same arguments and write the same bytes and messages, so SDK makefiles can use
them unchanged; the differences are listed in each tool's header comment.
Everything below was learned by running the SDK tools on test files.

### coffpack

`coffpack` keeps only the contents of the text and data sections (flags 0x20
or 0x40) and drops relocations, line numbers and symbols:

- The sections are sorted by load address (their physical address); two at
  the same address come in reverse table order.
- Consecutive text and data sections merge while the gap from the end of one
  to the start of the next is at most the padding, 32 bytes unless `-p` says
  otherwise. Any other section between them in that order, even an empty
  one, keeps them apart.
- A merged section starts at its first section's load address, has a
  run-time address of 0 and that section's flags, and ends where its last
  section ends. Gaps are filled with zeros, and where sections overlap the
  later one wins.
- The sections are named `sect000`, `sect001` and so on. The file header is
  kept, with no symbols but the same symbol table pointer, and so is the
  optional header.
- The contents are read in table order from the end of the section table on,
  not from each section's file position. Linkers write them in that order.

With three or more sections at the same load address `coffpack` orders them
in a way not worked out yet; linked programs have none.

### vmstrip

`vmstrip` removes symbols and debugging information from objects and
programs; the SDK's disc instructions run `vmstrip -F` before packing, and
some sample makefiles strip assembled objects. Line numbers always go, and
sections that are neither text nor data become bss without contents. The
`.file` entries stay with their auxiliary entries, and by default the
external and static symbols that relocations refer to (`-E` adds every
external symbol, `-k` named ones, `-r` removes one; `-F` drops the
relocations and the symbols kept for them). The symbols that stay lose their
type and auxiliary entries, common symbols lose the alignment in the top four
bits of their value, and the order changes: other symbols first, then defined
external ones, then undefined ones. Names all go in the string table, whose
length also counts some names vmstrip leaves out (local labels like `LC5`,
and external symbols merged by name). The full rules are in
`nuon-vmstrip.cpp`; `-D`, which makes downloadable drivers, is not done.

### Signing programs

A NUON player runs a program from a DVD only if it is signed: `nuon.run` is
a 1136-byte (0x470) block followed by the program. `vmmakeapp` builds the
block with `blessapp`, GnuPG 1.1.1 and `padapp`:

- The blessing (112 bytes): `Bles`, version 1, the app type (a byte), at
  0x40 the MD5 of the program's headers and the contents of its text and
  data sections in table order, then 0x470, 0, 0 and 0x70.
- A version 3 OpenPGP signature of the blessing: binary document, MD5, made
  with the SDK's "VM Labs Application Signing Key", a 1024-bit ElGamal
  signing key (algorithm 20). The digest is encoded PKCS #1 style in the
  size of the prime, as GnuPG 1.x does for ElGamal.
- Zeros to 0x470.

A version 2 blessing, which the SDK's `authinfo` also reads, adds at 0x70
a little-endian mask of the media the program may run from (1 DVD, 2 DVD-R,
4 DVD-RW) and at 0x74 the offset of the lead-in authentication string. The
app type is 0 for a game; `authinfo` calls every other value "hybrid".
`nuon-authinfo` prints these fields and writes the program after the block
back out, as `authinfo` does.

Current GnuPG no longer makes ElGamal signatures, so `nuon-makeapp` makes
them itself, reading the key from the SDK's GnuPG keyring. The signature's
creation time and its two numbers differ from run to run, as they do with
GnuPG; everything else is the same as `vmmakeapp`'s output, and the SDK's
GnuPG verifies the signatures.

### Disc and driver blessings

Discs and drivers are blessed by three more SDK tools, which `nuon-blessdisk`,
`nuon-blessdriver` and `nuon-hash-image` replace. Unlike `vmmakeapp`, none of
these sign: they only write the blessing or hash block, and the SDK's
`makedisk`/`makedriver` scripts run GnuPG over it separately. (The SDK's disc
and driver signing keys are passphrase-protected and the passphrases were
never released — the one in the SDK's own authentication notes does not
decrypt them — so that signing step still needs a key the project does not
have; the blessing tools themselves are complete.)

- `blessdriver` writes `<driver>.bless`, 32 bytes: `Bles`, the format 2
  (16 bits), at offset 6 the MD5 of the *whole* driver file (not just its
  COFF headers and sections, as `blessapp` hashes), then a 4-byte
  speed/compatibility flag and 6 reserved bytes, all zero.
- `hash-image` writes `<image>.hash`, the MD5 of each 0x20000-byte (128 KiB)
  block of a disc image in order, 16 bytes each; the last block is whatever
  is left, and an empty image still yields one hash (the MD5 of no bytes).
- `blessdisk` writes `<program>.bless`: the 112-byte blessing, then a hash
  list of empty 16-byte entries (filled in later by mastering), then a
  1024-byte signature area. The blessing holds `Bles`, the format 1, and at
  0x20 the MD5 of the program up to its COFF symbol table (the big-endian
  word at COFF offset 8); at 0x50 the offset to the program (blessing + hash
  list + signature area), at 0x5c the hash list's offset (0x70) and at 0x60
  its length, and, if a `nuon.dat` is present in the current directory, at
  0x64 its length in 2048-byte sectors. The number of hash entries is one per
  128 KiB of the program, `nuon.dat`, blessing, signature area and the hash
  list itself, rounded up as `blessdisk` rounds it. `blessdisk` takes an
  app-type argument but, through a quirk of the original, writes it to its
  template only after the file is written, so it never reaches the output;
  `nuon-blessdisk` reproduces that.

### NUON.CD

`CreateNuonCD` writes a "ROM disk": a 256-byte directory followed by the
files, numbers big-endian. The directory starts with `NUONROM-DISK`, the
maximum number of entries (8) and the number of entries; each entry, from
offset 0x20, holds a 16-byte name, the file's offset and length, its type (2)
and a zero word. Each file is padded with 0xFF bytes to a multiple of 4, and
the length includes the padding. There are two files: `nuon.run`, a signed
loader that the player starts, and `cd_app.cof`, the program given on the
command line. The loader is VM Labs code and is not in this repository:
`nuon-createcd` takes it from the SDK's `CreateNuonCD.exe`, which holds it
unchanged, and checks it against its MD5. `CreateNuonCD` also contains a
parser for a configuration file describing other layouts, but version 1.08
always uses its built-in one.

### h2i

`h2i` compiles each file with `mgcc -g` (`-DFOR_H2I -x c`) and reads the
structure, union and enum definitions back from the COFF debugging symbols:
every one defined in the file or what it includes, in the order their
definitions end (inner before outer, a type local to a function too),
tagless ones named `$<n>fake` in that order. A member gives its byte offset,
an enumerator its value as 32 bits, a definition its size. A member declared
as a bit-field (the COFF symbols mark it, whatever its width) gives the
32-bit word it starts in (`_offset`), its first bit counted from the most
significant bit of that word (`_shift`) and its `_width`; unnamed members
are left out. Names get the C underscore: `_tag_member`, `_tag$size`, and
`-x _tag` leaves a definition out.

`nuon-h2i` does the same with clang's front end on the AST: the layouts come
from clang's record layout, which follows `mgcc` (see "Types and layout"),
and the order from walking the declarations, nested ones first. It leaves out
definitions in clang's own headers (`max_align_t`). On all 278 SDK headers it
writes what `h2i` writes. An enum whose values do not fit in 32 bits is 8
bytes in clang and 4 in `mgcc`.

### DataTool

DataTool, a Windows GUI program, joins data files into `NUON.DAT` (by
default `C:\NUON\NUON.DAT`) in list order. A file whose alignment is on
starts on a block (512, 1024 or 2048 bytes); one with it off follows the one
before. Gaps and the end, up to a whole block, are zeros. For each file it
can export six numbers: FILEREF (its index), BLOCK and BLOCKOFFSET (its
offset divided by the block size and the remainder), NUMBLOCKS, NUMBYTES
(its size) and BYTEOFFSET (its offset). The names are the file's path as
listed, in capitals, with `\`, `.`, space and `-` made `_`. Exports go next
to the data file, named `<stem>-dat`: `.h` (`#define NAME_FIELD  \t\t(n)`,
CRLF line ends, a blank line after each file), `.i` (`.export` lines, a
blank line, `NAME_FIELD = n` lines, three blank lines; CRLF), and `.c` and
`.s`, a table of eight words per file (block, NUMBLOCKS, NUMBYTES,
BLOCKOFFSET, BYTEOFFSET, three zeros) named `nuon_dat_directory` (LF line
ends). The fields of the `.h` and the `.i` are chosen separately (bits 1
FILEREF, 2 BLOCK, 4 NUMBLOCKS, 8 NUMBYTES, 16 BLOCKOFFSET, 32 BYTEOFFSET, 64
FILENAME in the registry), BLOCK, NUMBLOCKS and NUMBYTES by default.

A project (`.LST`) is `NUONDATATOOLLIST`, the block size, the home directory
and the data file (200 bytes each), the number of files and, for each, its
alignment flag, size and time (4 bytes each, little-endian) and its name (244
bytes). `nuon-datatool -list` reads it.

These facts come from running DataTool under Wine on an X server of its
own, driven with `xdotool`, and from the format strings and file handling in
its code. 46 random lists, block sizes and field choices give the same
data files and exports from both, apart from the fixes. DataTool's NUMBLOCKS
is the size divided by the block size, rounded up; `nuon-datatool` counts
the blocks the file spans. Its in-file directory (`-d`) was broken in
DataTool and is new: big-endian eight-word entries, four words of -1, padded
to a block, with every offset counting it.

## Graphics tools

The SDK converts images with Windows-only tools: `BMP2MBM`, `MBMINFO`,
`MBMPOS`, `MERGEMBM` and `TFN2MBM` (version 0.26 and 0.02, from Miracle
Designs, the authors of M3DL) for M3DL textures, and `rgb2ycrcb` for raw
pixel data. The tools in `llvm/tools/nuon-gfx` replace them with the same
options, messages and output; `nuon-mbm2bmp` and `nuon-ycrcb2bmp` convert
back to BMP files. The rules were learned by running the SDK tools under
Wine on generated images and comparing; each tool's header comment lists
them, and the differences that remain.

### MBM files

An MBM file (MBI for an image) holds textures, each a list of levels
(mip-maps); each level points to a bitmap and, for 4- and 8-bit pixels, a
colour table of 16-bit colours. Sizes are stored as a quarter of the real
size in a byte, so a level narrower or lower than four pixels has no pixels
in the file and an image is at most 1020 pixels wide. The pixel type holds
the DMA pixel mode, YCrCb or GRB, and "index 0 / black is transparent".
`MERGEMBM` and `TFN2MBM` concatenate files, padding the texture table to
eight bytes; `MBMPOS` assigns load addresses (bitmaps of 512 bytes or more
in SDRAM start on 512-byte boundaries and are transferred as pixels, the
others carry M3DL's "linear" flag, bit 29).

### M3D models

`M3DINFO` lists the polygons of an M3D model, the format the M3DL exporter
for 3D Studio MAX writes and `mdRenderObject` draws: "M3D" and a version
byte, a polygon count, for version 0x11 a bounding box, then each polygon's
type (an M3DL primitive code) and texture ID, its 16.16 vertices, a G, R,
B, alpha colour per vertex if the type has the RGB, alpha or depth-cue flag,
and 6.10 texture coordinates if it is textured. It names and counts the 54
types M3DL draws from models and skips others, reading three vertices for a
triangle type and four for anything else. Its numbers are printed through
`float` with ties rounded away from zero, as Microsoft's `printf` does.

### Colours

`BMP2MBM`'s 16-bit colours round each 8-bit component to 5 or 6 bits and
saturate. Its YCrCb is BT.601 with the studio-range factors held as floats
and computed in double precision, rounded to 8 bits and then to 6 and 5.
`rgb2ycrcb` uses the full-range factors rounded to three places, scaled to
the studio range, and rounds by adding a half and truncating toward zero.
Both read BMP files as if rows had no padding.

### The quantizer

4- and 8-bit textures come from Xiaolin Wu's quantizer ("Efficient
Statistical Computations for Optimal Color Quantization", Graphics Gems II)
on a 32x32x32 histogram. The palette is in the order the boxes are cut, and
each pixel takes the mean colour of its box. The sums of squares are
floats, so rounding decides between nearly equal cuts; matching the SDK's
output for images with many colours needed the exact points where its x87
code rounds to float. Those were read from the instructions of `BMP2MBM`'s
quantizer (where values are stored to memory); no code was taken from it.
The rest of the tool's behaviour was learned from its output alone,
including what it does with a colour table it keeps for the whole run,
whose stale entries show in the padding of short tables.

### MIDI files

`mergemf` turns a format 1 MIDI file into a format 0 one. It takes events
in order of time; between events at the same time, the next event of the
track the last one came from goes first, then the other tracks in order.
Running status is redone for the merged stream (a meta or system exclusive
event cancels it, in the input too, so a data byte after one is an error),
there is one end-of-track event at the latest end of any track, and track
names (meta type 3) are kept from the first track only. `-StripText` drops
meta types 1 to 15; `-Karaoke` drops them too, except the type 1 text of
the third track (where a .KAR file has its words) that is not empty and
does not start with "@". Events dropped do not count as the last one.
These rules were found by comparing its output with nuon-mergemf's for
generated files until 300 random ones came out the same.

`nuon-splitmf` goes the other way, which no SDK tool does: the meta and
system exclusive events in the first track, then a track for each channel.
With `-Karaoke` the text events go to a second and third track, where a
.KAR file has its header ("@" texts) and its words. Which track an event
came from is lost in the merge, so merging the result again gives the same
events at the same times but may order events of one time differently;
that held for about 3000 generated files.

## Verification

Four independent checks were used, all against the VM Labs tools. They are run
by hand because those tools are proprietary.

1. **Decode sweep.** `vmdisasm` was run over every 16-bit word and about
   18,000 32-bit words, to learn the valid encodings and any undocumented ones
   (such as `buttm`).
2. **Round trip through llama.** Every word our disassembler accepts, and
   random 48/64-bit instructions, was decoded, printed, reassembled by llama
   and by `llvm-mc`, and compared:
   - In exact mode, `llvm-mc` reproduces every 16-bit encoding.
   - In llama mode, it matches llama's output.
3. **Real source.** The hand-written llama source in Nuance assembles to
   section contents and COFF section headers identical to llama's: its BIOS,
   three minibios variants and some test programs.
4. **Linking.** A 28 KB test program converted by `nuon-elf2cof` links with
   `vmld` to the same executable as llama's own object.
5. **The SDK samples.** All 55 sample programs of the NUON SDK that build on
   Linux were built with `vmld`, recording each link, and relinked by
   `nuon-ld` from the same objects and libraries. Every one is identical to
   `vmld`'s output: each section's load and run address, size and contents,
   and every global symbol. Programs from both linkers run in Nuance with
   identical screenshots. With their assembly sources assembled by `llvm-mc`
   instead of llama, 20 of the 21 that the assembler accepts are still
   identical; the other one hits the unknown `-c` padding rule above.
   `utils/nuon-link-compare.py` repeats the comparison.
6. **The compiler.** `utils/nuon-run-tests.py` builds the C programs in
   `test/run` with clang and runs them in Nuance's headless runner. What they
   print must match what the `mgcc` builds print, at every optimisation
   level. The ABI test is two files, built by each compiler and linked in all
   four combinations. Its expected output was produced by `mgcc` builds, so a
   clang-only build can be checked without the VM Labs tools. The SDK's C
   samples were also built with clang standing in for `mgcc` and run in
   Nuance, and their screenshots compared with those of the `mgcc` builds:
   37 of 53 programs are identical at frames 100, 200 and 300, and the 15
   others that draw a screen show the same things at a different moment of
   an animation, a clock or a random sequence. This check found the variadic
   argument rule above, which broke every `sprintf` into a buffer.
7. **C++.** `test/run/cxx_lang.cpp` uses the C++ that `mg++` has: classes,
   multiple and virtual inheritance, templates, operators, static
   construction, pointers to members, RTTI and exceptions. Built by `mg++`
   and by clang, it prints the same at every optimisation level.
   `test/run/cxx_lib.cpp` uses libc++, which `mg++` lacks; its expected output
   is what it prints built natively on the host, by clang and by GCC alike.
   Writing these found that `mg++` does not destroy a constructed member when
   a constructor throws, and crashes afterwards; that case is only in
   `cxx_lib.cpp`.
8. **SDK program tools.** `nuon-coffpack`, `nuon-createcd`, `nuon-vmstrip`
   and `nuon-makeapp` were run next to `coffpack`, `CreateNuonCD` (under
   Wine), `vmstrip` and `vmmakeapp` on every program of the SDK samples (and for `vmstrip` every
   object, in each mode and with random option sets) and on test files built
   for each rule and error case, comparing the output files, the messages and
   the exit status. Signatures from `nuon-makeapp` were checked with the
   SDK's GnuPG, and a signed program runs in Nuance as the unsigned one does.
   `nuon-blessdriver`, `nuon-blessdisk` and `nuon-hash-image` were likewise
   run next to `blessdriver`, `blessdisk` and `hash-image` on programs and
   images of many sizes, with and without a `nuon.dat`, and at the 128 KiB
   block boundaries: every `.bless` and `.hash` file matches byte for byte.
9. **cctest.** `bench/cctest` runs 42 feature tests and 22 benchmarks,
   built by `mgcc`/`mg++` and by clang, and checks that both builds compute
   what the `mgcc` build computes; each build also runs the other
   compiler's copy of the C benchmarks, linked in, so speed is compared on
   the same machine and calls cross between the compilers' code. Both builds
   pass at -O0, -O1, -O2, -O3 and -Os. The program reports through the
   screen (data pages a script reads from screenshots or captured frames),
   so it runs on a NUON as well as in Nuance. It found that computed `goto`
   could not be compiled, and three faults of the SDK's runtime, which its
   tests avoid (see `bench/cctest/README.md`).
10. **Graphics tools.** The SDK samples' images convert to the files the
   samples ship with, and about a thousand random images and option sets
   give the same files and messages from `nuon-bmp2mbm` as from `BMP2MBM`.
   The MBM tools and `nuon-rgb2ycrcb` were compared the same way, and
   `nuon-m3dinfo` on 150 generated models. The test files in `test/gfx`
   come from those runs.
11. **Other SDK tools.** `nuon-mergemf` writes the same files as `mergemf`
   for 300 generated MIDI files with every option, and `nuon-authinfo`
   prints the same as `authinfo` for 450 generated blessings and command
   lines (where it does not fix `authinfo`) and dumps the same programs.

The lit suite in `test` keeps the results: about 800 llama-verified
encodings, layout tests whose expected bytes came from llama, COFF headers,
relocations and symbols, and linked programs whose expected contents came from
`vmld`.

## Roadmap

1. **Compiler performance:** done for code that runs from the cache (see
   "Optimisation" above and the wiki's Performance page). Left: local data
   memory for code built with `-mlocal` (absolute loads and stores, a stack
   in local memory), and llama's assembly optimizer (`-O`).
2. **Libraries and headers:** clean-room replacements for the SDK's C
   library, BIOS interface and media libraries.
3. **The GCC 2.95 C++ ABI**, if programs need to use the SDK's C++
   libraries.
4. **Upstreaming:** propose the target and the core patch to LLVM.
5. **The remaining SDK tools:** the README lists every SDK tool with its
   replacement, and those without one (`createrom`, `zcoff`, the
   development-hardware loaders and debuggers, profiling, disc signing).

## Clean-room notes

The encodings were learned from:

- the behaviour of the VM Labs tools (assembling, disassembling and linking
  test inputs) and the facts in their usage messages;
- the architecture documentation;
- the instruction decoder of the Nuance emulator;
- for the graphics tools, their output, and the order of the floating-point
  operations in `BMP2MBM`'s quantizer (see above).

No VM Labs code, documentation text, headers or binaries are in this
repository. Nuance's original code is not under an open licence, so only
facts were taken from it.
