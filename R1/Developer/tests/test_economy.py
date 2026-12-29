#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Material tie-breaks in CORALIA, using only Python 3 and the USI binary.

Run: python test_economy.py path/to/CORALIA.exe

All four positions are constructed controls with 40 pieces, not game records.
Each test checks the final MultiPV rows, complete lines and the chosen move.
The two attack tests keep the same legal first moves and exchange the square
of the enemy bishop. Each defense test also runs without a root restriction.
"""
import argparse
import queue
import subprocess
from runtime import open_engine, timed, limit
import threading
import time
from pathlib import Path

# Expected rows are in order, from the perspective of the player to move.
CASES = [
    # Both moves use the same tokin. The bishop is on 1b in the first
    # position and on 2b in the second. Its capture must win the tie.
    ("bishop_1b", "7nk/8b/6G+PP/9/9/9/9/9/K8 b 2RB3G4S3N4L16P 1",
     1, ("2c1b", "2c2b")),
    ("bishop_2b", "7nk/7b1/6G+PP/9/9/9/9/9/K8 b 2RB3G4S3N4L16P 1",
     1, ("2c2b", "2c1b")),
    # White can take the attacking lance or flee. Black plays the same
    # gold drop in either case. Taking the lance reduces White's loss.
    ("take_lance", "8k/8L/6G2/8P/9/9/9/9/K8 w G2r2b2g4s4n3l17p 2",
     -2, ("1a1b G*2b", "1a2a G*2b")),
    # Neither side captures. The knight on 1c checks the king on 2a.
    # On 3a a lance would allow escape to 4a. On 1a a lance suffices.
    ("force_gold", "7k1/R8/8N/9/9/9/9/9/K8 w GLr2b3g4s3n3l18p 2",
     -2, ("2a3a G*3b", "2a1a L*1b")),
]


def run(binary, ms):
    proc = open_engine(binary)
    inbox = queue.Queue()

    def receive():
        for raw in proc.stdout:
            inbox.put(raw.decode("utf-8", "replace").strip())
        inbox.put(None)

    threading.Thread(target=receive, daemon=True).start()

    def send(command):
        proc.stdin.write((command + "\n").encode("ascii"))
        proc.stdin.flush()

    def until(keyword):
        end = time.monotonic() + limit(90)
        while True:
            try:
                text = inbox.get(timeout=max(0, end - time.monotonic()))
            except queue.Empty:
                raise TimeoutError("No " + keyword) from None
            if text is None:
                raise RuntimeError("Engine stopped before " + keyword)
            words = text.split()
            if not words:
                continue
            yield words
            if words[0] == keyword:
                return

    total = 0
    try:
        send("usi")
        for words in until("usiok"):
            if words[:2] == ["id", "name"]:
                print(" ".join(words[2:]))
        for key, val in (("Threads", 1), ("USI_Hash", 64), ("USI_OwnBook", "false"), ("BookFile", "no_book"),
                         ("MultiPV", 5), ("ResignValue", 99999), ("PvInterval", 0)):
            send(f"setoption name {key} value {val}")
        for label, sfen, score, lines in CASES:
            roots = [s.split()[0] for s in lines]
            # Try the disfavored move first to rule out move-generation order.
            trials = [roots[::-1], roots]
            if score < 0:
                trials.append([])
            expected = [(i, "mate", score, text) for i, text in enumerate(lines, 1)]
            for trial in trials:
                send("isready")
                for _ in until("readyok"):
                    pass
                send("usinewgame")
                send("position sfen " + sfen)
                command = timed(f"go movetime {ms}")
                if trial:
                    command += " searchmoves " + " ".join(trial)
                send(command)
                rows = []
                best = None
                for words in until("bestmove"):
                    if words[0] == "bestmove":
                        best = words[1]
                    elif (words[:2] != ["info", "string"] and words[0] == "info"
                          and "score" in words and "pv" in words):
                        rank = int(words[words.index("multipv")+1]) if "multipv" in words else 1
                        if rank == 1:
                            rows.clear()
                        i = words.index("score")
                        rows.append((rank, words[i+1], int(words[i+2]),
                                     " ".join(words[words.index("pv")+1:])))
                if rows != expected or best != roots[0]:
                    raise AssertionError(f"{label}\nposition sfen {sfen}\n{command}\n"
                                         f"expected {expected} bestmove {roots[0]}\n"
                                         f"received {rows} bestmove {best}")
                total += 1
                print(f"PASS {label} {' '.join(trial) or 'unrestricted'} | "
                      f"mate {score} | {' > '.join(lines)} | bestmove {best}", flush=True)
    finally:
        if proc.poll() is None:
            try:
                send("stop")
                send("quit")
                proc.wait(timeout=limit(10))
            except (BrokenPipeError, subprocess.TimeoutExpired):
                proc.kill()
                proc.wait()
    print(f"PASS {total} searches, {len(CASES)} constructed positions")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    cli.add_argument("--ms", type=int, default=200)
    args = cli.parse_args()
    if args.ms < 1:
        cli.error("--ms must be positive")
    run(args.engine.resolve(strict=True), args.ms)
