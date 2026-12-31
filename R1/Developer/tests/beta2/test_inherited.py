#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Test terminal proof reuse in a continuous GUI-like USI session."""
import argparse
from pathlib import Path
import time
from terminal_tree import ATTACK, attack_position
from verify_no_precheck import Engine, reference, analyze, check, save, digest, TEST


def run(engine, position, mode, name, reset):
    print('# '+name, file=engine.log)
    if reset:
        engine.send('isready')
        engine.read('readyok')
        engine.send('usinewgame')
    engine.send('position sfen '+position)
    engine.send(mode)
    stop = None
    if mode == 'go infinite':
        time.sleep(0.5)
        stop = engine.send('stop')
    return engine.read('bestmove', stop)


def check_case(engine, label, mode, position, refs, reset, expected_inheritance):
    rows = run(engine, position, mode, label, reset)
    key = 'rook_attack' if position == ATTACK else 'after_rook'
    r = analyze(key, mode, 5, refs[key], rows)
    inherited = [i for i, s in enumerate(rows) if s == 'info string CORALIA terminal inherited']
    check(len(inherited) == int(expected_inheritance), (label, rows[:8]))
    spent = None
    if key == 'after_rook':
        check(len(refs[key]['legal']) == 42 and len(r['hidden']) == 42, (label, r))
        i = next(i for i,s in enumerate(rows) if s.startswith(TEST+'terminal '))
        parts = rows[i].split()
        spent = int(parts[parts.index('spent')+1])
        if expected_inheritance:
            check(inherited[0] < i and spent == 0, (label, rows))
        else:
            check(spent > 0, (label, rows))
        check(r['best'] == 'resign' and r['score'].startswith('cp ') and r['pv'] == 'resign',
              (label, rows))
    r.update(test=label, new_game=reset, inherited=bool(inherited), spent=spent, input=position)
    print(label, r['score'], r['best'], len(r['hidden']), bool(inherited), spent, flush=True)
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('edition', choices=('R1', 'N3'))
    ap.add_argument('binary', type=Path)
    ap.add_argument('--out', type=Path, default=Path(__file__).resolve().parent/'results'/'inheritance')
    args = ap.parse_args()
    binary = args.binary.resolve(strict=True)
    cwd = binary.parent.parent if binary.parent.name.lower() == 'engine' else binary.parent
    out = args.out/args.edition
    out.mkdir(parents=True, exist_ok=False)
    sha = digest(binary)
    direct = attack_position()
    via = ATTACK+' moves 2h1h'
    refs = {'rook_attack': reference(ATTACK, 'mate'), 'after_rook': reference(direct, 'mate')}
    report = []
    with (out/'usi.txt').open('w', encoding='utf-8') as log:
        engine = Engine(binary, cwd, args.edition, log)
        try:
            for mode in ('go infinite', 'go depth 5'):
                for name, pos, reset, inherited in (
                        ('attack', ATTACK, True, False),
                        ('same_history', via, False, True),
                        ('new_direct', direct, True, False),
                        ('attack_again', ATTACK, True, False),
                        ('different_history', direct, False, False),
                        ('attack_before_reset', ATTACK, True, False),
                        ('new_game_with_moves', via, True, False)):
                    report.append(check_case(engine, name, mode, pos, refs, reset, inherited))
        finally:
            engine.close()
    check(digest(binary) == sha, 'Binary changed while testing')
    save(out/'summary.json', dict(edition=args.edition, engine=engine.name, sha256=sha,
                                 cases=len(report), passed=len(report), results=report))


if __name__ == '__main__':
    main()
