#!/usr/bin/env python3
"""Checks what octc puts around a program: Windows subsystem, relocation table, manifest, icon, version
information, and files compiled in with --add-file.

  python tests/windows/run.py --octc build/octc [--cc zig]

On Windows the program also runs. Elsewhere it is cross-compiled for Windows and only inspected, and a
native build of the same source is run instead.
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
MANIFEST, VERSION, GROUP_ICON, ICON = 24, 16, 14, 3
EXPECTED = """exist 2
text  compiled in
fgetl compiled in
other 0 -1
name  [206 188 32 230 184 172 46 116 120 116]
read  inside
shell 0 [111 110 101 10 116 119 111 10]
type  0 inside
gone  0"""


def icon_file(path: Path) -> bytes:
    """A 16x16 icon holding one PNG picture; returns the picture."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + bytes([20, 60, 110, 255]) * 16 for _ in range(16))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    path.write_bytes(struct.pack("<HHH", 0, 1, 1) + struct.pack("<BBBBHHII", 16, 16, 0, 0, 1, 32, len(png), 22) + png)
    return png


class Pe:
    def __init__(self, path: Path):
        b = self.b = path.read_bytes()
        pe = struct.unpack_from("<I", b, 0x3C)[0]
        assert b[pe:pe + 4] == b"PE\0\0"
        self.machine, nsec = struct.unpack_from("<HH", b, pe + 4)
        opt_size, self.flags = struct.unpack_from("<HH", b, pe + 20)
        opt = pe + 24
        plus = struct.unpack_from("<H", b, opt)[0] == 0x20B
        self.subsystem, self.dll_flags = struct.unpack_from("<HH", b, opt + 68)
        dirs = opt + (112 if plus else 96)
        self.rsrc = struct.unpack_from("<I", b, dirs + 16)[0]
        self.reloc_size = struct.unpack_from("<I", b, dirs + 44)[0]
        self.sections = [struct.unpack_from("<IIII", b, opt + opt_size + 40 * k + 8) for k in range(nsec)]

    def offset(self, rva: int) -> int:
        for size, va, raw_size, raw in self.sections:
            if va <= rva < va + max(size, raw_size):
                return raw + rva - va
        raise AssertionError(f"no section holds {rva:#x}")

    def resources(self) -> dict:
        assert self.rsrc, "no resource directory"
        base, found = self.offset(self.rsrc), {}

        def walk(at, key):
            named, ids = struct.unpack_from("<HH", self.b, base + at + 12)
            for k in range(named + ids):
                name, to = struct.unpack_from("<II", self.b, base + at + 16 + 8 * k)
                if to >> 31:
                    walk(to & 0x7FFFFFFF, key + (name,))
                else:
                    rva, size = struct.unpack_from("<II", self.b, base + to)
                    o = self.offset(rva)
                    found[key + (name,)] = self.b[o:o + size]
        walk(0, ())
        return found


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--octc", required=True)
    ap.add_argument("--cc", default="")
    a = ap.parse_args()
    octc = str(Path(a.octc).resolve())
    cc = ["--cc", a.cc] if a.cc else []
    windows = os.name == "nt"

    def build(out, *extra):
        subprocess.run([octc, "build", str(HERE / "desktop.m"), "-q", "-o", str(out),
                        "--add-file", str(HERE / "greeting.txt"), *cc, *extra], check=True)

    def run(exe, env=None):
        p = subprocess.run([str(exe)], capture_output=True, env=env, timeout=120)
        got = p.stdout.decode("utf-8", "replace").replace("\r\n", "\n").rstrip("\n")
        assert p.returncode == 0 and got == EXPECTED, f"exit {p.returncode}\n{got}\n{p.stderr.decode('utf-8', 'replace')}"

    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        png = icon_file(tmp / "app.ico")
        (tmp / "own.manifest").write_text('<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"/>')
        target = [] if windows else ["--target", "windows-x64"]
        build(tmp / "plain.exe", *target)
        build(tmp / "app.exe", *target, "--windowed", "--icon", str(tmp / "app.ico"), "--version-info",
              "ProductName=Test program", "--version-info", "FileVersion=1.2.3", "--version-info", "ProductVersion=4.5")
        build(tmp / "own.exe", *target, "--manifest", str(tmp / "own.manifest"))
        plain, app, own = (Pe(tmp / n) for n in ("plain.exe", "app.exe", "own.exe"))
        assert (plain.subsystem, app.subsystem) == (3, 2), f"subsystems {plain.subsystem}, {app.subsystem}: --windowed"
        for p in (plain, app):
            # Windows starts no program without a relocation table in an AppContainer (error 623)
            assert not p.flags & 1 and p.reloc_size and p.dll_flags & 0x40, "relocations stripped"
        res = plain.resources()
        assert list(res) == [(MANIFEST, 1, 0x409)] and b">UTF-8</activeCodePage>" in res[MANIFEST, 1, 0x409]
        res = app.resources()
        assert res[ICON, 1, 0x409] == png and struct.unpack_from("<HHH", res[GROUP_ICON, 1, 0x409]) == (0, 1, 1)
        ver = res[VERSION, 1, 0x409]
        assert struct.unpack_from("<IIIIII", ver, 40) == (0xFEEF04BD, 0x10000, 0x10002, 0x30000, 0x40005, 0)
        assert "Test program".encode("utf-16-le") in ver
        assert own.resources()[MANIFEST, 1, 0x409] == (tmp / "own.manifest").read_bytes()
        print("ok   headers and resources")
        if windows:
            run(tmp / "plain.exe")
            run(tmp / "app.exe")
        else:
            build(tmp / "native")
            run(tmp / "native")
        print("ok   program")
        # a real file beside the program comes before the one compiled in
        (tmp / "greeting.txt").write_text("beside\n")
        exe = tmp / ("plain.exe" if windows else "native")
        out = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120).stdout
        assert "text  beside" in out, out
        print("ok   file beside the program")
        bad = subprocess.run([octc, "build", str(HERE / "desktop.m"), "-o", str(tmp / "x"), "--add-file", str(tmp / "none")],
                             capture_output=True, text=True)
        assert bad.returncode == 1 and "no file" in bad.stderr, bad.stderr
        print("ok   missing file is an error")
    print("PASS: windows")
    return 0


if __name__ == "__main__":
    sys.exit(main())
