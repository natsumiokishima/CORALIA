#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""20261225-191958 第156手 △５八飛打の独立検算。python -B audit_156.py

cshogi の合法手生成だけを使う。エンジンの実行、評価関数、詰み探索を必要としない。
全応手を列挙し、１手詰と３手詰を調べる。より長い詰みの有無は判定しない。
"""
from collections import Counter
import cshogi

START = "l8/9/p1gpp1G2/2s2pp2/Pk2N3P/2pB1n1g1/3PP1PB1/1s1SrrS2/2P3KNL b 4Pgn2l2p 157"
CORE = {"4h3h+", "4f3h+"}
PLAIN, PROMOTED = "4h3h", "4h3h+"
usi = cshogi.move_to_usi


def require(ok, details):
    if not ok:
        raise AssertionError(details)


def mate_in_one(board):
    final = set()
    for move in list(board.legal_moves):
        board.push(move)
        if board.is_check() and not any(board.legal_moves):
            final.add(usi(move))
        board.pop()
    return sorted(final)


def attacks(board):
    """詰む初手 -> 全合法応手 -> その応手に対する１手詰の全初手。応手ゼロは即詰み。"""
    wins = {}
    for move in list(board.legal_moves):
        board.push(move)
        if board.is_check():
            lines = {}
            for defense in list(board.legal_moves):
                board.push(defense)
                finishes = mate_in_one(board)
                board.pop()
                if not finishes:
                    break
                lines[usi(defense)] = finishes
            else:
                wins[usi(move)] = lines
        board.pop()
    return wins


def reference(board):
    # 比較対象として、現局面で後手に手番だけ渡したと仮定する。パスは合法手に数えない。
    require(not board.is_check(), board.sfen())
    board.push_pass()
    wins = attacks(board)
    board.pop_pass()
    require(set(wins) == CORE | {PLAIN}, wins)
    require(set(wins[PLAIN]) == {"2g3h", "3i4i"}, wins)
    require(set(wins[PROMOTED]) == {"2g3h"}, wins)
    require(wins[PROMOTED]["2g3h"] == wins[PLAIN]["2g3h"], wins)
    return wins


def collapse(wins):
    # この局面でのみ４八飛からの不成を比較する。成の応手が全て同じ升での
    # 取り返しで、その先が完全に一致する場合に限り、不成の重複をまとめる。
    # ４六桂からの３八桂成は別の攻め。別の成・不成や指し手は併合しない。
    reduced = dict(wins)
    if PLAIN in wins and PROMOTED in wins and wins[PROMOTED]:
        if all(reply[2:4] == "3h" and wins[PLAIN].get(reply) == finishes
               for reply, finishes in wins[PROMOTED].items()):
            del reduced[PLAIN]
    return reduced


def audit(board, stage, expected, counters):
    print(stage, board.sfen())
    initial = reference(board)
    print("  手番を後手と仮定した場合", initial)
    require(set(collapse(initial)) == CORE, initial)
    moves = list(board.legal_moves)
    require(len(moves) == expected, (stage, len(moves)))
    checks = set()
    summary = Counter()
    for move in sorted(moves, key=usi):
        first = usi(move)
        board.push(move)
        if board.is_check():
            checks.add(first)
            print(" ", first, "王手。応手を別に検査")
        else:
            wins = attacks(board)
            unique = collapse(wins)
            immediate = sorted(key for key, tree in wins.items() if not tree)
            if immediate:
                tag = "１手詰あり"
            else:
                require(CORE <= set(unique), (first, wins))
                tag = "基準の２筋が残る" if set(unique) == CORE else "３手詰の初手が増加"
            summary[tag] += 1
            print(" ", first, tag, "１手詰", immediate, "３手詰",
                  sorted(key for key in wins if wins[key]), "統合", sorted(set(wins) - set(unique)))
            if first == "5g5f":
                require(set(wins) == CORE and not immediate, wins)
                board.push_usi(PLAIN)
                require("3i4i" in {usi(m) for m in board.legal_moves}, board.sfen())
                board.push_usi("3i4i")
                require(not mate_in_one(board), board.sfen())
                board.pop()
                board.pop()
                print("    ５六歩で４八飛の不成だけは４九玉で３手詰を逃れる。成と桂成は両方残る。")
        board.pop()
    require(checks == counters, checks)
    expected_counts = {"基準の２筋が残る": expected - len(counters) - 9,
                       "３手詰の初手が増加": 1, "１手詰あり": 8}
    require(summary == expected_counts, summary)
    print("  全合法手", len(moves), "王手", sorted(checks), "非王手", dict(summary))


def main():
    root = cshogi.Board(START)
    audit(root, "156手後", 53, {"P*8f"})
    root.push_usi("P*8f")
    replies = {usi(m) for m in root.legal_moves}
    require(replies == {"8e9f", "8e9e", "8e8f"}, replies)
    print("８六歩への全合法応手", sorted(replies))
    for reply in sorted(replies):
        root.push_usi(reply)
        print(" ", reply, "後手の詰み筋の基準", sorted(collapse(reference(root))))
        if reply == "8e9f":
            audit(root, "８六歩、９六玉の後", 48, set())
        root.pop()
    root.pop()
    require(root.sfen() == START, root.sfen())
    print("PASS 156手後の53手と８六歩、９六玉後の48手。非王手は２筋を残すか１手詰を許す。")
    print("４八飛の成は同角だけ。不成は同角後の詰め手が同じで、４九玉の余地を与える。")


if __name__ == "__main__":
    main()
