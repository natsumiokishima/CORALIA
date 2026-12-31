#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Independently enumerate legal blocks and captures by a rook or dragon."""
import argparse
from collections import Counter
from functools import lru_cache
import json
from pathlib import Path
import cshogi as c

ATTACK = '7lk/9/7+P1/9/9/9/9/7R1/7K1 b r2b4g4s4n3l17p 1'
IMAGES = {
    'figure1': '9/6Gpk/5+R3/8R/9/9/9/9/K8 w p 2',
    'figure2': '9/7pk/5+R3/8R/9/9/9/9/K8 w Gp 2',
}


def insist(ok, *data):
    if not ok:
        raise ValueError(data)


def block(board, m):
    return c.move_is_drop(m) or (not board.piece(c.move_to(m)) and
        board.piece_type(c.move_from(m)) != c.KING)


def only_blocks(sfen, rook_only=False):
    """Choose a single checking recapture per reply and retain the longest line."""
    @lru_cache(maxsize=None)
    def rec(sfen):
        b = c.Board(sfen)
        insist(b.is_check(), sfen)
        moves = sorted(b.legal_moves, key=c.move_to_usi)
        longest, counts, lines = [], Counter(), {}
        if not moves:
            return [], {0: 1}, {}
        for m in moves:
            u = c.move_to_usi(m)
            if not block(b,m):
                return None, {}, {}
            b.push(m)
            choices = []
            for a in b.legal_moves:
                if c.move_to(a) != c.move_to(m):
                    continue
                if rook_only and b.piece_type(c.move_from(a)) not in (c.ROOK, c.PROM_ROOK):
                    continue
                if rook_only and b.piece_type(c.move_from(a)) == c.ROOK:
                    if c.move_to(a) % 9 < 3 and not c.move_to_usi(a).endswith('+'):
                        continue
                b.push(a)
                if b.is_check():
                    line, subcounts, _ = rec(b.sfen())
                    if line is not None:
                        choices.append(([u, c.move_to_usi(a)] + line, subcounts))
                b.pop()
            b.pop()
            if not choices:
                return None, {}, {}
            line, subcounts = min(choices, key=lambda x: (len(x[0]), x[0]))
            lines[u] = line
            counts.update({k+2: v for k, v in subcounts.items()})
            if len(line) > len(longest):
                longest = line
        return longest, dict(sorted(counts.items())), lines
    line, counts, lines = rec(sfen)
    b = c.Board(sfen)
    root_blocks = sorted(c.move_to_usi(m) for m in b.legal_moves if block(b,m))
    other_moves = sorted(c.move_to_usi(m) for m in b.legal_moves if not block(b,m))
    return dict(sfen=sfen, all_blocks_and_captures=line is not None, total_paths=sum(counts.values()),
                root_blocks=root_blocks, other_moves=other_moves,
                elapsed_plies=None if line is None else len(line),
                first_blocks=len(root_blocks), longest=line, counts=counts,
                per_first=lines, unique_positions_checked=rec.cache_info().misses)


def attack_position():
    b = c.Board(ATTACK)
    move = b.move_from_usi('2h1h')
    insist(b.is_legal(move), ATTACK)
    b.push(move)
    return b.sfen()


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out', type=Path)
    args = ap.parse_args()
    s = attack_position()
    print('First move 2h1h gives check. Position after move:', s)
    results = {'attack': ATTACK, 'first': '2h1h', 'reply': only_blocks(s, rook_only=True)}
    main = results['reply']
    insist(main['all_blocks_and_captures'] and main['first_blocks'] == 42, main)
    insist(main['elapsed_plies'] == 12 and main['total_paths'] == 182099, main)
    results['full_length'] = main['elapsed_plies'] + 1
    results['full_line'] = [results['first']] + main['longest']
    for key, board in IMAGES.items():
        results[key] = only_blocks(board)
    for k, item in results.items():
        if isinstance(item, dict):
            print(k, {a:v for a,v in item.items() if a != 'per_first'})
    if args.out:
        with args.out.open('x',encoding='utf-8') as f:
            json.dump(results, f, ensure_ascii=False, indent=2)
            f.write('\n')
