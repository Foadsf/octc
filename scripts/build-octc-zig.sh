#!/usr/bin/env sh
# Cross-compile the octc compiler itself into a monolithic, static binary with Zig.
#
#   scripts/build-octc-zig.sh <zig-target> <output-path>
#   scripts/build-octc-zig.sh x86_64-linux-musl dist/octc
#   scripts/build-octc-zig.sh aarch64-windows-gnu dist/octc.exe
#
# Requires: zig, cmake (only for the runtime embedding step, run in script mode).
set -eu
TARGET="$1"
OUT="$2"
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GEN="$ROOT/build-zig/gen"
mkdir -p "$GEN" "$(dirname "$OUT")"
cmake -DRT_DIR="$ROOT/runtime" -DOUT="$GEN/runtime_embed.inc" -P "$ROOT/cmake/embed_runtime.cmake"
cmake -DSTD_DIR="$ROOT/stdlib" -DOUT="$GEN/stdlib_embed.inc" -P "$ROOT/cmake/embed_stdlib.cmake"
cmake -DSTD_DIR="$ROOT/stdlib/scilab" -DOUT="$GEN/stdlib_sci_embed.inc" "-DPATTERN=*.sci" \
  -DTABLE_NAME=kOctcSciStdlib -DPREFIX=kSci_ -P "$ROOT/cmake/embed_stdlib.cmake"
EXTRA=""
case "$TARGET" in
  *linux*) EXTRA="-static" ;;
  *windows*) EXTRA="-D_CRT_SECURE_NO_WARNINGS" ;;
esac
# shellcheck disable=SC2086
zig c++ -target "$TARGET" -mcpu=baseline -std=c++17 -O2 -s $EXTRA \
  -I "$GEN" -I "$ROOT/src" \
  "$ROOT/src/main.cpp" "$ROOT/src/lexer.cpp" "$ROOT/src/parser.cpp" "$ROOT/src/scilab.cpp" "$ROOT/src/codegen.cpp" "$ROOT/src/toolchain_bundle.cpp" \
  -o "$OUT"
echo "built $OUT for $TARGET"
