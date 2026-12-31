#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Replay fixed beta references and ShogiHome's five-PV continuous analysis.

Python 3.10+, cshogi 1.3.7. No network access, no installation changes.
Usage: python verify_bulk.py R1 /path/to/engine/CORALIA_AVX2 --out results
"""
import argparse
import hashlib
import json
import os
import queue
import subprocess
import threading
import time
from pathlib import Path
import cshogi

BASE=Path(__file__).resolve().parent
SFEN='lr4snl/3g2k2/2n1ppppp/2P1s1g2/P2P3PP/3GS4/LSN1P4/3G3R1/1K5NL w 2B6Pp 76'


def dump(x):
    return json.dumps(x, ensure_ascii=False)


class USI:
    def __init__(self, binary, edition, mb, width, stream):
        self.log=stream
        self.q=queue.Queue()
        cwd=binary.parent
        if cwd.name.lower()=='engine': cwd=cwd.parent
        self.proc=subprocess.Popen([str(binary)],cwd=cwd,env=dict(os.environ,CORALIA_TRACE="1"),
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        self.t0=time.monotonic()
        threading.Thread(target=self.pump,daemon=True).start()
        self.send("usi")
        hello=self.read("usiok")
        self.identifier=next(line for t,line in hello if line.startswith('id name '))
        if edition not in self.identifier or '1.0β2' not in self.identifier:
            raise RuntimeError(self.identifier)
        options={line.split(' type ')[0][12:] for t,line in hello if line.startswith('option name ')}
        settings=dict(Threads=1,USI_Hash=mb,MultiPV=width,PvInterval=300,USI_OwnBook='false',
                      BookFile='no_book',NetworkDelay=0,NetworkDelay2=0,ResignValue=99999,
                      MaxMovesToDraw=0,Stochastic_Ponder='false',USI_Ponder='false',CORALIA_AddOn='true')
        for key,value in settings.items():
            if key in options:
                self.send(f"setoption name {key} value {value}")
            elif key not in {'USI_Ponder','Stochastic_Ponder'}:
                raise RuntimeError('Missing option '+key)
        self.ready()

    def pump(self):
        for line in self.proc.stdout:
            self.q.put((time.monotonic(),line.decode('utf-8',errors='replace').strip()))
        self.q.put((time.monotonic(),None))

    def send(self,s):
        ts=time.monotonic()
        if s!='stop':
            print(f"{ts-self.t0:.6f} > {s}",file=self.log,flush=True)
        self.proc.stdin.write((s+'\n').encode('ascii'))
        self.proc.stdin.flush()
        return ts

    def read(self,end,timeout=60,stop=None):
        lines=[]
        deadline=time.monotonic()+timeout
        while True:
            t,s=self.q.get(timeout=max(0.001,deadline-time.monotonic()))
            if s is None: raise RuntimeError('Engine exited unexpectedly')
            if stop is not None and t>=stop:
                print(f"{stop-self.t0:.6f} > stop",file=self.log)
                stop=None
            print(f"{t-self.t0:.6f} < {s}",file=self.log)
            lines.append((t,s))
            if s.split(' ')[0]==end: return lines

    def ready(self):
        self.send('isready')
        self.read('readyok')
        self.send('usinewgame')

    def close(self):
        if self.proc.poll() is None: self.send('quit')
        self.proc.wait(timeout=10)
        if self.proc.returncode!=0: raise RuntimeError('Exit '+str(self.proc.returncode))

    def run(self,position,depth=0,seconds=0):
        self.ready()
        self.send(position)
        start=self.send(f'go depth {depth}' if depth else 'go infinite')
        stop=None
        if not depth:
            time.sleep(seconds)
            stop=self.send('stop')
        lines=self.read('bestmove',stop=stop)
        if not depth:
            forbidden=('info string BLOCKSTART ', 'info string BLOCKTEST ', 'info string CORALIA blocks ply ',
                       'info string CORALIA terminal blocks verified', 'info string CORALIA root mate verified')
            if any(s.startswith(forbidden) for t,s in lines): raise RuntimeError('Unexpected block classification')
            if not any(s.startswith('info string CORALIA proof ply ') for t,s in lines): raise RuntimeError('No probe log')
        best=lines[-1][1].split()[1]
        if stop and lines[-1][0]<stop: raise RuntimeError('Premature bestmove')
        root=cshogi.Board()
        if position.startswith('position sfen '):
            root.set_sfen(position[len('position sfen '):])
        else:
            for u in position.split()[3:]:
                m=root.move_from_usi(u)
                if not root.is_legal(m): raise ValueError((position,u))
                root.push(m)
        if not root.is_legal(root.move_from_usi(best)): raise ValueError((position,best))
        rows=[]
        ordinary=None
        for t,s in lines:
            if s.startswith('info string BLOCKEND ordinary '):
                ordinary=int(s.split()[4])
            if not (s.startswith('info ') and ' pv ' in s and ' score 'in s): continue
            pre,pv=s.split(' pv ',1)
            parts=pre.split()
            i=parts.index('score')
            board=root.copy()
            moves=pv.split()
            for u in moves:
                m=board.move_from_usi(u)
                if not board.is_legal(m): raise ValueError(('illegal PV',position,s,u))
                board.push(m)
            rows.append(dict(wall_ms=round((t-start)*1e3,3),before_stop=stop is None or t<stop,
                rank=int(parts[parts.index('multipv')+1]) if 'multipv'in parts else 1,
                depth=int(parts[parts.index('depth')+1]),engine_ms=int(parts[parts.index('time')+1]),
                val=' '.join(parts[i+1:i+3]),bound=next((v for v in parts if v.endswith('bound')),None),
                count=len(moves),pv=pv,legal=True))
        return best,ordinary,rows


def fixed(args,ed,output):
    cases=list(map(json.loads,(BASE/(ed+'_fixtures.jsonl')).read_text(encoding='utf-8').splitlines()))
    report={}
    with (output/'fixed.jsonl').open('w',encoding='utf-8') as f, (output/'fixed_usi.txt').open('w',encoding='utf-8') as log:
        for test,mb in [('blocks',16),('opening',64)]:
            e=USI(args.binary,ed,mb,1,log)
            records=[]
            try:
                for case in cases:
                    if case['test']!=test: continue
                    best,ordinary,rows=e.run(case['position'],case['depth'])
                    last=next(r for r in reversed(rows) if r['rank']==1)
                    expected=case['expected']
                    actual=dict(best=best,ord=ordinary,pv=last['pv'],val=last['val'])
                    match={k:actual[k]==v for k,v in expected.items()}
                    match['depth']=last['depth']==case['depth']
                    r=dict(case,actual=actual,match=match,pv_rows=len(rows),legal=True,pass_all=all(match.values()))
                    records.append(r)
                    print(dump(r),file=f,flush=True)
                    if not r['pass_all']: print('MISMATCH',ed,dump(r),flush=True)
            finally:
                e.close()
            result={k:sum(r['match'][k] for r in records)for k in records[0]['match']}
            result.update(cases=len(records),all_pass=sum(r['pass_all']for r in records),
                          all_pv_rows_legal=sum(r['pv_rows']for r in records))
            report[test]=result
            print(ed,test,dump(result),flush=True)
    return report


def live(args,ed,output):
    with (output/'live_usi.txt').open('w',encoding='utf-8') as log:
        e=USI(args.binary,ed,64,5,log)
        try: best,ordinary,rows=e.run('position sfen '+SFEN,seconds=args.seconds)
        finally: e.close()
    with (output/'live.jsonl').open('w',encoding='utf-8') as f:
        for row in rows: print(dump(row),file=f)
    all_lead=[r for r in rows if r['rank']==1]
    exact=[r for r in all_lead if not r['bound'] and r['before_stop']]
    anchor=[r for r in exact if r['pv'].startswith('8a8g+')]
    reply=[r for r in anchor if r['pv'].startswith('8a8g+ P*8h ')]
    result=dict(seconds=args.seconds,best=best,ordinary=ordinary,all_pv_rows_legal=len(rows),all_lead_rows=len(all_lead),
                exact_live_lead=len(exact),rook_first=len(anchor),rook_pawn_followed_by_more=len(reply),
                rook_only=sum(r['count']==1 for r in anchor),shortest_rook=min((r['count']for r in anchor),default=None),
                first_rook_pawn=reply[0] if reply else None,latest_live=exact[-1] if exact else None,
                last_update_at_52s=next((r for r in reversed(all_lead)if r['wall_ms']<=52100 and r['before_stop']),None),
                last_exact_at_52s=next((r for r in reversed(exact)if r['wall_ms']<=52100),None),
                single_move_lead_rows=[r for r in all_lead if r['count']==1],
                late_50s_exact_lead=[r for r in exact if r['wall_ms']>=50000],final=all_lead[-1])
    result['unexpected_block_classification']=False
    result['pass_all']=len(reply)>=2 and result['rook_only']==0 and best=='8a8g+' and exact[-1]['count']>1
    print(ed,'live',dump(result),flush=True)
    return result


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('edition',choices=['R1','N3'])
    ap.add_argument('binary',type=Path)
    ap.add_argument('--out',type=Path,default=BASE/'results')
    ap.add_argument('--only',choices=['live','fixed','all'],default='all')
    ap.add_argument('--seconds',type=float,default=53)
    args=ap.parse_args()
    args.binary=args.binary.resolve(strict=True)
    output=args.out/args.edition
    output.mkdir(exist_ok=True,parents=True)
    summary=dict(edition=args.edition,sha256=hashlib.sha256(args.binary.read_bytes()).hexdigest())
    ok=True
    if args.only!='live':
        v=fixed(args,args.edition,output)
        summary.update(v)
        ok&=all(c['cases']==c['all_pass'] for c in v.values())
    if args.only!='fixed':
        v=live(args,args.edition,output)
        summary['live']=v
        ok&=v['pass_all']
    (output/(args.only+'_summary.json')).write_text(json.dumps(summary,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    if hashlib.sha256(args.binary.read_bytes()).hexdigest()!=summary['sha256']:raise RuntimeError('Binary changed during verification')
    if not ok: raise SystemExit(1)
