#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""[CORALIA 1.0β2] 追加40局から、初回に無駄合だけが残る３局面の投了表示を検証。"""
import argparse
from pathlib import Path
import queue
import time

from runtime import limit
from verify import BLOCK, Entry, HIDDEN_BLOCKS, Session, check, evaluate, parse

# N第20局・R第２局・N第16局。途中図だけでなく、初手からの履歴を渡す。
N20 = (
    "position startpos moves 2g2f 3c3d 7g7f 4c4d 2f2e 2b3c 7i7h 3a4b 3i4h 4a3b 3g3f 4b4c 5i6h "
    "9c9d 4i5h 8c8d 8h7g 5c5d 4h3g 6a5b 4g4f 8d8e 6h7i 7c7d 3g2f 3c4b 2e2d 8e8f 8g8f 2c2d "
    "2f1e 4b8f 7g8f 8b8f P*8g 8f7f 1e2d P*8f P*7g 7f4f 2d3e 3d3e 2h2a+ 5a6b N*8c 8f8g+ 7h8g "
    "P*8h 8c7a+ B*6e S*7f 4f4i+ 5h5i 8h8i+ 7i8i 4i2i 2a6a 6b5c 7f6e 5c4b P*8h N*7e P*2e P*2d "
    "B*5f 2i2h B*4f 2h3i 2e2d 7e8g+ 8h8g N*4e 5f4e 4d4e P*4d 4c3d N*2f S*5a 2f3d 4b3c S*4b "
    "3c3d 4b5a S*4a S*4h 3i2i 3f3e 3d2e 4f9a+ N*7c 2d2c+ 3b2c 4d4c+ 7c6e 6i7h B*1e P*2f 1e2f "
    "L*2h P*2g 2h2g 2i2g 4c5b L*7f 6a6c 6e7g 8i8h 2c2d N*3g 2e1d 5b4a S*3f S*3c 7g8i+ 8h8i "
    "P*2c P*7g P*8h 8i8h P*6d 9a6d P*8f 3c2d+ 2c2d 1g1f 3f3g+ G*1e 2f1e 1f1e 1d2e G*1f 2g1f "
    "B*5b N*4c 5b4c+ 2e3e P*3f 1f3f 6d5c 3e4f 6c6f"
)
R2 = (
    "position startpos moves 2g2f 3c3d 7g7f 8c8d 2f2e 8d8e 6i7h 4a3b 2e2d 2c2d 2h2d 8e8f 8g8f "
    "8b8f 2d3d 2b3c 5i5h 5a4a 3d3c+ 2a3c B*7g 8f8h+ 7i8h R*2g P*2h 2g2e+ 7g6f 3a4b 8i7g 4a5b "
    "9g9f 6a7b R*8e 2e8e 7g8e R*2e P*8f 2e2d 9f9e 7a8b 3g3f P*8d 8e9c 8b9c 4i3h 9c8b 9e9d "
    "P*9e 3f3e 9a9d 3e3d 2d3d R*2a P*2g P*3f 3d3f 2i3g 3f6f 6g6f B*1b 2a8a+ 7b7a R*7b 7a7b "
    "8a7b B*6b 7h6h 8b7a 7b8a N*5e N*2d 5e6g+ 6h6g R*7h G*6h 7h8h+ 5g5f 3b2c 2d1b+ 8h9i 6g7g "
    "1a1b N*8c S*7b 8a9b 7b8c 9b8c N*4d S*7b L*8b B*6a 5b4a 8c9d 4d5f 6h7h N*2f L*7i 2f3h+ "
    "3i3h 5c5d 7b7a 6b3e 4g4f 2g2h+ 3h4g P*3f 4g5f 3e4f S*5g 4f5g+ 5h5g 3f3g+ N*4i S*5e 5f6e "
    "3c4e 5g6g N*5c 7f7e 5c6e 6f6e S*8h N*5h 8h7g+ 6g7g 9i9g N*8g G*9f 7a6b+ 9g8f 7g6h 3g4g "
    "6b5b 4a3b S*6g G*5g 6h6i 5g5h 6g5h 4g5h 6i5h 8f5f P*5g N*6f 5h6h 6f7h+ 7i7h S*6g 6h7i "
    "G*6h 7i8i 6g7h 8i9i L*9h 9i9h 9f8g 9h9i 5f9f"
)
N16 = (
    "position startpos moves 2g2f 4a3b 6i7h 8c8d 2f2e 8d8e 3i3h 7a7b 9g9f 1c1d 5i5h 9c9d 3g3f "
    "8e8f 8g8f 8b8f 2i3g 8f8b P*8g 6a5b 2e2d 2c2d 2h2d P*2c 2d2i 3c3d 7g7f 6c6d P*2d 2c2d "
    "2i2d P*2c 2d3d 5a4b 3g4e 4c4d 3d4d 3b4c 4d4c+ 4b4c 8h2b+ 3a2b G*3d 4c3d B*1f 3d4e 1f5b+ "
    "4e5d 5g5f 5d4d 4g4f P*4c 5b4b 2a3c 4b3b 2b1c P*2d 1c2d 3b2c N*6c 2c2d G*3d S*4e 3d4e "
    "4f4e 4d5d 2d3c 6d6e G*4g 5d6d 3c1a 6d7d 9f9e 9d9e 1a7g P*3g 4g3g P*8d 7f7e 7d8c 8g8f "
    "7c7d 8f8e 7d7e N*8f S*7d 8e8d 8c8d P*9b 9a9b P*9c 9b9c P*9d 7e7f 7g7f 8d7c P*7e 7d7e "
    "G*7d 7c6b 7d7e 6b5a 9d9c+ 8a9c L*8d 8b9b 7e6d P*7g 8i7g B*1c L*4f 5a4a 4e4d 4c4d 7f6e "
    "P*7f 6e9b 7f7g+ R*1a 1c3a 4f4d P*4b 9b6e R*3d 4d4b+ 4a4b S*4c 4b5a 4c3d P*2a 1a2a+ P*4a "
    "2a3a 7g6g 7h6g L*4b B*3c 7b7c R*7a N*6a 6d6c"
)

