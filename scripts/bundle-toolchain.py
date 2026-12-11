#!/usr/bin/env python3
"""Pack a pruned C11-only Zig toolchain into an octc executable (or standalone payload file).

Produces a single bare monolithic octc binary that runs `octc build` with zero
external C compilers installed.

Modes:
  1. Payload file only (for macOS -Wl,-sectcreate,__DATA,__octc_tc,<payload>):
       python3 scripts/bundle-toolchain.py --zig-dir <dir> --payload-out payload.bin
  2. Append payload + 40-byte footer to an ELF or PE octc executable:
       python3 scripts/bundle-toolchain.py --zig-dir <dir> --octc build/octc --out dist/octc-linux-x64

Pruning keeps everything `zig cc` needs for C11 compilation & cross-compilation
(zig binary, lib/include, lib/libc, lib/compiler_rt, lib/c, lib/compiler) while
dropping C++ libraries, Zig stdlib, sanitizers, and docs that octc never uses.
"""
import argparse
import hashlib
import os
import stat
import struct
import sys
import tarfile
import zipfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

MAGIC1 = b"OCTCTC01"
MAGIC2 = b"10CTCTCO"
CHUNK_RAW_SIZE = 4 * 1024 * 1024  # 4 MiB solid deflate blocks

# Top-level entries under zig's `lib/` dropped for C11 compilation & cross-compilation.
# Note: keep `libunwind` — zig cc builds it when linking Linux targets.
DEFAULT_DROP_TOP = {
    "libcxx",
    "libcxxabi",
    "libtsan",
    "tsan",
    "ubsan",
    "fuzzer",
    "docs",
    "init",
    "build-web",
}


def _keep_rel(rel: str, drop_top: set) -> bool:
    if rel in ("zig", "zig.exe"):
        return True
    if not rel.startswith("lib/"):
        return False
    parts = rel.split("/")
    if len(parts) < 2:
        return False
    return parts[1] not in drop_top


def _strip_top_dir(name: str) -> str:
    s = name.replace("\\", "/").lstrip("/")
    if s.startswith("./"):
        s = s[2:]
    idx = s.find("/")
    if idx < 0:
        return ""
    return s[idx + 1 :].rstrip("/")


def _iter_dir_entries(zig_dir: Path, drop_top: set):
    """Yield (rel_posix_path, kind, data_bytes) sorted deterministically from an unpacked directory."""
    zig_dir = zig_dir.resolve()
    entries = []
    for name in ("zig", "zig.exe"):
        p = zig_dir / name
        if p.is_file():
            entries.append((name, 2, p))
            break
    else:
        raise FileNotFoundError(f"no zig or zig.exe found in {zig_dir}")

    lib_dir = zig_dir / "lib"
    if not lib_dir.is_dir():
        raise FileNotFoundError(f"no lib/ directory found in {zig_dir}")

    for root, dirs, files in os.walk(lib_dir, followlinks=False):
        rel_root = Path(root).relative_to(zig_dir)
        if rel_root == Path("lib"):
            dirs[:] = sorted(d for d in dirs if d not in drop_top)
        else:
            dirs.sort()
        files.sort()
        for f in files:
            full = Path(root) / f
            rel = full.relative_to(zig_dir).as_posix()
            st = os.lstat(full)
            if stat.S_ISLNK(st.st_mode):
                entries.append((rel, 3, full))
            elif stat.S_ISREG(st.st_mode):
                is_exec = bool(st.st_mode & 0o111)
                entries.append((rel, 2 if is_exec else 1, full))
        for d in list(dirs):
            full = Path(root) / d
            if full.is_symlink():
                rel = full.relative_to(zig_dir).as_posix()
                entries.append((rel, 3, full))
                dirs.remove(d)

    for rel, kind, path in entries:
        if kind == 3:
            yield rel, 3, os.readlink(path).encode("utf-8")
        else:
            yield rel, kind, path.read_bytes()


