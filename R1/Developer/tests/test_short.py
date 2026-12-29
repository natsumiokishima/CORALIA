# SPDX-License-Identifier: GPL-3.0
"""Short-clock integration check. The printed response time is wall-clock time."""
from verify import Session,check,parse,ATTACK,BLOCK,GAME187
from pathlib import Path
import sys,time
from runtime import timed
clock=timed("go movetime 100").split()[-1]
e=Session(Path(sys.argv[1]).resolve(strict=True),None)
e.start()
try:
    for n in (1,5):
        for repeat in range(3):
            e.ask('setoption name MultiPV value '+str(n))
            e.ask('setoption name PvInterval value 300')
            e.ask('isready');e.collect('readyok');e.ask('usinewgame')
            def run(name,position):
                e.ask('position sfen '+position)
                t=time.monotonic()
                e.ask('go movetime 100')
                lines=e.collect('bestmove',10)
                total=(time.monotonic()-t)*1000
                group=[];mate=False
                for line in lines:
                    row=parse(line)
                    if not row: continue
                    if row.rank==1:
                        if mate:check(row.unit=='mate',"Mate lost after discovery")
                        if row.unit=='mate':mate=True
                        group=[]
                    group.append(row)
                check(group and group[0].unit=="mate",f'No proof within {clock} ms for {name}')
                check(group[0].line[0]==lines[-1].split()[1],"bestmove inconsistent")
                check(len(group)==len(set(row.line[0] for row in group)),"Duplicate root")
                print(f"{n} {repeat+1} {name:10} {total:6.2f} ms {group[0].line[0]:5} mate {group[0].score:3} | {len(group)} PV",flush=True)
                return group
            a=run("attack152",ATTACK)
            check(a[0].line[0]=="5h3h" and len(a)==n,"Expected attack with fillers")
            b=run("defense153",ATTACK+" moves 5h3h")
            check(b[0].line[0]=="2g3h" and 0 < -b[0].score < a[0].score,"Proof not transferred")
            c=run("block185",BLOCK)
            check([r.line[0] for r in c]==['2c1b','2c1c'][:n],"Block selection")
            d=run("game187-83",GAME187)
            branch=' '.join(d[0].line[:2])
            f=run("game187-85",GAME187+" moves "+branch)
            check(0<f[0].score<=d[0].score-2,"Lost two-ply certificate")
    print(f"PASS 30 movetime {clock} searches")
finally:
    e.finish()
