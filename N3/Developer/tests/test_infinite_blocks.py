# SPDX-License-Identifier: GPL-3.0
"""CORALIA N3 Edition 1.0β2. Require forced mate before screening, and verify USI stop."""
import queue
import re
import sys
import time
from pathlib import Path
from runtime import limit
from verify import Session, check, parse, BLOCK

# Same board as case 1.157. The smaller draw horizon is a test fixture only.
G157 = "5lsSl/3+R1g3/p2pp1k2/3b2npp/5p3/1P2n2sP/2GK2+r2/9/1N4P1L b GPbgsnl8p 157"
FLIGHT = "4r3k/9/9/9/9/9/9/9/4K4 b P 1"
TRACE = re.compile(r"BLOCKTEST (\w+) .*?hidden \[([^\]]*)\] pending \[([^\]]*)\]")

def run(e, name, board, horizon, moves="", width=10):
    for k,v in (("MaxMovesToDraw",horizon),("MultiPV",width)):
        e.ask(f"setoption name {k} value {v}")
    e.ask("isready")
    e.collect("readyok")
    e.ask("usinewgame")
    e.ask("position sfen " + board)
    started = time.monotonic()
    e.ask("go infinite" + (" searchmoves " + moves if moves else ""))
    end = started + limit(12)
    phases, lines = [], []
    pending = None
    while True:
        try:
            s = e.inbox.get(timeout=max(0, end-time.monotonic()))
        except queue.Empty:
            break
        check(s is not None and not s.startswith("bestmove"), f"{name} premature {s}")
        lines.append(s)
        mt = TRACE.search(s)
        if mt:
            phases.append(mt[1])
            pending = mt[3].split()
        if name=="stop":
            if s.startswith("info string CORALIA root mate unconfirmed"): break
        elif pending==[]:
            if name in ("fallback","restricted","only_hidden"): break
            row=parse(s)
            if row and row.unit=="mate" and row.rank==2: break
    time.sleep(limit(0.045))
    # Drain before stop, to catch a premature move even on fast hardware.
    while not e.inbox.empty():
        s=e.inbox.get_nowait()
        check(s is not None and not s.startswith("bestmove"), f"{name} premature {s}")
        lines.append(s)
    sent=time.monotonic()
    e.ask("stop")
    lines+=e.collect("bestmove",5)
    delay=(time.monotonic()-sent)*1000
    final=[]
    confirmed=set()
    verified=False
    for s in lines:
        if s.startswith("info string CORALIA root mate verified"):
            verified=True
        if s.startswith(("info string BLOCKSTART ", "info string BLOCKTEST ", "info string CORALIA blocks ply ")):
            check(verified, f"{name} classification before checked-root proof: {s}")
        mt=TRACE.search(s)
        if mt: confirmed.update(mt[2].split())
        mt=re.search(r"CORALIA blocks ply \d+ hidden \[([^\]]+)\]",s)
        if mt: confirmed.update(mt[1].split())
        r=parse(s)
        if not r or not r.line: continue
        check(r.line[0] not in confirmed, f"{name} reappeared: {s}")
        if r.rank==1: final=[]
        final.append(r)
    best=lines[-1].split()[1]
    pv=[r.line[0] for r in final]
    print(name, "stages", phases, "excluded", sorted(confirmed),
          "final", pv, "best",best,"stop_ms",round(delay,2),flush=True)
    if name!="stop":
        check(verified and phases and all(stage in ("pre","resume","post") for stage in phases),
              f"{name} missing verified root or wrong stages: {phases}")
    check(best not in confirmed, name+" excluded bestmove")
    if name=="stop":
        check(any(s.startswith("info string CORALIA root mate unconfirmed") for s in lines),
              "FLIGHT needs an unconfirmed root")
        check(not verified and not phases and not confirmed, "FLIGHT ran block classification")
        check(best!="resign" and pv and best==pv[0], "FLIGHT lost a legal reply")
    elif name=="block185":
        check(len(confirmed)==20 and pv==["2c1b","2c1c"] and pv[0]==best, "block185 "+str(pv))
        check([(r.unit,r.score) for r in final]==[("mate",-8),("mate",-4)], "block185 scores")
    else:
        check(confirmed=={"P*4g","G*4g"},name+" lost block decisions")
        if name=="only_hidden":
            check(best=="resign" and pv in ([],["resign"]),"retained only ineffective blocks")
            return
        check("P*5g" in pv and best==pv[0] and not confirmed.intersection(pv),name+" lost legal evasion or bestmove")
        if name=="restricted": check(pv==["P*5g"],"searchmoves ignored")
        if name=="fallback": check(len(pv)==7, "effective replies missing "+str(pv))

if __name__=="__main__":
    e=Session(Path(sys.argv[1]).resolve(strict=True),None,trace=True)
    try:
        e.start(dict(Threads=4,USI_Hash=64,BookFile="no_book",USI_OwnBook="false",PvInterval=50))
        run(e,"fallback",G157,164)
        run(e,"restricted",G157,164,"P*4g P*5g G*4g")
        run(e,"only_hidden",G157,164,"P*4g G*4g")
        run(e,"stop",FLIGHT,320)
        run(e,"block185",BLOCK,320,width=5)
        print("PASS infinite: fallback, searchmoves, cancellation and block185")
    finally:
        e.finish()
