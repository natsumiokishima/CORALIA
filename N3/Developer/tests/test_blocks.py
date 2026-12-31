# SPDX-License-Identifier: GPL-3.0
"""CORALIA N3 Edition 1.0β2. Check which interpositions appear in USI candidates.

From the package root:
    python Developer/tests/test_blocks.py ./CORALIA.exe

Use one ordinary search thread, all underpromotions, no book and MultiPV=32.
Compare stock NAGISA (AddOn off, all legal replies) and CORALIA (AddOn on,
block filtering and merge of equivalent promotion choices). Check each distinct continuation and explicitly test
both 8e8c+ and 8e8c in isolation where their common mate line is merged. When on, no suppressed reply may appear, even in an
intermediate PV. At least one complete batch must exactly match the allowed
set. If every legal reply is suppressed, the engine must resign.
A separate, deeper run restricts the last position to the two king moves.
GenerateAllLegalMoves=true must also work where the search examines only
captures and has no continuation history.

These are position tests. Each SFEN contains the real board and both hands.
The first 15 fixtures retain the supplied Floodgate move sets. When an
evasion escapes mate, beta b requires all candidates to remain. For the
last fixture the source is the ShogiIsland capture at move 185. All 16 sets
of legal moves with filtering off were cross-checked with cshogi 1.3.4.
Python 3.8+, standard library. Timeout is a watchdog per USI command.
"""

import argparse
import queue
import subprocess
from runtime import open_engine, limit, timed
import sys
import threading
import time
from pathlib import Path


# Floodgate timestamp (or player pair), SFEN including next move number,
# beta 1 escapes and effective blocks, beta 1 excluded blocks.
# Keep these sets intact to compare the behavior with and without a proof.
CASES = (
    ("20260920223003",
     "g3S4/2P4+R1/p1l2s2G/4l1sn1/7k+b/4pP1nn/PP1P1+BL1R/3K5/1+n1G5 w 4Pgsl7p 176",
     "", "G*3f S*3f P*3f L*3f"),
    ("20260920223001",
     "ln1+R2knl/4Ssgs1/p4p1p1/3P2P1p/2P3pP1/PPp1pP2P/1p1GP4/1sGK3R1/LN3+b1NL w Pbg 100",
     "G*5a B*5a", "4b5a G*4a B*4a"),
    ("20260920113003",
     "l1R2k3/1S1g1g3/2+P1p2+L1/p5B2/1KRN1pNnp/Lp1p1nPp1/3SP4/5G3/8L w BG2S7Pp 134",
     "", "6b6a"),
    ("20261217233010",
     "1ng1G3l/lrk1+R4/ppppSpp1p/4p4/9/2P6/PP1PPPP1P/1B7/LNSGKGSNL w BSn2p 30",
     "N*6b", "7a6b"),
    ("20260920230006",
     "l7s/3+R1g2P/3s1k1+N1/p1p1pppRN/1S7/P+bP1PPP1l/3+p1S2b/5G2+p/L3K1g1L b GNPn4p 107",
     "5i6i", "G*7g N*7g P*6h N*6h G*6h"),
    ("20260920213000",
     "l7l/3gk1p2/5pSs1/p2pP1Ppp/3P5/P1Ps1P1n1/2b1GG2P/1+r2K4/L2S2R1L b 3N3Pbg2p 159",
     "5h4i N*7h N*6h", "6i6h 6i7h"),
    ("20260920150000",
     "l3+R1s1l/2g1p4/p2p1pngp/1s1kP4/3+b2n2/P1P2P3/6glP/7P1/+s4G1KL b Prbs2n6p 117",
     "2i1h 2i3i P*3h", "4i3h"),
    ("20260920203006",
     "1+Ls4g1/2n1g2g1/r1Kpp2pl/3LPp3/1Ln2Pk2/S2P4P/1P1+b5/2P6/3N4+b b RGSN2Ps6p 233",
     "7c7d R*8c G*8c S*8c N*8c 8e8c+ 8e8c", ""),
    ("20260920100005",
     "lnsgk4/4l1g2/prpp+Bp+Bpp/9/1p4pP1/PLP3P2/3PPP1SP/6R2/+pN1GKG2L w SNsnp 50",
     "5a4a 3b3c S*4b N*4b", "3b4b"),
    ("20261217053002",
     "l1kg3+P1/4+Rp2l/p1sp4p/s1N6/2pnP1BR1/8P/P2P5/1GSG5/LN2KS1+pL w BGN7P 90",
     "7a8a", "6a6b 7c6b"),
    ("20261217000003",
     "1p1+R3nl/3p2g1k/2Pnp3p/2B2pBP1/2p6/6P2/PP1SPP2P/2G4+p1/L2K1GSNL w RGSNLs3p 116",
     "1b2b", "3b2c P*2c S*2c"),
    ("20260920213002",
     "l6nl/4S1gk1/p1+BpR1gp1/2p3p1p/1p1+b3N1/8P/PP3KPP1/3+r5/6NNL b 2G2S4Psl2p 119",
     "4g3f 4g4f G*5f S*5f P*5f 5c5f+ 5c5f", ""),
    ("20260920230005",
     "l1g4n1/9/4p2g1/p1sp2pp1/4k3l/Pp3+s3/3Pb4/1P1s3r1/LN1rNGKNL b bgs9p 117",
     "3i2h", "4i4h"),
    ("20261217213002",
     "lnr6/1k1+R5/1ppS3pl/1n1n2+b1p/p5gs1/2P2Pb2/PPNPP2PP/2K1G4/L1S5L w GS5Pg 106",
     "8b9c G*7b", "7a7b"),
    ("20261217153009",
     "l2kn+R3/1g3p3/1p6p/Pn1gp1Bp1/1GppP4/6P1P/SP+BS5/L4+p3/KN1g+p2NL w RSLs4p 162",
     "6a6b 6a7a 6a7b S*4c", "4b4c S*5b"),
    ("minicon-NAGISA_V3_N150",
     "l7l/2+P2n1s1/p2p3k1/2g5p/2pbp1+R2/6S1P/Pp1PPPS2/B4GKR1/L8 w G2N2Pgsnl4p 186",
     "2c1b 2c1c", " ".join(piece + "*2" + rank for piece in "GSNLP" for rank in "defg")),
)
# At least one defense prevents a complete continuous-check mate proof.
# The specified legal defense was checked separately with cshogi DfPn.
# No root block may be classified in any of these positions.
NO_MATE = {
    "20260920223001",  # B*5a
    "20260920213000",  # N*7h
    "20260920100005",  # S*4b
    "20260920213002",  # P*5f
    "20261217213002",  # G*7b
}
MULTIPV = 32


