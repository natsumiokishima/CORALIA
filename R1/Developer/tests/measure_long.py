# SPDX-License-Identifier: GPL-3.0
import sys, csv
from pathlib import Path
import argparse
ap = argparse.ArgumentParser(description='Check four late positions three times, then increase the time if necessary.')
ap.add_argument('engine', type=Path)
ap.add_argument('out', type=Path)
ap.add_argument('--only198', action='store_true', help='Study only game 22, ply 198.')
args = ap.parse_args()
from test_rijin_games import setup, rows, examine, HEADER
src = rows()
eng = setup(args.engine, 'on')
try:
    with open(args.out, 'x', encoding='utf-8-sig', newline='') as f:
        w = csv.writer(f)
        w.writerow(HEADER)
        for key in ([('22', '198')] if args.only198 else [('22', '202'), ('24', '160'), ('47', '163'), ('22', '196')]):
            r = next((r for r in src if (r['局'], r['手目']) == key))
            for ms in [7500, 10000, 15000]:
                yes = 0
                for i in range(3):
                    result = examine(eng, r, 'movetime ' + str(ms), True)
                    w.writerow(result)
                    f.flush()
                    print(key, result[3:8], result[-4:], flush=True)
                    if result[5] == 'mate' and result[-2] == '一致' and (not result[-3]) and (result[-4] != '相違'):
                        yes += 1
                if yes == 3:
                    break
finally:
    eng.finish()
