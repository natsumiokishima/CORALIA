#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""CORALIA 1.0β2. Check ordinary PV, checked root, hisshi and proven mate.

python Developer/tests/test_mate_gate.py ./CORALIA.exe [--logs DIR]
Use the same test utilities as the other USI regression tests.
"""
import argparse
import time
from pathlib import Path
from runtime import limit
from test_only_blocks import N16
from verify import HIDDEN_BLOCKS, QUIET, Session, check, parse

# alpha2_games.csv, game 3 after ply 75 and game 9 after ply 109.
ROOK = "lr4snl/3g2k2/2n1ppppp/2P1s1g2/P2P3PP/3GS4/LSN1P4/3G3R1/1K5NL w 2B6Pp 76"
DRAGON = "l5snl/3pk4/p5+Sp1/5g3/5+R2P/PP4P2/1lNPPP3/2G1p4/L1K1S3+r w B2GN7Pbsn 110"
# 20260920223001: B*5a refutes forced mate. No global proof is possible.
ESCAPE = "ln1+R2knl/4Ssgs1/p4p1p1/3P2P1p/2P3pP1/PPp1pP2P/1p1GP4/1sGK3R1/LN3+b1NL w Pbg 100"
# 20261217233010: a forced four-ply mate. N*6b is effective; 7a6b is not.
MIXED = "1ng1G3l/lrk1+R4/ppppSpp1p/4p4/9/2P6/PP1PPPP1P/1B7/LNSGKGSNL w BSn2p 30"
# 320th move. All legal blocks allow immediate recapture mate.
ONLY = "8k/6G2/7GR/9/9/9/9/9/K8 w r2b2g4s4n4l18p 320"


def search(e, name, position, command, width=5, addon=True, horizon=320):
    e.record = e.header[:]
    for key, value in (("CORALIA_AddOn",str(addon).lower()),
                       ("MaxMovesToDraw",horizon), ("MultiPV",width)):
        e.ask(f"setoption name {key} value {value}")
    e.ask("isready")
    e.collect("readyok")
    e.ask("usinewgame")
    e.ask(position if position.startswith("position ") else "position sfen " + position)
    e.ask(command)
    if command == "go infinite":
        time.sleep(limit(1.0))
        with e.inbox.mutex:
            batch = list(e.inbox.queue)
        check(not any(s and s.startswith("bestmove ") for s in batch), "Premature bestmove")
        if name == "infinite":
            live = [r for r in map(parse, filter(None, batch)) if r and r.rank == 1 and r.unit == "cp"]
            check(sum(r.line[:3] == ["8a8g+", "P*8h", "8g9g"] for r in live) >= 2, live)
        e.ask("stop")
    lines = e.collect("bestmove", 15)
    e.save(name, False)
    rows, hidden = [], set()
    for line in lines:
        mt = HIDDEN_BLOCKS.search(line)
        if mt:
            hidden.update(mt[1].split())
        row = parse(line)
        if not row:
            continue
        if row.rank == 1:
            rows.clear()
        check(row.line and row.line[0] not in hidden, line)
        rows.append(row)
    best = lines[-1].split()[1]
    check(rows and rows[0].line[0] == best and best not in hidden, (name, best, rows))
    print(name, rows[0], "hidden", sorted(hidden), flush=True)
    return rows, hidden, lines


def suite(e):
    e.start(dict(Threads=1, USI_Hash=32, PvInterval=300, USI_OwnBook="false",
                 BookFile="no_book", ResignValue=99999, USI_Ponder="false",
                 NetworkDelay=0, NetworkDelay2=0))
    # Mate proof and ordinary work must remain separate even after a real mate.
    for h in (320, 0):
        rows, hidden, logs = search(e, f"only_{h}", ONLY, "go depth 4", horizon=h)
        check(len(rows) == 1 and rows[0].line == ["resign"] and rows[0].unit == "cp", rows)
        check(all(r.line == ["resign"] for r in map(parse, logs) if r), logs)

    rows, hidden, logs = search(e, "mixed", MIXED, "go infinite")
    check(len(rows) == 1 and rows[0].unit == "mate" and rows[0].score == -4
          and rows[0].line == ["N*6b", "S*6a", "7a6a", "5b6a"], rows)
    check(not hidden.difference({"7a6b"}), hidden)

    for name, board, prefix in (("rook", ROOK, ["8a8g+", "P*8h", "8g9g"]),
                                ("dragon", DRAGON, ["1i5i", "G*6i"]),
                                ("answer", ROOK+" moves 8a8g+", ["P*8h", "8g9g"])):
        for width in (1, 5):
            tag = name + str(width)
            off, _, _ = search(e, tag+"_off", board, "go depth 8", width, False)
            on, hidden, _ = search(e, tag+"_on", board, "go depth 8", width)
            check(on[0].unit == "cp" and on[0].line[:len(prefix)] == prefix, on)
            check(len(on) == len(off) and not hidden, (tag, on, off, hidden))
            for row, ref in zip(on, off):
                check((row.rank, row.line) == (ref.rank, ref.line), (tag, row, ref))
                if ref.unit == "cp":
                    check(row == ref, (tag, row, ref))
                else:
                    # The ordinary mate -2 at PV4 becomes cp, as in 1.0 beta.
                    check((row.unit, row.score) == ("cp", -35553), (tag, row))

    # The GUI keeps the search running. Require useful PV output before stop.
    on, hidden, logs = search(e, "infinite", ROOK, "go infinite")
    check(on[0].line[:2] == ["8a8g+", "P*8h"] and not hidden, on)

    # Non-checking mate-range scores on the ordinary side must remain cp.
    rows, hidden, _ = search(e, "quiet_win", QUIET, "go depth 9 searchmoves 4b3c", 1)
    check(rows[0].unit == "cp" and rows[0].score >= 35284 and rows[0].line[0] == "4b3c"
          and not hidden, rows)
    rows, hidden, _ = search(e, "quiet_loss", N16, "go depth 8")
    check(rows[0].line == ["resign"] and len(rows) == 5 and not hidden
          and all(row.unit == "cp" and row.score == -35553 for row in rows), rows)

    # One losing interposition must not remove ordinary candidates in a position
    # where a different evasion disproves the forcing line.
    rows, hidden, _ = search(e, "root_escape", ESCAPE, "go depth 3")
    expected = {"B*5a", "G*5a", "4b5a", "G*4a", "B*4a"}
    check(not hidden and {row.line[0] for row in rows} == expected, (rows, hidden))
    print("PASS mate gate: cp PV, in-check evasion, quiet scores, proven mate and move limit")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("engine", type=Path)
    ap.add_argument("--logs", type=Path)
    args = ap.parse_args()
    engine = Session(args.engine.resolve(strict=True), args.logs, trace=True)
    try:
        suite(engine)
    except Exception:
        engine.save("mate_gate_failure", True)
        raise
    finally:
        engine.finish()