def require(ok, message):
    if not ok:
        raise AssertionError(message)


class Engine:
    def __init__(self, exe, timeout):
        self.timeout = limit(timeout)
        self.output = queue.Queue()
        self.proc = open_engine(exe, trace=True)
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        try:
            for line in self.proc.stdout:
                self.output.put(line.decode("utf-8", errors="replace").strip())
        finally:
            self.output.put(None)

    def send(self, command):
        self.proc.stdin.write((command + "\n").encode("ascii"))
        self.proc.stdin.flush()

    def exchange(self, command, end):
        deadline = time.monotonic() + self.timeout
        lines = []
        self.send(command)
        while True:
            remaining = deadline - time.monotonic()
            try:
                if remaining <= 0:
                    raise queue.Empty
                line = self.output.get(timeout=remaining)
            except queue.Empty:
                raise AssertionError(f"{command} timeout waiting for {end}: {lines[-4:]}") from None
            require(line is not None, f"Engine closed during {command}: {lines[-4:]}")
            require("no such option" not in line.lower() and "error" not in line.lower(), line)
            lines.append(line)
            if line.split()[:1] == [end]:
                return lines

    def start(self, filtering):
        options = self.exchange("usi", "usiok")
        settings = {
            "Threads": 1, "USI_Hash": 64, "MultiPV": MULTIPV, "PvInterval": 0,
            "GenerateAllLegalMoves": "true", "USI_OwnBook": "false", "USI_Ponder": "false",
            "ResignValue": 99999, "BookFile": "no_book", "CORALIA_AddOn": str(filtering).lower(),
        }
        for key, value in settings.items():
            require(any(line.startswith(f"option name {key} type ") for line in options),
                    "Missing USI option " + key)
            self.send(f"setoption name {key} value {value}")

    def close(self):
        try:
            if self.proc.poll() is None:
                self.send("quit")
                self.proc.wait(timeout=limit(5))
        except (OSError, subprocess.TimeoutExpired):
            self.proc.kill()
            self.proc.wait()
        finally:
            self.proc.stdin.close()
            self.proc.stdout.close()