# 探索途中で最後の無駄合を除外したときと同じ USIEngine::to_cp(VALUE_MIN_EVAL)。
RESIGN = Entry(1, "cp", -35281, ["resign"])
CASES = (
    ("N20/141", N20, {"G*5f", "S*5f"}),
    ("R2/158", R2, {p + "*9" + r for p in "BGNLP" for r in "gh"}),
    ("R2/160", R2 + " P*9g 9f9g", {p + "*9h" for p in "BGNL"}),
)


def before_stop(engine):
    # PV 受信後もしばらく待ち、直後に bestmove まで返す誤りを検出する。
    lines = []
    deadline = time.monotonic() + limit(5)
    seen = False
    while time.monotonic() < deadline:
        try:
            line = engine.inbox.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            break
        check(line is not None, "Engine exited during go infinite")
        engine.record.append("< " + line)
        lines.append(line)
        check(not line.startswith("bestmove"), "Before stop: " + line)
        if not seen and parse(line):
            check(parse(line) == RESIGN, line)
            seen = True
            deadline = time.monotonic() + limit(0.1)
    check(seen, "No scored pv resign before stop")
    engine.ask("stop")
    return lines


def search(engine, position, width, command):
    engine.ask(f"setoption name MultiPV value {width}")
    engine.ask("isready")
    startup = engine.collect("readyok")
    check(not any(s.startswith("bestmove") or parse(s) for s in startup), startup)
    engine.ask("usinewgame")
    engine.ask(position)
    engine.ask(command)
    lines = before_stop(engine) if command == "go infinite" else []
    lines.extend(engine.collect("bestmove", 10))
    return lines


def rows(lines):
    # score のない PV も見逃さない。診断出力は候補に数えない。
    return [parse(s) for s in lines if s.startswith("info ") and
            not s.startswith("info string ") and " pv " in s]


def controls(engine):
    # N第20局から仮に２手進めた詰み上がり。合法手ゼロの表示を維持する。
    lines = search(engine, N20 + " G*5f 6f5f", 5, "go movetime 250")
    check(rows(lines) == [Entry(1, "mate", "-", ["resign"])], lines)
    check(lines[-1] == "bestmove resign", lines[-1])

    # N第16局の必至では、投了のほか第２～５候補に実際の着手を残す。
    lines = search(engine, N16, 5, "go movetime 250")
    final = evaluate(lines, [], 5)
    check(lines[-1] == "bestmove resign" and final[0].line == ["resign"], final)
    check(all(r.unit == "cp" and r.score == -35553 for r in final), final)
    check(all(len(r.line) == 2 for r in final[1:]), final)

    # 185手後は玉の逃げ道がある。初手指定だけで対象が尽きても全合法手の
    # 無駄合とはしない。深さ指定では初回の判定量が実行速度に依存しない。
    command = "go depth 3 searchmoves G*2g"
    lines = search(engine, "position sfen " + BLOCK, 5, command)
    check(not rows(lines) and lines[-1] == "bestmove resign", lines)
    lines = search(engine, "position sfen " + BLOCK, 5, command + " 2c1b")
    evaluate(lines, ["2c1b"], 1)
    print("PASS checkmate, hisshi and two searchmoves controls")


def suite(engine):
    engine.start(dict(CORALIA_AddOn="true", Threads=4, USI_Hash=64, USI_OwnBook="false",
                      BookFile="no_book", USI_Ponder="false", ResignValue=99999,
                      MaxMovesToDraw=320, NetworkDelay=0, NetworkDelay2=0))
    for name, position, blocks in CASES:
        for width, command in ((1, "go movetime 250"), (5, "go movetime 5000"), (5, "go infinite")):
            lines = search(engine, position, width, command)
            pre = [HIDDEN_BLOCKS.match(s) for s in lines if s.startswith("info string BLOCKTEST terminal ")]
            check(len(pre) == 1 and pre[0] and set(pre[0][1].split()) == blocks,
                  (name, command, "initial exclusions", lines[:5]))
            check(rows(lines) == [RESIGN] and lines[-1] == "bestmove resign",
                  (name, command, "expected one cp resign PV and bestmove resign", lines))
            print(f"PASS {name} MultiPV {width} {command}", flush=True)
    controls(engine)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("--logs", type=Path)
    args = parser.parse_args()
    engine = Session(args.engine.resolve(strict=True), args.logs, trace=True)
    try:
        suite(engine)
        engine.save("only_blocks", False)
    except Exception:
        engine.save("only_blocks", True)
        raise
    finally:
        engine.finish()
