# octc — an ahead-of-time compiler for GNU Octave and Scilab

`octc` compiles GNU Octave (`.m`) and Scilab (`.sce`, `.sci`) programs into **native, monolithic executables** — real machine
code, no Octave or Scilab installation, no interpreter or engine bundled inside, no unpacking at run time.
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
octc build prog.sce               # the same for a Scilab script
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
| `--mode <n>` | Scilab: initial display mode of the script, as `mode(n)` (default `-1`: silent; `0` shows the results of statements without `;`) |
| `--cpu native` | tune for the build machine (default: portable baseline ISA) |
| `--dynamic` | link the C runtime dynamically (default: static, monolithic) |
| `-g`, `--no-strip`, `--line` | debug info, keep symbols, `#line` mapping back to `.m` |
| `--gui` / `--no-gui` | force the graphics runtime in or out (default: included when the program calls a graphics function) |
| `--windowed` | Windows: build a GUI-subsystem executable (no console window; output still reaches a parent console) |
| `--icon <file.ico>` | Windows: icon of the program and of its windows |
| `--manifest <file>` | Windows: application manifest to embed instead of the default one (UTF-8 code page, long paths, runs as the invoker) |
| `--version-info <K=V>` | Windows: version resource entry, e.g. `ProductName=My App`, `FileVersion=1.2.3` (repeatable) |
| `--add-file <file[=name]>` | compile a data file in: the program reads it by that name when there is no such file on disk (repeatable) |
| `--keep`, `-X <flag>`, `-v`, `-q` | keep generated C, extra C flag, verbose, quiet |
| `--no-harden` | leave out the protections against memory errors: stack protector, random load address on Linux, Control Flow Guard with `cl` |
| `--no-cache`, `--single-tu` | recompile the runtime instead of reusing its cached object; build runtime and program as one translation unit (a few percent faster in call-heavy loops, much slower to build) |

The runtime is compiled once per compiler, target and flag set and cached as an object file (in the user cache folder, or `OCTC_CACHE_DIR`; `OCTC_CACHE_DIR=off` disables it), so later builds compile only the program's own code.

### Targets

`linux-x64`, `linux-arm64`, `linux-armv7`, `linux-x86`, `linux-riscv64`, `linux-ppc64le`,
`linux-s390x`, `linux-loongarch64` (all fully static, musl), `windows-x64`, `windows-arm64`,
`windows-x86`, `macos-arm64`, `macos-x64`, plus any other Zig target triple.

Executables are **hardware- and vendor-agnostic**: each architecture is compiled for its
baseline ISA (x86-64 v1 + SSE2, ARMv8-A + NEON, RV64GC …), no vendor libraries are linked,
and Linux builds are static, so a binary runs on any machine of that OS/architecture.

### Protections in the compiled programs

octc and the programs it builds are compiled with a stack protector, so an overflowing buffer on the stack ends the program instead of running foreign code, and they load at a random address on every system. Static Linux programs are position-independent for this (`static-pie`); where a system compiler cannot link such a program, octc falls back to a plain static one. With MSVC, Control Flow Guard is on as well. Together this costs about 1% in run time and makes a Linux program 70 to 110 KB larger. `--no-harden` leaves it out.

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
  stdout and stderr), `nthargout`, `onCleanup`.
