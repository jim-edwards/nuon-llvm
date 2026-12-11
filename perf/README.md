# perf: compiler performance tests

Small C programs that measure the code a NUON C compiler produces, its
speed in cycles of MPE 3 and its size in bytes, built with the VM Labs
compiler of the SDK and with nuon-llvm's clang at each optimisation level.
The results go to the wiki's
[Performance](https://github.com/jim-edwards/nuon-llvm/wiki/Performance)
page.

## What is here

- `tests/*.c`: the tests. Each defines `perf_setup`, which prepares its
  input, and `perf_run`, the timed part, which returns a checksum of
  everything it computed (`harness/perf.h`).
- `harness/`: `main.c` runs `perf_run` twice, with the caches cold and then
  warm, between calls of `perf_mark` (`marks.c`, kept apart so that no
  compiler inlines it), and prints both checksums with `kprintf`. Built for
  the host (`-DPERF_HOST`) it prints the checksum.
- `nuon-perf.py`: builds, runs and reports (below).
- `perfreport.py`: writes the wiki page and its charts.
- `nuon-fuzz.py`: random differential testing of the compiler.
- `results/`: the results of each step of the compiler work, which the
  wiki's history charts show.

## Needs

- The SDK, with `$VMLABS` set to its `vmlabs` directory, and Wine: the
  SDK's compiler is that of SDK release 2 (cc1 of 13 August 2001, llama of
  20 September 2001), a Windows program. `--sdk-toolchain linux` uses the
  SDK's older Linux build instead (cc1 of 28 March 2001).
- nuon-llvm built (`--tools build/bin`).
- Nuance's headless runner with the cycle model, `nuance-cli --perf`
  (`--nuance-cli`), from the `perf-model` branch of
  [jim-edwards/NuanceResurrection](https://github.com/jim-edwards/NuanceResurrection/tree/perf-model),
  built with `-DNUANCE_BUILD_CLI=ON`.

## Running

```sh
perf/nuon-perf.py run --tools build/bin --nuance-cli /path/to/nuance-cli
```

builds every test with each compiler at `-O0`, `-O1`, `-O2`, `-O3` and
`-Os` (`--compilers sdk,clang`, `--levels`, `--tests` choose), runs them, and
prints the SDK's cycles and code bytes over clang's for each test and level
(above 1, clang's code is faster or smaller). The results go to
`perf-build/results.json` (`--json`); `--save` also keeps them in
`perf/results`. A test fails when a run's checksum is not the expected one;
the exit status is then 1.

The compilers: `sdk` is `mgcc -mreopt` (the assembler packs instructions
into packets, as the SDK's sample makefiles have it), `sdk-plain` and
`sdk-reopt2` (`-mreopt -mreopt-more`) are the SDK's other settings, `clang`
nuon-llvm's. `--clang-flags` adds options to clang, for experiments:

```sh
perf/nuon-perf.py run --compilers clang --clang-flags="-mllvm -nuon-delay-slots=0" \
    --json /tmp/nodelay.json ...
perf/nuon-perf.py compare perf-build/results.json /tmp/nodelay.json
```

Other commands:

- `report RESULTS --wiki DIR --history perf/results` writes
  `DIR/Performance.md` and `DIR/images/perf/*.svg`.
- `compare OLD NEW` shows how clang's numbers changed between two runs.
- `profile TEST [--compiler clang] [--level O2]` runs one test with a
  profile and prints the cycles spent in each function.
- `expect [--tests a,b]` computes each test's checksum on the host and
  writes it into the test's `PERF_EXPECT` line.

The whole matrix (27 tests, two compilers, five levels) takes about half a
minute.

## What the numbers are

**Speed** is the cycles of the warm run in Nuance's cycle model
(`nuance-cli --perf`, `PerfModel.h` in Nuance): one cycle per packet, two
dead cycles for every taken branch, call or return of the `nop` form, and
the caches as the player's BIOS leaves them for MPE 3: a direct-mapped 4 KB
instruction cache of 64-byte blocks, and a 3 KB data cache of three 1 KB
ways and 32-byte blocks, searched a way per cycle starting with the way of
the last hit. A miss fills its block from the System Bus (code and data are
at `$80000000`) in about 42 cycles plus one per byte, which gives the 74
cycles a 32-byte block took on a Samsung N501 (nuon-probe's timing tests);
a dirty block is written back first. A store that misses does not stall,
but the next cacheable access waits for its fill. The cost of each mark is
measured (two marks back to back) and taken off. Nuance runs the BIOS
itself, and BIOS calls cost a cycle each: the timed parts make none.

**Size** is the bytes in the code sections of the test's object file: what
the compiler made of the test, without the harness or the libraries.

**Correctness**: both runs must return the checksum the test gives in its
`PERF_EXPECT` line, which the host computes. The floating-point test is
checked against the SDK's `-O0` build instead, since the SDK's software
floating point truncates where the host rounds.

## Adding a test

Write `tests/NAME.c` with `perf_setup` and `perf_run` in the C both
compilers take (C89 with GNU extensions: declarations at the top of blocks,
no `//` comments), using the fixed-size types of `perf.h`, unsigned
arithmetic where values wrap, and no undefined behaviour (the tests are
built with `-fsanitize=address,undefined` on the host now and then). Add
`/* PERF_EXPECT 0 */`, then run `nuon-perf.py expect --tests NAME`. Keep the
timed part between about 50,000 and 2,000,000 cycles.

## Fuzzing

```sh
perf/nuon-fuzz.py --count 500 --tools build/bin --nuance-cli /path/to/nuance-cli
```

generates random programs whose behaviour C fully defines, builds each for
the host and with clang at every level, runs them and compares the
checksums. Failing programs stay in `perf-build/fuzz/`. `--compiler sdk`
tests the SDK's compiler instead.

## Finding a miscompiled function

`-mllvm -nuon-packetize-limit=N` packs only the first N functions of a
file; bisecting N finds the function whose packing goes wrong.
`-nuon-packetize=0`, `-nuon-delay-slots=0`, `-nuon-shrink=0`,
`-nuon-hardware-loops=0` turn the other parts of the backend's work off.
