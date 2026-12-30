#!/usr/bin/env sh
# Cross-compile the octc compiler itself into a monolithic, static binary with Zig.
#
#   scripts/build-octc-zig.sh <zig-target> <output-path> [<payload>]
#   scripts/build-octc-zig.sh x86_64-linux-musl dist/octc
#   scripts/build-octc-zig.sh aarch64-windows-gnu dist/octc.exe
#   scripts/build-octc-zig.sh aarch64-macos.11.0 dist/octc payload.bin
#
# <payload> (macOS only): file written by bundle-toolchain.py --payload-out, embedded as the section
# __DATA,__octc_tc. The result still needs a signature, see .github/workflows/release.yml.
# Requires: zig, cmake (only for the runtime embedding step, run in script mode).
set -eu
TARGET="$1"
OUT="$2"
PAYLOAD="${3:-}"
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GEN="$ROOT/build-zig/gen"
mkdir -p "$GEN" "$(dirname "$OUT")"
cmake -DRT_DIR="$ROOT/runtime" -DOUT="$GEN/runtime_embed.inc" -P "$ROOT/cmake/embed_runtime.cmake"
cmake -DSTD_DIR="$ROOT/stdlib" -DOUT="$GEN/stdlib_embed.inc" -P "$ROOT/cmake/embed_stdlib.cmake"
cmake -DSTD_DIR="$ROOT/stdlib/scilab" -DOUT="$GEN/stdlib_sci_embed.inc" "-DPATTERN=*.sci" \
  -DTABLE_NAME=kOctcSciStdlib -DPREFIX=kSci_ -P "$ROOT/cmake/embed_stdlib.cmake"
EXTRA=""
case "$TARGET" in
  *linux*) EXTRA="-static -pie -fPIE" ;;
  *windows*) EXTRA="-D_CRT_SECURE_NO_WARNINGS" ;;
  *macos*) EXTRA="-Wl,-headerpad_max_install_names" ;;  # room in the header for the signature
esac
if [ -n "$PAYLOAD" ]; then
  case "$TARGET" in *macos*) ;; *) echo "a payload section needs a macOS target" >&2; exit 1 ;; esac
  # Zig's linker has no -sectcreate, so the assembler makes the section.
  cp "$PAYLOAD" "$GEN/payload.bin"
  printf '.section __DATA,__octc_tc\n.globl _octc_tc_payload\n.no_dead_strip _octc_tc_payload\n.p2align 4\n_octc_tc_payload:\n.incbin "%s"\n' \
    "$GEN/payload.bin" > "$GEN/payload.s"
  set -- "$GEN/payload.s"
else
  set --
fi
# shellcheck disable=SC2086
zig c++ -target "$TARGET" -mcpu=baseline -std=c++17 -O2 -s -fstack-protector-strong $EXTRA \
  -I "$GEN" -I "$ROOT/src" \
  "$ROOT/src/main.cpp" "$ROOT/src/lexer.cpp" "$ROOT/src/parser.cpp" "$ROOT/src/scilab.cpp" "$ROOT/src/codegen.cpp" "$ROOT/src/toolchain_bundle.cpp" "$ROOT/src/pe_resources.cpp" "$@" \
  -o "$OUT"
echo "built $OUT for $TARGET"
