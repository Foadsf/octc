#!/usr/bin/env python3
"""octc conformance runner.

For every tests/cases/*.m program:
  1. compile it with octc (optionally for a --target),
  2. run the executable (unless cross-compiled),
  3. compare stdout with tests/expected/<name>.out, produced by real GNU Octave.

  python tests/run_tests.py --octc build/octc            run the suite
  python tests/run_tests.py --octc build/octc -k strings  only matching cases
  python tests/run_tests.py --regen --octave octave-cli    regenerate expected outputs from Octave
  python tests/run_tests.py --octc build/octc --target linux-arm64 --build-only
"""
import argparse
import difflib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
CASES = ROOT / "cases"
EXPECTED = ROOT / "expected"


def norm(text: str) -> str:
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    lines = [l.rstrip() for l in lines]
    while lines and lines[-1] == "":
        lines.pop()
    return "\n".join(lines) + "\n"


def regen(octave: str, cases):
    EXPECTED.mkdir(exist_ok=True)
    for c in cases:
        p = subprocess.run([octave, "-qf", "--no-window-system", c.name], cwd=CASES,
                           capture_output=True, text=True, timeout=300)
        (EXPECTED / (c.stem + ".out")).write_text(norm(p.stdout), encoding="utf-8", newline="\n")
        status = "ok" if p.returncode == 0 else f"exit {p.returncode}"
        print(f"regen {c.stem}: {status}")
        if p.stderr.strip():
            print("  stderr:", p.stderr.strip().splitlines()[-1])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--octc", default=os.environ.get("OCTC", "octc"))
    ap.add_argument("--octave", default="octave-cli")
    ap.add_argument("--regen", action="store_true")
    ap.add_argument("--target", default="")
    ap.add_argument("--build-only", action="store_true")
    ap.add_argument("--cc", default="")
    ap.add_argument("--runner", default="", help="emulator prefix for cross-compiled binaries, e.g. qemu-aarch64")
    ap.add_argument("--exe-suffix", default=None, help="executable suffix (default: .exe on Windows or windows targets)")
    ap.add_argument("-k", default="")
    ap.add_argument("-v", action="store_true")
    args = ap.parse_args()
    # Builds run with cwd set elsewhere, so a relative path like build/octc must be made absolute.
    for cand in (args.octc, args.octc + ".exe"):
        if os.sep in cand or "/" in cand:
            if Path(cand).is_file():
                args.octc = str(Path(cand).resolve())
                break

    cases = sorted(c for c in CASES.glob("*.m") if args.k in c.stem and not c.stem.startswith("lib_"))
    if args.regen:
        regen(args.octave, cases)
        return 0

    failed, passed = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        for c in cases:
            # cases that load Forge packages run only where the packages are installed (or OCTC_FORGE_PATH)
            if re.search(r"^\s*pkg\s+load\b", c.read_text(encoding="utf-8"), re.M):
                chk = subprocess.run([args.octc, "check", str(c)], capture_output=True, text=True)
                miss = re.findall(r"Forge package '([^']+)' is not installed", chk.stderr + chk.stdout)
                if miss:
                    print(f"SKIP {c.stem}: Forge package {', '.join(sorted(set(miss)))} not installed")
                    continue
            exe = Path(tmp) / c.stem
            cmd = [args.octc, "build", str(c), "-o", str(exe), "-q"]
            if args.target:
                cmd += ["--target", args.target]
            if args.cc:
                cmd += ["--cc", args.cc]
            b = subprocess.run(cmd, capture_output=True, text=True)
            if b.returncode != 0:
                failed.append(c.stem)
                print(f"FAIL {c.stem}: compile error\n{b.stderr.strip()}")
                continue
            if args.build_only:
                passed += 1
                print(f"ok   {c.stem} (built)")
                continue
            suffix = args.exe_suffix
            if suffix is None:
                suffix = ".exe" if (os.name == "nt" and not args.target) or "windows" in args.target else ""
            exe_path = str(exe) + suffix
            run_cmd = ([args.runner] if args.runner else []) + [exe_path]
            r = subprocess.run(run_cmd, cwd=CASES, capture_output=True, text=True, timeout=300)
            got = norm(r.stdout)
            exp_file = EXPECTED / (c.stem + ".out")
            if not exp_file.exists():
                print(f"SKIP {c.stem}: no expected output")
                continue
            want = norm(exp_file.read_text(encoding="utf-8"))
            if got == want and r.returncode == 0:
                passed += 1
                print(f"ok   {c.stem}")
            else:
                failed.append(c.stem)
                if got == want:
                    print(f"FAIL {c.stem}: output matches but exit code is {r.returncode}")
                else:
                    print(f"FAIL {c.stem}: output differs (exit {r.returncode})")
                diff = difflib.unified_diff(want.splitlines(), got.splitlines(), "octave", "octc", lineterm="", n=1)
                lines = list(diff)
                print("\n".join(lines[: (400 if args.v else 40)]))
                if r.stderr.strip():
                    print("  stderr:", r.stderr.strip()[:500])
    print(f"\n{passed} passed, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
