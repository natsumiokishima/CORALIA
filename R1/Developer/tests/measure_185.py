# SPDX-License-Identifier: GPL-3.0
"""Measure cold block185 responses without CORALIA_TRACE. Writes all trials, including misses."""
import argparse, csv, time
from pathlib import Path
from verify import Session, check, parse, BLOCK
from collections import defaultdict

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('engine', type=Path)
    ap.add_argument('csv', type=Path)
    ap.add_argument('--runs', type=int, default=10)
    args = ap.parse_args()
    with args.csv.open('w', newline='', encoding='utf-8-sig') as f:
        w = csv.writer(f)
        w.writerow('threads multipv ms run elapsed_ms first_mate_ms bestmove unit score roots correct over_ms'.split())
        for th in [1, 4]:
            s = Session(args.engine.resolve(strict=True), None, trace=False)
            try:
                s.start(dict(Threads=th, USI_Hash=64, USI_OwnBook='false', BookFile='no_book', PvInterval=300))
                for n in [1, 5]:
                    s.ask('setoption name MultiPV value ' + str(n))
                    fit = defaultdict(list)
                    for i in range(args.runs):
                        for ms in [100, 200, 500]:
                            s.ask('isready')
                            s.collect('readyok')
                            s.ask('usinewgame')
                            s.ask('position sfen ' + BLOCK)
                            start = time.perf_counter()
                            s.ask('go movetime ' + str(ms))
                            group = []
                            first = None
                            while True:
                                value = s.inbox.get(timeout=10)
                                dt = round((time.perf_counter() - start) * 1000, 3)
                                check(value is not None, 'unexpected termination')
                                if value.startswith('bestmove '):
                                    best = value.split()[1]
                                    break
                                r = parse(value)
                                if not r:
                                    continue
                                if r.rank == 1:
                                    group = []
                                    if first is None and r.unit == 'mate':
                                        first = dt
                                group.append(r)
                            roots = [r.line[0] for r in group if r.line]
                            valid = bool(best == '2c1b' and roots == ['2c1b', '2c1c'][:n] and all((r.unit == 'mate' and len(r.line) == -r.score for r in group)))
                            a = group[0] if group else None
                            fit[ms].append(valid)
                            w.writerow([th, n, ms, i + 1, dt, first, best, a.unit if a else '', a.score if a else '', ' '.join(roots), int(valid), max(0, round(dt - ms, 3))])
                            f.flush()
                    print('threads', th, 'MultiPV', n, [(ms, sum(v), len(v)) for ms, v in fit.items()], flush=True)
            finally:
                s.finish()
if __name__ == '__main__':
    main()
