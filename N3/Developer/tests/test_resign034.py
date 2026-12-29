#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""156手後の投了・別の合法手の再現性・投了を許さない条件を確認する。"""
from pathlib import Path
import argparse
from verify import Session, check, evaluate, parse, ARABELLA, CHECK

HISTORY = "position startpos moves 2g2f 8c8d 2f2e 4a3b 6i7h 8d8e 3i3h 7a7b 9g9f 5a5b 2e2d 2c2d 2h2d P*2c 2d2f 7c7d 7g7f 8e8f 8g8f 8b8f P*8g 8f8e 1g1f 1c1d 7i6h 3c3d 8h7g 8a7c 5i4h 6a6b 9f9e 4c4d 7g8f 8e8a 7f7e 7b8c 7e7d 8c7d 2f3f 3a4b P*7e 7d8e 8f9g P*7f 7e7d 7c6e 7d7c+ 6b7c 8g8f 7f7g+ 8i7g 6e7g+ 6h7g 8e7d 3f3d 4b4c 3d3f 4d4e 9g8h P*3d 4h3i 5b4b 4g4f 4e4f 3f4f 2b1c 4f4c+ 4b4c 7g6h P*4d P*4e 2a3c 4e4d 4c5b S*4c 3b4c 4d4c+ 5b4c P*2g P*4d N*5e 4c5b G*4c 5b6b 4c3c N*4f 3h4g 8a8f P*8g 8f7f P*7i 6b7b 8h9g P*7e N*6i 1d1e 7h7g 7f9f 9g8h S*9h 7g8f 9h9i 8f9f 9i8h 3i2h B*6e P*4h 6e8g+ R*4a 8g9f 4a1a+ 9f6i 1a1c N*3e 1c2c 3e4g+ 4h4g 6i4g B*3f R*3h 4i3h 4g3h 2h1g G*3e R*2b 7b8c 1f1e P*2e 2c2e 3e2e 3f2e P*2f 2e3f G*3e P*8d 8c8d L*8g P*8e G*2h 2f2g+ 3f2g S*2f 2b2f+ 3h2h 1g2h 3e2f N*7f 7e7f 8g8e 8d7e B*6f 7e8e S*3h R*4h 2h3i R*5h"
POSITION = "position sfen l8/9/p1gpp1G2/2s2pp2/Pk2N3P/2pB1n1g1/3PP1PB1/1s1SrrS2/2P3KNL b 4Pgn2l2p 157"
EXPECTED = ["resign", "6f8h 4f3h+ 2g3h 4h3h+", "3i2h 4f3h+ 2h1h 3h2h",
            "3c3d 4f3h+ 2g3h 4h3h+", "5e6c+ 4f3h+ 2g3h 4h3h+"]


def suite(e):
    check(len(HISTORY.split()) == 159, HISTORY)
    e.start(dict(USI_Hash=64, USI_OwnBook="false", BookFile="no_book", ResignValue=99999))
    def run(pos=HISTORY, command="go depth 12", count=5, threads=1,
            addon=True, positive=True, warm=False):
        if not warm:
            for key, val in dict(Threads=threads, MultiPV=count, CORALIA_AddOn=str(addon).lower()).items():
                e.ask(f"setoption name {key} value {val}")
            e.ask("isready")
            e.collect("readyok")
            e.ask("usinewgame")
        e.ask(pos)
        e.ask(command)
        lines = []
        if command == "go infinite":
            while not any(" pv resign" in s for s in lines):
                packet = e.collect("info", 15)
                check(not any(s.startswith("bestmove") for s in packet), packet)
                lines.extend(packet)
                check(len(lines) < 5000, "No verified resignation during infinite analysis")
            e.ask("stop")
        lines.extend(e.collect("bestmove", 30))
        if not positive:
            check(any(parse(s) for s in lines), lines)
            check(not any("pv resign" in s or s.startswith("bestmove resign") for s in lines), lines[-8:])
            print("  no resignation", lines[-1])
            return
        rows = evaluate(lines, [], count)
        check(lines[-1]=="bestmove resign", lines[-1])
        check([" ".join(r.line) for r in rows] == EXPECTED[:count], rows)
        check(all(r.unit=="cp" and r.score==-35551 for r in rows), rows)
        # 一度確定した後の順位と全手順を検査する。最終行だけの確認ではない。
        confirmed=False
        for s in lines:
            r=parse(s)
            if not r:
                continue
            if r.line == ["resign"]:
                confirmed=True
            if confirmed:
                check(" ".join(r.line)==EXPECTED[r.rank-1] and r.unit=="cp" and r.score==-35551, s)
    for threads in [1,4]:
        run(threads=threads)
        run(threads=threads,warm=True)
        run(threads=threads,count=1)
    run(pos=POSITION,count=3)
    run(command="go infinite",threads=4)
    print("PASS PV1=resign, stable PV2..5, complete history, SFEN, 1 and 4 threads, warm, stop")
    # A tiny shared USI budget cannot establish the proof. The next
    # search also checks that disabling the add-on clears a warm result.
    run(command="go nodes 1",positive=False)
    run()
    run(addon=False,positive=False)
    run(command="go depth 9 searchmoves 6f8h",count=1,positive=False)
    run(pos="position sfen "+ARABELLA,command="go depth 14",positive=False)
    run(pos="position sfen "+CHECK,command="go depth 14",positive=False)
    run(pos=HISTORY+" 6f8h 4f3h+",positive=False)
    print("PASS no forced resignation with go nodes 1, add-on off, restricted search, real defense or check")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine",type=Path)
    parser.add_argument("--logs",type=Path)
    a=parser.parse_args()
    e=Session(a.engine.resolve(strict=True),a.logs)
    try:
        suite(e)
        e.save("resign034",False)
    except Exception:
        e.save("resign034",True)
        raise
    finally:
        e.finish()


if __name__=="__main__":
    main()
