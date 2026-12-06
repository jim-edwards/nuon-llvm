# nuon-llvm design

This document describes nuon-llvm so far: an LLVM assembler and disassembler
for the NUON media processor (MPE), a linker (`ld.lld` with a NUON port and
`nuon-ld`, a front end that works like the VM Labs linker), and converters
between ELF and the VM Labs COFF format. It records the decisions made and the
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

Not yet done: code generation, C/C++ libraries, debug information, and
llama's optimizer (`-O`).

## Repository layout and LLVM version

The repository is not an LLVM fork. It holds:

- the NUON target (`llvm/lib/Target/NUON`) and the converter
  (`llvm/tools/nuon-elf2cof`), as directories to drop into an LLVM tree;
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
target). Its first two operands count pad words, and the rest are the
instructions in encoding order. Shared code in `MCTargetDesc/NUONPacket.cpp`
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
- add/sub of a negative constant become sub/add when that gives a shorter
  form.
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

Pads depend on absolute addresses, so a section with a run address (below)
uses it in the calculation.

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
can link the SDK's libraries. Facts it relies on, learned from llama's and
`mgcc`'s output:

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

The lit suite in `test` keeps the results: about 800 llama-verified
encodings, layout tests whose expected bytes came from llama, COFF headers,
relocations and symbols, and linked programs whose expected contents came from
`vmld`.

## Roadmap

1. **Compiler:** NUON code generation in LLVM, with a calling convention
   compatible with the SDK's GCC 2.95 libraries during the transition.
   Packetisation and the MPEs' small local memories are the hard parts.
2. **Libraries and headers:** clean-room replacements for the SDK's C
   library, BIOS interface and media libraries.
3. **Upstreaming:** propose the target and the core patch to LLVM once the
   compiler exists.

## Clean-room notes

The encodings were learned from:

- the behaviour of the VM Labs tools (assembling, disassembling and linking
  test inputs) and the facts in their usage messages;
- the architecture documentation;
- the instruction decoder of the Nuance emulator.

No VM Labs code, documentation text, headers or binaries are in this
repository. Nuance's original code is not under an open licence, so only
facts were taken from it.
