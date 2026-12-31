#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""python matrix51.py <Developer/tests> <binary> <new output directory>"""
from pathlib import Path
import csv,re,sys,json,time,contextlib
sys.path.insert(0,sys.argv[1])
from verify import Session,HIDDEN_BLOCKS,parse
out=Path(sys.argv[3]);out.mkdir(parents=True,exist_ok=False)
e=Session(Path(sys.argv[2]).resolve(),out,trace=True)
with contextlib.redirect_stdout(sys.stderr):e.start(dict(Threads=1,MultiPV=5,USI_Hash=32,PvInterval=100,USI_OwnBook='false',BookFile='no_book',NetworkDelay=0,NetworkDelay2=0))
cases=list(csv.DictReader((Path(__file__).with_name('blocks4.csv')).open(encoding='utf-8-sig')))
def run(c,ms):
 e.record=e.header[:];e.ask('isready');e.collect('readyok');e.ask('usinewgame')
 e.ask('position startpos moves '+c['startpos_moves']);e.ask('go movetime '+str(ms))
 rows=e.collect('bestmove',20)
 e.save(c['case']+'-'+str(ms),False)
 proved=False;hidden=set();target=set(c['mudaai'].split());last=[]
 for s in rows:
  if 'CORALIA root mate verified' in s or 'CORALIA terminal blocks verified' in s:proved=True
  if s.startswith(('info string BLOCKTEST ','info string BLOCKSTART ','info string CORALIA blocks ply ')):
   assert proved,(c,s)
  r=HIDDEN_BLOCKS.search(s)
  if r:hidden.update(r[1].split())
  z=parse(s)
  if z and z.line:
   if z.rank==1:last=[]
   assert z.line[0] not in hidden,s
   last.append(z.line[0])
 best=rows[-1].split()[1]
 assert best not in hidden and not hidden.intersection(last),(c,hidden,last)
 assert hidden<=target,(c,hidden-target)
 result=dict(case=c['case'],ms=ms,verified=proved,hidden=sorted(hidden),remaining=sorted(target-hidden),best=best,final=last)
 print(json.dumps(result),flush=True)
 return result
try:
 result=[run(c,500) for c in cases]
 for c,r in zip(cases,result):
  if r['remaining']:run(c,5000)
finally:
 e.finish()
