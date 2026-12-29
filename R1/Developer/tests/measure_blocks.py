# SPDX-License-Identifier: GPL-3.0
"""Optional four-thread block measurements, including repeated exclusions and deadlines.
Run with an engine path and a fresh output directory. The JSONL captures the complete USI replies.
"""
import os, argparse
from pathlib import Path
import time, re, sys, json, csv, queue
base = Path(__file__).resolve().parent
from verify import Session, parse, BLOCK
from test_infinite_blocks import G157, FLIGHT
cases = {r['case']: r for r in csv.DictReader(open(base / 'blocks4.csv', encoding='utf-8-sig'))}

def start(which, trace=True):
    s = Session(engine_path, None, with_prefix=False, trace=trace)
    s.start(dict(Threads=4, MultiPV=5, USI_Hash=64, BookFile='no_book', USI_OwnBook='false', PvInterval=50))
    return s

def run(s, which, key, ms, rest='', mode='infinite', h=320, w=5):
    for k, v in (('MaxMovesToDraw', h), ('MultiPV', w)):
        s.ask(f'setoption name {k} value {v}')
    s.ask('isready')
    s.collect('readyok')
    s.ask('usinewgame')
    if key in cases:
        pos = 'startpos moves ' + cases[key]['startpos_moves']
        targets = set(cases[key]['mudaai'].split())
    elif key == '185':
        pos = 'sfen ' + BLOCK
        targets = {v + '*2' + u for v in 'PSGLN' for u in 'defg'}
    elif key == 'flight':
        pos = 'sfen ' + FLIGHT
        targets = set()
    else:
        pos = 'sfen ' + G157
        targets = {'G*4g', 'P*4g'}
    s.ask('position ' + pos)
    cmd = 'go ' + mode + ('' if mode == 'infinite' else ' ' + str(ms)) + (' searchmoves ' + rest if rest else '')
    t = time.perf_counter()
    s.ask(cmd)
    raw = []
    sent = None
    while True:
        elapsed = (time.perf_counter() - t) * 1000
        if mode == 'infinite' and sent is None and (elapsed >= ms):
            sent = elapsed
            s.ask('stop')
        try:
            line = s.inbox.get(timeout=(ms - elapsed) / 1000 if mode == 'infinite' and sent is None else 30)
        except queue.Empty:
            if mode == 'infinite' and sent is None:
                continue
            raise
        dt = round((time.perf_counter() - t) * 1000, 3)
        raw.append([dt, line])
        if line is None:
            raise RuntimeError('Died')
        if line.startswith('bestmove '):
            break
    best = line.split()[1]
    hidden = set()
    late = set()
    last = []
    ph = []
    pending = None
    mate = None
    val = None
    nodes = ''
    proofs = []
    ti = None
    for tm, l in raw:
        if 'BLOCKTEST ' in l:
            ph.append(l.split()[3])
            pending = l.split('pending [')[1].split(']')[0].split()
        if ' hidden [' in l:
            hidden.update(l.split(' hidden [')[1].split(']')[0].split())
            if targets and hidden == targets and (ti is None):
                ti = tm
        if 'QUOTA final ' in l:
            nodes = l.split('QUOTA final ')[1].split()[0]
        r = parse(l)
        if not r or not r.line:
            continue
        if r.rank == 1:
            if r.unit == 'mate' and mate is None:
                mate = tm
            last = []
            val = r.unit + str(r.score)
        if r.line[0] in hidden:
            late.add(r.line[0])
        last.append(r.line[0])
    return ([which, key, h, rest, mode, ms, round(dt - sent, 3) if sent is not None else dt, ','.join(ph), len(hidden & targets), len(hidden - targets), None if pending == None else len(pending), ti, mate, val, best, ' '.join(last), ' '.join(sorted(late)), int(best in targets), ' '.join(sorted(targets & set(last))), nodes, sent], raw)

def test(tag, series, trace=True):
    with open(tag + '.csv', 'w', newline='', encoding='utf-8') as f, open(tag + '.jsonl', 'w', encoding='utf-8') as g:
        w = csv.writer(f)
        w.writerow('side case horizon restriction mode limit delay phases hidden wrong pending done_ms mate_ms score bestmove final reappeared badbest badfinal quota stop_sent_ms'.split())
        for which, jobs in series:
            s = start(which, trace)
            try:
                for job in jobs:
                    x, r = run(s, which, *job)
                    w.writerow(x)
                    f.flush()
                    g.write(json.dumps([x, r]) + '\n')
                    g.flush()
            finally:
                s.finish()
import csv, sys, json, statistics
from pathlib import Path

def get(t):
    return list(csv.DictReader(open(t + '.csv')))
ref = {r['case']: set(r['mudaai'].split()) for r in cases.values()}
ref.update({'fallback': {'P*4g', 'G*4g'}, 'flight': set(), '185': {i + '*2' + n for i in 'PLNSG' for n in 'defg'}})