def inspect(lines, expected):
    batch = {}
    complete = False
    for line in lines:
        row = line.split()
        if row[:1] != ["info"] or row[1:2] == ["string"] or "pv" not in row:
            continue
        moves = row[row.index("pv") + 1:]
        if not moves or moves[0] in ("resign", "none", "(none)"):
            continue
        k = int(row[row.index("multipv") + 1]) if "multipv" in row else 1
        move = moves[0]
        require(move in expected, f"Unexpected {move} in {line}, expected {sorted(expected)}")
        require(1 <= k <= len(expected), f"Out-of-range rank {k}: {line}")
        if k == 1:
            batch.clear()
        batch[k] = move
        if len(batch) == len(expected):
            require(set(batch.values()) == expected, f"Duplicate or missing roots in {batch}")
            complete = True
    best = lines[-1].split()[1]
    if expected:
        require(complete, f"Missing full batch {sorted(expected)}. Last batch {batch}")
        require(best in expected, f"Unexpected bestmove {best}")
    else:
        require(best == "resign", f"Expected resign, got {best}")
    return best


def run(exe, timeout, filtering):
    engine = Engine(exe, timeout)
    try:
        engine.start(filtering)
        for game, sfen, kept, removed in CASES:
            ply = int(sfen.split()[-1]) - 1
            label = f"{game} ply={ply} AddOn={filtering}"
            expected, hidden = set(kept.split()), set(removed.split())
            require(not expected & hidden and len(expected | hidden) <= MULTIPV, label)
            if not filtering or game in NO_MATE:
                expected |= hidden
            engine.exchange("isready", "readyok")
            engine.send("usinewgame")
            engine.send("position sfen " + sfen)
            try:
                # A bare depth 3 can finish before the separate proof
                # thread starts. Require the same mate PV for each lance.
                command = timed("go movetime 100") if filtering and game == "20260920203006" else "go depth 3"
                lines = engine.exchange(command, "bestmove")
                if game in NO_MATE or not filtering:
                    require(not any(s.startswith(("info string BLOCKTEST ", "info string BLOCKSTART ",
                                                  "info string CORALIA blocks ply ")) for s in lines),
                            label + " ran block classification without a proof or while disabled")
                if game == "20260920203006":
                    # Two legal lance moves lead to the same reply 1i6d.
                    # Only CORALIA merges them. Test each separately as well.
                    if filtering:
                        expected.remove("8e8c")
                    require(any("score mate -2 " in line and line.endswith(" pv 8e8c+ 1i6d")
                                for line in lines), "Missing promoted lance PV")
                    for first in ("8e8c+", "8e8c"):
                        engine.exchange("isready","readyok")
                        engine.send("usinewgame")
                        engine.send("position sfen " + sfen)
                        sample = engine.exchange(command + " searchmoves " + first, "bestmove")
                        inspect(sample, {first})
                        require(any("score mate -2 " in line and line.endswith(" pv " + first + " 1i6d")
                                    for line in sample), "Wrong continuation: " + first)
                        print("PASS", label, "isolated", first, "1i6d")
                best = inspect(lines, expected)
            except AssertionError as exc:
                raise AssertionError(f"{label} {exc}") from None
            print(f"PASS {label} roots={len(expected)} bestmove={best}", flush=True)
        # On the unpatched capture scorer this search could terminate
        # unexpectedly during the ninth iteration, even with filtering off.
        _, sfen, kept, _ = CASES[-1]
        engine.send("setoption name MultiPV value 5")
        engine.exchange("isready", "readyok")
        engine.send("usinewgame")
        engine.send("position sfen " + sfen)
        lines = engine.exchange("go depth 11 searchmoves " + kept, "bestmove")
        best = inspect(lines, set(kept.split()))
        print(f"PASS ply=185 depth=11 limited roots AddOn={filtering} bestmove={best}", flush=True)
    finally:
        engine.close()
    require(engine.proc.returncode == 0, f"Engine exit code {engine.proc.returncode}")


def main():
    parser = argparse.ArgumentParser(description="Verify 16 interposition fixtures via USI")
    parser.add_argument("binary", type=Path)
    parser.add_argument("--timeout", type=float, default=30.0, help="seconds per command")
    args = parser.parse_args()
    if args.timeout <= 0 or not args.binary.is_file():
        parser.error("Specify an existing engine binary and a positive timeout")
    for filtering in (False, True):
        run(args.binary.resolve(), args.timeout, filtering)
    print(f"PASS {len(CASES)} positions and restricted depth-11 search, AddOn off and on")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        sys.exit(f"FAIL {error}")
