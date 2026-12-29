#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""実戦156手後。再検討の全順位・投了・駒損の独立検査。cshogi を使用する。"""
from pathlib import Path
from time import monotonic, sleep
import argparse
import cshogi as cs
from test_resign034 import HISTORY, EXPECTED, POSITION
from verify import Session, parse, check


def audit(lines):
    settled=False
    groups=0
    complete=[]
    for s in lines:
        row=parse(s)
        if not row:
            continue
        if row.line == ['resign']:
            if settled:
                check(len(complete)==5,complete)
            settled=True
            complete=[]
            groups+=1
        if settled:
            check(row.rank==len(complete)+1 and row.unit=='cp' and row.score==-35551, row)
            complete.append(' '.join(row.line))
            check(complete[-1]==EXPECTED[row.rank-1],row)
    check(complete==EXPECTED and lines[-1]=='bestmove resign',lines[-6:])
    return groups


def replay():
    points = {cs.PAWN:90,cs.LANCE:315,cs.KNIGHT:405,cs.SILVER:495,cs.GOLD:540,
              cs.BISHOP:855,cs.ROOK:990,0:0}
    for pv,cost in zip(EXPECTED[1:],[450,495,855,855]):
        b=cs.Board()
        for mv in HISTORY.split()[3:]:
            b.push_usi(mv)
        check(POSITION=='position sfen '+b.sfen(),b.sfen())
        loss=0
        for i,move in enumerate(pv.split()):
            m=b.move_from_usi(move)
            check(b.is_legal(m),(b.sfen(),move))
            pt=b.piece_type(cs.move_to(m))
            if pt>cs.KING:
                pt-=8
            loss+=points[pt]*(1 if i%2 else -1)
            b.push(m)
            if i%2:
                check(b.is_check(),(pv,i))
        check(not list(b.legal_moves) and loss==cost,(pv,loss,cost))
        print('PASS legal mate PV',pv,'net loss',loss)


def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('engine',type=Path)
    args=cli.parse_args()
    replay()
    e=Session(args.engine.resolve(),None)
    try:
        e.start(dict(Threads=4,USI_Hash=64,MultiPV=5,ResignValue=99999,USI_OwnBook='false',BookFile='no_book'))
        for i,ms in enumerate([100]*20+[3700,8000,25300]):
            if i%2==0:
                e.ask('isready')
                e.collect('readyok')
                e.ask('usinewgame')
            e.ask(HISTORY)
            start=monotonic()
            if ms==100:
                e.ask('go movetime 100')
            else:
                e.ask('go infinite')
                sleep(ms/1000)
                check(all(not s.startswith('bestmove') for s in tuple(e.inbox.queue)), 'bestmove before stop')
                e.ask('stop')
            lines=e.collect('bestmove',10)
            print('PASS',i+1,'reset' if i%2==0 else 'reuse',ms,'ms',audit(lines),
                  'complete groups after proof; elapsed',round(monotonic()-start,3),'s')
    finally:
        e.finish()
    print('PASS 23/23, stable MultiPV 1..5, all returned bestmove resign')


if __name__=='__main__':
    main()
