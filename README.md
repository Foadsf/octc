# octc — an ahead-of-time compiler for GNU Octave

`octc` compiles GNU Octave (`.m`) programs into **native, monolithic executables** — real machine
code, no Octave installation, no interpreter or engine bundled inside, no unpacking at run time.
One `octc` binary on any host can produce executables for Windows, Linux and macOS on x86-64,
ARM64, RISC-V and more.

```text
            ┌──────────── octc (single static C++17 binary, any OS/arch) ────────────┐
 prog.m ──▶ │ context-sensitive lexer → recursive-descent/Pratt parser → AST          │
 lib/*.m    │ name resolution (variables · subfunctions · path functions · builtins)  │
            │ C11 code generator  +  embedded C runtime (~16k lines, amalgamated)     │
            └───────────────────────────────┬─────────────────────────────────────────┘
                                            │ portable C11 (one self-contained file)
                 zig cc / clang / gcc / MSVC│ baseline ISA, static C runtime
        ┌───────────────┬───────────────────┼──────────────────┬───────────────────┐
   Windows .exe     Linux ELF (static)   macOS Mach-O     Linux ARM64/RISC-V   … any Zig target
```

## Quick start

```sh
octc build prog.m                 # native executable for this machine (prog / prog.exe)
octc run prog.m -- arg1 arg2      # compile to a temp dir and run
octc build prog.m --target linux-arm64 --target windows-x64
octc build prog.m --target all    # every supported platform at once
octc emit-c prog.m -o prog.c      # one self-contained C11 file; compile it anywhere
octc targets                      # list cross-compilation targets
octc doctor                       # show which C toolchains octc can drive
```

`octc` drives an existing C toolchain for the last step. Native builds work with **clang, gcc
or MSVC**; cross-compilation uses **[Zig](https://ziglang.org/download)** (a single ~50 MB
download that bundles clang, lld and libc for every target). Without any toolchain you can
still `emit-c` and compile the file elsewhere.

### Options

| Option | Meaning |
|---|---|
| `-o <file>` | output path |
| `-t, --target <t>` | cross-compile: a name from `octc targets`, any Zig triple, or `all` (repeatable) |
| `-O0 … -O3, -Os` | optimization of the generated code (default `-O2`) |
| `-I <dir>` | add a directory to the function search path (also `OCTC_PATH`) |
| `--cc <compiler>` | `zig`, `clang`, `gcc`, `cc`, `cl` or a path (also `OCTC_CC`) |
| `--cpu native` | tune for the build machine (default: portable baseline ISA) |
| `--dynamic` | link the C runtime dynamically (default: static, monolithic) |
| `-g`, `--no-strip`, `--line` | debug info, keep symbols, `#line` mapping back to `.m` |
| `--keep`, `-X <flag>`, `-v`, `-q` | keep generated C, extra C flag, verbose, quiet |

### Targets

`linux-x64`, `linux-arm64`, `linux-armv7`, `linux-x86`, `linux-riscv64`, `linux-ppc64le`,
`linux-s390x`, `linux-loongarch64` (all fully static, musl), `windows-x64`, `windows-arm64`,
`windows-x86`, `macos-arm64`, `macos-x64`, plus any other Zig target triple.

Executables are **hardware- and vendor-agnostic**: each architecture is compiled for its
baseline ISA (x86-64 v1 + SSE2, ARMv8-A + NEON, RV64GC …), no vendor libraries are linked,
and Linux builds are static, so a binary runs on any machine of that OS/architecture.

## Language coverage

Programs are script files (with local functions) or function files; functions in other
`.m` files are found on the search path, as in Octave.

* **Values:** double, single, logical, char, int8…uint64 (saturating arithmetic), complex,
  cell arrays, structs and struct arrays, function handles and closures, ranges.
* **Syntax:** the full expression grammar with Octave precedence; `'` transpose vs. string
  disambiguation; whitespace-sensitive `[1 -2]` matrices; `...` continuations; `%`/`#` and
  `%{ … %}` block comments; double-quoted escape strings; `+= -= *= /= ++ --`; `!=`/`~=`;
  command syntax (`format long`, `hold on`); `end` inside indexing (also inside nested
  calls such as `x(min(end, 3))`); `endif/endwhile/endfunction/…` keywords.
* **Statements:** `if/elseif/else`, `for` (ranges, matrices by column, cells), `while`,
  `do … until`, `switch` (numbers, strings, cell cases), `break/continue/return`,
  `try/catch err`, `unwind_protect`, `global`, `persistent`, multiple assignment
  `[a, ~, c] = f(...)`, cs-lists (`c{:}`, `s.field`, `varargin{:}`), deletion `x(i) = []`,
  automatic growth (`x(end+1) = v`, amortized O(1)), nested assignment
  `s.a(3).b{2} = v`, dynamic fields `s.(name)`.
