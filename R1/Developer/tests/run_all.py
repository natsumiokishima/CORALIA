#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Run the fixed-depth comparison and the eighteen regression suites.
Examples (prefix arguments, if used, must come last):
  python Developer/tests/run_all.py engine/CORALIA_AVX2.exe --logs logs/AVX2
  python Developer/tests/run_all.py engine/CORALIA_AVXVNNI.exe --logs logs/VNNI --time-scale 30 --prefix <sde.exe> -adl --

--time-scale is for emulators only. It increases timed search limits, brief
interactive waits and watchdogs. It never changes the fixed depth or nodes,
the assertions, or the long 28 s review. This is not a native timing result.
Optional cshogi replay runs when the module is installed. --alpha2 adds
20 timed searches and 5 infinite/stop checks, all with complete histories.
"""
import argparse
import importlib.util
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("engine", type=Path)
    parser.add_argument("--reference", type=Path, help="JSON written by test_reference.py --record")
    parser.add_argument("--logs", type=Path)
    parser.add_argument("--alpha2", action="store_true", help="also run the 25 alpha2 history checks")
    parser.add_argument("--time-scale", type=float, default=1.0)
    argv = sys.argv[1:]
    prefix = []
    if "--prefix" in argv:
        # A literal double dash is required by Intel SDE and must be kept.
        idx = argv.index("--prefix")
        prefix = argv[idx + 1:]
        argv = argv[:idx]
        if not prefix:
            parser.error("--prefix needs a program and optional arguments")
        if Path(prefix[0]).is_file():
            prefix[0] = str(Path(prefix[0]).resolve())
    args = parser.parse_args(argv)
    if not math.isfinite(args.time_scale) or args.time_scale < 1:
        parser.error("--time-scale must be finite and >= 1")
    binary = str(args.engine.resolve(strict=True))
    env = dict(os.environ, CORALIA_TEST_PREFIX=json.dumps(prefix),
               CORALIA_TEST_TIME_SCALE=str(args.time_scale), PYTHONIOENCODING="utf-8")
    title = Path(binary).name
    print(f"{title}: command prefix {prefix} / time factor {args.time_scale:g}", flush=True)
    if args.time_scale != 1:
        print("EMULATED timing allowances. Not a native short-clock measurement.", flush=True)
    extra = ["--reference", str(args.reference.resolve(strict=True))] if args.reference else []
    started = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="coralia-log-") as temp:
        logs = args.logs.resolve() if args.logs else Path(temp)
        logs.mkdir(parents=True, exist_ok=True)
        traces, review = logs / "traces", logs / "review"
        tests = [
            ("test_reference", binary, "--logs", str(logs / "fixed"), *extra),
            ("verify", binary, "--logs", str(traces)),
            ("test_display", binary, "--logs", str(review)),
            ("test_review", binary, "--logs", str(review)),
            ("test_continuity", binary),
            ("test_blocks", binary),
            ("test_mate_gate", binary, "--logs", str(logs / "mate-gate")),
            ("test_economy", binary),
            ("test_repetition", binary),
            ("test_short", binary),
            ("test_infinite_blocks", binary),
            ("test_confirmed_blocks", binary, "--logs", str(logs / "confirmed")),
            ("test_depth_settle", binary, "--logs", str(logs / "depth-settle")),
            ("test_usi034", binary, "--logs", str(logs / "protocol")),
            ("test_defense034", binary, "--logs", str(logs / "defense")),
            ("test_resign034", binary, "--logs", str(logs / "resignation")),
            ("test_035", binary, "--logs", str(logs / "035")),
            ("test_alpha6", binary, "--logs", str(logs / "alpha6")),
            ("test_only_blocks", binary, "--logs", str(logs / "only_blocks")),
        ]
        if args.alpha2:
            tests.extend([
                ("test_alpha2", binary, "--logs", str(logs / "alpha2")),
                ("test_alpha2", binary, "--logs", str(logs / "alpha2"), "--infinite", "--widths", "5"),
            ])
        if importlib.util.find_spec("cshogi"):
            # Audit captured PVs immediately, even if a later timed test fails.
            after_review = next(i + 1 for i, step in enumerate(tests) if step[0] == "test_review")
            tests[after_review:after_review] = [("replay", str(traces)), ("replay", str(review))]
            if args.alpha2:
                tests.append(("replay", str(logs / "alpha2")))
        else:
            print("Optional independent replay omitted (cshogi is not installed).", flush=True)
        for index, (script, *params) in enumerate(tests, 1):
            name = script if script != "replay" else script + "_" + Path(params[0]).name
            if "--infinite" in params:
                name += "_infinite"
            print(f"[{index}/{len(tests)}] {title} {name} (+{time.monotonic()-started:.1f}s)", flush=True)
            cmd = [sys.executable, "-B", "-u", str(HERE / (script + ".py")), *params]
            log = logs / (name + ".txt")
            for trial in range(2):
                with log.open("w", encoding="utf-8") as record:
                    with subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          encoding="utf-8", errors="replace") as proc:
                        for line in proc.stdout:
                            print(line, end="", flush=True)
                            record.write(line)
                if not proc.returncode:
                    break
                if (script == "test_short" and not prefix and trial == 0 and
                        "No proof within 100 ms" in log.read_text(encoding="utf-8")):
                    log.replace(log.with_suffix(".first.txt"))
                    print("WARNING 100 ms deadline missed. One full retry with identical limits.", flush=True)
                    time.sleep(2)
                    continue
                raise SystemExit(f"FAIL {title} {name} (exit {proc.returncode})")
    extended = " plus 25 alpha2 history checks" if args.alpha2 else ""
    print(f"PASS {title} fixed-depth comparison and 18 regression suites{extended} ({time.monotonic()-started:.1f}s)",
          flush=True)


if __name__ == "__main__":
    main()
