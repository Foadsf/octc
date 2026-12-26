#!/usr/bin/env python3
"""Check a macOS octc executable on any system, without a Mac.

    python3 scripts/check-macho.py <file> --arch arm64|x86_64 --payload payload.bin

Fails unless the file is a thin 64-bit executable for that processor, loads nothing but
libraries every Mac has, runs from macOS 11 on, carries the payload unchanged in
__DATA,__octc_tc, and has a signature whose page hashes match its contents (macOS stops a
program at the first page that does not).
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

CPUS = {"x86_64": 0x01000007, "arm64": 0x0100000C}
LIBRARIES = {"/usr/lib/libSystem.B.dylib", "/usr/lib/libc++.1.dylib"}
LC_SEGMENT_64, LC_CODE_SIGNATURE, LC_BUILD_VERSION, LC_VERSION_MIN_MACOSX = 0x19, 0x1D, 0x32, 0x24
LOAD_DYLIB = {0x0C, 0x20, 0x80000018, 0x8000001F, 0x80000023}


def check_signature(data: bytes, start: int) -> str:
    """Compare the page hashes of every code directory; return a short description."""
    magic, _length, count = struct.unpack_from(">3I", data, start)
    assert magic == 0xFADE0CC0, "no embedded signature"
    kinds = []
    for i in range(count):
        _slot, offset = struct.unpack_from(">2I", data, start + 12 + 8 * i)
        d = start + offset
        if struct.unpack_from(">I", data, d)[0] != 0xFADE0C02:
            continue
        _version, _flags, hashes, _ident, _special, pages, limit = struct.unpack_from(">7I", data, d + 8)
        size, kind, _platform, page_bits = struct.unpack_from("4B", data, d + 36)
        algorithm = {1: "sha1", 2: "sha256", 3: "sha256", 4: "sha384"}[kind]
        assert limit == start, f"signature covers {limit} bytes, the code has {start}"
        page = 1 << page_bits
        assert pages == (limit + page - 1) // page, "wrong number of page hashes"
        for n in range(pages):
            digest = hashlib.new(algorithm, data[n * page : min((n + 1) * page, limit)]).digest()[:size]
            at = d + hashes + n * size
            assert digest == data[at : at + size], f"{algorithm} hash of page {n} does not match"
        kinds.append(f"{pages} pages {algorithm}")
    assert kinds, "signature without a code directory"
    return ", ".join(kinds)


def check(data: bytes, arch: str, payload: bytes) -> str:
    magic, cpu, _sub, filetype, commands = struct.unpack_from("<5I", data)
    assert magic == 0xFEEDFACF, "not a thin 64-bit Mach-O file"
    assert cpu == CPUS[arch], f"not built for {arch}"
    assert filetype == 2, "not an executable"
    libraries, oldest, section, signature = [], None, None, None
    at = 32
    for _ in range(commands):
        cmd, size = struct.unpack_from("<2I", data, at)
        if cmd in LOAD_DYLIB:
            name = at + struct.unpack_from("<I", data, at + 8)[0]
            libraries.append(data[name : at + size].split(b"\0", 1)[0].decode())
        elif cmd in (LC_BUILD_VERSION, LC_VERSION_MIN_MACOSX):
            v = struct.unpack_from("<I", data, at + (12 if cmd == LC_BUILD_VERSION else 8))[0]
            oldest = (v >> 16, (v >> 8) & 255)
        elif cmd == LC_CODE_SIGNATURE:
            signature = struct.unpack_from("<I", data, at + 8)[0]
        elif cmd == LC_SEGMENT_64:
            for i in range(struct.unpack_from("<I", data, at + 64)[0]):
                s = at + 72 + 80 * i
                names = [data[s + k : s + k + 16].rstrip(b"\0") for k in (16, 0)]
                if names == [b"__DATA", b"__octc_tc"]:
                    length, offset = struct.unpack_from("<QI", data, s + 40)
                    section = data[offset : offset + length]
        at += size
    assert libraries and set(libraries) <= LIBRARIES, f"loads {libraries}"
    assert oldest is not None and oldest <= (11, 0), f"needs macOS {oldest}"
    assert section is not None, "no __DATA,__octc_tc section"
    assert section == payload, f"payload differs ({len(section)} bytes, expected {len(payload)})"
    assert signature is not None, "not signed"
    return (f"{arch}, macOS {oldest[0]}.{oldest[1]}, loads {' '.join(libraries)}, "
            f"payload {len(section)} bytes, signed ({check_signature(data, signature)})")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("file", type=Path)
    ap.add_argument("--arch", choices=sorted(CPUS), required=True)
    ap.add_argument("--payload", type=Path, required=True)
    args = ap.parse_args()
    try:
        print(f"{args.file}: {check(args.file.read_bytes(), args.arch, args.payload.read_bytes())}")
    except (AssertionError, struct.error) as e:
        print(f"{args.file}: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
