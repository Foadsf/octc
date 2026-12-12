# octc — an ahead-of-time compiler for GNU Octave

`octc` compiles GNU Octave (`.m`) programs into **native, monolithic executables** — real machine
code, no Octave installation, no interpreter or engine bundled inside, no unpacking at run time.
One `octc` binary on any host can produce executables for Windows, Linux and macOS on x86-64,
ARM64, RISC-V and more.

```text
            ┌──────────── octc (single static C++17 binary, any OS/arch) ────────────┐
 prog.m ──▶ │ context-sensitive lexer → recursive-descent/Pratt parser → AST          │
 lib/*.m    │ name resolution (variables · subfunctions · path functions · builtins)  │
            │ C11 code generator  +  embedded C runtime (~26k lines, amalgamated)     │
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

Release binaries of `octc` are **standalone monolithic executables** that embed a pruned C11
backend, so `octc build` (including cross-compilation via `--target`) works out of the box with
no external C compiler installed. You can also override the backend with `--cc` (`clang`, `gcc`,
`cl`, `zig`, or `bundled`), or build `octc` from source without an embedded backend and drive any
installed C compiler (or `emit-c` and compile the generated C11 file elsewhere).

### Options

| Option | Meaning |
|---|---|
| `-o <file>` | output path |
| `-t, --target <t>` | cross-compile: a name from `octc targets`, any Zig triple, or `all` (repeatable) |
| `-O0 … -O3, -Os` | optimization of the generated code (default `-O2`) |
| `-I <dir>` | add a directory to the function search path (also `OCTC_PATH`) |
| `--cc <compiler>` | `bundled`, `zig`, `clang`, `gcc`, `cc`, `cl` or a path (also `OCTC_CC`) |
| `--cpu native` | tune for the build machine (default: portable baseline ISA) |
| `--dynamic` | link the C runtime dynamically (default: static, monolithic) |
| `-g`, `--no-strip`, `--line` | debug info, keep symbols, `#line` mapping back to `.m` |
| `--gui` / `--no-gui` | force the graphics runtime in or out (default: included when the program calls a graphics function) |
| `--windowed` | Windows: build a GUI-subsystem executable (no console window; output still reaches a parent console) |
| `--keep`, `-X <flag>`, `-v`, `-q` | keep generated C, extra C flag, verbose, quiet |
| `--no-cache`, `--single-tu` | recompile the runtime instead of reusing its cached object; build runtime and program as one translation unit (a few percent faster in call-heavy loops, much slower to build) |

The runtime is compiled once per compiler, target and flag set and cached as an object file (in the user cache folder, or `OCTC_CACHE_DIR`; `OCTC_CACHE_DIR=off` disables it), so later builds compile only the program's own code.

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
  cell arrays, structs and struct arrays, function handles and closures, ranges,
  N-dimensional arrays (indexing, growth, deletion, broadcasting, `cat`/`permute`/`squeeze`/
  `reshape`, dimension-aware reductions and `ans(:,:,k)` display), sparse matrices (`A\b`
  dispatches like Octave: diagonal, tridiagonal SPD, supernodal Cholesky with nested-dissection
  ordering for symmetric positive definite systems, otherwise threshold-pivoting LU).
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
  `func2str`, `eval`/`evalc` with literal strings (compiled ahead of time; `evalc` captures
  stdout and stderr), `onCleanup`.
