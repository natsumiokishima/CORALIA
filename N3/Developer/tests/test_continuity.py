# SPDX-License-Identifier: GPL-3.0
"""Test proof transfer, stopping, ranking, supplementary MultiPV and USI modes.
Run from package root: python Developer/tests/test_continuity.py CORALIA.exe
Time limits allow relatively slow machines. No external Python package needed.
"""
import sys, time
from runtime import timed, limit
from pathlib import Path
from verify import Session, check, parse, ATTACK, BLOCK, MIX, ECONOMY, QUIET

def main():
    e=Session(Path(sys.argv[1]).resolve(strict=True),None)
    def settings(**kw):
        for k,v in kw.items():
            e.ask(f"setoption name {k} value {v}")
        e.ask("isready")
        e.collect("readyok")
        e.ask("usinewgame")
    def run(pos,go,moves="",wait=None,hit=False,addon=True):
        e.ask("position sfen "+pos+(" moves "+moves if moves else ""))
        t=time.monotonic()
        e.ask("go "+go)
        if wait is not None:
            time.sleep(limit(wait))
            e.ask("ponderhit" if hit else "stop")
        result=e.collect("bestmove",30)
        elapsed=round(1000*(time.monotonic()-t))
        lead=[]; rows=[]
        for text in result:
            r=parse(text)
            if r is None: continue
            if r.rank==1:
                lead.append(r)
                rows=[]
            rows.append(r)
            if addon and r.unit=="mate" and r.line!=["resign"]:
                check(abs(r.score)==len(r.line), text)
        move=result[-1].split()[1]
        if lead:
            check(move in (lead[-1].line[0],"resign"),(result[-1],lead[-1]))
            check(len({x.line[0] for x in rows})==len(rows),"Repeated move in last batch")
            print(f"  {timed('go '+go)[3:]} {moves[-13:]} {elapsed}ms {move} {lead[0].unit} {lead[0].score} -> {lead[-1].unit} {lead[-1].score}",flush=True)
        return lead,rows,move
    def stable(lead,bound):
        check(lead and all(r.unit=="mate" and r.score*bound>0 and 0<abs(r.score)<=abs(bound)
                           for r in lead), "Lost proof or worsened bound: "+str(lead[:2]))
    e.start()
    try:
        for n in [1,5]:
            print("Complete principal variation, MultiPV",n)
            settings(MultiPV=n)
            lead,rows,move=run(ATTACK,"movetime 1000")
            check(lead[-1].score==15 and move=="5h3h","No 15-ply proof")
            check(len(rows)==n,"Missing ordinary alternatives")
            moves=[move]
            remaining=14
            while remaining:
                lead,rows,move=run(ATTACK,"movetime 100"," ".join(moves))
                stable(lead,-remaining if len(moves)%2 else remaining)
                check(move!="resign","Premature resignation")
                if len(moves)==1: check(move=="2g3h","Wrong first defense")
                moves.append(move)
                remaining=abs(lead[-1].score)-1
            print("PASS continuous handover",n,len(moves),"plies")
        settings(MultiPV=5)
        lead,rows,move=run(BLOCK,"movetime 600")
        check([r.score for r in rows]==[-8,-4],"Expected both king flights")
        lead,rows,move=run(BLOCK,"movetime 100","2c1c")
        stable(lead,3)
        print("PASS branch from second candidate")
        settings(MultiPV=5)
        lead,rows,move=run(ATTACK,"movetime 1000")
        lead,rows,move=run(ATTACK,"infinite","5h3h",wait=.1)
        stable(lead,-14)
        check(move=="2g3h","stop selected the wrong reply")
        print("PASS stop on defense")
        settings(MultiPV=5,Threads=2)
        lead,rows,move=run(MIX,"infinite searchmoves P*7d G*3h P*8g S*3h P*3f",wait=.25)
        check(move=="S*3h" and [r.unit for r in rows]==["mate"]*2+["cp"]*3,rows)
        check(rows[1].line[0]=="G*3h","Gold in wrong slot")
        print("PASS searchmoves, two regular threads, stop and mixed list")
        settings(MultiPV=2,Threads=1,USI_Ponder="true")
        lead,rows,move=run(ECONOMY,"ponder movetime 200 searchmoves G*1b 2c1b",wait=.1,hit=True)
        check(move=="2c1b" and rows[0].unit=="mate","Wrong ponder decision")
        print("PASS ponderhit")
        settings(USI_Ponder="false")
        lead,rows,move=run(ECONOMY,"depth 4 searchmoves G*1b 2c1b")
        check(move=="2c1b" and [r.score for r in rows]==[1,1] and all(r.unit=="mate" for r in rows),rows)
        print("PASS depth-limited mate ranking")
        # Reuse one live process across both transitions. Stock NAGISA
        # reports a quiet win as mate. CORALIA must display cp again.
        for enabled in (True, False, True):
            settings(CORALIA_AddOn=str(enabled).lower())
            lead,rows,move=run(QUIET,"depth 9 searchmoves 4b3c",addon=enabled)
            check(move=="4b3c" and lead and lead[-1].score>0,rows)
            check(lead[-1].unit==("cp" if enabled else "mate"),rows)
        print("PASS quiet win cp / stock mate / cp after switching")
        settings(ResignValue=500)
        lead,rows,move=run(BLOCK,"movetime 500")
        check(move=="resign","Configured resignation not honored")
        print("PASS explicit resignation")
        settings(ResignValue=99999)
        lead,rows,move=run(BLOCK,"depth 6 searchmoves P*2g")
        check(not lead and move=="resign","A filtered-only request fabricated a mate score")
        print("PASS no fictitious score when searchmoves only allows an omitted block")
    finally: e.finish()
if __name__=="__main__": main()
