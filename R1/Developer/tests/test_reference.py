#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Compare USI option defaults and fixed-depth searches between two builds.

  python test_reference.py engine/REFERENCE_AVX2.exe --record reference.json
  python test_reference.py engine/CORALIA_AVXVNNI.exe --reference reference.json

Record stock Rijin 1.0 or a CORALIA R1 Edition build with the add-on disabled.
The candidate must advertise exactly one additional option, enabled by
default. Only stock Threads and ResignValue are translated to the R1 Edition defaults.
Disable it for the 12 fixed-depth searches. Without --reference,
use the supplied stock Linux AVX2 reference. Every PV is compared in full.
"""
import argparse
import json
from pathlib import Path

from verify import ADDON, ENGINE_ID, Session, check, check_addon, parse, SETTINGS

HERE = Path(__file__).resolve().parent
DEPTH = 8
OPTIONS = dict(SETTINGS, MultiPV=1)
# Four opening positions with game history and eight SFEN positions.
OPENINGS = (
    "startpos",
    "startpos moves 7g7f 3c3d 2g2f",
    "startpos moves 2g2f 8c8d 2f2e 8d8e 7g7f 3c3d 7i7h 4a3b",
    "startpos moves 7g7f 3c3d 2g2f 4c4d 4g4f 2b3c 3i4h 3a3b 4h4g 8b4b 4g5f",
)


def positions():
    training = (HERE.parent / "tools" / "build" / "pgo-train-ply32-60.txt")
    middle = training.read_text(encoding="utf-8-sig").splitlines()
    check(len(middle) == 60, "Expected 60 SFEN positions")
    return OPENINGS + tuple("sfen " + middle[i] for i in (0, 7, 15, 23, 31, 39, 47, 55))


def observe(binary, label, logs=None):
    engine = Session(binary, logs)
    try:
        usi = engine.start(OPTIONS)
        port = any(v.startswith("option name CORALIA") for v in usi)
        if port or label == "candidate":
            check(ENGINE_ID in usi, f"Expected {ENGINE_ID}")
            check_addon(usi)
            engine.ask("setoption name CORALIA_AddOn value false")
        else:
            check("id name Rijin 1.0" in usi, "Expected stock Rijin 1.0")
        # Min/max may depend on the target platform. Compare names, types and defaults.
        opts = sorted(v.split(" min ")[0].split(" var ")[0] for v in usi
                      if v.startswith("option name ") and v != ADDON)
        names = [v[12:].partition(" type ")[0] for v in opts]
        check(len(set(names)) == len(opts) == 48, f"Expected 48 distinct Rijin options: {names}")
        # Rijin selects the thread count at startup. Translate only the two
        # documented overrides on the *stock* side. All CORALIA binaries,
        # including a Windows reference recorded locally, must pass directly.
        if not port:
            threads = [v for v in opts if v.startswith("option name Threads type spin default ")]
            check(len(threads) == 1 and int(threads[0].split()[-1]) > 0, threads)
            opts[opts.index(threads[0])] = "option name Threads type spin default 4"
            original = "option name ResignValue type spin default 3000"
            check(original in opts, opts)
            opts[opts.index(original)] = "option name ResignValue type spin default 99999"
            opts.sort()
        for key, value in (("Threads", 4), ("ResignValue", 99999), ("FV_SCALE", 24)):
            check(f"option name {key} type spin default {value}" in opts, opts)
        result = {"options": opts, "settings": OPTIONS, "results": []}
        for i, pos in enumerate(positions(), 1):
            engine.ask("isready")
            ready = engine.collect("readyok")
            check(not any("error" in v.lower() or "failed to" in v.lower() for v in ready), ready)
            if i == 1:
                check(any("loading eval file" in v and "nn.bin" in v for v in ready), ready)
            engine.ask("usinewgame")
            engine.ask("position " + pos)
            engine.ask("go depth " + str(DEPTH))
            lines = engine.collect("bestmove")
            errors = [s for s in lines if "error" in s.lower() or "illegal" in s.lower()]
            check(not errors, errors)
            pv = next(s for s in reversed(lines) if parse(s) is not None)
            words = pv.split()
            depth = int(words[words.index("depth")+1])
            nodes = int(words[words.index("nodes")+1])
            best = lines[-1].split()[1]
            row = parse(pv)
            check(depth == DEPTH and nodes > 0 and row.rank == 1 and row.line[0] == best, pv)
            check("lowerbound" not in words and "upperbound" not in words, pv)
            record = dict(position=pos, depth=depth, bestmove=best, unit=row.unit, score=row.score, nodes=nodes, pv=row.line)
            result["results"].append(record)
            print(f"{label} {i:02} depth {depth} bestmove {best} score {row.unit} {row.score} nodes {nodes}", flush=True)
        engine.save(label, False)
        return result
    except Exception:
        engine.save(label, True)
        raise
    finally:
        engine.finish()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("--reference", type=Path, help="JSON written by --record")
    parser.add_argument("--record", type=Path, help="Write the results of this engine and stop")
    parser.add_argument("--logs", type=Path)
    args = parser.parse_args()
    binary = args.engine.resolve(strict=True)
    if args.record:
        result = observe(binary, "reference", args.logs)
        args.record.write_text(json.dumps(result, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
        print("PASS recorded", len(result["results"]), "positions")
        return
    source = args.reference or HERE / "reference_rijin10_linux.json"
    expected = json.loads(source.read_text(encoding="utf-8"))
    actual = observe(binary, "candidate", args.logs)
    check(expected["settings"] == actual["settings"], "Settings do not match")
    diff = set(expected["options"]) ^ set(actual["options"])
    check(not diff and len(expected["options"]) == len(actual["options"]), f"Option differences: {diff}")
    check(len(expected["results"]) == len(actual["results"]) == len(positions()), "Missing searches")
    for i, (left, right) in enumerate(zip(expected["results"], actual["results"]), 1):
        check(left == right, f"Position {i} mismatch\nreference {left}\ncandidate {right}")
    print(f"PASS {len(actual['options'])} Rijin USI options (Threads=4, ResignValue=99999) + CORALIA_AddOn, {len(positions())} depth-{DEPTH} positions, bestmove/score/nodes/PV identical with add-on off")


if __name__ == "__main__":
    main()
