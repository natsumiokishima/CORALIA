# SPDX-License-Identifier: GPL-3.0
"""Test the actual fourth occurrence and distinguish a nonchecking cycle."""
from pathlib import Path
from verify import Session,check,parse
import sys

def main():
    engine=Session(Path(sys.argv[1]).resolve(strict=True),None)
    engine.start()
    try:
        # The first position is already in check. On the twelfth ply Black
        # would give the sixth consecutive check and recreate it a fourth time.
        for check_cycle in [True,False]:
            rook="R8" if check_cycle else "2R6"
            pos="k8/9/"+rook+"/9/9/9/9/9/8K w r2b4g4s4n4l18p 1"
            cycle=(["9a8a","9c8c","8a9a","8c9c"] if check_cycle else
                   ["9a8a","7c6c","8a9a","6c7c"])
            alternative="8c7c" if check_cycle else "6c5c"
            for rep in [2,3,4]:
                engine.ask("isready");engine.collect("readyok");engine.ask("usinewgame")
                engine.ask("position sfen "+pos+" moves "+" ".join((cycle*(rep-1))[:-1]))
                engine.ask("go depth 4 searchmoves "+cycle[-1]+" "+alternative)
                result=engine.collect("bestmove")
                observed={parse(l).line[0] for l in result if parse(l)}
                expected={alternative}
                if rep<4 or not check_cycle: expected.add(cycle[-1])
                check(expected==observed, (check_cycle,rep,expected,observed))
                check(result[-1].split()[1] in expected,"Bad bestmove")
                print("PASS", "checking" if check_cycle else "quiet", "occurrence",rep, sorted(observed))
    finally:
        engine.finish()
if __name__=="__main__": main()
