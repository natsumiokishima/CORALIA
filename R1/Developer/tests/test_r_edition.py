# SPDX-License-Identifier: GPL-3.0
"""R1 Edition integration. Verify GUI analysis, AddOn alias, and restricted roots."""
import sys
from pathlib import Path
from verify import Session, check, parse, evaluate, check_addon, BLOCK
from test_defense034 import AFTER_212, GAME, search
from test_display import BRANCH

def main(path):
    e = Session(path, None)
    try:
        check_addon(e.start(dict(Threads=4, USI_Hash=64, BookFile='no_book', USI_OwnBook='false', MultiPV=5, ConsiderationMode='true', PvInterval=0)))
        for pos in [GAME, AFTER_212]:
            data = search(e, 5, pos)
            pv = evaluate(data, [], 4)
            check([(p.unit, p.score) for p in pv] == [('mate', -4), ('mate', -4), ('mate', -2), ('mate', -2)], pv)
            check([p.line[0] for p in pv[:2]] == ['6f6g', '6f7f'] and data[-1].split()[1] == '6f6g', pv)
        print('PASS ConsiderationMode, four workers, depth 18, history and SFEN')
        pos = 'position sfen ' + BLOCK + ' moves ' + ' '.join(BRANCH[:7])
        data = search(e, 5, pos, 'go movetime 500')
        pv = evaluate(data, [], 5)
        check(pv[0].line == ['3e3c'] and pv[0].unit == 'mate' and (pv[0].score == 1) and (data[-1].split()[1] == '3e3c'), pv)
        print('PASS ConsiderationMode, one-ply mate, four secondary rows')
        data = search(e, 5, 'position startpos', 'go depth 6 searchmoves 7g7g')
        check(data[-1] == 'bestmove resign' and (not any((r and (r.unit == 'mate' or r.line != ['resign']) for r in map(parse, data)))), data[-4:])
        print('PASS invalid restriction never becomes unrestricted or a mate score')
        for enabled in ['false', 'true']:
            e.ask('setoption name CORALIA AddOn value ' + enabled)
            data = search(e, 1, 'position startpos', 'go depth 6 searchmoves 7g7g')
            check((data[-1] == 'bestmove resign') == (enabled == 'true'), data[-1])
        print('PASS spaced AddOn spelling and stock fallback when disabled')
    finally:
        e.finish()
if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
