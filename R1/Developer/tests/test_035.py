#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""CORALIA 0.3.5 regression tests, 20261225-215205 games.

python Developer/tests/test_035.py CORALIA.exe [--case tie|shorten|pv] [--logs DIR]
No external Python package required. Use the exact game histories so that
legitimate proof transfer and a change of variation can both be tested.
"""
import argparse
from pathlib import Path
from time import monotonic

from runtime import limit
from verify import Session, check, evaluate, parse

# [CORALIA 追加] 第1局116手目△２六角まで、第2局123手目▲３八飛まで。
G1_117 = " ".join((
    "position startpos moves 2g2f 4a3b 2f2e 8c8d 6i7h 8d8e 3i3h 5a5b 2e2d 2c2d 2h2d P*2c 2d2f 3c3d",
    "1g1f 1c1d 9g9f 9c9d 7g7f 8e8f 8g8f 8b8f 2f3f 3a4b 7f7e 8f3f 8h2b+ 3b2b 3g3f B*2h B*3g 2h3g+",
    "2i3g 2b3b B*7g 4c4d 7g4d 2a3c P*2d 2c2d R*2a 3b4c 4d5e 3d3e 7e7d P*4h 4i3i 6c6d 2a1a+ 3e3f L*4f",
    "4h4i+ 3h4i P*4d 4f4d 4c4d 5e4d 3f3g+ P*3d 3c4e 3d3c+ 4b5a 7h6h P*4h 4i5h 7a6b 7d7c+ 8a7c P*7d",
    "7c6e 1a2b 5b6c G*7c 6b7c 7d7c+ 6c7c P*7d 7c8c P*8d 8c7d P*7e 7d8e 8i7g 6e7g+ 6h7g R*8i S*8f",
    "8i8f+ 7g8f 8e8f N*7h 8f8e R*8f 8e7e 4d6f 7e7d 8d8c+ L*7a 3c4c P*8e 8c8d 7d6c 2b3c N*4a 4c5c",
    "4a5c 8f8e G*4i 5h4i 4h4i+ 3i4i S*4h 4i4h 3g4h 5i4h B*2f",
))
G2_124 = " ".join((
    "position startpos moves 2g2f 8c8d 6i7h 8d8e 2f2e 4a3b 9g9f 7a7b 3i3h 5a5b 2e2d 2c2d 2h2d P*2c",
    "2d2f 7c7d 7g7f 8e8f 8g8f 8b8f P*8g 8f8e 1g1f 1c1d 5i4h 3c3d 8h6f 7b7c 7i6h 8e8b 6f2b+ 3a2b 8i7g",
    "2b3c 6g6f 1d1e 6h6g 5b4b B*4f 6a5b 8g8f B*4d 2f2e 3d3e 1f1e 3c3d 2e2g 7d7e 1e1d 7c6d 1d1c+ 1a1c",
    "P*1d 1c1d 1i1d P*1c 2g1g 3e3f 1d1c+ 4d1g+ 2i1g 7e7f 6g7f P*1f B*1e 2a3c 6f6e 1f1g+ 6e6d 6c6d",
    "S*2a 3b3a L*3e 3f3g+ 4f3g 3d3e P*3d 2c2d 3d3c+ 4b3c P*3f 3e3f 3g6d 8b6b P*6c 6b6c 6d5e 3c3d",
    "P*6d 6c7c P*7d 7c7d 7f6e 7d7a 1c1d 3d2e 5e3c+ L*2b N*2c 3f2g+ 3c2d 2e1f 1e3g N*3f 4h5h 1g2h",
    "1d1e 1f1g 2d3e P*2f 3h2g 2h2g 3e3f R*2i P*1i 2i2h+ 3g2h 1g2h R*1h 2h2i S*3h 2g3h 1h3h",
))
G1_119 = G1_117 + " P*3g 4e3g+"
G2_126 = G2_124 + " 2f2g+ 3f2g"
SILVER = "S*1g 3h3i"
BISHOP = "B*1g 2g1h"


def reset(engine, count=1):
    engine.ask(f"setoption name MultiPV value {count}")
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")


def search(engine, position, command, count=1):
    engine.ask(position)
    engine.ask(command)
    lines = engine.collect("bestmove", 120)
    return evaluate(lines, [], count)


def expect_cp(rows, expected):
    actual = [" ".join(row.line) for row in rows]
    check(actual == expected, f"Expected PVs {expected}, got {actual}")
    check(all(row.unit == "cp" and row.score < 0 for row in rows),
          f"Expected losing cp, got {rows}")


def tie(engine):
    # 初手を限定せず、１手詰３筋を１筋に減らせる２択を調べる。
    reset(engine, 2)
    rows = search(engine, G2_126, "go depth 32", 2)
    expect_cp(rows, [SILVER, BISHOP])
    check(rows[0].score == rows[1].score, f"Expected equal evaluations, got {rows}")
    # 次は比較基準を個別に試す。指定順、確定した表示枠数に左右されない。
    for moves in ("B*1g S*1g", "S*1g B*1g"):
        reset(engine, 2)
        rows = search(engine, G2_126, "go depth 6 searchmoves " + moves, 2)
        expect_cp(rows, [SILVER, BISHOP])
    reset(engine)
    expect_cp(search(engine, G2_126, "go depth 6 searchmoves B*1g"), [BISHOP])
    # 同じ歩を打ち、３筋とも残す。駒の使用まで等しいので着手先で決まる。
    squares = ["P*1a", "P*1c", "P*2d"]
    for moves in (squares, squares[::-1]):
        reset(engine, 3)
        rows = search(engine, G2_126, "go depth 6 searchmoves " + " ".join(moves), 3)
        actual = [r.line[0] for r in rows]
        check(actual == squares, f"Expected square order {squares}, got {actual}")
    print("PASS tie: silver before bishop, restricted roots and square order")


def until_mate(engine, position, head, target):
    # 時間切れを不詰とせず、証明の到着で stop。時刻はテストが固まらないための上限。
    engine.ask(position)
    engine.ask("go infinite")
    deadline = monotonic() + limit(45)
    lines = []
    while True:
        left = deadline - monotonic()
        check(left > 0, f"Did not reach {head} mate {target}: {lines[-4:]}")
        packet = engine.collect("info", left / limit(1))
        check(not any(s.startswith("bestmove ") for s in packet),
              f"Unexpected bestmove before stop: {packet}")
        lines.extend(packet)
        row = parse(packet[-1])
        if row and row.rank == 1 and row.unit == "mate" and row.score == target and row.line[:1] == [head]:
            break
    engine.ask("stop")
    lines.extend(engine.collect("bestmove", 30))
    final = evaluate(lines, [], 1)[0]
    check((final.unit, final.score, final.line[0]) == ("mate", target, head),
          f"Expected {head} mate {target} after stop, got {final}")
    reported = [r for r in map(parse, lines) if r and r.rank == 1]
    reached = next(i for i, r in enumerate(reported) if r.unit == "mate" and r.score == target)
    check(all(r.unit == "mate" and r.score == target for r in reported[reached:]),
          f"Lost mate {target} before bestmove: {reported[reached:]}")
    return reported


def shorten(engine):
    # 通常探索が先行する深さでも、２手先の読みは再検証してから使う。
    reset(engine)
    initial = search(engine, G1_117, "go depth 16")[0]
    continuation = until_mate(engine, G1_119, "3c3g", -12)
    # 14手の読み筋が得られたとき、深さ16の時点で詰みが未証明でも、
    # 119手目で最初に証明・表示する詰みが16手や14手に延びないこと。
    first_mate = next(r for r in continuation if r.unit == "mate")
    print(f"  depth 16 at ply 117: {initial}, first mate at ply 119: {first_mate}")
    if len(initial.line) == 14 and initial.line[:4] == ["P*3g", "4e3g+", "3c3g", "N*3f"]:
        check(first_mate.score == -12 and first_mate.line[0] == "3c3g",
              f"Expected first proof 3c3g mate -12 after 14-ply PV, got {first_mate}")
    else:
        print("  No matching 14-ply PV at depth 16. Checking confirmed proof transfer next.")

    # 先に全応手の証明を取得し、同じ棋譜を２手進める。初報から保持する。
    reset(engine)
    rows = until_mate(engine, G1_117, "P*3g", -14)
    check(rows[-1].line[:2] == ["P*3g", "4e3g+"],
          f"Expected P*3g 4e3g+ to test transfer, got {rows[-1]}")
    continuation = until_mate(engine, G1_119, "3c3g", -12)
    check(all(r.unit == "mate" and r.score == -12 for r in continuation),
          f"Expected retained mate -12 from first reply, got {continuation[:4]}")

    # 同じプロセス・同じ対局のまま、異なる局面で旧来の mate が漏れないこと。
    engine.ask("position startpos")
    engine.ask("go depth 4")
    lines = engine.collect("bestmove")
    evaluate(lines, [], 1)
    check(not any("score mate " in s or "hint inherited" in s for s in lines),
          f"Unrelated position reused a mate or hint: {lines}")
    print("PASS shorten: -14 to -12, stop, proof transfer and unrelated position")


def pv(engine):
    # 124手目で２手先の有効な受けまで表示。実際に進めた126手目と比較する。
    reset(engine)
    first = search(engine, G2_124, "go depth 32")
    expect_cp(first, ["2f2g+ 3f2g " + SILVER])
    next_rows = search(engine, G2_126, "go depth 32")
    expect_cp(next_rows, [SILVER])
    check(first[0].line[2:] == next_rows[0].line, f"PV mismatch: {first} vs {next_rows}")
    print("PASS pv: 2f2g+ 3f2g S*1g 3h3i, same defense when advanced")


def main():
    cases = {"tie": tie, "shorten": shorten, "pv": pv}
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    cli.add_argument("--case", choices=tuple(cases))
    cli.add_argument("--logs", type=Path)
    args = cli.parse_args()
    check(len(G1_117.split()) == 119 and len(G2_124.split()) == 126, "Bad game input")
    engine = Session(args.engine.resolve(strict=True), args.logs, trace=True)
    name = "035" if not args.case else "035-" + args.case
    try:
        engine.start({"Threads": 1, "USI_Hash": 64, "ResignValue": 99999, "PvInterval": 0,
                      "USI_OwnBook": "false", "BookFile": "no_book"})
        for case in ([args.case] if args.case else cases):
            print("Testing", case, flush=True)
            cases[case](engine)
        engine.save(name, False)
    except Exception:
        engine.save(name, True)
        raise
    finally:
        engine.finish()


if __name__ == "__main__":
    main()
