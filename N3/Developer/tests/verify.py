#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Run the clean CORALIA N3 Edition 1.0β2 build as a USI process (Python 3.8+).

python verify.py /path/to/CORALIA.exe [--logs logs]
No game library, engine installation changes or network connection required.
Logs show the input positions and actual scores. An optional directory keeps
the complete USI exchange. Failed cases always save their exchange.
"""
import argparse
import queue
import re
import subprocess
from runtime import open_engine, timed, limit
import sys
import tempfile
import threading
import time
from collections import namedtuple
from pathlib import Path

# SFEN's final field is the number of the next move.
ATTACK = "l7l/4+B1+N2/p6pp/5pp2/1p2ngP2/2PP2k1S/PPGGS2+bP/2K1R1s2/L5+n1L b RG4Psn2p 153"
MIX = "l1s6/6g1g/p2Pppnpk/3p2N1p/6PP1/4PP1n1/P5+n1P/7S1/L4s1KL w R4Pr2b2gslp 162"
BLOCK = "l7l/2+P2n1s1/p2p3k1/2g5p/2pbp1+R2/6S1P/Pp1PPPS2/B4GKR1/L8 w G2N2Pgsnl4p 186"
QUIET = "l2g2snl/2+P2k3/2ppp1Sgp/1p3ppp1/9/1P3P3/3gPS+b+sP/L5N2/3r1GKPL w Prb2n3p 96"
ARABELLA = "k8/5SP2/pg2+Np2s/2psB4/1S7/2P2P2P/1K2P4/1L1+r3+r1/LN3b2L b L5P3g2n5p 119"
CHECK = "l2+P4l/2pRl3k/p2+Bp+N1pp/5p3/2b1S4/1p5GP/PP1GP1P2/3S3K1/L4G1N+n w RG2SN2P3p 102"
# Constructed example: the extra king is on 9i. Both moves mate in one.
ECONOMY = "7lk/9/7+PP/8r/9/9/9/9/K8 b G 1"
GAME187 = "l6nl/4g1g1k/1r3s+Ppp/4p2+S1/p1P2N2B/PP1GP4/3PsP2P/2G4+p1/LN1K4L b BN3Prs2p 83"
SETTINGS = {"Threads": 1, "USI_Hash": 64, "USI_OwnBook": "false", "BookFile": "no_book",
            "PvInterval": 0, "MultiPV": 5}
ENGINE_ID = "id name CORALIA N3 Edition 1.0β2"
ADDON = "option name CORALIA_AddOn type check default true"
Entry = namedtuple("Entry", "rank unit score line")
MOVE = re.compile(r"(?:[1-9][a-i][1-9][a-i][+]?|[PLNSGBR][*][1-9][a-i])")

# Early screening and later proof updates both confirm root exclusions.
HIDDEN_BLOCKS = re.compile(r"^info string (?:BLOCKTEST .*?|CORALIA blocks ply [0-9]+) hidden \[([^\]]*)\]")


def check(ok, message):
    if not ok:
        raise AssertionError(message)


def check_addon(greeting):
    private = [s for s in greeting if s.startswith("option name CORALIA")]
    check(private == [ADDON], f"Expected only {ADDON}, got {private}")


class Session:
    def __init__(self, binary, logs, with_prefix=True, cwd=None, trace=False):
        self.logs = logs
        self.record = []
        self.inbox = queue.Queue()
        self.proc = open_engine(binary, with_prefix, cwd, trace=trace)
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        for line in self.proc.stdout:
            self.inbox.put(line.decode("utf-8", "replace").strip())
        self.inbox.put(None)

    def ask(self, message):
        message = timed(message)
        self.record.append("> " + message)
        self.proc.stdin.write((message + "\n").encode("ascii"))
        self.proc.stdin.flush()

    def collect(self, keyword, seconds=90):
        seconds = limit(seconds)
        start = time.monotonic()
        result = []
        while True:
            left = seconds - (time.monotonic() - start)
            try:
                reply = self.inbox.get(timeout=max(0.0, left))
            except queue.Empty:
                raise TimeoutError("No " + keyword)
            if reply is None:
                raise RuntimeError("Engine exited before " + keyword)
            self.record.append("< " + reply)
            check("no such option" not in reply.lower() and
                  "option name not found" not in reply.lower(), reply)
            result.append(reply)
            if reply.split(" ", 1)[0] == keyword:
                return result

    def start(self, settings=SETTINGS):
        self.ask("usi")
        greeting = self.collect("usiok")
        names = {s[12:].partition(" type ")[0] for s in greeting if s.startswith("option name ")}
        for s in greeting:
            if s.startswith(("id name ", "option name CORALIA")):
                print(s)
        for k, value in settings.items():
            check(k in names, "Missing option: " + k)
            self.ask(f"setoption name {k} value {value}")
        print("settings", settings, flush=True)
        self.header = self.record[:]
        return greeting

    def save(self, name, failed):
        if not self.logs and not failed:
            return
        folder = self.logs or Path(tempfile.mkdtemp(prefix="coralia-usi-"))
        folder.mkdir(parents=True, exist_ok=True)
        out = folder / (name + ".txt")
        out.write_text("\n".join(self.record) + "\n", encoding="utf-8")
        if failed:
            print("  trace", str(out.resolve()))

    def finish(self):
        if self.proc.poll() is None:
            try:
                self.ask("stop")
                self.ask("quit")
                self.proc.wait(timeout=limit(10))
            except (BrokenPipeError, subprocess.TimeoutExpired):
                self.proc.kill()
                self.proc.wait()


def parse(s):
    parts = s.split()
    if parts[:1] != ["info"] or parts[1:2] == ["string"]:
        return
    if "pv" not in parts or "score" not in parts:
        return
    score = parts.index("score")
    rank = int(parts[parts.index("multipv") + 1]) if "multipv" in parts else 1
    moves = parts[parts.index("pv") + 1:]
    # USI mate - carries the losing side without a remaining ply count.
    amount = parts[score + 2]
    if parts[score + 1] == "mate" and amount in ("-", "+"):
        return Entry(rank, "mate", amount, moves)
    return Entry(rank, parts[score + 1], int(amount), moves)


def evaluate(lines, allowed, expected_count):
    # A new rank one starts a new list. No old row can fill a missing slot.
    final = []
    for text in lines:
        row = parse(text)
        if not row:
            continue
        check(row.unit in ("mate", "cp") and row.line, "Bad PV: " + text)
        check(1 <= row.rank <= 5, "Rank outside MultiPV: " + text)
        if allowed:
            check(row.line[0] in allowed, "Outside searchmoves: " + text)
        if row.unit == "mate":
            check(len(row.line) == abs(row.score) and all(MOVE.fullmatch(m) for m in row.line),
                  "Mate length or move notation: " + text)
        if row.rank == 1:
            final.clear()
        final.append(row)
    check(len(final) == expected_count, f"Expected {expected_count} rows, received {final!r}")
    firsts = [r.line[0] for r in final]
    check(len(set(firsts)) == len(firsts), "Duplicate roots: " + str(firsts))
    check([r.rank for r in final] == list(range(1, expected_count + 1)), "Rank gap")
    best = lines[-1].split()[1]
    check(best == firsts[0], f"bestmove {best} differs from {firsts[0]}")
    print("  " + " ".join(f"{r.line[0]}={r.unit}({r.score})" for r in final),
          "bestmove", best)
    return final


def expect_mates(rows, values):
    check([r.unit for r in rows] == ["mate"] * len(values) + ["cp"] * (len(rows) - len(values)),
          f"Expected {len(values)} mate rows followed by ordinary lines")
    check([r.score for r in rows[:len(values)]] == list(values), f"Expected mate scores {values}")
    tail = [r.score for r in rows[len(values):]]
    check(tail == sorted(tail, reverse=True), f"Unsorted supplemental scores: {tail}")


def suite(engine):
    failed = []
    tested = []

    def run(name, sfen, limit, *, roots="", moves="", count=5, mates=None, lead="", validate=None):
        tested.append(name)
        position = "position sfen " + sfen + ((" moves " + moves) if moves else "")
        command = "go " + limit + ((" searchmoves " + roots) if roots else "")
        print(f"[{name}] {position}\n  {timed(command)}", flush=True)
        if not moves:
            # Keep the same game and engine for the continuation cases.
            engine.record = engine.header[:]
            engine.ask("isready")
            engine.collect("readyok")
            engine.ask("usinewgame")
        engine.ask(position)
        start = time.monotonic()
        engine.ask(command)
        lines = engine.collect("bestmove")
        elapsed = 1000 * (time.monotonic() - start)
        try:
            rows = evaluate(lines, roots.split(), count)
            if mates is not None:
                expect_mates(rows, mates)
            if lead:
                check(rows[0].line[:len(lead.split())] == lead.split(), "Expected PV prefix " + lead)
            if validate:
                validate(rows)
        except (AssertionError, IndexError, ValueError) as problem:
            failed.append(name)
            print("  FAIL", problem, flush=True)
            engine.save(name, True)
            return None
        engine.save(name, False)
        print(f"  PASS ({elapsed:.1f} ms)", flush=True)
        return rows

    def all_cp(rows):
        check(all(r.unit == "cp" for r in rows), "Hisshi must be shown as cp")
        check(rows[0].score <= -35284, "The loss has not been established")

    def arabella22(rows):
        all_cp(rows)
        # A shorter refutation after 8g9f is proved in the continuation.
        # Compare that bound before tie-breaking on material.
        flight = next((r for r in rows if r.line[:2] == ["8g9f", "G*9e"]), None)
        check(flight is not None and rows[0].score > flight.score,
              "The shorter refutation of 8g9f did not reach the root ranking")

    def useful(rows, tied=False):
        all_cp(rows)
        # The full PV can contain two consecutive check/answer pairs.
        # Count the effect of the defense, not the two pairs as extra resistance.
        move = next((r for r in rows if r.line[:2] == ["1i2i", "2h2i"]), None)
        check(move is not None, "The captured check should remain among the candidates")
        if tied:
            check(rows[0].score == move.score and move.rank == 4 and rows[2].score < move.score,
                  "Expected the captured check in fourth, tied with the leader on raw cp")
        else:
            check(rows[0].score < move.score, "Raw score order did not distinguish these defenses")
        short = next((r for r in rows if r.line[0] == "5c5d"), None)
        check(short is not None and rows[0].rank < move.rank < short.rank,
              "Expected the useful check between the long and short defenses")

    def defense(rows):
        check(all(r.unit == "mate" and r.score < 0 for r in rows), "Expected only mating replies")
        check(rows[0].score == -14, "Expected -14 on the first reply")
        check([r.score for r in rows] == sorted(r.score for r in rows), "Expected longest defense first")

    def quiet(rows):
        check(rows[0].unit == "cp" and rows[0].score >= 35284, "Expected cp for the quiet threat")

    run("attack152", ATTACK, "movetime 500", mates=[15], lead="5h3h")
    run("defense153", ATTACK, "movetime 500", moves="5h3h", lead="2g3h", validate=defense)
    run("attack154", ATTACK, "movetime 500", moves="5h3h 2g3h", mates=[13], lead="S*2g")
    run("two_plus_three", MIX, "movetime 500", mates=[1, 1],
        roots="P*7d G*3h P*8g S*3h P*3f", lead="S*3h",
        validate=lambda r: check(r[1].line[0] == "G*3h", "Gold must be second"))
    run("interpositions185", BLOCK, "movetime 1000", count=2, mates=[-8, -4],
        lead="2c1b", validate=lambda r: check(r[1].line[0] == "2c1c", "Expected second king move"))
    run("hisshi95", QUIET, "depth 9", count=1, roots="4b3c", lead="4b3c", validate=quiet)
    # Keep the original behavior checks at the depths where NAGISA shows
    # them. Also pin the deeper results at the two former Rijin depths.
    run("arabella118_d18", ARABELLA, "depth 18", lead="L*7h 6h7h", validate=all_cp)
    run("arabella118", ARABELLA, "depth 22", lead="L*7h 6h7h", validate=arabella22)
    run("useful_check101_d16", CHECK, "depth 16", lead="P*3b", validate=useful)
    run("useful_check101", CHECK, "depth 18", lead="P*3b", validate=lambda r: useful(r, tied=True))
    run("board_before_drop", ECONOMY, "movetime 500", count=2,
        roots="G*1b 2c1b", mates=[1, 1], lead="2c1b")
    pair = run("game187_83", GAME187, "movetime 500",
               validate=lambda r: check(r[0].unit == "mate" and r[0].score == 17,
                                         "Expected a mate in 17"))
    branch = "3c2c 3b2c"
    if pair and pair[0].line[:2] == ["2d2c", "3b2c"]:
        branch = "2d2c 3b2c"
    run("game187_85", GAME187, "movetime 500", moves=branch,
        lead="2d2c" if branch.startswith("3c") else "3c2c",
        validate=lambda r: check(r[0].unit == "mate" and r[0].score == 15,
                                 "Expected a mate in 15"))
    print(f"Result: {len(tested) - len(failed)}/{len(tested)} passed.", "Failed:", *failed)
    return 1 if failed else 0


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=Path)
    cli.add_argument("--logs", type=Path)
    args = cli.parse_args()
    engine = Session(args.engine.resolve(strict=True), args.logs)
    try:
        engine.start()
        return suite(engine)
    except Exception:
        engine.save("engine_error", True)
        raise
    finally:
        engine.finish()


if __name__ == "__main__":
    sys.exit(main())