def stats(a):
    return dict(N=len(a), complete=sum((r['pending'] == '0' and (not int(r['wrong'])) and (int(r['hidden']) == len(ref[r['case']])) for r in a)), hit=sum((int(r['hidden']) for r in a)), wrong=sum((int(r['wrong']) for r in a)), bad=sum((int(r['badbest']) for r in a)), final=sum((bool(r['badfinal']) for r in a)), again=sum((bool(r['reappeared']) for r in a)), over=sum((float(r['delay']) > int(r['limit']) for r in a)) if a and a[0]['mode'] == 'movetime' else None, mate=sum((r['score'].startswith('mate') for r in a)))
import re

# Re-parse recorded USI responses independently of verify.parse().
def verify(t):
    a = get(t)
    b = [json.loads(line) for line in open(t + '.jsonl')]
    assert len(a) == len(b)
    out = []
    for i, (r, (x, lines)) in enumerate(zip(a, b), 1):
        hidden = set()
        again = set()
        order = []
        pending = None
        ph = []
        first = None
        used = None
        assert [str(k) if k is not None else '' for k in x] == list(r.values()), (i, r, x)
        for d, v in lines:
            if v.startswith('info string BLOCKTEST '):
                ph.append(v.split()[3])
                pending = len(v.split('pending [')[1].split(']')[0].split())
            h = re.search(' hidden \\[([^\\]]*)\\]', v)
            if h:
                hidden.update(h[1].split())
            if v.startswith('info string BLOCKEND '):
                used = int(v.split()[4]) + int(v.split()[6])
            if v.startswith('info ') and ' pv ' in v and (' score ' in v) and (not v.startswith('info string ')):
                parts = v.split()
                p = parts.index('score')
                if not 'multipv' in parts or parts[parts.index('multipv') + 1] == '1':
                    order = []
                    sc = parts[p + 1] + parts[p + 2]
                    if first is None and parts[p + 1] == 'mate':
                        first = d
                m = parts[parts.index('pv') + 1]
                if m in hidden:
                    again.add(m)
                order.append(m)
        assert v.split()[0] == 'bestmove'
        best = v.split()[1]
        target = ref[r['case']]
        assert int(r['hidden']) == len(target & hidden) and int(r['wrong']) == len(hidden - target)
        assert r['pending'] == (str(pending) if pending != None else '')
        assert r['bestmove'] == best and r['final'].split() == order
        if order:
            assert sc == r['score']
        assert set(r['reappeared'].split()) == again and r['phases'].split(',') == ph or (not ph and (not r['phases']) and (not again))
        assert bool(int(r['badbest'])) == (best in target)
        assert set(r['badfinal'].split()) == target & set(order)
        assert r['mate_ms'] == ('' if first is None else str(first))
        out.append([t, i, r['side'], r['case'], r['mode'], r['limit'], r['bestmove'], int(best in hidden), ' '.join(sorted(hidden & set(order))), ' '.join(sorted(again)), used])
    return out

# Record exclusions and audit the replies for each timing group.
def shoot(tag, jobs):
    test(tag, [('R1-beta', jobs)])
    rows = verify(tag)
    data = get(tag)

    def show(m):
        a = [r for r in data if r['limit'] == m]
        print(tag, m, stats(a), 'excluded later played', [r[:7] for r in rows if str(r[5]) == m and r[7]], 'max', max((float(r['delay']) for r in a)), flush=True)
        print('unsettled', [(r['case'], r['hidden'], r['pending'], r['bestmove']) for r in a if r['pending'] != '0' or r['badfinal'] or r['reappeared'] or int(r['badbest'])], flush=True)
    for m in sorted({r['limit'] for r in data}, key=int):
        show(m)
    return [r['case'] for r in data if r['pending'] != '0' or r['badfinal'] or int(r['badbest']) or (int(r['hidden']) != len(ref[r['case']]))]

def main():
    if not __debug__:
        raise RuntimeError('Run without -O to enable all USI consistency checks.')
    global engine_path
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('engine', type=Path)
    ap.add_argument('out', type=Path)
    args = ap.parse_args()
    engine_path = args.engine.resolve(strict=True)
    args.out.mkdir(parents=True, exist_ok=False)
    os.chdir(args.out)
    short = shoot('short', [('185', m, '', 'movetime') for i in range(10) for m in (100, 500)])
    todo = shoot('real', [(k, 500, '', 'movetime') for k in cases])
    for m in [2000, 5000, 7500, 10000]:
        if not todo:
            break
        todo = shoot('retry' + str(m), [(k, m, '', 'movetime') for k in todo])
    todo = shoot('nodes', [(k, n, '', 'nodes') for k in ['185', '22.202', '36.138', '1.157'] for n in [100000, 2000000]])
    shoot('study', [(k, 7500) for k in ['22.202', '36.138']])
if __name__ == '__main__':
    main()
