#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Regression 1,2,3,4,6: declaration, dedicated go mate, stop and no legal moves."""
import argparse
import time
from pathlib import Path
from runtime import limit
from verify import Session, check, parse

# [CORALIA 追加] 実戦 20261225-130847 の 238 手後と 215 手後、191954 の
# 240 手後と 159 手後。局面ごとに USI の最終応答と途中の score を検査する。
DECL_238 = "1+Nn1G1+RKR/1L2Pp1+S+P/p2g2p+SP/3p5/9/PP4P2/3+l+lg3/+pp7/k8 b 2BG2SL3P2n3p 239"
DECL_240 = "+BR+S1+R+L3/K+N1p3s1/GGB+Sn2p1/G4pp2/7n1/P8/1PP+p3n1/8+l/L4+l1k1 b GS8P2p 241"
MATE_215 = "3sk3l/5g3/p2g5/6p1p/1Pgn1pPp1/Pp2P2LP/3Kb4/9/L1N6 w RB2Srgs2nl7p 216"
MATE_159 = "l8/9/p1gpp1G2/2s2pp2/Pk2N3P/2p2n1g1/3PP1P2/1B1Sr1B2/2P3KNL w RS4Pgsn2l2p 160"
MATE_157 = "l8/9/p1gpp1G2/2s2pp2/Pk2N3P/2p2n1g1/3PP1PB1/1B1SrrS2/2P3KNL w S4Pgn2l2p 158"
# [CORALIA 追加] 238 手後から後手の９八と・８八歩を先手の持駒にし、７八に先手の銀を置く。
# 入玉宣言と８九金の１手詰が両立する。go mate で宣言可能なら即不詰とする誤りを検出する。
BOTH = "1+Nn1G1+RKR/1L2Pp1+S+P/p2g2p+SP/3p5/9/PP4P2/3+l+lg3/2S6/k8 b 2BGSL5P2n3p 239"
NO_LEGAL = "k8/2K6/1G7/9/9/9/9/9/9 w 2R2B3G4S4N4L18P 200"
HARD = "4k4/9/9/9/9/9/9/9/4K4 b RBGSNLPrb 1"


def exchange(engine, sfen, command, final, stop_after=None, timeout=3):
    engine.ask("position sfen " + sfen if sfen else "position startpos")
    start = time.monotonic()
    engine.ask(command)
    if stop_after is not None:
        time.sleep(stop_after)
        engine.ask("stop")
    lines = engine.collect(final, timeout)
    elapsed = time.monotonic() - start
    # A second terminal response would otherwise spill into the following test.
    engine.ask("isready")
    more = engine.collect("readyok")
    terminals = [s for s in lines + more if s.startswith(("bestmove ", "checkmate "))]
    check(terminals == [lines[-1]], (command, terminals))
    print(f"{command:18} {elapsed*1000:7.1f} ms  {lines[-1]}")
    return lines, elapsed


def ordinary(engine, sfen, move, mate=False):
    lines, _ = exchange(engine, sfen, "go depth 7", "bestmove")
    rows = [r for r in map(parse, lines) if r]
    check(lines[-1] == "bestmove " + move and rows and rows[-1].line == [move], lines)
    if mate:
        check(rows[-1].unit == "mate" and rows[-1].score == "-", lines)
    else:
        check(all(" score mate " not in s for s in lines), lines)
        check(rows[-1].unit == "cp" and (rows[-1].score > 0 if move == "win" else rows[-1].score < 0), lines)


def dedicated(engine, sfen, answers, command=None, stop_after=None):
    # Longer allowance only when run under instruction emulation.
    command = command or "go mate " + str(int(limit(100)))
    lines, elapsed = exchange(engine, sfen, command, "checkmate", stop_after)
    check(lines[-1] in {"checkmate " + x for x in answers}, lines)
    check(all(" score mate " not in x for x in lines), lines)
    return elapsed


