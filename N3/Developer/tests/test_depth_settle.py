# SPDX-License-Identifier: GPL-3.0
"""Recheck the equal-length defensive PVs with four regular threads."""
import argparse
from pathlib import Path
from test_defense034 import AFTER_212, GAME, search
from verify import Session, check, check_addon, evaluate, expect_mates

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("engine", type=Path)
    ap.add_argument("--logs", type=Path)
    args = ap.parse_args()
    e = Session(args.engine.resolve(strict=True), args.logs)
    try:
        check_addon(e.start(dict(Threads=4, USI_Hash=64, USI_OwnBook="false",
                                 BookFile="no_book", ResignValue=99999)))
        reference = None
        # Reinitialize the engine between searches, vary display width in both
        # directions and alternate between full history and the same board.
        for i, width in enumerate((5, 1, 3, 5, 2, 4)):
            lines = search(e, width, AFTER_212 if i%2 else GAME, "go depth 18")
            n = min(width, 4)
            rows = evaluate(lines, [], n)
            expect_mates(rows, [-4, -4, -2, -2][:n])
            if reference is None:
                check([r.line for r in rows[:2]] == [
                    ["6f6g", "G*6h", "6g7f", "G*7e"],
                    ["6f7f", "G*7e", "7f6g", "G*6h"]], rows)
                reference = rows
            check(rows == reference[:n], f"PV differed at width={width}: {rows}")
        print("PASS depth 18 with Threads=4, MultiPV 5/1/3/5/2/4, history, SFEN, PVs and bestmove")
        e.save("depth-settle", False)
    except Exception:
        e.save("depth-settle-failed", True)
        raise
    finally:
        e.finish()

if __name__ == "__main__":
    main()
