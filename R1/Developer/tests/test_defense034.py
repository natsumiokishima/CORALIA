#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Verify that MultiPV only limits the displayed defenses, not the proof."""
import argparse
from pathlib import Path

from verify import Session, check, evaluate, expect_mates, parse

# [CORALIA 追加] 20261225-130847 第2局、212手目△５七角まで。全履歴を再現する。
GAME = " ".join((
    "position startpos moves 2g2f 8c8d 2f2e 8d8e 9g9f 4a3b 6i7h 7a7b 3i3h 5a5b 4g4f 8e8f 8g8f 8b8f",
    "3h4g 8f8b P*8g 7c7d 1g1f 7d7e 3g3f 3c3d 2e2d 2c2d 2h2d P*2c 2d2e P*8f 8g8f 8b8f 5i5h 8f8d P*8g",
    "6a6b 2i3g 1c1d 4i4h 8a7c 7g7f 7e7f 2e7e 2b8h+ 7i8h 8d8e 7e7f P*7e 7f6f 8e8d 8g8f B*2h 8f8e",
    "8d4d B*8b 2h1i+ 8b9a+ L*2f P*7d 4d7d 9a9b P*8c L*8d 2f2g+ 8d8c+ 7b6a 8c7c 6b7c 3g4e 2g3g N*6e",
    "3a4b 4h3g 1i3g 6e7c 7d7c G*3h 7c7b 9b8c 3g2f L*7d N*7f 3h4h 7f8h+ 7h8h L*6d N*6e 7b6b 7d7a+",
    "S*7b 7a6a 7b6a P*2b 6d6e 6f6e G*6h 5h6h 2f4h 6e7e P*7d 8c7d L*7a P*7c G*6d 2b2a+ 6d7d 7e7d",
    "4h4g L*5f N*6d S*6e 6d5f 6e5f 4g4f N*5e L*7e 8i7g B*9b 7d7e 9b5f 2a3a 3b3a P*4d 5f4e 4d4c+",
    "4b4c 5e4c+ 5b4c P*4d 4c4d L*4g N*7f 7e7f 4f4g N*5i 4g4h N*5f 4d3c G*4d 3c2b P*2d N*3c S*4c",
    "S*3b 2d2c+ 3b2c P*2d 2c2d 4c3d 4e3d 4d3d S*2c 3d2c 2b2c S*3e P*3d 3e2d 2c2d B*4f L*3e 7f7d",
    "6c6d 3f3e P*4e 4f5e S*5h L*2f P*2e 6h7h 4h5i 7h8g 5h6g 8g9g P*8f 5e3c+ 2d3c G*4d 3c3b S*3c",
    "3b4a P*4b 4a5a N*7i G*6c 4b4a+ 3a4a 4d5c 6c5c P*4b 4a3a 5f6d 5c6d 7c7b+ 7a7b P*6c 6d6c 4b4a+",
    "3a4a 7d7b+ 6b7b 3c4b 4a4b L*5f 6g5f+ 5g5f 7b7g+ 8h7g S*8h 9g8h 5i7g 8h7g N*6e 7g6f B*5g",
))

AFTER_212 = "position sfen 3sk3l/5g3/p2g5/6p1p/1P1n1pPp1/Pp1KP2LP/4b4/9/L1N6 b RB2Sr2gs2nl7p 213"
# 後手の持ち駒を金1枚に変える。☗５五玉なら☖５四金の詰みだが、☗７六玉にはその筋がない。
ESCAPE = AFTER_212.replace("r2gs2nl7p", "g")


def search(engine, count, position=GAME, command="go depth 18"):
    engine.ask(f"setoption name MultiPV value {count}")
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    engine.ask(position)
    engine.ask(command)
    return engine.collect("bestmove", 15)


def suite(engine):
    engine.start({"Threads": 1, "USI_Hash": 64, "USI_OwnBook": "false", "BookFile": "no_book", "ResignValue": 99999})
    expected = []
    for count in range(1, 6):
        lines = search(engine, count)
        n = min(count, 4)
        rows = evaluate(lines, [], n)
        expect_mates(rows, [-4, -4, -2, -2][:n])
        check(rows[:len(expected)] == expected, f"MultiPV={count}: inconsistent lines {rows}")
        expected = rows
    check({r.line[0] for r in expected[:2]} == {"6f7f", "6f6g"}, expected)
    check({r.line[0] for r in expected[2:]} == {"6f6e", "6f5e"}, expected)
    # 0.3.5 では両方４手、駒取りなし、攻め金２枚、受けの駒打ちなし。
    # 旧版の生成順（７六が先）から、着手先の符号順（６七が先）に変わる。
    check([x.line for x in expected[:2]] == [
        ["6f6g", "G*6h", "6g7f", "G*7e"],
        ["6f7f", "G*7e", "7f6g", "G*6h"]], expected)
    direct = evaluate(search(engine, 5, AFTER_212), [], 4)
    check(direct == expected, direct)
    print("PASS history and SFEN: same ranking, PV and bestmove, MultiPV 1..5")
    # The former per-solver ply and node controls are gone. Exercise a
    # shared USI node budget and an actual escape as independent controls.
    for lines in [search(engine, 1, AFTER_212, "go nodes 1"),
                  search(engine, 1, ESCAPE, "go depth 7")]:
        rows = [row for row in map(parse, lines) if row]
        check(rows and all(r.unit == "cp" for r in rows), lines)
        check(lines[-1].split()[1] != "resign", lines)
    # A single forced line reaches depth 7 before the mate thread has
    # reliably been scheduled. Give the solver its own time to respond.
    forced = evaluate(search(engine, 1, ESCAPE, "go movetime 100 searchmoves 6f5e"), ["6f5e"], 1)
    expect_mates(forced, [-2])
    print("PASS defense incomplete proof and escapable position")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    cli.add_argument("--logs", type=Path)
    args = cli.parse_args()
    engine = Session(args.engine.resolve(strict=True), args.logs)
    try:
        suite(engine)
        engine.save("defense034", False)
    except Exception:
        engine.save("defense034", True)
        raise
    finally:
        engine.finish()


if __name__ == "__main__":
    main()
