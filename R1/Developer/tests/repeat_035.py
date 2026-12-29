#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Time-limited observations on the two games. python -B repeat_035.py engine --runs 10
Use cshogi to replay the lines independently. Keep misses in the log.
This supplement does not substitute for the fixed-depth and proof tests."""
import argparse
from pathlib import Path
from collections import Counter
import cshogi
from verify import Session, parse, check
from test_035 import G1_117, G1_119, G2_124, G2_126, SILVER, BISHOP

def board_at(position):
    b=cshogi.Board()
    for token in position.split()[3:]:
        m=b.move_from_usi(token)
        check(m and b.is_legal(m),token)
        b.push(m)
    return b

def replay(pos,row):
    b=board_at(pos)
    attacker=b.turn if row.score>0 else 1-b.turn
    for u in row.line:
        m=b.move_from_usi(u)
        check(m and b.is_legal(m),(pos,row,u,b.sfen()))
        b.push(m)
        if row.unit=='mate' and b.turn!=attacker:
            check(b.is_check(),('Missing check',row,u))
    if row.unit=='mate':
        check(len(row.line)==abs(row.score) and b.is_check(),row)
    return b.is_check() and not list(b.legal_moves)

def command(e,position,pv,ms):
    e.ask(position)
    e.ask('go movetime '+str(ms))
    lines=e.collect('bestmove',30)
    batch=[]
    first=None
    for msg in lines:
        v=parse(msg)
        if not v: continue
        if v.rank==1:
            batch=[]
            if v.unit=='mate' and first is None: first=v.score
        batch.append(v)
    check(batch and batch[0].rank==1 and lines[-1].split()[1]==batch[0].line[0],lines[-5:])
    check(len(batch)<=pv,batch)
    terminal=[replay(position,v) for v in batch]
    tokens=lines[-1].split()
    if len(tokens)>3 and len(batch[0].line)>1:
        check(tokens[3]==batch[0].line[1],(tokens,batch[0]))
    return batch,first,terminal

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('engine',type=Path)
    p.add_argument('--runs',type=int,default=10)
    p.add_argument('--ms',type=int,default=500)
    p.add_argument('--hash',type=int,default=1024)
    p.add_argument('--threads',type=int,default=4)
    p.add_argument('--logs',type=Path)
    a=p.parse_args()
    e=Session(a.engine.resolve(strict=True),a.logs)
    summary=Counter()
    try:
        e.start(dict(Threads=a.threads,MultiPV=1,NetworkDelay=0,NetworkDelay2=0,
            MaxMovesToDraw=320,ResignValue=99999,USI_Ponder="false",USI_OwnBook="false",
            BookFile="no_book",USI_Hash=a.hash))
        for name,positions,pv in [('game1',[(117,G1_117),(119,G1_119)],1),
                                  ('game2',[(124,G2_124),(126,G2_126)],1),
                                  ('tie',[(126,G2_126)],5)]:
            e.ask(f'setoption name MultiPV value {pv}')
            for i in range(a.runs):
                e.ask('isready')
                e.collect('readyok')
                e.ask('usinewgame')
                for index,pos in positions:
                    rows,first,terminal=command(e,pos,pv,a.ms)
                    r=rows[0]
                    key=f'{name}/{index}'
                    plays=[' '.join(v.line) for v in rows]
                    if index==117: match=r.unit=='mate' and r.score==-14
                    if index==119: match=r.unit=='mate' and r.score==-12 and r.line[0]=='3c3g'
                    if index==124: match=r.unit=='cp' and plays[0]=='2f2g+ 3f2g '+SILVER and terminal[0]
                    if index==126: match=r.unit=='cp' and plays[0]==SILVER and terminal[0]
                    if pv>1: match=match and len(rows)==pv and plays[1]==BISHOP and terminal[1]
                    summary[key]+=int(match)
                    if index==119: summary['first mate at 119 = -12']+=int(first==-12)
                    print(name,i+1,index,pv,'first_mate',first,'final',r.unit,r.score,plays[:2],match,flush=True)
                e.save(f'{name}-{i+1:02}',False)
                e.record=e.header[:]
        print('All final PV moves legal, first moves equal bestmove. Counts at',a.ms,'ms:')
        for k,v in summary.items(): print(f'{k} {v}/{a.runs}')
    finally:
        e.finish()
if __name__=='__main__': main()
