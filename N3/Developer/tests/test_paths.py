#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Start an engine directly from a foreign working directory, with Japanese path components.

python Developer/tests/test_paths.py engine/CORALIA_AVX2.exe
"""
import argparse
import os
from pathlib import Path
import shutil
import tempfile

from verify import Session, check, parse

START = "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"


def check_paths(binary):
    with tempfile.TemporaryDirectory(prefix="coralia-paths-") as tmp:
        root = Path(tmp) / "将棋 検討" / "CORALIA N3 Edition 1.0β2"
        foreign = Path(tmp) / "将棋 GUI"
        for folder in (root / "engine", root / "book", root / "eval", foreign):
            folder.mkdir(parents=True)
        candidate = root / "engine" / binary.name
        shutil.copy2(binary, candidate)
        resources = binary.parent
        if resources.name.lower() == "engine":
            resources = resources.parent
        for name in ("nn.bin", "progress.bin"):
            original = resources / "eval" / name
            target = root / "eval" / name
            try:
                os.link(original, target)
            except OSError:
                shutil.copyfile(original, target)
        (foreign / "engine_name.txt").write_text("Wrong cwd\nWrong author\n", encoding="ascii")
        (root / "engine_name.txt").write_text("Path test\nRoot author\n", encoding="ascii")
        # Each file overrides a distinct option. No user settings are touched.
        (root / "engine_options.txt").write_text("BookFile=user_book1.db\n", encoding="ascii")
        (root / "eval_options.txt").write_text("BookMoves=22\n", encoding="ascii")
        overrides = (resources / "eval" / "eval_options.txt").read_text(encoding="utf-8-sig")
        (root / "eval" / "eval_options.txt").write_text(
            overrides.rstrip() + "\nDrawValueBlack=36\n", encoding="utf-8")
        (root / "book" / "user_book1.db").write_text(
            "#YANEURAOU-DB2016 1.00\nsfen " + START + "\n9g9f 9c9d 120 32 1\n",
            encoding="ascii",
        )
        e = Session(candidate, None, with_prefix=False, cwd=foreign)
        try:
            hello = e.start({"Threads": 1, "USI_Hash": 64, "USI_OwnBook": "true",
                             "CORALIA_AddOn": "false", "PvInterval": 0})
            check("id name Path test" in hello and "id author Root author" in hello, hello[:4])
            e.ask("isready")
            ready = e.collect("readyok")
            for key, value in (("BookFile", "user_book1.db"), ("BookMoves", "22"),
                               ("DrawValueBlack", "36"), ("LS_BUCKET_MODE", "progress8kpabs"),
                               ("LS_PROGRESS_COEFF", "eval/progress.bin")):
                check(any("name = " + key + " , value = " + value in s for s in ready), ready)
            check(any("loading progress file" in s for s in ready), ready)
            check(not any("error" in s.lower() for s in ready), ready)
            e.ask("usinewgame")
            e.ask("position startpos")
            e.ask("go depth 3")
            rows = e.collect("bestmove")
            check(rows[-1].split()[1] == "9g9f", rows)
            e.ask("position startpos moves 7g7f")
            e.ask("go depth 3")
            rows = e.collect("bestmove")
            final = next(row for row in reversed(rows) if parse(row))
            words = final.split()
            check(parse(final).unit == "cp" and int(words[words.index("nodes")+1]) > 0, rows)
            print("PASS Japanese and spaced paths, foreign working directory, engine_name.txt, "
                  "engine_options.txt, both eval_options.txt files, book probe (9g9f), progress.bin and NNUE search.")
        except Exception:
            e.save("path-error", True)
            raise
        finally:
            e.finish()


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    check_paths(cli.parse_args().engine.resolve(strict=True))
