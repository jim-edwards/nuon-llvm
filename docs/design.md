# nuon-llvm design

This document describes the first phase of nuon-llvm: an LLVM assembler and
disassembler for the NUON media processor (MPE), and `nuon-elf2cof`. It records
the decisions made and the facts about the hardware and the VM Labs tools they
rest on.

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

Not in this phase: a linker, code generation, C/C++ libraries, debug
information, and llama's optimizer (`-O`).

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

### Fixed addresses: `.origin`

llama code places sections at run addresses with `.origin`. The assembler
records the address as an absolute symbol `__nuon_origin.<section>`. The
backend resolves references into such sections to absolute values instead of
leaving relocations, as llama's executable output does. `nuon-elf2cof` reads
the same symbols to set COFF section addresses. Without an `.origin`, a
section is relocatable and references become ELF relocations.

As in llama, code before any section directive goes to `iram` at $20300000.

### ELF relocations

There is one ELF relocation type per bit layout. Each instruction relocation
applies at the start of the instruction, which is the prefix word for 48/64-bit
forms. The data and instruction types correspond one-to-one with the COFF
relocation kinds of the VM Labs tools, so `nuon-elf2cof` converts them
directly. The branch types and the `st_s #imm,<addr>` address have no COFF
equivalent: the assembler must resolve them, and `nuon-elf2cof` reports them
if it cannot.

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
`.if`/`.else`/`.endif` and `.if` closed by `.end`; macros with bare parameter
names and `.mend`; `.cache`/`.nocache` for `jmp`/`jsr` sizing.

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
- `.binclude` (use LLVM's `.incbin`);
- llama's C-preprocessor directives.

## nuon-elf2cof

The VM Labs COFF variant, as llama writes it and `vmld` reads it:

- **Header:** 20 bytes, big-endian. The magic is $0121 for relocatable files
  and $0120 for executable ones. The flags are $4204 and $4006.
- **Section headers:** 44 bytes, with 32-bit relocation and line counts. The
  flags hold the type (text $20, data $40, bss $80) plus bit 16 + log2 of the
  alignment. Data that only reserves space gets no type bit. Sizes are rounded
  up to 4, and names are cut to 8 characters.
- **Relocations:** 14 bytes (address, symbol, type, addend). The type's high
  byte is the kind; the low byte is 1 for a section of this file (the symbol
  field then holds the section number and the addend the offset) or 2 for an
  imported symbol.
- **Symbols:** 18 bytes. Every name goes in the string table, because `vmld`
  rejects names stored in the entry. Labels in fixed-address sections are
  absolute. Section symbols carry their length and relocation count in an
  auxiliary entry.
- `vmld` reads the file in order and requires the symbol table to follow the
  relocations (or line numbers) directly.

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

The lit suite in `test` keeps the results: about 800 llama-verified
encodings, layout tests whose expected bytes came from llama, and COFF
headers, relocations and symbols.

## Roadmap

1. **Linker:** add NUON to `lld`'s ELF port, using the relocations above.
2. **Compiler:** NUON code generation in LLVM, with a calling convention
   compatible with the SDK's GCC 2.95 libraries during the transition.
   Packetisation and the MPEs' small local memories are the hard parts.
3. **Libraries and headers:** clean-room replacements for the SDK's C
   library, BIOS interface and media libraries.
4. **Upstreaming:** propose the target and the core patch to LLVM once the
   compiler exists.

## Clean-room notes

The encodings were learned from:

- the behaviour of the VM Labs tools (assembling, disassembling and linking
  test inputs);
- the architecture documentation;
- the instruction decoder of the Nuance emulator.

No VM Labs code, documentation text, headers or binaries are in this
repository. Nuance's original code is not under an open licence, so only
facts were taken from it.