* **Functions:** `nargin/nargout`, `varargin/varargout`, `narginchk`, recursion,
  subfunctions, anonymous functions capturing by value, `feval`, `cellfun`/`arrayfun`,
  `func2str`, `eval` with literal strings (compiled ahead of time).
* **Library:** ~380 builtins — construction and shape functions, elementwise math (with
  complex branch cuts), reductions, sorting and sets, linear algebra (`\`, `/`, `inv`,
  `det`, `lu`, `qr`, `chol`, `eig`, `svd`, `expm`, `pinv`, `norm`, `cond`, …), `fft/ifft`,
  `ode45`, `fzero`, `fminsearch`, `integral`, `interp1`, `polyfit`, strings and regular
  expressions, cells/structs, `sprintf/printf/fprintf` with Octave's recycling rules, file
  I/O, time functions.
* **Output** is formatted exactly like Octave (`x = 5`, column scaling, `Columns 1 through
  8:`, cell/struct layouts, `format long`) and error messages/identifiers follow Octave, so
  `err.message` prints the same text.

### Not supported (by design or not yet)

* N-dimensional arrays (2-D only), `classdef` classes, sparse matrices.
* `eval`/`evalin`/`assignin` of strings only known at run time, `str2func` of anonymous
  function text at run time — there is no interpreter inside the executable.
* Graphics and GUI functions (`plot`, `figure`, …) compile to no-ops with a warning.
* `int64` values beyond 2^53 lose precision; random number sequences differ from Octave's
  Mersenne Twister; eigen/singular vector signs may differ from LAPACK.

## Performance

Scalar-heavy loops, where interpreters are slowest (`examples/bench_loops.m`, Windows x64):

| | time |
|---|---|
| GNU Octave 11.3 interpreter | 14.2 s |
| `octc build -O2` | 0.26 s (≈55×) |

Results are bit-identical. Values are reference counted with copy-on-write, so passing large
matrices to functions never copies them unless they are modified.

## Verification

`tests/cases/*.m` are Octave programs; `tests/expected/*.out` is the output of
**GNU Octave 11.3** for each of them. `tests/run_tests.py` compiles every case with `octc`,
runs it and diffs stdout byte-for-byte:

```sh
python tests/run_tests.py --octc build/octc                     # native
python tests/run_tests.py --octc build/octc --cc cl             # with a specific C compiler
python tests/run_tests.py --octc build/octc --target linux-arm64 --runner qemu-aarch64-static
python tests/run_tests.py --regen --octave octave-cli           # refresh expectations
```

Verified locally: all cases pass with clang (Windows), MSVC `cl` (Windows), MinGW-w64 gcc
(Windows) and gcc (Linux, static). CI repeats this on Linux x64/ARM64, Windows x64/ARM64 and
macOS ARM64/x64, cross-compiles every case to eight targets from one Linux host and executes
the ARM64, ARMv7 and RISC-V binaries under QEMU.

## Building octc

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Any C++17 compiler works (GCC, Clang, MSVC). The C runtime in `runtime/` is amalgamated and
embedded into the compiler at build time (`cmake/embed_runtime.cmake`), so `octc` is a single
self-contained file. `scripts/build-octc-zig.sh <triple> <out>` cross-compiles `octc` itself.

Releases (`.github/workflows/release.yml`, on `v*` tags) publish monolithic `octc` binaries for
linux-x64, linux-arm64, linux-armv7, linux-riscv64, windows-x64, windows-arm64 and a macOS
universal binary, each verified by running the conformance suite on real hardware.

## Layout

```text
src/        lexer.cpp parser.cpp codegen.cpp main.cpp octc.hpp   (compiler)
runtime/    octrt.h builtins.def octrt_core.c octrt_ops.c octrt_lib.c octrt_str.c
tests/      cases/*.m  expected/*.out  run_tests.py
examples/   hello.m bench_loops.m
.github/    workflows/ci.yml  workflows/release.yml
```

## Roadmap

* Type inference that unboxes provably-scalar doubles into C `double`s (another large
  speed-up for loops).
* Optional heterogeneous offload of large elementwise/GEMM kernels through runtime-loaded
  Vulkan/OpenCL (SPIR-V), with the CPU path as the always-available fallback.
* N-D arrays, sparse matrices, `classdef` value classes.

## License

MIT — see [LICENSE](LICENSE). octc contains no GNU Octave source code; compiled programs
link only against the octc runtime and the platform C library.
