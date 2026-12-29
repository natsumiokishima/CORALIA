#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Play the supplied analysis branch with the engine defaults except MultiPV and book.
Observe late PV updates, then deliver a fresh terminal PV before stop.
Usage: python Developer/tests/test_review.py CORALIA.exe [--seconds 28] [--logs folder]
"""
from pathlib import Path
import argparse, time
from runtime import limit
from verify import Session, check, evaluate
from test_display import position, check_batches, identity

def review(e,seconds):
    e.ask("usi")
    e.collect("usiok")
    e.header=e.record[:]
    identity(e)
    e.ask("setoption name BookFile value no_book")
    e.ask("setoption name MultiPV value 5")
    e.ask("isready")
    e.collect("readyok")
    e.ask("usinewgame")
    for ply,delay in [(186,seconds),(192,limit(0.5))]:
        position(e,ply)
        e.ask("go infinite")
        time.sleep(delay)
        e.ask("stop")
        rows=e.collect("bestmove",20)
        groups=check_batches(rows)
        final=evaluate(rows,[],5)
        print("PASS ply",ply,"seconds",delay,"groups",groups,flush=True)
        for r in final:
            print(r.rank, r.unit, r.score, *r.line)
        if ply==186:
            check(any(r.line[0]=="2h2b+" and r.score==7 for r in final), final)
            check(not any(r.line[0]=="2h2b" for r in final),final)
        else:
            check((final[0].score,final[0].line)==(1,["3e3c"]),final)
    position(e,193)
    t=time.monotonic()
    e.ask("go infinite")
    message=[]
    while not any(" pv " in x for x in message):
        message.extend(e.collect("info",2))
    ms=(time.monotonic()-t)*1000
    print("before stop, %.2f ms"%ms,message[-1],flush=True)
    check("score mate - " in message[-1] and message[-1].endswith(" pv resign"),message)
    time.sleep(limit(0.15))
    check(e.inbox.empty(),"Additional output before stop")
    e.ask("stop")
    end=e.collect("bestmove",3)
    check(end==["bestmove resign"],end)
    print("after stop",end[0],flush=True)
    position(e,192)
    e.ask("go movetime 250")
    r=evaluate(e.collect("bestmove",10),[],5)
    check((r[0].score,r[0].line)==(1,["3e3c"]),r)
    print("PASS one move back")

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("engine",type=Path)
    p.add_argument("--seconds",type=float,default=28)
    p.add_argument("--logs",type=Path)
    a=p.parse_args()
    e=Session(a.engine.resolve(strict=True),a.logs)
    try:
        review(e,a.seconds)
        e.save("review",False)
    finally:
        e.finish()
