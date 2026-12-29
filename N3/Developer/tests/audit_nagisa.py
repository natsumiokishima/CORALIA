# SPDX-License-Identifier: GPL-3.0
"""Compare replay reports to the saved α2 sample; never use a position to guide engine choices."""
import argparse
import csv
from collections import Counter
from pathlib import Path

import cshogi as sh

from test_nagisa_games import rows, play, examine, setup
from verify import check


def read(file):
    with file.open(encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))


def key(r):
    return r["局"], r["手目"]


def previous(r, field):
    p = "α2追試1スレッド5秒 " if r["α2追試1スレッド5秒 USI"] else "α2初回 "
    return r[p + field]


def merit(sfen, attack, pv):
    """Recalculate captures and drops from each line, with promoted pieces valued as base pieces."""
    b = sh.Board(sfen)
    values = [0, 90, 315, 405, 495, 855, 990, 540]
    captures, drops = [0, 0], [[], []]
    first = 0
    for i, u in enumerate(pv.split()):
        m = b.move_from_usi(u)
        side = (i + int(not attack)) % 2
        captures[side] += values[b.piece_type(sh.move_to(m)) & 7]
        if sh.move_is_drop(m):
            v = dict(P=90, L=315, N=405, S=495, G=540, B=855, R=990)[u[0]]
            drops[side].append(v)
            if not i:
                first = v
        play(b, u)
    balance = captures[0] - captures[1]
    if attack:
        return balance, first, len(drops[0]), sum(drops[0])
    return balance, sum(drops[0]), len(drops[0]), captures[1], first, sum(drops[1]), len(drops[1])


def endings(r, result):
    b = sh.Board(r["SFEN"])
    for u in result["pv"].split():
        play(b, u)
    check(b.is_check(), key(r))
    replies = list(b.legal_moves)
    check(set(result["終端の応手"].split()) == {sh.move_to_usi(m) for m in replies}, key(r))
    for m in replies:
        b.push(m)
        mates = []
        for last in list(b.legal_moves):
            b.push(last)
            if b.is_check() and not list(b.legal_moves):
                mates.append(sh.move_to_usi(last))
            b.pop()
        print("reply", key(r), sh.move_to_usi(m), "mate in one", mates)
        check(mates, "Check endpoint " + str(key(r)))
        b.pop()
    return bool(replies)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("first", type=Path)
    ap.add_argument("retry", type=Path)
    ap.add_argument("--length", type=Path, help="Read extra 5-second checks for length differences.")
    ap.add_argument("--material", type=Path, help="Read or generate a final 5-second check for capture and drop differences.")
    ap.add_argument("--recheck", type=Path, help="Engine to generate --length instead of reading it.")
    args = ap.parse_args()
    src = rows()
    index = {key(r): r for r in read(args.first)}
    check(len(src) == len(index) == 448, "Incomplete first run")
    index.update({key(r): r for r in read(args.retry)})
    different = [r for r in src if r["区分"].startswith("詰み") and previous(r, "USI") !=
                 index[key(r)]["unit"] + " " + index[key(r)]["score"]]
    print("length recheck cases", len(different))
    if args.recheck:
        check(args.length, "Supply --length as the output path")
        from test_nagisa_games import HEADER
        engine = setup(args.recheck, "on")
        try:
            with args.length.open("x", encoding="utf-8-sig", newline="") as out:
                writer = csv.writer(out)
                writer.writerow([*HEADER, "前回のUSI", "旧版α2のUSI"])
                for r in sorted(different, key=lambda x: not bool(x["基準最上位の手"])):
                    prior = index[key(r)]
                    cur = examine(engine, r, "movetime 5000", True)
                    writer.writerow([*cur, prior["unit"]+" "+prior["score"], previous(r,"USI")])
                    out.flush()
        finally:
            engine.finish()
    if args.length:
        extra = read(args.length)
        check(set(map(key, extra)) == set(map(key, different)), "Unexpected length trial sample")
        index.update({key(r): r for r in extra})
    if args.material:
        from test_nagisa_games import HEADER
        mismatch = []
        for r in src:
            if not r["基準最上位の手"]:
                continue
            attack = r["区分"] == "詰み・攻め"
            if merit(r["SFEN"], attack, index[key(r)]["pv"]) != merit(r["SFEN"], attack, previous(r,"読み筋")):
                mismatch.append(r)
        if args.recheck:
            engine = setup(args.recheck, "on")
            try:
                with args.material.open("x", encoding="utf-8-sig", newline="") as out:
                    writer = csv.writer(out)
                    writer.writerow(HEADER)
                    for r in mismatch:
                        writer.writerow(examine(engine, r, "movetime 5000", True))
                        out.flush()
            finally:
                engine.finish()
        fresh = read(args.material)
        check(set(map(key,fresh)) == set(map(key,mismatch)), "Unexpected material trial sample")
        index.update({key(r): r for r in fresh})
    stats = Counter()
    for r in src:
        row = index[key(r)]
        check(row["最終PVと着手"] == "一致", key(r))
        stats[r["区分"], row["unit"]] += 1
        if row["unit"] == "mate":
            stats["endpoints with interpositions"] += int(endings(r, row))
        if not r["基準最上位の手"]:
            continue
        attack = r["区分"] == "詰み・攻め"
        same = row["bestmove"] in r["基準最上位の手"].split()
        length = previous(r, "USI") == row["unit"]+" "+row["score"]
        material = merit(r["SFEN"], attack, row["pv"]) == merit(r["SFEN"], attack, previous(r, "読み筋"))
        stats[r["区分"], "rank difference "+r["順位に差がある局面"], same, length, material] += 1
        if not (same and length and material):
            print("difference", key(r), "first, length, material match", same, length, material)
    print("comparison groups (side, rank difference, first, length, material)", stats)


if __name__ == "__main__":
    main()
