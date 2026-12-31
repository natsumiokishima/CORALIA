#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""CORALIA R1 Edition 1.0β2. Time the mate-in-15 on ply 139 from its full history.

python Developer/tests/test_shorten.py CORALIA.exe --runs 5 --csv results.csv
python Developer/tests/test_shorten.py CORALIA.exe --threads 1 --stop-on-mate

Every run uses a fresh process. Seconds run from sending go infinite to
receiving each complete USI line. The default mode waits for the engine's
13-ply disproof. --stop-on-mate disables tracing and stops at the first
matching principal variation. No shogi library or external game file needed.
"""
import argparse
import csv
import math
from pathlib import Path
import queue
import re
import statistics
import subprocess
import threading
from time import perf_counter

from runtime import open_engine, limit
from verify import check, parse

HISTORY = """
2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 3i3h 7a7b 9g9f 5a5b 2e2d 2c2d
2h2d P*2c 2d2f 7c7d 1g1f 1c1d 7g7f 8e8f 8g8f 8b8f P*8g 8f8e
7i6h 3c3d 8h6f 5b4b 3g3f P*8f 8g8f 8e8f P*8g 8f7f 8i7g 7f6f
6g6f 2b4d 2f2e 2a3c 2e2g B*4e 6h6g 4e3f 2g2h P*8h 7h8h 1d1e
1f1e P*1h 1i1h P*1g 1h1g 3c2e R*1f 3f4e 5i6h 2c2d 4g4f 4e5d
3h4g 6c6d 4g5f 4d1g+ 2i1g 2e3g+ 2h2f 5d2g+ 2f2g 3g2g B*5e R*2i
6g5h 2g1g 1f1g N*7f 6h7h L*4h P*3c 3b2b N*5d 4b5b 5e6d 7b6c
5f5e 6c6d 5e6d 5c5d 7g6e 5b4b B*5c 4b4a P*2c 2b2c 1e1d 1a1d
S*2a B*4b 5c4b+ 4a4b B*5c 4b3c 5c3a+ 2d2e 2a3b+ 3c2d 3a4b 2d3e
1g3g 3e2f S*3h 2i2h+ 4i4h 1d1h+ P*2i 1h2i P*1h P*1g 3b3c 2c1c
4b4c 7f8h+ 7h8h B*5i 4c4d N*3e P*2g 2f1e 3g3f G*1f 3c3d 2h3h
4h3h 1g1h+ 4d3c S*2d 3d2d 1c2d
""".split()
MATE_DEFAULTS = {"CORALIA_AddOn": "true"}
RULED_OUT = re.compile(r"^info string CORALIA shorter ruled_out bound 13\b")


def trial(args, index):
    proc = open_engine(args.engine, trace=not args.stop_on_mate)
    inbox = queue.Queue()

    def read():
        for raw in proc.stdout:
            inbox.put((perf_counter(), raw.decode("utf-8", "replace").strip()))
        inbox.put((perf_counter(), None))

    def send(text):
        proc.stdin.write((text + "\n").encode("ascii"))
        proc.stdin.flush()

    def receive(deadline, label):
        try:
            stamp, line = inbox.get(timeout=max(0, deadline - perf_counter()))
        except queue.Empty:
            raise TimeoutError("Timed out waiting for " + label) from None
        if stamp > deadline:
            raise TimeoutError("Timed out waiting for " + label)
        if line is None:
            raise RuntimeError("Engine exited waiting for " + label)
        return stamp, line

    threading.Thread(target=read, daemon=True).start()
    try:
        send("usi")
        deadline = perf_counter() + limit(60)
        defaults = {}
        name = ""
        while True:
            _, line = receive(deadline, "usiok")
            if line == "usiok":
                break
            if line.startswith("id name "):
                name = line[8:]
            match = re.match(r"option name (\S+) type \S+ default (\S+)", line)
            if match:
                defaults[match[1]] = match[2]
        settings = dict(MATE_DEFAULTS, Threads=args.threads, MultiPV=1,
                        USI_Hash=args.hash_mb, USI_Ponder="false", USI_OwnBook="false",
                        MaxMovesToDraw=320, BookFile="no_book")
        for key, val in MATE_DEFAULTS.items():
            check(defaults.get(key) == val, f"Unexpected default {key}={defaults.get(key)}")
        for key, val in settings.items():
            check(key in defaults, "Missing option " + key)
            send(f"setoption name {key} value {val}")
        send("isready")
        deadline = perf_counter() + limit(120)
        while receive(deadline, "readyok")[1] != "readyok":
            pass
        send("usinewgame")
        send("position startpos moves " + " ".join(HISTORY))
        row = dict(run=index, engine=name, threads=args.threads, hash_mb=args.hash_mb,
                   trace=not args.stop_on_mate, mate17_s=None, mate15_s=None,
                   ruled_out13_s=None, bestmove="", pv15="")
        start = perf_counter()
        send("go infinite")
        deadline = start + limit(args.timeout)
        stopped = False
        while True:
            label = ("bestmove" if stopped else
                     "mate 15 pv 3c2d" if row["mate15_s"] is None else "13-ply disproof")
            stamp, line = receive(deadline, label)
            elapsed = round(stamp - start, 6)
            if line.startswith("bestmove "):
                check(stopped, "Unexpected bestmove before stop")
                row["bestmove"] = line.split()[1]
                check(row["bestmove"] == "3c2d", line)
                return row
            if RULED_OUT.match(line) and row["ruled_out13_s"] is None:
                check(row["mate15_s"] is not None, "13-ply disproof before 15-ply PV")
                row["ruled_out13_s"] = elapsed
            entry = parse(line)
            if entry and entry.rank == 1:
                if entry.unit == "mate" and entry.score == 17 and row["mate17_s"] is None:
                    row["mate17_s"] = elapsed
                if entry.unit == "mate" and entry.score == 15 and entry.line[:1] == ["3c2d"]:
                    check(len(entry.line) == 15, "Incomplete mate PV: " + line)
                    if row["mate15_s"] is None:
                        row["mate15_s"] = elapsed
                        row["pv15"] = " ".join(entry.line)
                elif row["mate15_s"] is not None:
                    raise AssertionError("Lost mate 15 after discovery: " + line)
            if (not stopped and row["mate15_s"] is not None
                    and (args.stop_on_mate or row["ruled_out13_s"] is not None)):
                send("stop")
                stopped = True
                deadline = perf_counter() + limit(10)
    finally:
        if proc.poll() is None:
            try:
                send("quit")
                proc.wait(timeout=limit(10))
            except (BrokenPipeError, subprocess.TimeoutExpired):
                proc.kill()
                proc.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("engine", type=Path)
    parser.add_argument("--threads", type=int, default=4)
    parser.add_argument("--hash-mb", type=int, default=1024, help="USI_Hash only. MateHashMB stays at 64.")
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=45, help="Search timeout in seconds per run")
    parser.add_argument("--stop-on-mate", action="store_true")
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args()
    if min(args.runs, args.threads, args.hash_mb, args.timeout) <= 0 or not math.isfinite(args.timeout):
        parser.error("Settings must be positive and finite")
    args.engine = args.engine.resolve(strict=True)
    check(len(HISTORY) == 138, "Wrong history length")
    print("Ply 139, MultiPV 1, parallel mate, 64 MB, 63 plies, 2000000 nodes", flush=True)
    rows = []
    for i in range(1, args.runs + 1):
        row = trial(args, i)
        rows.append(row)
        print(" ".join(f"{k}={v}" for k, v in row.items()), flush=True)
        if args.csv:
            with args.csv.open("w" if i == 1 else "a", newline="", encoding="utf-8") as stream:
                writer = csv.DictWriter(stream, fieldnames=list(row))
                if i == 1:
                    writer.writeheader()
                writer.writerow(row)
    for key in ("mate17_s", "mate15_s", "ruled_out13_s"):
        times = [r[key] for r in rows if r[key] is not None]
        if times:
            print(f"{key} n={len(times)} median={statistics.median(times):.6f}"
                  f" min={min(times):.6f} max={max(times):.6f}")
    print(f"PASS {len(rows)} independent runs, bestmove 3c2d")


if __name__ == "__main__":
    main()