def _iter_archive_entries(archive_path: Path, drop_top: set):
    """Stream (rel_posix_path, kind, data_bytes) directly from a Zig .zip or .tar.* archive."""
    name = archive_path.name.lower()
    saw_zig = False
    if name.endswith(".zip"):
        with zipfile.ZipFile(archive_path, "r") as zf:
            infos = []
            for info in zf.infolist():
                if info.is_dir():
                    continue
                rel = _strip_top_dir(info.filename)
                if not rel or not _keep_rel(rel, drop_top):
                    continue
                infos.append((rel, info))
            infos.sort(key=lambda x: x[0])
            for rel, info in infos:
                mode = (info.external_attr >> 16) & 0xFFFF
                if rel in ("zig", "zig.exe"):
                    saw_zig = True
                    kind = 2
                elif stat.S_ISLNK(mode):
                    kind = 3
                else:
                    kind = 2 if (mode & 0o111) else 1
                yield rel, kind, zf.read(info)
    else:
        # Stream .tar.xz / .tar.gz in a single sequential pass (no backward seeks).
        with tarfile.open(archive_path, "r:*") as tf:
            for member in tf:
                if member.isdir():
                    continue
                rel = _strip_top_dir(member.name)
                if not rel or not _keep_rel(rel, drop_top):
                    continue
                if member.issym():
                    yield rel, 3, member.linkname.encode("utf-8")
                elif member.isfile():
                    if rel in ("zig", "zig.exe"):
                        saw_zig = True
                        kind = 2
                    else:
                        kind = 2 if (member.mode & 0o111) else 1
                    fh = tf.extractfile(member)
                    if fh is None:
                        continue
                    yield rel, kind, fh.read()
    if not saw_zig:
        raise FileNotFoundError(f"no zig or zig.exe found inside {archive_path}")


def _compress_chunk(take: bytes, level: int) -> bytes:
    crc = zlib.crc32(take) & 0xFFFFFFFF
    co = zlib.compressobj(level, zlib.DEFLATED, -15)
    comp = co.compress(take) + co.flush()
    if len(comp) >= len(take):
        comp = take
    return struct.pack("<III", len(comp), len(take), crc) + comp


def build_payload(entry_iter, level: int = 6) -> tuple[bytes, int, int, int]:
    raw_chunks = []
    buf = bytearray()
    raw_total = 0
    nfiles = 0

    def flush_chunk(force=False):
        nonlocal buf
        while len(buf) >= CHUNK_RAW_SIZE or (force and len(buf) > 0):
            raw_chunks.append(bytes(buf[:CHUNK_RAW_SIZE]))
            del buf[:CHUNK_RAW_SIZE]

    for rel, kind, data in entry_iter:
        rel_b = rel.encode("utf-8")
        buf += struct.pack("<BH", kind, len(rel_b)) + rel_b + struct.pack("<Q", len(data)) + data
        raw_total += len(data)
        nfiles += 1
        flush_chunk()

    # EOF sentinel
    buf += b"\x00"
    flush_chunk(force=True)

    workers = max(1, min(os.cpu_count() or 4, 8))
    with ThreadPoolExecutor(max_workers=workers) as ex:
        chunks = list(ex.map(lambda c: _compress_chunk(c, level), raw_chunks))

    sha = hashlib.sha256()
    for ch in chunks:
        sha.update(ch)
    payload_hash = struct.unpack("<Q", sha.digest()[:8])[0]

    header = MAGIC1 + struct.pack("<QI", payload_hash, len(chunks))
    payload = b"".join([header] + chunks)
    return payload, payload_hash, nfiles, raw_total


def main():
    ap = argparse.ArgumentParser()
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--zig-dir", help="Unpacked Zig toolchain directory")
    src.add_argument("--zig-archive", help="Zig .zip or .tar.xz archive (streamed directly, no unpack)")
    ap.add_argument("--octc", help="Input bare octc executable (ELF or PE)")
    ap.add_argument("--out", help="Output standalone monolithic octc executable")
    ap.add_argument("--payload-out", help="Write raw payload only (for macOS -sectcreate)")
    ap.add_argument("--drop-std", action="store_true", help="Also drop lib/std")
    ap.add_argument("--level", type=int, default=6, help="Deflate compression level 1-9 (default 6)")
    args = ap.parse_args()

    drop = set(DEFAULT_DROP_TOP)
    if args.drop_std:
        drop.add("std")

    if args.zig_archive:
        it = _iter_archive_entries(Path(args.zig_archive), drop)
    else:
        it = _iter_dir_entries(Path(args.zig_dir), drop)

    payload, phash, nfiles, raw_total = build_payload(it, level=args.level)
    print(
        f"packed {nfiles} entries: {raw_total / (1024*1024):.1f} MiB raw -> "
        f"{len(payload) / (1024*1024):.1f} MiB compressed (hash={phash:016x})"
    )

    if args.payload_out:
        Path(args.payload_out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.payload_out).write_bytes(payload)
        print(f"wrote payload: {args.payload_out}")

    if args.octc and args.out:
        base = Path(args.octc).read_bytes()
        off = len(base)
        footer = MAGIC1 + struct.pack("<QQQ", off, len(payload), phash) + MAGIC2
        out_p = Path(args.out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        with open(out_p, "wb") as f:
            f.write(base)
            f.write(payload)
            f.write(footer)
        if os.name != "nt":
            os.chmod(out_p, 0o755)
        print(f"wrote standalone executable: {out_p} ({out_p.stat().st_size / (1024*1024):.1f} MiB)")


if __name__ == "__main__":
    main()