* **Library:** ~650 builtins — construction and shape functions, elementwise math (with
  complex branch cuts), reductions, sorting and sets, linear algebra (`\`, `/`, `inv`,
  `det`, `lu`, `qr`, `chol`, `eig`, `svd`, `expm`, `pinv`, `norm`, `cond`, …), `fft/ifft`,
  `fft2`/`fftn`, `ode45`/`ode23`/`ode15s`/`lsode`, `fzero`, `fminsearch`, `integral`,
  `interp1`/`interp2`/`griddata`, `delaunay`/`tsearch`, `polyfit`, statistics (`mean`,
  `median`, `mode`, `var`, `std`, `cov`, `iqr`, `quantile`, `skewness`, `kurtosis`, `meansq`,
  `bounds`, `center`, `zscore`, `detrend`), strings and regular expressions (also `strjust`,
  `untabify`, `do_string_escapes`/`undo_string_escapes`, `dec2base`), cells/structs,
  `containers.Map`, `typeinfo`, `sprintf/printf/fprintf` with Octave's recycling rules,
  `s = disp (x)`, file I/O (`fopen`/`fread`/`fwrite`/`textscan`/`fscanf`, `save`/`load` incl. MAT v6/v7),
  `dlmread`/`csvread`, `jsonencode`/`jsondecode`, archives without external programs
  (`unzip`, `zip`, `gzip`, `tar`, …), `imread`/`imwrite` (PNG, JPEG, BMP), preferences
  (`getpref`/`setpref`), file system (`fullfile`, `fileparts`, `dir`, `mkdir`, `delete`,
  `tempname`, …), time functions.
* **Random numbers** reproduce Octave's streams bit for bit: `rand`/`randn`/`rande`/`randi`/
  `randperm` with `"state"`/`"twister"` (Mersenne Twister, ziggurat) and the legacy
  `"seed"` generators, so seeded programs print the same numbers as Octave.
* **Search path:** `addpath(fullfile(fileparts(mfilename('fullpath')), 'lib'))`, `genpath`
  and similar calls with arguments known at compile time are resolved by octc, so programs
  that set up their own path compile unchanged. A relative folder is looked up next to the
  calling file, then in the current directory; `pwd` is the directory octc runs in.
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
* classdef limits: no object arrays, events, enumerations or `matlab.mixin.*` (beyond handle); access attributes are parsed but not enforced; `subsref`/`subsasgn` overloads are used for `obj(...)`, `obj{...}` and unknown names, not for declared properties; destructors are not run automatically.
* `eval`/`evalin`/`assignin` of strings only known at run time, `str2func` of anonymous
  function text at run time — there is no interpreter inside the executable.
* An error caught by `try` loses the temporary values of the failed statement, some hundred bytes for small ones, until the program ends. `chol(A)` in a loop is safe, `chol(A + d*eye(n))` leaks the sum each time it fails.
* `getframe`, `uitree`, timers; `print` writes PNG only.
* `int64` values beyond 2^53 lose precision; eigen/singular vector signs may differ from
  LAPACK; FFT results agree with FFTW to rounding (≈1e-16 relative), not bit for bit.

## Scilab

A `.sce` or `.sci` file is compiled by a Scilab front end that shares the syntax tree, code generator and runtime with Octave, and gets Scilab's own semantics where the two languages differ. The reference is Scilab 2026.1.

```sh
octc build model.sce                 # native executable
octc run model.sce --mode 0          # results of statements without `;` are shown, as at the prompt
octc build app.sce --target all      # every platform at once
```

* **Language:** string matrices, polynomials and rationals, `list`/`tlist`/`mlist` with `%type_op` overloading, structs, cells, hypermatrices, sparse matrices, wrapping integers, `$`, implicit ranges, `#(x) -> (…)` lambdas, `arguments` blocks, named arguments, `varargin`/`varargout`, `resume`, `global`, `select`/`case`, `try`/`catch`, nested functions. A function sees the variables of its callers, as in Scilab.
* **Text as code:** `deff`, `execstr`, `exec`, `getd`, `genlib` and `integrate("…")` are compiled in when their text or file name is a literal.
* **Library:** about 500 functions: strings and regular expressions, formatted and binary files, CSV, dates, linear algebra, polynomials, `ode`, `fsolve`, `optim`, `lsqrsolve`, `leastsq`, `qpsolve`, `karmarkar`, `intg`, splines and interpolation, statistics and distributions, `grand`, FFT and filter design, linear systems (`syslin`, `csim`, `bode`, `nyquist`, `evans`, `ppol`, `lqr`, …) and the `assert_*` functions.
* **Display:** `disp`, `mprintf` and the echo of results follow Scilab's formats, including polynomials, wide matrices and nested containers.
* **Graphics and GUIs:** graphic handles with Scilab's property names (`gcf().color_map`, `a.data_bounds`, `e.children(1).thickness = 3`), `plot`, `plot2d`, `plot3d`, `param3d`, `surf`, `contour`, `grayplot`, `histplot`, `xstring`, `xrect`, …; `uicontrol` (push buttons, check boxes, radio groups, edit fields, texts, list boxes, pop-up menus, sliders, spinners, tables, frames), `uimenu`, the `border`, `grid` and `gridbag` layouts, borders, tags with `findobj`/`get`/`set`, and dialogs (`messagebox`, `x_dialog`, `x_mdialog`, `x_choose`, `uigetfile`, …). Callbacks given as text are compiled too; they share the variables of the script, honour `callback_type`, and can stop a running loop.

The programs of [ScilabGUItuts](https://github.com/Foadsf/ScilabGUItuts) are the end-to-end test of the graphics layer: they compile and run unchanged except those that need Tcl/Tk (`Ex022`, `Ex023`), an image toolbox (`Ex018`) or Scicos (`Ex042`), and `Ex017` and `Ex027`, which Scilab 2026 rejects as well.

**Not supported in Scilab programs**

* There is no interpreter in the executable. Text built at run time and passed to `execstr`, `evstr` or a callback may contain assignments, expressions and function calls, but no control structures; `deff` and `exec` need literal arguments.
* Xcos and Scicos, Tcl/Tk (`TCL_*`), toolboxes (ATOMS), Java/C gateways (`link`, `call`, `jimport`), `.sod` files (`save`/`load`), images and `Matplot`, sound.
* Controls of the styles `image`, `tab`, `layer` and `browser`. LaTeX is reduced to symbols, sub- and superscripts and simple fractions; HTML texts are shown without markup. Windows have no Scilab menu or tool bar.
* `mode(1)` and `mode(3)` show results but not the source lines; redefining a function gives no warning.
* The last displayed digit may differ where two algorithms round differently. `rand` and the `def`, `unf`, `uin` and `lgi` generators of `grand` reproduce Scilab's sequences; its other distributions draw from a different stream.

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
* **Mouse tools:** the figure toolbar (`ToolBar`, `MenuBar` as in Octave) has pan, rotate, zoom in and out,
  reset view, axes and grid; `zoom`, `pan` and `rotate3d` switch the same tools. Double-click resets, the
  wheel zooms, and with a zoom tool the right button does the opposite.
* **Dialogs:** `msgbox`, `errordlg`, `warndlg`, `helpdlg`, `questdlg`, `inputdlg`, `listdlg`;
  `uigetfile`/`uiputfile`/`uigetdir` use the native file dialog (Windows common dialog,
  `NSOpenPanel` on macOS, zenity or kdialog on Linux) and fall back to a built-in one;
  `uigetfile` takes several filters and `"MultiSelect", "on"`.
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
octc build app.m --windowed --icon app.ico --version-info "ProductName=My App" --add-file defaults.csv -o App.exe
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

Matrix products and solves run on a built-in, single-threaded packed kernel (`runtime/octrt_gemm.c`) with variants for AVX-512, AVX2 + FMA, NEON and plain C. An x86-64 program chooses its variant at start-up, so the same executable also runs on older CPUs. Times for n = 1024 in double precision on an i7-11850H (AVX-512), against GNU Octave 11.3 with OpenBLAS limited to one thread:

| | `A*B` | `A\b` | `A\B` | `inv(A)` |
|---|---|---|---|---|
| octc before this kernel | 823 ms | 282 ms | 1344 ms | 970 ms |
| octc | 75 ms | 76 ms | 249 ms | 253 ms |
| Octave, one thread | 67 ms | 67 ms | 208 ms | 129 ms |

By default Octave uses all cores and is faster still for large matrices. The kernel accumulates with fused multiply-add as OpenBLAS does, so on a CPU with AVX-512 most products, and `A\B`, `det` and `lu` up to n = 31, equal Octave's to the last bit. For larger matrices, and on other CPUs, the last digits can differ.

`svd` follows LAPACK's `gesvd`, Octave's default driver, on the same kernel (`runtime/octrt_svd.c`), so `U` and `V` come out with Octave's signs. For a 512x512 matrix, again against Octave on one thread:

| | `svd(A)` | `[U, S, V] = svd(A)` | `pinv(A)` |
|---|---|---|---|
| octc before | 3400 ms | 3746 ms | 4392 ms |
| octc | 56 ms | 206 ms | 212 ms |
| Octave, one thread | 57 ms | 1118 ms | 1131 ms |

Arrays that grow in a loop are extended in place instead of being copied at each step. Times for 40,000 steps, against GNU Octave 11.3:

| | octc | Octave |
|---|---|---|
| `v(end+1) = x` | 9 ms | 489 ms |
| `M(:,end+1) = c` | 33 ms | 3555 ms |
| `v = [v x]` | 3 ms | 1323 ms |
| `c{end+1} = x` | 16 ms | 719 ms |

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

`tests/scilab/cases/*.sce` and `tests/scilab/expected` do the same for Scilab, with the output of **Scilab 2026.1**. `--lang octave` or `--lang scilab` limits a run to one language, and expectations are refreshed with `--regen --lang scilab --scilab scilab-cli`.

`tests/gui/*` exercise the graphics runtime; `gui_smoke.m` passes unchanged in GNU Octave
11.3 (Qt toolkit) and in octc, headless and on a real display. `tests/windows/run.py` checks the
Windows program file itself: subsystem, relocations, manifest, icon and compiled-in files.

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
and `macos-x64`. The Linux and Windows files are verified under an empty `PATH` on real hardware (or QEMU) before publishing. The macOS files are cross-built and signed on Linux; `mac-check.yml` runs them on real Macs, and a release does not wait for it.

## Layout

```text
src/        lexer.cpp parser.cpp scilab.cpp codegen.cpp main.cpp pe_resources.cpp octc.hpp   (compiler)
runtime/    octrt.h builtins.def octrt_core.c octrt_ops.c octrt_lib.c octrt_str.c octrt_sys.c
            octrt_gemm.c gemm_kernel.inc (matrix multiplication)  octrt_svd.c (svd)
            octrt_num.c (sparse, interpolation, geometry, ODEs)  octrt_io.c io_*.c (files,
            archives, images, JSON)  octrt_lang.c (classdef, packages)  octrt_gui.c
            octrt_sci.c sci_*.c (Scilab values, display, library)
runtime/gui graphics: object system, renderer, fonts, PNG, Win32/X11/Cocoa backends, gui_scilab.c
stdlib/     library functions written in Octave; stdlib/scilab: the same in Scilab
tests/      cases/*.m  expected/*.out  scilab/  run_tests.py  gui/  windows/
examples/   hello.m bench_loops.m
.github/    workflows/ci.yml  workflows/release.yml  workflows/mac-check.yml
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

MIT — see [LICENSE](LICENSE). octc contains no GNU Octave or Scilab source code; compiled programs
link only against the octc runtime and the platform C library. GUI programs embed a subset
of the DejaVu Sans font ([license](runtime/gui/LICENSE-DejaVu.txt)).