def suite(engine):
    engine.start({"Threads": 4, "USI_Hash": 64, "USI_OwnBook": "false", "BookFile": "no_book", "MultiPV": 5})
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    for sfen in (DECL_238, DECL_240):
        ordinary(engine, sfen, "win")
        dedicated(engine, sfen, {"nomate"})
    ordinary(engine, BOTH, "win")
    dedicated(engine, BOTH, {"G*8i"})
    print("PASS 1-2 declaration and genuine mate on a declarable board")
    dedicated(engine, MATE_215, {"R*6h", "G*6h"})
    dedicated(engine, MATE_159, {"5h3h+", "4f3h+"})
    # All legal 3-ply mating lines in this position, including non-promotion.
    lines = {"4f3h+ 2g3h 4h3h+"}
    for suffix in ("4f3h+", "5h3h+"):
        lines.update({"4h3h+ 2g3h " + suffix, "4h3h 2g3h " + suffix})
    lines.update("4h3h 3i4i " + x for x in ("G*3i", "L*4h", "S*4h", "G*4h", "3h4h+", "5h4h+"))
    dedicated(engine, MATE_157, lines, "go mate infinite")
    print("PASS 3 real 1-ply and 3-ply mates")
    dedicated(engine, None, {"nomate"})
    dedicated(engine, None, {"nomate"}, "go mate infinite")
    dedicated(engine, HARD, {"timeout"}, "go mate 0")
    elapsed = dedicated(engine, HARD, {"timeout"}, "go mate 25")
    check(elapsed < limit(0.25), f"deadline not respected: {elapsed:.3f} s")
    elapsed = dedicated(engine, HARD, {"timeout"}, "go mate infinite", stop_after=0.01)
    check(elapsed < limit(0.25), f"stop not respected: {elapsed:.3f} s")
    dedicated(engine, MATE_159, {"5h3h+", "4f3h+"})
    print("PASS 4 timeout, stop and subsequent search")
    ordinary(engine, NO_LEGAL, "resign")
    ordinary(engine, MATE_159 + " moves 5h3h+", "resign", mate=True)
    print("PASS 6 no legal moves with and without check")

    # NAGISA's ordinary engine treats go mate as a normal search and
    # responds with bestmove. A declaration appears as mate 1 in stock.
    engine.ask("setoption name CORALIA_AddOn value false")
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    raw, _ = exchange(engine, DECL_238, "go depth 7", "bestmove")
    decl = next(r for r in map(parse, reversed(raw)) if r)
    check((decl.unit, decl.score, decl.line, raw[-1]) == ("mate", 1, ["win"], "bestmove win"), raw)
    raw, _ = exchange(engine, MATE_159, "go mate 100", "bestmove", stop_after=limit(0.1))
    check(raw[-1].split()[1] in ("5h3h+", "4f3h+"), raw[-5:])
    engine.ask("setoption name CORALIA_AddOn value true")
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    ordinary(engine, DECL_238, "win")
    dedicated(engine, MATE_159, {"5h3h+", "4f3h+"})
    print("PASS stock declaration and go mate, then CORALIA re-enabled")

    # With MultiPV=1 and helper threads, a declaration skips the normal
    # search. Restricting roots to the actual mate must suppress the win.
    engine.ask("setoption name MultiPV value 1")
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    for move in ("win", "G*8i"):
        raw, _ = exchange(engine, BOTH, "go movetime 50 searchmoves " + move, "bestmove")
        scored = [r for r in map(parse, raw) if r]
        check(raw[-1].split()[1] == move and scored and all(r.line[:1] == [move] for r in scored), raw)
        if move == "win":
            check(scored[-1].unit == "cp" and scored[-1].score > 0, raw)
        else:
            check((scored[-1].unit, scored[-1].score, scored[-1].line) == ("mate", 1, [move]), raw)
    print("PASS MultiPV=1 with four threads, restricted declaration and restricted mate")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("--logs", type=Path)
    args = parser.parse_args()
    engine = Session(args.engine.resolve(strict=True), args.logs)
    try:
        suite(engine)
        engine.save("usi034", False)
    except Exception:
        engine.save("usi034", True)
        raise
    finally:
        engine.finish()


if __name__ == "__main__":
    main()
