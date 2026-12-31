# SPDX-License-Identifier: GPL-3.0
"""CORALIA R1 Edition 1.0β2. Replay the affected games from the initial position.

python Developer/tests/test_alpha2.py CORALIA.exe --logs alpha2-logs
Use --infinite for a separate stop/last PV check. --ms is per position.
"""
import argparse
import time
from pathlib import Path
from verify import HIDDEN_BLOCKS, MOVE, Session, check, check_addon, parse
from runtime import limit

# Game and ply in 20261227-030112. No names or engine output are required.
# Expected bestmove, signed effective mate distance, unavailable root blocks.
CASES = {
    "47.167": ("2a2c", 5, ()),
    "3.137": ("5a7c", 3, ()),
    "1.157": ("P*5g", -10, ("P*4g", "G*4g")),
    "36.138": ("1c2d", -12, ("P*1d", "R*1d", "N*1d")),
    "53.193": ("P*9e", -8, ("P*9f",)),
}
HISTORY = {
    "1.157": (
        "2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 9g9f 7a7b 3i3h 5a5b 2e2d 2c2d 2h2d P*2c "
        "2d2f 7c7d 1g1f 1c1d 7g7f 8e8f 8g8f 8b8f P*8g 8f8e 5i4h 3c3d 8h6f 2b6f "
        "6g6f 8a7c B*5f B*4d 2f4f 4d5e 8i7g 5e4f 7g8e 4f5e 8e7c+ 7b7c 7f7e 7c6b "
        "7e7d N*2f 7d7c+ 5e7c 5f8c+ P*7g 7h6h R*8i R*8a 6a5a 6h6i 8i9i+ N*7d 7g7h+ "
        "6i7h P*7g 7d6b+ 7c6b 8c7b 4c4d S*8h 9i9h 8h7g 2f3h+ 4h3h S*6g 7h8h 9h9i "
        "N*8i 5b4c 8a9a+ 4c3c L*2h L*4e 3g3f N*2d 2h2d 2c2d 9a8b 4e4g+ 3h4g P*7f "
        "7g7f 6g7f+ 7b6b 5a6b 8b6b 7f6f 4g3h B*6d L*3g 6f5g P*4h 9i9f P*5h S*2f "
        "N*8f 9f8f 8g8f N*4f 3h3i 4f5h+ B*7f 5h4i 3i4i L*4e G*5h G*6f N*3e 6f7f "
        "5h5g 3d3e 3f3e N*4b 3e3d 3c2c 3d3c+ 2a3c 3g3c+ 2c3c P*3d 4b3d S*2a B*8d "
        "R*5b 3b4b 5b5a+ L*4a 7i6h 8d6b 5a6b R*2h 4i5h 4e4h+ 5h6i 2h2i+ P*5i 4h5i "
        "6i7h 5i5h N*4e 4d4e B*7g 7f7g 8h7g 5h5g P*3i 5g6h 7h6h N*5f 6h6g 2i2g "
        "L*3g 2g3g "
    ).strip(),
    "3.137": (
        "2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 3i3h 7a7b 9g9f 5a5b 4g4f 9c9d 3h4g 7c7d "
        "7g7f 3c3d 8h7g 2b7g+ 7h7g 8a7c 4g5f 3b3c 6g6f 6c6d 1g1f 7b6c 1f1e 6c5d "
        "3g3f 4c4d 5i6h 5b4b 4i5h 6a6b 6h7h 4b3b 4f4e 6d6e 3f3e 6e6f 3e3d 3c3d "
        "4e4d P*4b 7g6f 8e8f 8g8f 8b8f P*8g 8f8b 2h3h P*3c 7i8h 3d4d 3h4h 4d3d "
        "8i7g 9d9e 9f9e 4b4c P*6e 8b8a 5h6h P*9f 4h2h 7d7e 7f7e P*8f 7e7d 9f9g+ "
        "9i9g B*8i 7h8i 8f8g+ 8h8g 8a8g+ P*8h 8g9g 7d7c+ P*6g 6h6g 9a9e 8i7h L*8a "
        "6g6h P*7f 6f7f 9g8h 7h6g 6b7c B*6b P*7e 6h7h 8h8i 7f7e 8a8g+ 7h8g 7c7d "
        "7e7d 8i8g N*2d 2c2d 6b5a+ P*6f 6g5h 3b2b G*2c 2b2c 2e2d 3d2d 2h2d 2c2d "
        "B*4f N*3e 4f3e 2d2c P*2d 2c3d N*4f 3d3e P*3f 3e3f 5f4g 3f2g G*3h 2g2f "
        "3h3g 2f3e 4g3f 3e4d P*4e 5d4e 3f4e 4d4e S*3f 4e5e "
    ).strip(),
    "36.138": (
        "2g2f 8c8d 2f2e 4a3b 7g7f 8d8e 8h7g 3c3d 7i8h 2b7g+ 8h7g 3a2b 6i7h 2b3c "
        "9g9f 1c1d 3g3f 9c9d 1g1f 6c6d 3i3h 7a6b 2i3g 5a4b 4g4f 6b6c 3h4g 7c7d "
        "5i6h 8a7c 4i4h 8b8a 4g5f 6a6b 2h2i 6d6e 6g6f 6e6f 7g6f 8e8f 8g8f 8a8f "
        "3g4e 3c4d 2e2d 2c2d P*2b 3b2b 6f5e P*6f B*7g 8f8a P*8b 8a6a 2i2d P*2c "
        "2d2i 4d5e 5f5e S*4g 4h3g 6b5b 7g6f 4g4h+ 3f3e P*8f 6f8d 6c7b S*6d 5c5d "
        "P*6c 8f8g+ 7h8g 5d5e 6d7c+ P*8f 8g7g 7b6c N*2f 6c5d P*6b P*6g 6h7h 6a3a "
        "7c7d 4b3b 2f3d 2b1c P*2b 5d4e 8d7e 4e3d 7e3a+ 3b3a 2b2a+ 3a2a 3e3d 6g6h+ "
        "7h6h N*5f 5g5f N*6e N*5g 6e7g+ 6h7g B*8h 7g8f B*4b N*7e P*3b N*2e S*2d "
        "R*7a G*5a S*4a 2d2e 4a5b+ 4b2d 2i2e 5e5f 8f8e 5f5g+ 7a9a+ 1c1b 5b5a 8h4d+ "
        "5a4a 4d3d 4a3a 2a2b 3a2a 2b1c 1f1e 2d1e 2e1e 1d1e 1i1e "
    ).strip(),
    "47.167": (
        "2g2f 8c8d 2f2e 4a3b 3i3h 8d8e 9g9f 3c3d 2e2d 2c2d 2h2d 7a7b 6i7h 5a4b "
        "5i5h 8e8f 8g8f 8b8f P*8g 8f8b 1g1f 1c1d 7g7f 2b8h+ 7i8h 3a2b 3g3f P*2c "
        "2d2f 7c7d 2i3g 6c6d 9f9e 8a7c 4i4h 7b6c 4g4f 8b8a 8h7g 2b3c 2f2i 6a6b "
        "3h4g 2c2d 4f4e 3b2c 7g6f 5c5d 5g5f 4b3b 6f5g 7d7e 7f7e 5d5e 5f5e 7c6e "
        "5g6f 9c9d P*2e 2d2e 9e9d B*7f 3g2e 3c2d 9d9c+ 7f8g+ P*8b 8g7h 8b8a+ P*5g "
        "6f5g 6e5g+ 5h5g P*2h 2i2h 7h8i 4e4d 8i7i 5g5h 4c4d N*5f G*3a 5f4d 3b2b "
        "R*7a P*4a 2h2i N*4f 4g4f 7i4f 7a5a+ 6b5b 4d5b+ S*5f G*4g 5f4g+ 4h4g P*5g "
        "4g5g 4f3f S*4g 3f2e B*5c 6c5b 5c3a+ 2b3a 5a5b N*4b N*4d 3a2b 5b4a 2b1c "
        "S*3b G*2b G*3f P*5f 5g5f N*3e 3f2e 3e4g+ 5h4g S*3f 4g5g 2d2e 3b2c+ 2b2c "
        "4a2a S*2b P*2d 1c2d P*2f B*3e 5g6f 2e2f 4d3b+ 3e6h+ N*7g S*8f B*4f 6h4f "
        "5f4f B*4h N*5g G*4g 4f4g 3f4g 3b2b 4h5g+ 6f5g G*5f 5g6h 2d3e 2b2c 4g4h "
        "G*3f 3e3f 2i2f 3f2f S*2g 2f2g B*1h 2g3g G*3f 3g2h 2c1b G*2c "
    ).strip(),
    "53.193": (
        "2g2f 8c8d 6i7h 8d8e 2f2e 4a3b 3i3h 5a4b 9g9f 7a7b 3g3f 3c3d 2e2d 2c2d "
        "2h2d 8e8f 8g8f 8b8f 5i5h 8f8b P*8g P*2c 2d3d 6c6d 3d3e 2c2d 3e7e 2b4d "
        "7e7f 3a2b 9f9e 1c1d 7i6h 2b2c 5g5f 6a5b 6h5g 7b6c 7f8f P*8e 8f9f 6c7d "
        "5g4f 8e8f 8g8f 7d7e 8i9g 9c9d 9e9d 7e8f P*8d 8f7e 4f5e 4d3c 7g7f P*9e "
        "9f9e 7e8d 9e9f 5c5d 5e6f 6d6e 6f7g P*9e 9f8f 9a9d P*8e 8d9c 7g6h 4c4d "
        "8h7g 4b3a P*9b 9e9f 9b9a+ 9f9g+ 9a9b 8b8c 9b9c 8a9c S*8d 8c8a 8d9c+ N*7d "
        "9c9d 3c4b 8f8i P*8h 8i7i 7d8f 7g4d 8f7h+ 7i7h 9g8g 7h7i G*3c 4d3c+ 4b3c "
        "N*4e 3c4b N*3e 8h8i+ 7i8i 8g7h L*5c 4b5c 4e5c+ 5b5c B*6b 5c4c P*2e N*6d "
        "2e2d 2c3d 2d2c+ 3d2c P*2d 2c3d 2d2c+ 3d2c P*2d 2c3d 2d2c+ 3d2c P*2d 2c3d "
        "2d2c+ 3d2c 4i5i 6d7f P*7g 7f6h+ 5i6h 7h6h 5h6h 8a6a 6b7c+ 6e6f 6g6f P*8h "
        "8i7i L*6b 6h7h B*5g 7c4f 5g6f+ P*6c 8h8i+ 7i8i 6b6c 7h8g G*7e G*8f 7e8f "
        "8g8f S*7e 8f9e 6f7g G*8f P*8h 8i8h G*7f 9d8c P*9c 8c9c 7f8f 9e9d 7g8h "
        "3e2c 3b2c S*7d 8h9i P*2d L*8a 4f7c 2c2d N*2c 2d2c P*2d 2c2d P*2b 3a2b "
        "P*7f 7e6d 9c8b 9i6f 7c8d 6f8d 8e8d 8a8b B*9b R*9g "
    ).strip(),
}


