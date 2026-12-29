# SPDX-License-Identifier: GPL-3.0
"""A confirmed root exclusion must survive partial searches, stop and bestmove."""
import argparse
import re
import time
from pathlib import Path
from runtime import limit
from verify import BLOCK, HIDDEN_BLOCKS, Session, check, check_addon, parse
from test_infinite_blocks import G157

# BLOCK is after 185. All 20 interpositions are ineffective, two king moves remain.
BLOCKS = {p+"*2"+r for p in "PLNSG" for r in "defg"}
KINGS = ["2c1b", "2c1c"]
COUNT = re.compile(r"^info string BLOCKEND ordinary (\d+) work (\d+)")

def analyze(lines, expected):
    hidden, final, used = set(), [], None
    for line in lines:
        mt = HIDDEN_BLOCKS.search(line)
        if mt:
            hidden.update(mt[1].split())
            check(hidden <= expected, "Effective move excluded: "+line)
        mt = COUNT.search(line)
        if mt:
            used = int(mt[1])+int(mt[2])
        row = parse(line)
        if not row or not row.line:
            continue
        check(row.line[0] not in hidden, "Reappeared after exclusion: "+line)
        if row.rank == 1:
            final.clear()
        final.append(row)
    best = lines[-1].split()[1]
    check(best not in hidden, "Excluded bestmove: "+lines[-1])
    moves = [row.line[0] for row in final]
    check(moves and moves[0] == best and best != "resign", "PV1/bestmove mismatch: "+str((moves,best)))
    check(not hidden.intersection(moves), "Stale final candidates: "+str(moves))
    check(len(set(moves)) == len(final) and [r.rank for r in final] == list(range(1,len(final)+1)),
          "Duplicate or missing rank: "+str(final))
    return hidden, moves, used

def search(e, name, command, require_full=False):
    e.record = e.header[:]
    infinite = command.startswith("go infinite")
    # This shorter draw horizon is a test fixture only. It makes the full proof
    # unavailable and exercises the fallback to the ordinary search at stop.
    e.ask("setoption name MaxMovesToDraw value "+("164" if infinite else "320"))
    e.ask("isready")
    e.collect("readyok")
    e.ask("usinewgame")
    e.ask("position sfen "+(G157 if infinite else BLOCK))
    start = time.monotonic()
    e.ask(command)
    lines = []
    if infinite:
        # Stop on the first actual exclusion, without waiting for all replies.
        until = start + limit(15)
        while True:
            text = e.inbox.get(timeout=max(0, until-time.monotonic()))
            check(text is not None and not text.startswith("bestmove"), "Stopped before stop")
            e.record.append("< "+text)
            lines.append(text)
            match = HIDDEN_BLOCKS.search(text)
            if match and match[1].strip():
                break
        e.ask("stop")
    lines += e.collect("bestmove", 15)
    elapsed = (time.monotonic()-start)*1000
    expected = {"P*4g", "G*4g"} if infinite else BLOCKS
    hidden, moves, used = analyze(lines, expected)
    if infinite:
        check(hidden and "P*5g" in moves, "No exclusion or effective block lost")
    else:
        check(set(moves) <= BLOCKS.union(KINGS), "Unexpected move: "+str(moves))
    if command.startswith("go nodes"):
        check(used is not None and 0 < used <= int(command.split()[2]), "Node limit: "+str(used))
    if require_full:
        check(hidden == expected and moves == KINGS, name+" incomplete: "+str((hidden,moves)))
    print(f"{name}: {elapsed:.2f} ms, excluded={len(hidden)}, nodes={used}, PV={moves}, best={moves[0]}", flush=True)
    e.save(name, False)

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("engine",type=Path)
    ap.add_argument("--logs",type=Path)
    args = ap.parse_args()
    e = Session(args.engine.resolve(strict=True),args.logs,trace=True)
    try:
        check_addon(e.start(dict(Threads=4, MultiPV=5, USI_Hash=64, USI_OwnBook="false",
                                 BookFile="no_book", PvInterval=50)))
        # A short budget can leave some moves undecided. Always check every
        # exclusion; require the full set independently with the larger budgets.
        for i in range(3):
            search(e, "time100-"+str(i+1), "go movetime 100")
        search(e, "time500", "go movetime 500", True)
        search(e, "nodes15000", "go nodes 15000")
        search(e, "nodes200000", "go nodes 200000", True)
        search(e, "infinite-stop", "go infinite searchmoves P*4g P*5g G*4g")
        print("PASS confirmed exclusions: movetime, nodes, infinite/stop, final PV and bestmove")
    except Exception:
        e.save("confirmed-failed", True)
        raise
    finally:
        e.finish()

if __name__ == "__main__":
    main()
