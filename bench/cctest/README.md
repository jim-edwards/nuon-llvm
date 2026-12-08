# cctest

A test and benchmark program for NUON C and C++ compilers. It is built twice,
with the VM Labs compiler of the SDK (`mgcc`, `mg++`) and with nuon-llvm's
clang, and runs on a NUON or in the Nuance emulator. It checks that both
builds compute the same, times both compilers' code, and shows the results
on screen, both for people and, as pages of black and white cells, for a
program reading a screenshot or a video capture.

## What it tests

42 feature tests, each a checksum of everything it computes:

- integers: 32-bit, 8- and 16-bit, 64-bit, division by variables and by
  constants, shifts, compares, conversions, bit operations;
- floating point: `float` and `double` arithmetic and compares, conversions,
  calls into libm;
- data: structure layout (sizes and offsets must be `mgcc`'s), structures
  passed and returned by value, unions, bit-fields, arrays, pointers,
  function pointers, strings;
- control: dense, sparse and `char` switches, loops, `goto`, recursion,
  variadic functions (and `va_list` passed on), calls with many arguments
  of mixed types, `setjmp`/`longjmp`, static data, `volatile`, `alloca` and
  variable-length arrays, GNU extensions (statement expressions,
  `__typeof__`, computed `goto`, designated initializers, `?:`), a big stack
  frame and deep recursion;
- the C library: string and memory functions, `sprintf`, `qsort`/`bsearch`,
  `<ctype.h>`;
- C++: classes and operators, virtual, multiple and virtual inheritance,
  templates and specializations, exceptions (rethrow, unwinding through
  destructors), RTTI, static construction, placement `new`, pointers to
  members.

22 benchmarks, each also checked by its checksum: an integer mix in the
spirit of Dhrystone, a sieve, recursive Fibonacci, an integer matrix
product, CRC-32, the library's `qsort` and a Shell sort, linked lists,
strings, block copies, a 16.16 fixed-point FIR filter, single-precision
vertex transforms, double-precision orbits, 64-bit integers, division, a
bytecode interpreter, a hash table, bit twiddling, structures by value,
calls through pointers, and two C++ ones (virtual calls, templates).

The C benchmarks (`bench.c`) are in each build twice: compiled by the
build's own compiler, and as `alt_b_...` by the other one. Each build runs
both, so the two compilers' code is compared on the same machine. The
`mgcc` build links clang's copy, converted to COFF by `nuon-elf2cof`, with
the SDK's linker; the clang build links `mgcc`'s copy with `nuon-ld`.

The expected checksums (`expected.h`) are those of the `mgcc` `-O2` build.

## Running it in Nuance

With the SDK (`$VMLABS`), nuon-llvm built, and Nuance's headless runner:

```sh
utils/nuon-cctest.py run --tools build/bin --nuance-cli /path/to/nuance-cli
```

builds both versions (in `cctest-build/`), runs each until it shows its data
pages, reads them back from the screenshots and prints the two builds side
by side: every feature's checksum and status, and every benchmark's time
and the other compiler's time for the same code. The exit status is 1 if a
test failed or the builds disagree. `--opt` sets the optimisation options
of both compilers, `--json` writes the results out as well.

Nuance runs these with deterministic timing, so the times (emulated
microseconds) repeat exactly and changes in the generated code show
directly.

After changing a test, `utils/nuon-cctest.py expect` writes a new
`expected.h` from the `mgcc` build. `make -C bench/cctest` builds by hand
(see the Makefile's variables); `-DCCTEST_TRACE` in `OPT` adds `kprintf`
output for each test, which `nuance-cli --kprintf` saves.

## Running it on a NUON

`utils/nuon-cctest.py build` also makes `cctest-build/cd-mgcc/NUON.CD` and
`cctest-build/cd-clang/NUON.CD` (with `nuon-coffpack` and `nuon-createcd`,
which take the signed CD loader from the SDK). Write one to a CD-R as for
any SDK program and start it on a player that runs NUON CD-Rs.

The program runs the tests (a few seconds) and the benchmarks (about ten
seconds each build; times on a NUON differ from Nuance's), with a progress
bar for each benchmark and one for the whole run. Then it shows, in turn,
the summary screen for 8 seconds and each data page for 3 seconds, for
ever. Capture the video, save some frames while the data pages show (PNG,
BMP or binary PPM), and read them:

```sh
utils/nuon-cctest.py decode frame1.png frame2.png ...
```

Any frames will do: the script finds the pages among them. It finds the
grid by its white border and clock row and column, so scaling, overscan
and a blurred or noisy capture are fine; each page carries a CRC-32.

## The screen

360x240 pixels (doubled by the video output), 45 columns of 8x8 text in a
5x7 font of this program's own (`font.h`), inside the margins a television
may hide:

- the title line: the build, the other compiler, the overall progress;
- the features, three columns: `ok`, `FAIL`, or `??` when `expected.h` has
  no value;
- the benchmarks, two columns: the time of this build's code, and the other
  compiler's time over it as a percentage (above 100%: this build's code is
  faster); the header line ends with the totals over the C benchmarks.

## The data pages

Cells of 4x4 pixels, 81 by 54, from (18, 12). The top row and left column
alternate white and black, starting white; the last row and column are
white. The other 79x52 cells hold bits, white for 1, row by row, the most
significant bit of each byte first:

    "NCT", page, pages, length (2 bytes), data, CRC-32 (4 bytes)

The data of the pages, joined, is the record (big-endian): version (2), the
build and the other build (32 bytes each), the number of features and of
benchmarks; for each feature its checksum (4) and status (1); for each
benchmark its checksum (4), status (1), time in microseconds (4), units of
work (4), and the other compiler's status (1) and time (4). Status: 1
passed, 0 failed, 2 no expected value, 3 not in this build.

## What the tests leave out

The SDK's own runtime gets some things wrong, and the tests stay clear of
them so that its build passes:

- libgcc's `__moddi3` (signed 64-bit remainder) is wrong for negative
  operands (−1 % 1 gives 0xffffffff00000000) and crashes on some (the most
  negative value % −3); the test takes remainders of non-negative values.
- The SDK's conversion of `unsigned int` to `float` is wrong above 2^31
  (0xffffffff becomes 2^33) and truncates where it should round; the test
  converts only values a `float` holds exactly. (Signed conversions
  truncate too, but both builds use the same library routine for them.)
- With `mg++`'s runtime, a failing `dynamic_cast` to a reference aborts
  instead of throwing `std::bad_cast`; the test casts pointers.
- libgcc's soft-float arithmetic truncates instead of rounding to nearest.
  Both builds use it by default, so their results agree; a clang build
  linked with `-lieeefp` rounds correctly and so fails the float tests.

The top README's "Bugs in the original SDK" lists these and the others
found so far.

Writing the tests found a clang bug, now fixed: computed `goto` (an
indirect branch) could not be compiled.