def run(engine, args, key, width):
    target, distance, omit = CASES[key]
    name = "g" + key.replace(".", "-") + "-pv" + str(width) + ("-stop" if args.infinite else "")
    check(len(HISTORY[key].split()) + 1 == int(key.split(".")[1]), key)
    engine.record = engine.header[:]
    engine.ask("setoption name MultiPV value " + str(width))
    engine.ask("isready")
    engine.collect("readyok")
    engine.ask("usinewgame")
    engine.ask("position startpos moves " + HISTORY[key])
    start = time.monotonic()
    if args.infinite:
        engine.ask("go infinite")
        time.sleep(limit(args.ms / 1000))
        # The reader continues to drain stdout during the timed wait.
        with engine.inbox.mutex:
            check(not any(s and s.startswith("bestmove ") for s in engine.inbox.queue),
                  "Early bestmove in go infinite")
        engine.ask("stop")
    else:
        engine.ask("go movetime " + str(args.ms))
    lines = engine.collect("bestmove", 15 + args.ms / 1000)
    elapsed = round((time.monotonic()-start)*1000)
    engine.save(name, False)
    final = []
    hidden = set()
    for text in lines:
        trace = HIDDEN_BLOCKS.search(text)
        if trace:
            hidden.update(trace[1].split())
        row = parse(text)
        if not row or not row.line:
            continue
        if row.rank == 1:
            final.clear()
        final.append(row)
        check(row.line[0] not in hidden, "Block returned after exclusion: " + text)
        if row.unit == "mate":
            check(isinstance(row.score, int) and len(row.line) == abs(row.score)
                  and all(MOVE.fullmatch(m) for m in row.line), "Wrong mate PV: " + text)
    best = lines[-1].split()[1]
    pv = [r.line[0] for r in final]
    info = f"{key} MultiPV={width} {elapsed}ms best={best} rows={pv}"
    print(info, "lead", final[:1], "excluded", sorted(hidden), flush=True)
    check(final and (best, pv[0], final[0].unit, final[0].score) ==
          (target, target, "mate", distance), info + f" expected {target} mate {distance}")
    check(len(pv) <= width and len(set(pv)) == len(pv) and not set(omit).intersection(pv), info)
    check(not hidden.intersection(pv) and best not in hidden, "Excluded move at stop: " + info)
    check([r.rank for r in final] == list(range(1, len(pv)+1)), info)
    if key in ("1.157", "36.138"):
        check(set(omit) <= hidden, "Missing full verification of " + str(omit))
    if distance > 0:
        check(len(pv) == width, "Missing alternatives " + info)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("engine", type=Path)
    ap.add_argument("--logs", type=Path)
    ap.add_argument("--cases", nargs="+", choices=CASES, default=list(CASES))
    ap.add_argument("--widths", nargs="+", type=int, default=[1, 3, 5, 10])
    ap.add_argument("--threads", type=int, default=4)
    ap.add_argument("--ms", type=int, default=5000)
    ap.add_argument("--infinite", action="store_true")
    args = ap.parse_args()
    if min(args.threads, args.ms, *args.widths) < 1 or max(args.widths) > 600:
        ap.error("Use positive integers and MultiPV up to 600")
    engine = Session(args.engine.resolve(strict=True), args.logs, trace=True)
    failures = []
    try:
        greeting = engine.start(dict(Threads=args.threads, NetworkDelay=0, NetworkDelay2=0,
                                     MaxMovesToDraw=320, ResignValue=99999, USI_Ponder="false",
                                     USI_OwnBook="false", BookFile="no_book", USI_Hash=1024))
        check_addon(greeting)
        for width in args.widths:
            for key in args.cases:
                try:
                    run(engine, args, key, width)
                except AssertionError as exc:
                    failures.append(str(exc))
                    print("FAIL", exc, flush=True)
    finally:
        engine.finish()
    check(not failures, str(failures))
    print("PASS", len(args.widths) * len(args.cases), "alpha2 checks")


if __name__ == "__main__":
    main()
