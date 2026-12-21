#!/usr/bin/env python3
"""octc conformance runner.

For every tests/cases/*.m program and every tests/scilab/cases/*.sce program:
  1. compile it with octc (optionally for a --target),
  2. run the executable (unless cross-compiled),
  3. compare stdout with expected/<name>.out, produced by real GNU Octave or real Scilab.

  python tests/run_tests.py --octc build/octc            run the suite
  python tests/run_tests.py --octc build/octc -k strings  only matching cases
  python tests/run_tests.py --regen --octave octave-cli    regenerate expected outputs from Octave
  python tests/run_tests.py --octc build/octc --lang scilab  only the Scilab cases
  python tests/run_tests.py --regen --lang scilab --scilab scilab-cli   the same from Scilab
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
SCI_CASES = ROOT / "scilab" / "cases"
SCI_EXPECTED = ROOT / "scilab" / "expected"


def expected_file(case: Path) -> Path:
    return (SCI_EXPECTED if case.suffix == ".sce" else EXPECTED) / (case.stem + ".out")


def label(case: Path) -> str:
    return "scilab/" + case.stem if case.suffix == ".sce" else case.stem


def norm(text: str) -> str:
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    lines = [l.rstrip() for l in lines]
    while lines and lines[-1] == "":
        lines.pop()
    return "\n".join(lines) + "\n"


def regen(octave: str, cases):
    EXPECTED.mkdir(exist_ok=True)
    for c in cases:
        if re.search(r"^% octc-only:", c.read_text(encoding="utf-8"), re.M):
            print(f"regen {c.stem}: kept (octc-only)")
            continue
        p = subprocess.run([octave, "-qf", "--no-window-system", c.name], cwd=CASES,
                           capture_output=True, text=True, timeout=300)
        (EXPECTED / (c.stem + ".out")).write_text(norm(p.stdout), encoding="utf-8", newline="\n")
        status = "ok" if p.returncode == 0 else f"exit {p.returncode}"
        print(f"regen {c.stem}: {status}")
        if p.stderr.strip():
            print("  stderr:", p.stderr.strip().splitlines()[-1])


def regen_scilab(scilab: str, cases):
    SCI_EXPECTED.mkdir(exist_ok=True)
    for c in cases:
        p = subprocess.run([scilab, "-noatomsautoload", "-nb", "-quit", "-f", c.name], cwd=SCI_CASES,
                           stdin=subprocess.DEVNULL, capture_output=True, timeout=300)
        out = p.stdout.decode("utf-8", "replace")
        expected_file(c).write_text(norm(out), encoding="utf-8", newline="\n")
        print(f"regen {label(c)}: {'ok' if p.returncode == 0 else f'exit {p.returncode}'}")
        if p.stderr.strip():
            print("  stderr:", p.stderr.decode("utf-8", "replace").strip().splitlines()[-1])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--octc", default=os.environ.get("OCTC", "octc"))
    ap.add_argument("--octave", default="octave-cli")
    ap.add_argument("--scilab", default="scilab-cli", help="Scilab executable for --regen --lang scilab")
    ap.add_argument("--lang", choices=["all", "octave", "scilab"], default="all")
    ap.add_argument("--regen", action="store_true", help="rewrite the expected output (Octave unless --lang scilab)")
    ap.add_argument("--target", default="")
    ap.add_argument("--build-only", action="store_true")
    ap.add_argument("--cc", default="")
    ap.add_argument("--runner", default="", help="emulator prefix for cross-compiled binaries, e.g. qemu-aarch64")
    ap.add_argument("--exe-suffix", default=None, help="executable suffix (default: .exe on Windows or windows targets)")
    ap.add_argument("-k", default="")
    ap.add_argument("-v", action="store_true")
    ap.add_argument("--part", default="", help="i/n: run only the i-th of n equal parts (for parallel runs)")
    args = ap.parse_args()
    # Builds run with cwd set elsewhere, so a relative path like build/octc must be made absolute.
    for cand in (args.octc, args.octc + ".exe"):
        if os.sep in cand or "/" in cand:
            if Path(cand).is_file():
                args.octc = str(Path(cand).resolve())
                break

    cases = []
    if args.lang != "scilab":
        cases += sorted(c for c in CASES.glob("*.m") if args.k in c.stem and not c.stem.startswith("lib_"))
    if args.lang == "scilab" or (args.lang == "all" and not args.regen):
        cases += sorted(c for c in SCI_CASES.glob("*.sce") if args.k in label(c))
    if args.part:
        i, n = (int(x) for x in args.part.split("/"))
        cases = cases[i - 1::n]
    if args.regen:
        if args.lang == "scilab":
            regen_scilab(args.scilab, cases)
        else:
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
                    print(f"SKIP {label(c)}: Forge package {', '.join(sorted(set(miss)))} not installed")
                    continue
            exe = Path(tmp) / label(c).replace("/", "_")
            cmd = [args.octc, "build", str(c), "-o", str(exe), "-q"]
            if args.target:
                cmd += ["--target", args.target]
            if args.cc:
                cmd += ["--cc", args.cc]
            b = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
            if b.returncode != 0:
                failed.append(label(c))
                print(f"FAIL {label(c)}: compile error\n{b.stderr.strip()}")
                continue
            if args.build_only:
                passed += 1
                print(f"ok   {label(c)} (built)")
                continue
            suffix = args.exe_suffix
            if suffix is None:
                suffix = ".exe" if (os.name == "nt" and not args.target) or "windows" in args.target else ""
            exe_path = str(exe) + suffix
            run_cmd = ([args.runner] if args.runner else []) + [exe_path]
            r = subprocess.run(run_cmd, cwd=c.parent, capture_output=True, text=True, encoding="utf-8",
                               errors="replace", timeout=300)
            got = norm(r.stdout)
            exp_file = expected_file(c)
            if not exp_file.exists():
                print(f"SKIP {label(c)}: no expected output")
                continue
            want = norm(exp_file.read_text(encoding="utf-8"))
            if got == want and r.returncode == 0:
                passed += 1
                print(f"ok   {label(c)}")
            else:
                failed.append(label(c))
                if got == want:
                    print(f"FAIL {label(c)}: output matches but exit code is {r.returncode}")
                else:
                    print(f"FAIL {label(c)}: output differs (exit {r.returncode})")
                diff = difflib.unified_diff(want.splitlines(), got.splitlines(), "scilab" if c.suffix == ".sce" else "octave", "octc", lineterm="", n=1)
                lines = list(diff)
                print("\n".join(lines[: (400 if args.v else 40)]))
                if r.stderr.strip():
                    print("  stderr:", r.stderr.strip()[:500])
    print(f"\n{passed} passed, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
