#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""USI regressions for MultiPV promotion pairs and a completed game.

Run from the package directory: python Developer/tests/test_display.py CORALIA.exe
Uses only the Python standard library and the companion verify.py.
"""
import argparse
import queue
from runtime import limit
import re
import time
from pathlib import Path

from verify import BLOCK, MIX, ENGINE_ID, Session, check, check_addon, evaluate, parse

# minicon vs NAGISA_V3_N150. The origin is the unmodified game after move 185.
# This is the user's analysis branch, not the continuation played in the game.
BRANCH = "2c1b N*2d 1b1c N*2e 1c2c G*3c 2b3c 3e3c".split()
ROOK = "2h2b"
SIX = "2h2b+ 2h2b N*2d G*2c N*1e 3g2f"


def identity(engine):
    greeting = [s[2:] for s in engine.header if s.startswith("< ")]
    check(ENGINE_ID in greeting, "Unexpected release name")
    check_addon(greeting)
    author = next(s for s in greeting if s.startswith("id author "))
    check(author == "id author Natsumi Okishima, ChatGPT and Claude / Rijin 1.0 by Kabutooki and Claude Code / YaneuraOu", author)
    threads = next(s for s in greeting if s.startswith("option name Threads "))
    check(re.search(r"\bdefault 4\b", threads), threads)
    print("PASS", author)
    print("PASS", threads)


def position(engine, ply):
    engine.ask("position sfen " + BLOCK + " moves " + " ".join(BRANCH[:ply-185]))


def reset(engine):
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")


def check_batches(lines):
    # A fresh rank 1 starts a new list. A cp row is not proof of an
    # alternative mate, and two different suffixes may both be meaningful.
    mates = {}
    batches = 0
    for text in lines:
        row = parse(text)
        if not row:
            continue
        if row.rank == 1:
            batches += 1
            mates.clear()
        if row.unit != "mate":
            continue
        check(row.line and abs(row.score) == len(row.line), "Bad mate length: " + text)
        move = row.line[0]
        twin = move[:-1] if move.endswith("+") else move + "+"
        other = mates.get(twin)
        if other and other.score == row.score:
            check(other.line[1:] != row.line[1:],
                  f"Duplicate promotion pair in batch {batches}: {other} / {row}")
        mates[move] = row
    return batches


def rook_test(engine, roots, count, promoted=True):
    reset(engine)
    position(engine, 186)
    engine.ask("go movetime 1500" + (" searchmoves " + roots if roots else ""))
    lines = engine.collect("bestmove", 30)
    batches = check_batches(lines)
    rows = evaluate(lines, roots.split(), count)
    first = {r.line[0]: r for r in rows}
    expected = ROOK + "+" if promoted else ROOK
    excluded = ROOK if promoted else ROOK + "+"
    check(expected in first and excluded not in first, "Unexpected rook selection: " + str(rows))
    line = first[expected]
    check((line.unit, line.score, line.line[1]) == ("mate", 7, "1b2b"), line)
    if roots == SIX:
        check(set(first) == set(roots.split()) - {ROOK}, "Missing replacement: " + str(rows))
    print("PASS 186", roots or "unrestricted", "batches", batches, "PV", *line.line, flush=True)


def silver_test(engine, advance):
    # Same silver, origin and destination in both cases. At the original
    # position both moves mate immediately. Two plies into a legal variation
    # only the promoted silver mates immediately. The plain silver allows
    # the king to escape to 2h, and its distinct mate in three must remain.
    reset(engine)
    engine.ask("position sfen " + MIX + (" moves P*7d 2h3g" if advance else ""))
    engine.ask("go movetime 600 searchmoves 4i3h 4i3h+")
    lines = engine.collect("bestmove", 15)
    check_batches(lines)
    rows = evaluate(lines, ["4i3h", "4i3h+"], 2 if advance else 1)
    check((rows[0].unit, rows[0].score, rows[0].line) == ("mate", 1, ["4i3h+"]), rows)
    if advance:
        check((rows[1].unit, rows[1].score, rows[1].line[:2]) ==
              ("mate", 3, ["4i3h", "2i2h"]), rows)
    print("PASS silver", "distinct mates kept" if advance else "identical one-ply mates merged")


def terminal(engine, infinite):
    # Check the sign-only USI mate score directly, including its timing.
    position(engine, 193)
    engine.ask("go infinite" if infinite else "go movetime 200")
    lines = []
    if infinite:
        # Require a usable PV before stop. Distinguish informational strings
        # printed during setup from the terminal row consumed by ShogiHome.
        deadline = time.monotonic() + limit(3)
        while not any(" pv " in text for text in lines):
            left = deadline - time.monotonic()
            check(left > 0, "No terminal PV before stop")
            lines.extend(engine.collect("info", left / limit(1)))
        try:
            early = engine.inbox.get(timeout=limit(0.08))
        except queue.Empty:
            early = ""
        check(early is not None and not early.startswith("bestmove"), "Early bestmove in go infinite")
        if early:
            engine.record.append("< " + early)
            lines.append(early)
        engine.ask("stop")
    lines.extend(engine.collect("bestmove", 10))
    rows = [s for s in lines if s.startswith("info ") and " pv " in s]
    check(len(rows) == 1, "Expected one terminal PV: " + str(rows))
    row = rows[0]
    check(" score mate - " in row and row.endswith(" pv resign"), row)
    check(" multipv " not in row or " multipv 1 " in row, row)
    check(lines[-1] == "bestmove resign", lines[-1])
    print("PASS 193", "infinite/stop" if infinite else "fixed", row, "/", lines[-1])


def before_mate(engine):
    position(engine, 192)
    engine.ask("go movetime 400")
    lines = engine.collect("bestmove", 15)
    row = evaluate(lines, [], 5)[0]
    check((row.unit, row.score, row.line) == ("mate", 1, ["3e3c"]), row)
    print("PASS 192 mate in one remains playable")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    cli.add_argument("--logs", type=Path)
    args = cli.parse_args()
    e = Session(args.engine.resolve(strict=True), args.logs)
    try:
        e.start()
        identity(e)
        rook_test(e, "", 5)
        rook_test(e, SIX, 5)
        for roots in ("2h2b 2h2b+", "2h2b+ 2h2b"):
            rook_test(e, roots, 1)
        rook_test(e, "2h2b", 1, promoted=False)
        silver_test(e, False)
        silver_test(e, True)
        reset(e)
        before_mate(e)
        terminal(e, True)
        # Go back one move and play it again without clearing engine state.
        before_mate(e)
        terminal(e, False)
        e.save("display", False)
    except Exception:
        e.save("display", True)
        raise
    finally:
        e.finish()


if __name__ == "__main__":
    main()
