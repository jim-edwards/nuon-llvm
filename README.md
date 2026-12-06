# nuon-llvm

An open-source toolchain for the VM Labs NUON media processor (the MPE), built
on LLVM. The aim is a maintained replacement for the original NUON SDK tools,
which are closed-source 1990s binaries.

The first phase is an **assembler and disassembler** and **nuon-elf2cof**, a
converter from ELF objects to the COFF format used by the NUON SDK, the NUON
BIOS and the [Nuance](https://github.com/andkrau/NuanceResurrection) emulator.

## Status

| Piece | State |
|---|---|
| Assembler (`llvm-mc -triple=nuon`) | Accepts the syntax of the VM Labs assembler, llama: packets, local labels, equates, macros, `.origin` and the llama data directives. Picks the same encodings as llama. |
| Disassembler (`llvm-objdump`, `llvm-mc --disassemble`) | Decodes every encoding llama produces and prints llama syntax that reassembles to the same bytes. |
| `nuon-elf2cof` | Writes relocatable COFF that the VM Labs linker (`vmld`) links, and executable COFF that Nuance loads. |
| Linker, C compiler, libraries | Later phases. Until then, link with `vmld` from the SDK. |

How this was checked:

- Every 16-bit word, and a dense sample of 32-, 48- and 64-bit words, was decoded and the result reassembled by llama to the same bytes.
- The hand-written assembly in Nuance (its BIOS and minibios) assembles to output identical to llama's.
- Objects converted with `nuon-elf2cof` link with `vmld` to the same executable as llama's.

The [wiki](https://github.com/jim-edwards/nuon-llvm/wiki) tracks how the
disassembler and assembler do on commercial NUON software.

## Using it

Assemble llama source to an ELF object, then convert it:

```sh
llvm-mc -triple=nuon -filetype=obj game.s -o game.o
nuon-elf2cof game.o -o game.cof                 # relocatable, for vmld
nuon-elf2cof --executable bios.o -o bios.cof    # every section has an .origin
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

By default the assembler chooses encodings the way llama does, so llama
source produces llama's bytes. With `-nuon-exact-encoding` it keeps each
instruction in the form written, which lets disassembled code that llama
would not have produced reassemble byte for byte.

## Building

You need CMake, Ninja, Python 3.12 or later, git and a C++17 compiler.

```sh
python3 utils/setup-llvm.py            # fetch LLVM 23.1.7, patch it, add the NUON sources
cmake -G Ninja -S build/llvm-project/llvm -B build/llvm \
  -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_TARGETS_TO_BUILD="" -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD=NUON \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF
cmake --build build/llvm --target llvm-mc llvm-objdump llvm-readobj nuon-elf2cof FileCheck not count
python3 build/llvm-project/llvm/utils/lit/lit.py -v test --param llvm_tools_dir=build/llvm/bin
```

`setup-llvm.py --link` links the NUON sources into the tree instead of copying
them, so edits in this repository are picked up by the next build.

Every push is built and tested on Linux and Windows. The workflow's artifacts
contain the tools.

## Layout

- `llvm/lib/Target/NUON`: the LLVM target (TableGen description, assembler parser, disassembler, encoder, ELF writer).
- `llvm/tools/nuon-elf2cof`: the ELF to COFF converter.
- `patches/llvm-nuon.patch`: the changes to LLVM itself (a new architecture in `Triple`, the ELF machine and relocation numbers, and three assembler-parser options for llama syntax).
- `test`: the lit test suite.
- `docs/design.md`: how it fits together and why.

## License

Apache License v2.0 with LLVM Exceptions, the same as LLVM. See `LICENSE`.

NUON is a trademark of its owners. This project is not affiliated with VM Labs
or its successors, and contains no VM Labs code or documentation.
