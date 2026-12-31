#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Check root interpositions in a CORALIA 1.0 beta2 source/binary pair.

python verify_no_precheck.py R1 /path/to/R1/engine/CORALIA_AVX2 --out rerun
Pass --source /path/to/Developer/source if not next to the executable tree.
Requires Python 3.10+, cshogi 1.3.7. Logs use CORALIA_TRACE=1.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import subprocess
import threading
import time
import cshogi
from terminal_tree import ATTACK, IMAGES, attack_position, only_blocks

# alpha2_games.csv, game 3. Positions just before and after the reported one.
BEFORE = 'lr4snl/3g2k2/2n1ppppp/2P1s1g2/P2P3PP/3GS4/L+pN1P4/1S1G3R1/1K5NL b 2B5Pp 75'
MOVES = ('8h8g', '8a8g+', 'P*8h', '8g9g')
# test_blocks.py and test_infinite_blocks.py. Each allows at least one escape.
ESCAPES = {
    '20260920223001': 'ln1+R2knl/4Ssgs1/p4p1p1/3P2P1p/2P3pP1/PPp1pP2P/1p1GP4/1sGK3R1/LN3+b1NL w Pbg 100',
    '20260920100005': 'lnsgk4/4l1g2/prpp+Bp+Bpp/9/1p4pP1/PLP3P2/3PPP1SP/6R2/+pN1GKG2L w SNsnp 50',
    '20261217213002': 'lnr6/1k1+R5/1ppS3pl/1n1n2+b1p/p5gs1/2P2Pb2/PPNPP2PP/2K1G4/L1S5L w GS5Pg 106',
    'flight': '4r3k/9/9/9/9/9/9/9/4K4 b P 1',
}
MIXED = '1ng1G3l/lrk1+R4/ppppSpp1p/4p4/9/2P6/PP1PPPP1P/1B7/LNSGKGSNL w BSn2p 30'
ONLY = '8k/6G2/7GR/9/9/9/9/9/K8 w r2b2g4s4n4l18p 320'
R2 = '3B5/1l2+Ssk1l/2pp1p1gp/+Rp2p4/p1PPsn3/+r8/1g2P3P/2sg3+p1/K4N2L b BGNLPn5p 159'
TERMINALS = {'only': ONLY, 'R2_158': R2, 'figure1': IMAGES['figure1'], 'after_rook': attack_position()}
POST = {'mixed': MIXED, 'figure2': IMAGES['figure2']}
TERMINAL = 'info string CORALIA terminal blocks verified'
PROOF = 'info string CORALIA proof ply '
VERIFIED = 'info string CORALIA root mate verified'
START = 'info string BLOCKSTART '
TEST = 'info string BLOCKTEST '
HIDDEN = 'info string CORALIA blocks ply '