* **Library:** ~650 builtins — construction and shape functions, elementwise math (with
  complex branch cuts), reductions, sorting and sets, linear algebra (`\`, `/`, `inv`,
  `det`, `lu`, `qr`, `chol`, `eig`, `svd`, `expm`, `pinv`, `norm`, `cond`, …), `fft/ifft`,
  `fft2`/`fftn`, `ode45`/`ode23`/`ode15s`/`lsode`, `fzero`, `fminsearch`, `integral`,
  `interp1`/`interp2`/`griddata`, `delaunay`/`tsearch`, `polyfit`, strings and regular
  expressions, cells/structs, `sprintf/printf/fprintf` with Octave's recycling rules, file
  I/O (`fopen`/`fread`/`fwrite`/`textscan`/`fscanf`, `save`/`load` incl. MAT v6/v7),
  `dlmread`/`csvread`, `jsonencode`/`jsondecode`, archives without external programs
  (`unzip`, `zip`, `gzip`, `tar`, …), `imread`/`imwrite` (PNG, JPEG, BMP), preferences
  (`getpref`/`setpref`), file system (`fullfile`, `fileparts`, `dir`, `mkdir`, `delete`,
  `tempname`, …), time functions.
* **Random numbers** reproduce Octave's streams bit for bit: `rand`/`randn`/`rande`/`randi`/
  `randperm` with `"state"`/`"twister"` (Mersenne Twister, ziggurat) and the legacy
  `"seed"` generators, so seeded programs print the same numbers as Octave.
* **Search path:** `addpath(fullfile(fileparts(mfilename('fullpath')), 'lib'))`, `genpath`
  and similar calls with arguments known at compile time are resolved by octc, so programs
  that set up their own path compile unchanged.
* **Output** is formatted exactly like Octave (`x = 5`, column scaling, `Columns 1 through
  8:`, cell/struct layouts, `format long`) and error messages/identifiers follow Octave, so
  `err.message` prints the same text.

### Language features

* Indexing the result of any expression (`f(x)(2)`, `x'(:)`, `end` inside such indexes).
* Nested functions sharing parent variables by reference, including handles to them.
* Packages (`+pkg`, nested packages, `import`).
* classdef subset: value and handle classes, properties, methods, static methods, constructors, `@Class` folders, inheritance (`obj@Super`, `m@Super`), get./set. accessors, operator overloading, Octave-style object display, and an embedded `inputParser`.
* Cs-list targets such as `[c{1:n}] = f(...)`.

### Not supported (by design or not yet)

* Octave Forge packages (`pkg load ...`): their functions are not built in.
* classdef limits: no object arrays, events, enumerations or `matlab.mixin.*` (beyond handle); access attributes are parsed but not enforced; `subsref`/`subsasgn` overloads; destructors are not run automatically.
* `eval`/`evalin`/`assignin` of strings only known at run time, `str2func` of anonymous
  function text at run time — there is no interpreter inside the executable.
* `getframe`, `uitree`, timers; `print` writes PNG only.
* `int64` values beyond 2^53 lose precision; eigen/singular vector signs may differ from
  LAPACK; FFT results agree with FFTW to rounding (≈1e-16 relative), not bit for bit.

## Graphics and GUIs

Programs that use Octave Handle Graphics compile to native GUI applications with no toolkit,
no Qt and no shared libraries: octc embeds its own implementation of the graphics object
system and draws everything itself.

* **Objects and properties:** `figure`, `axes`, `uicontrol` (push/toggle buttons, check
  boxes, radio buttons, sliders, edit fields, list boxes, pop-up menus, text, frames),
  `uipanel`, `uibuttongroup`, `uimenu`, `uitable` (editing, selection, cell callbacks),
  `line`, `patch`, `image`, `text`, `surface`, `light`, legends, colorbars; `set`/`get`
  with Octave's case-insensitive, abbreviable property names, units and defaults; `findobj`,
  `findall`, `allchild`, `ancestor`, `copyobj`, `guidata`, `setappdata`/`getappdata`.
* **Plotting:** `plot`, `semilogx/y`, `loglog`, `bar`, `barh`, `area`, `stairs`, `scatter`,
  `fill`, `patch`, `image`, `imagesc`, `imshow`, `subplot`, `hold`, `grid`, `box`, `axis`,
  `xlim/ylim`, ticks and tick labels, `xlabel/ylabel/title` with TeX (`\alpha`, `x^2`),
  `legend`, `colormap` (viridis, parula, jet, …); 3-D with `surf`, `mesh`, `plot3`,
  `scatter3`, `view`, `shading`, lighting; `contour`, `contourf`, `contour3`, `clabel`,
  `colorbar`.
* **Events:** `Callback` (function handle, `{@fcn, args…}` or a function name),
  `ButtonDownFcn`, `KeyPressFcn`, `WindowButton{Down,Motion,Up}Fcn`, `SizeChangedFcn`,
  `CloseRequestFcn`, `DeleteFcn`; `uiwait`/`uiresume`, `waitfor`, `drawnow`, `pause`. A
  program whose figures are still open when the script ends keeps serving them, as Octave does.
* **Dialogs:** `msgbox`, `errordlg`, `warndlg`, `helpdlg`, `questdlg`, `inputdlg`, `listdlg`;
  `uigetfile`/`uiputfile`/`uigetdir` use the native file dialog (Windows common dialog,
  `NSOpenPanel` on macOS, zenity or kdialog on Linux) and fall back to a built-in one.
* **Export:** `print -dpng` / `saveas` render the figure, widgets included, to PNG, sized
  from `PaperPosition` and the screen's `ScreenPixelsPerInch` as in Octave.

The renderer is a software rasterizer (anti-aliased polygons, strokes, dashes, markers) with
its own TrueType engine; it uses the system fonts and falls back to an embedded DejaVu Sans
subset. It reaches the screen through a thin backend per platform: Win32 (`user32`/`gdi32`),
X11 spoken directly over its socket (no libX11, so static Linux binaries open windows), and
Cocoa loaded at run time through the Objective-C runtime (no frameworks linked). Setting
`OCTC_GUI=headless` runs the same program without a display, which is how GUI code is tested;
`OCTC_GUI_AUTOCLOSE=<seconds>` closes all figures after a delay.

```sh
octc build app.m --windowed -o App.exe        # Windows GUI application
octc build app.m --target linux-x64           # static ELF that opens X11 windows
OCTC_GUI=headless ./app                       # run the same GUI program without a display
```

The [octave-gui-template](https://github.com/Foadsf/octave-gui-template) repository is a
plain-Octave GUI application that octc compiles unchanged, and serves as an end-to-end test.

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

`tests/gui/*.m` exercise the graphics runtime; `gui_smoke.m` passes unchanged in GNU Octave
11.3 (Qt toolkit) and in octc, headless and on a real display.

Verified locally: all cases pass with clang (Windows), MSVC `cl` (Windows), MinGW-w64 gcc
(Windows) and gcc (Linux, static); the GUI tests pass on Win32 and on X11 (Xvfb, local socket
and TCP displays). CI repeats this on Linux x64/ARM64, Windows x64/ARM64 and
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

Releases (`.github/workflows/release.yml`, on `v*` tags) publish bare, zero-dependency
monolithic `octc` executables (no archive wrappers, embedded C11 backend) for `linux-x64`,
`linux-arm64`, `linux-armv7`, `linux-riscv64`, `windows-x64`, `windows-arm64`, `macos-arm64`,
and `macos-x64`, each verified under an empty `PATH` on real hardware (or QEMU).

## Layout

```text
src/        lexer.cpp parser.cpp codegen.cpp main.cpp octc.hpp   (compiler)
runtime/    octrt.h builtins.def octrt_core.c octrt_ops.c octrt_lib.c octrt_str.c octrt_sys.c
            octrt_num.c (sparse, interpolation, geometry, ODEs)  octrt_io.c io_*.c (files,
            archives, images, JSON)  octrt_lang.c (classdef, packages)  octrt_gui.c
runtime/gui graphics: object system, renderer, fonts, PNG, Win32/X11/Cocoa backends
tests/      cases/*.m  expected/*.out  run_tests.py  gui/*.m
examples/   hello.m bench_loops.m
.github/    workflows/ci.yml  workflows/release.yml
```

## Roadmap

* Type inference that unboxes provably-scalar doubles into C `double`s (another large
  speed-up for loops).
* Optional heterogeneous offload of large elementwise/GEMM kernels through runtime-loaded
  Vulkan/OpenCL (SPIR-V), with the CPU path as the always-available fallback.
* classdef object arrays and events.
* Selected Octave Forge functions behind an explicit opt-in.

## Related projects & prior art

Several other projects compile, JIT, or transpile MATLAB/Octave code. They target different trade-offs in licensing, runtime dependencies, platforms, and language scope:

| Project | License | Architecture | Standalone native binaries? | Platforms | Scope & key differences vs. `octc` |
|---|---|---|---|---|---|
| **`octc` (this repo)** | MIT | C++17 → C11 + amalgamated runtime + embedded Zig C11 backend | Yes — single-file zero-dep cross-compiler (`--target`) | Linux (x64/arm64/armv7/riscv64), Windows (x64/arm64), macOS (arm64/x64) | GNU Octave-first; `.mat`, `.xlsx`/tables, native Win32/X11/Cocoa Handle Graphics GUI; runtime values are currently boxed (`OV*`). |
| [CyberdyneCorp/matlab_llvm](https://github.com/CyberdyneCorp/matlab_llvm) | No `LICENSE` file (all rights reserved) | C++20 + MLIR / LLVM 22; emits LLVM, C/C++, Python, TS, SystemVerilog, CUDA/Metal/OpenCL; REPL/DAP/LSP | Requires LLVM 22 + Clang build (no prebuilt compiler releases) | macOS, Linux | MATLAB subset; ahead on MLIR/LLVM optimization, BLAS/LAPACK dispatch, toolbox breadth, and HDL/GPU emitters; explicitly excludes interactive GUI APIs, `.mat` files, Windows, and Octave syntax. |
| [runmat-org/runmat](https://github.com/runmat-org/runmat) | BSL 1.1 (source-available, non-FLOSS) | Rust + Cranelift JIT + wgpu | Yes (`runmat compile`) | Windows, Linux, macOS | MATLAB-syntax DSL & runtime focused on typed math, geometry/STEP, FEA, and circuits; not OSI-licensed FLOSS. |
| [CampusLivre/MatLivre](https://github.com/CampusLivre/MatLivre) | MIT | Clean-room Rust live-script editor & runtime | No — desktop IDE/runtime (`.mlx`/`.m`), not an AOT cross-compiler | Windows, macOS | Fast interactive live-script environment for MATLAB code rather than standalone binary deployment. |
| [shsajjadi/OctaveCoder](https://github.com/shsajjadi/OctaveCoder) | GPLv3 | Octave → C++ `.oct` loadable modules | No — links against full `liboctinterp`/`liboctave` | Via GNU Octave | Accelerates functions inside an existing Octave installation (~3–4×) rather than producing runtime-free executables. |
| GNU Octave LLVM JIT | GPLv3 | In-tree LLVM JIT (GSoC 2012–2013) | No | — | Permanently removed in GNU Octave 7 (2021) due to LLVM API maintenance burden. |
| [Sable/mclab-core](https://github.com/Sable/mclab-core) (`Mc2For`) / [specs-feup/matisse](https://github.com/specs-feup/matisse) | Apache-2.0 | Academic Java frameworks: MATLAB → Fortran 95 / C & OpenCL (LARA) | Via Fortran / C | — | Research compilers for static/embedded MATLAB subsets (`mclab-core` dormant since 2019). |
| [victorlei/smop](https://github.com/victorlei/smop) / [jonathf/matlab2cpp](https://github.com/jonathf/matlab2cpp) | MIT / BSD-3 | Source transpilers to Python / C++ (Armadillo) | No / manual type annotations | — | Migration helpers rather than drop-in AOT compilers. |
| [JuliaLang/JuliaC.jl](https://github.com/JuliaLang/JuliaC.jl) | MIT | Julia 1.12+ (`PackageCompiler.jl` + `--trim` LLVM) | Directory bundle (`bin/` + `libjulia`/stdlibs via rpath); requires Julia 1.12+ & external C compiler | Linux, macOS, Windows | Compiles **Julia**, not `.m`/Octave/MATLAB; closest modern scientific-language analog for shipping trimmed native apps/shared libs when rewriting in Julia is an option. |

## License

MIT — see [LICENSE](LICENSE). octc contains no GNU Octave source code; compiled programs
link only against the octc runtime and the platform C library. GUI programs embed a subset
of the DejaVu Sans font ([license](runtime/gui/LICENSE-DejaVu.txt)).
