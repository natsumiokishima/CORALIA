# SPDX-License-Identifier: GPL-3.0
"""Optional Linux/Windows replay. Requires cshogi. Supply a separate NAGISA normal to compare off."""
import argparse, csv, time
from collections import Counter
from pathlib import Path
import cshogi as cs
from verify import Session, parse, check, check_addon
HERE=Path(__file__).resolve().parent
HEADER=['局','手目','区分','条件','bestmove','unit','score','nodes','pv','mate行','終端の応手','基準初手','既知の無駄合','最終PVと着手','所要ms']
def rows():
    with (HERE/'alpha2_games.csv').open(encoding='utf-8-sig') as f:
        return list(csv.DictReader(f))
def setup(path,mode):
    e=Session(path.resolve(strict=True),None)
    g=e.start(dict(Threads=1,USI_Hash=128,USI_OwnBook='false',BookFile='no_book',USI_Ponder='false',
                   NetworkDelay=0, NetworkDelay2=0,PvInterval=0,MultiPV=1,MaxMovesToDraw=320,ResignValue=99999))
    if mode!='stock':
        check_addon(g)
        if mode=='off': e.ask('setoption name CORALIA_AddOn value false')
    return e
def play(b,u):
    m=b.move_from_usi(u)
    check(m and b.is_legal(m), (b.sfen(),u))
    b.push(m)
def replay(sfen,pv):
    b=cs.Board(sfen)
    if pv.unit=='mate':
        check(abs(pv.score)==len(pv.line),pv)
        if pv.score<0: check(b.is_check(),pv)
        attacker=b.turn if pv.score>0 else 1-b.turn
    for u in pv.line:
        if u in ('resign','win'): break
        play(b,u)
        if pv.unit=='mate' and b.turn!=attacker: check(b.is_check(),pv)
    if pv.unit=='mate':
        check(b.is_check(),pv)
        return ' '.join(cs.move_to_usi(m) for m in b.legal_moves)
    return ''
def examine(e,r,cmd,verify):
    hist=r['開始局面からのUSI手順']
    b=cs.Board()
    for u in hist.split(): play(b,u)
    check(b.sfen()==r['SFEN'],(r['局'],r['手目'],b.sfen(),r['SFEN']))
    e.record=[]
    e.ask('isready')
    init=e.collect('readyok')
    check(not any('error' in x.lower() for x in init),init)
    e.ask('usinewgame')
    e.ask('position startpos moves '+hist)
    t=time.monotonic()
    e.ask('go '+cmd)
    data=e.collect('bestmove',seconds=25)
    elapsed=round((time.monotonic()-t)*1000)
    best=data[-1].split()[1]
    if best not in ('resign','win'): play(b,best)
    reports=[(p,line) for line in data if (p:=parse(line)) and p.rank==1]
    check(reports,(r['局'],r['手目'],data[-3:]))
    last,txt=reports[-1]
    words=txt.split()
    nodes=words[words.index('nodes')+1]
    mrows=[p for p,line in reports if p.unit=='mate']
    if verify:
        for p in mrows: replay(r['SFEN'],p)
    terminal=replay(r['SFEN'],last) if verify else ''
    ref=r['基準最上位の手'].split()
    bad=r['無駄合に該当'].split()
    return [r['局'],r['手目'],r['区分'],cmd,best,last.unit,last.score,nodes,' '.join(last.line),len(mrows),terminal,
            ('一致' if best in ref else '相違') if ref else '', '該当' if best in bad else '',
            '一致' if best==last.line[0] else '相違',elapsed]
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('engine',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--stock',type=Path,help='Compare stock, AddOn off and on. 60 ordinary positions, depth 8.')
    p.add_argument('--retry',type=Path,help='Check unfinished mating cases again at 5000ms')
    p.add_argument('--part',default='1/1', help='Work slice, e.g. 1/2 or 2/2')
    args=p.parse_args()
    src=rows()
    if args.stock: src=[r for r in src if r['区分']=='通常']
    if args.retry:
        with args.retry.open(encoding='utf-8-sig') as f:
            relevant={(r['局'],r['手目']) for r in csv.DictReader(f) if (r['区分'].startswith('詰み') and r['unit']!='mate')
                      or r['基準初手']=='相違' or r['既知の無駄合'] or r['最終PVと着手']=='相違'}
        src=[r for r in src if (r['局'],r['手目']) in relevant]
    n,k=map(int,args.part.split('/'))
    check(1<=n<=k,args.part)
    modes=['stock','off','on'] if args.stock else ['on']
    engines=[setup(args.stock if m=='stock' else args.engine,m) for m in modes]
    counts=Counter()
    try:
        with args.output.open('w',encoding='utf-8-sig',newline='') as f:
            w=csv.writer(f)
            w.writerow(HEADER+['モード','原版と着手・評価・ノード・PV一致'])
            for r in src[n-1::k]:
                cmd='depth 8' if args.stock else 'movetime '+('5000' if args.retry else r['初回ms'])
                for mode,e in zip(modes,engines):
                    out=examine(e,r,cmd,mode=='on')
                    same=''
                    if args.stock:
                        if mode=='stock': original=out[4:9]
                        else: same='一致' if out[4:9]==original else '相違'
                    w.writerow(out+[mode,same])
                    f.flush()
                    counts[mode,r['区分'],out[5],same]+=1
                    print(mode,*out[:8],*out[10:15],same,flush=True)
        print(counts)
        if args.stock: check(not any(m=='off' and same=='相違' for m,_,_,same in counts),counts)
    finally:
        for e in engines: e.finish()
if __name__=='__main__': main()