def check(ok, why):
    if not ok:
        raise AssertionError(why)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save(path, obj):
    path.write_text(json.dumps(obj, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')


def inspect_sources(root):
    """Deleted pre-proof path. Also inventory df-pn calls in island/ for review."""
    needed = [root/'island'/name for name in ('blocks.h', 'session.h')]
    check(all(p.is_file() for p in needed), f'Missing source in {root}')
    files = sorted(f for f in root.rglob('*') if f.suffix in ('.h', '.hpp', '.cpp', '.cc', '.c', '.inl'))
    forbidden = ('MateCheck', 'confirmRoot', 'certifiedReplies')
    counts = dict.fromkeys(forbidden, 0)
    island_sha, locations = {}, []
    for f in files:
        data = f.read_text(encoding='utf-8-sig', errors='replace')
        for word in forbidden:
            counts[word] += len(re.findall(r'\b'+word+r'\b', data))
        if f.parent == root/'island':
            island_sha[f.name] = digest(f)
            for n, line in enumerate(data.splitlines(), 1):
                if re.search(r'\b(?:mate_dfpn|terminal|findAfterMate|inspectBlocks|reviewBlocks)\s*\(', line):
                    locations.append(f'{f.name}:{n} {line.strip()}')
    session_calls = [x for x in locations if x.startswith('session.h:') and 'mate_dfpn(' in x]
    return dict(files_checked=len(files), forbidden_identifiers=counts, island_sha256=island_sha,
                session_dfpn_calls=session_calls,
                call_sites_for_review=locations)


def push(board, u):
    m = board.move_from_usi(u)
    check(board.is_legal(m), (board.sfen(), u))
    board.push(m)


def positions():
    b = cshogi.Board(BEFORE)
    out = {'ply74': b.sfen()}
    for i, u in enumerate(MOVES, 75):
        push(b, u)
        out['ply'+str(i)] = b.sfen()
    out.update(ESCAPES)
    out.update(TERMINALS)
    out.update(POST)
    out['rook_attack'] = ATTACK
    return out


def reference(sfen, expect):
    """External classification, never an input to USI and not part of engine work."""
    b = cshogi.Board(sfen)
    solver = cshogi.DfPn(depth=63, nodes=800000, draw_ply=1024)
    if b.is_check():
        solver.search_andnode(b)
    else:
        solver.search(b)
    name = {solver.MATE: 'mate', solver.NO_MATE: 'no_mate', solver.UNKNOWN: 'unknown'}[solver.result]
    check(name == expect, (sfen, name))
    replies = sorted(cshogi.move_to_usi(m) for m in b.legal_moves)
    captures = {}
    if sfen in (MIXED, ONLY, IMAGES['figure1']):
        # These controls have no king flight or capture, so N = 0.
        # Exhaustively check for immediate checkmate by taking each block.
        for u in replies:
            push(b, u)
            captures[u] = []
            for m in b.legal_moves:
                move = cshogi.move_to_usi(m)
                if move[2:4] != u[2:4]:
                    continue
                b.push(m)
                if b.is_check() and not list(b.legal_moves):
                    captures[u].append(move)
                b.pop()
            b.pop()
        effective = {u for u in captures if not captures[u]}
        check(effective == ({'N*6b'} if sfen == MIXED else set()), captures)
    if expect == 'mate' and b.is_check():
        tree = only_blocks(sfen, rook_only=sfen == TERMINALS['after_rook'])
        check(tree['all_blocks_and_captures'] == (sfen in TERMINALS.values()), tree)
    else:
        tree = {}
    return dict(sfen=sfen, in_check=b.is_check(), result=name, depth_limit=63, terminal_tree=tree,
                nodes=solver.searched_node, legal=replies, immediate_capture_mates=captures)


class Engine:
    def __init__(self, binary, cwd, edition, log):
        self.log = log
        self.inbox = queue.Queue()
        self.start = time.monotonic()
        self.proc = subprocess.Popen([str(binary)], cwd=cwd,
            env=dict(os.environ, CORALIA_TRACE='1'), stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=self.pump, daemon=True).start()
        self.send('usi')
        rows = self.read('usiok')
        self.name = next(s[8:] for s in rows if s.startswith('id name '))
        check(edition in self.name and '1.0β2' in self.name, self.name)
        options = {s.split(' type ')[0][12:] for s in rows if s.startswith('option name ')}
        for key, val in dict(Threads=1, USI_Hash=32, PvInterval=300, MultiPV=5,
                USI_OwnBook='false', BookFile='no_book', CORALIA_AddOn='true',
                ResignValue=99999, MaxMovesToDraw=0, NetworkDelay=0, NetworkDelay2=0,
                GenerateAllLegalMoves='true').items():
            check(key in options, ('missing option', key))
            self.send(f'setoption name {key} value {val}')

    def pump(self):
        for line in self.proc.stdout:
            self.inbox.put((time.monotonic(), line.decode('utf-8', errors='replace').strip()))
        self.inbox.put((time.monotonic(), None))

    def send(self, s):
        now = time.monotonic()
        if s != 'stop':
            print(f'{now-self.start:.6f} > {s}', file=self.log, flush=True)
        self.proc.stdin.write((s+'\n').encode('ascii'))
        self.proc.stdin.flush()
        return now

    def read(self, end, stop=None):
        deadline = time.monotonic()+60
        rows = []
        deferred_stop = stop
        while True:
            stamp, s = self.inbox.get(timeout=max(0.01, deadline-time.monotonic()))
            check(s is not None, 'Unexpected process exit')
            if deferred_stop is not None and stamp >= deferred_stop:
                print(f'{deferred_stop-self.start:.6f} > stop', file=self.log)
                deferred_stop = None
            print(f'{stamp-self.start:.6f} < {s}', file=self.log)
            rows.append(s)
            if s.split(' ')[0] == end:
                check(stop is None or stop <= stamp, 'bestmove before stop')
                return rows

    def run(self, tag, sfen, command, width):
        print(f'# {tag}', file=self.log)
        self.send(f'setoption name MultiPV value {width}')
        self.send('isready')
        self.read('readyok')
        self.send('usinewgame')
        self.send('position sfen '+sfen)
        self.send(command)
        stop = None
        if command.startswith('go infinite'):
            time.sleep(0.4)
            stop = self.send('stop')
        return self.read('bestmove', stop)

    def close(self):
        if self.proc.poll() is None:
            self.send('quit')
        check(self.proc.wait(timeout=10) == 0, 'Engine exit code')


def analyze(key, command, width, ref, rows):
    indices = lambda prefix: [i for i, s in enumerate(rows) if s.startswith(prefix)]
    verified, starts, tests, removed = map(indices, (VERIFIED, START, TEST, HIDDEN))
    terminal = indices(TERMINAL)
    probes = indices(PROOF)
    witnesses = [i for i in probes if 'result witness' in rows[i]]
    guides = indices('info string CORALIA hint verified ply ')
    hidden = set()
    for i in tests+removed:
        hidden.update(re.search(r'hidden \[([^\]]*)\]', rows[i])[1].split())
    best = rows[-1].split()[1]
    pvs, final = [], {}
    for i, s in enumerate(rows):
        if not s.startswith('info ') or ' pv ' not in s or ' score ' not in s:
            continue
        a, line = s.split(' pv ', 1)
        words = a.split()
        rank = int(words[words.index('multipv')+1]) if 'multipv' in words else 1
        score = ' '.join(words[words.index('score')+1:words.index('score')+3])
        if rank == 1:
            final.clear()
        b = cshogi.Board(ref['sfen'])
        if line != 'resign':
            for u in line.split():
                push(b, u)
        pvs.append((i, rank, score, line))
        final[rank] = (score, line)
    check(final and final[1][1].split()[0] == best, (key, best, final))
    for i in tests+removed:
        excluded = set(re.search(r'hidden \[([^\]]*)\]', rows[i])[1].split())
        check(all(line.split()[0] not in excluded for n, rank, score, line in pvs if n > i),
              (key, 'a hidden move appeared after exclusion', i, excluded))
    if key not in TERMINALS:
        check(indices('info string BLOCKEND ordinary '), (key, 'missing trace end'))
        check(not terminal, (key, terminal))
    heads = {pv.split()[0] for score, pv in final.values()}
    check(all(rows[i].startswith(START+'post ') for i in starts), (key, 'pre/resume start'))
    stage = 'terminal' if key in TERMINALS else 'post'
    check(all(rows[i].startswith(TEST+stage+' ') for i in tests), (key, 'wrong stage'))
    if ref['result'] == 'no_mate':
        check(not (verified or starts or tests or removed or hidden), (key, 'unexpected check or hidden move', hidden))
        check(best in ref['legal'], (key, best))
        # A move forced by searchmoves might itself lose by mate. This is not
        # a proof for the unrestricted position and cannot remove any root move.
        if ' searchmoves ' not in command:
            check(all(score.startswith('cp ') for i, rank, score, line in pvs), (key, 'unexpected mate score'))
        if key == 'ply75':
            check(final[1][1].startswith('8a8g+ P*8h 8g9g'), final)
            check(all(len(line.split()) > 1 for i, rank, score, line in pvs if rank == 1), (key, 'one-ply output'))
        if key == 'ply76':
            check(final[1][1].startswith('P*8h 8g9g'), final)
        if key == '20260920223001' and ' searchmoves ' in command:
            check(best == command.split()[-1], (key, command, best))
        elif ref['in_check'] and width >= len(ref['legal']):
            check(set(ref['legal']) == heads, (key, ref['legal'], heads))
    elif key == 'rook_attack':
        check(not (verified or starts or tests or removed or hidden), (key, 'unexpected root classification'))
        check(final[1] == ('mate 1', '2h1h'), (key, final))
        check(all(score == 'mate 1' and line == '2h1h'
                  for i, rank, score, line in pvs if rank == 1 and score.startswith('mate ')),
              (key, 'wrong mate length'))
    elif key in TERMINALS:
        check(len(terminal) == len(tests) == 1 and terminal[0] < tests[0], (key, terminal, tests))
        check(not (starts or probes), (key, 'non-terminal processing'))
        check(hidden == set(ref['legal']), (key, hidden))
        check(all(line == 'resign' and score.startswith('cp ') for i, rank, score, line in pvs),
              (key, 'non-resign output', pvs[:5]))
    else:
        check(len(verified) == len(starts) == len(tests) == 1, (key, verified, starts, tests))
        # Ordinary-search guides can be fully verified before a fresh df-pn
        # witness is needed. Both paths must precede the root certificate.
        evidence = sorted(witnesses+guides)
        check(evidence and evidence[0] < verified[0] < starts[0] < tests[0],
              (key, evidence, verified, starts, tests))
        check(all(starts[0] < i < tests[0] for i in removed), (key, removed))
        if key == 'mixed':
            check(hidden == {'7a6b'}, (key, hidden))
            check(final == {1: ('mate -4', 'N*6b S*6a 7a6a 5b6a')}, final)
            b = cshogi.Board(ref['sfen'])
            for i, move in enumerate(final[1][1].split(), 1):
                push(b, move)
                if i % 2 == 0:
                    check(b.is_check(), (key, i, move))
            check(not list(b.legal_moves), (key, 'not checkmated'))
        if key == 'figure2':
            check(hidden == {'P*1c'}, (key, hidden))
            check(final == {1: ('mate -2', '1b2a G*3b')}, final)
            for sequence in ('1b2a G*3b', 'P*1c 1d1c+ 1b2a G*3b'):
                b = cshogi.Board(ref['sfen'])
                for i, u in enumerate(sequence.split(), 1):
                    push(b, u)
                    if i % 2 == 0:
                        check(b.is_check(), (key, sequence, i))
                check(not list(b.legal_moves), (key, 'not checkmated', sequence))
        check(all(line.split()[0] not in hidden for i, rank, score, line in pvs if i > tests[0]),
              (key, 'hidden move after post review'))
    return dict(position=key, command=command, width=width, reference=ref['result'],
                probes=len(probes), witnesses=len(witnesses), verified_hints=len(guides),
                verified=len(verified),
                start_post=len(starts), test_post=len(tests) if stage=='post' else 0,
                terminal_verified=len(terminal), test_terminal=len(tests) if stage=='terminal' else 0,
                hidden=sorted(hidden),
                best=best, score=final[1][0], pv=final[1][1], pv_rows=len(pvs),
                pre_review_hidden_outputs=sum(line.split()[0] in hidden for i, rank, score, line in pvs))


def cases():
    for key in ('rook_attack', *TERMINALS, *POST):
        yield key, 'go infinite', 5
    for key in ('rook_attack', 'after_rook', 'figure1', 'figure2'):
        yield key, 'go depth 5', 5
    for key in ('ply74', 'ply75', 'ply76', 'ply77', 'ply78', *ESCAPES):
        yield key, 'go depth 8', 5
        yield key, 'go infinite', 5
    for key in ('ply75', 'ply76'):
        yield key, 'go depth 8', 1
    for move in ('4b5a', 'G*4a', 'B*4a'):
        yield '20260920223001', 'go depth 6 searchmoves '+move, 5


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('edition', choices=('R1', 'N3'))
    ap.add_argument('binary', type=Path)
    ap.add_argument('--source', type=Path)
    ap.add_argument('--out', type=Path, default=Path(__file__).resolve().parent/'results')
    args = ap.parse_args()
    binary = args.binary.resolve(strict=True)
    cwd = binary.parent.parent if binary.parent.name.lower() == 'engine' else binary.parent
    source = args.source if args.source else cwd/'Developer'/'source'
    out = args.out/args.edition
    out.mkdir(parents=True, exist_ok=False)
    sha = digest(binary)
    static = inspect_sources(source)
    save(out/'source.json', static)
    check(not any(static['forbidden_identifiers'].values()), static['forbidden_identifiers'])
    session_calls = static['session_dfpn_calls']
    check(len(session_calls) == 1 and 'solver.mate_dfpn(p,cap)' in session_calls[0].replace(' ', ''), session_calls)
    refs = {k: reference(s, 'mate' if k in TERMINALS or k in POST or k == 'rook_attack' else 'no_mate') for k, s in positions().items()}
    save(out/'reference.json', refs)
    results, errors = [], []
    with (out/'usi.txt').open('w', encoding='utf-8') as log:
        engine = Engine(binary, cwd, args.edition, log)
        try:
            for key, command, width in cases():
                ctx = f'{key} / {command} / {width}'
                lines = engine.run(ctx, refs[key]['sfen'], command, width)
                try:
                    result = analyze(key, command, width, refs[key], lines)
                    results.append(result)
                    print('PASS', ctx, result['score'], result['best'], flush=True)
                except AssertionError as exc:
                    errors.append([ctx, str(exc)])
                    print('FAIL', ctx, str(exc), flush=True)
        finally:
            engine.close()
    normal = [r for r in results if r['reference'] == 'no_mate']
    restricted = [r for r in normal if ' searchmoves ' in r['command']]
    check(any(r['probes'] > 0 for r in normal), 'no parallel proof activity reported')
    check(sha == digest(binary) and static == inspect_sources(source), 'Files changed during test')
    summary = dict(edition=args.edition, engine=engine.name, sha256=sha,
                   cases=len(list(cases())), passed=len(results), errors=errors,
                   no_mate_root_cases=len(normal), restricted_cases=len(restricted),
                   no_mate_root_probes=sum(r['probes'] for r in normal),
                   no_mate_block_tests=sum(r['test_post'] for r in normal),
                   proven_mate_cases=len(results)-len(normal), details=results)
    save(out/'summary.json', summary)
    print(args.edition, str(len(results))+'/'+str(summary['cases']), 'errors', errors)
    if errors:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
