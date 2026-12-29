# SPDX-License-Identifier: GPL-3.0
"""Optional audit: pip install cshogi, then python replay.py /path/to/traces."""
from pathlib import Path
import sys
import cshogi as c
from verify import check, parse
def audit(directory):
    terminal=0
    checked=set();ends=set(); evaluations=0; matched=0
    for filename in sorted(directory.glob('*.txt')):
        root=None
        for row in filename.read_text(encoding="utf-8").splitlines():
            if row.startswith(('> position sfen ', '> position startpos')):
                initial,_,moves=row[len("> position "):].partition(" moves ")
                b=c.Board() if initial == "startpos" else c.Board(initial[len("sfen "):])
                for u in moves.split():
                    m=b.move_from_usi(u)
                    check(m and b.is_legal(m), (row, u))
                    b.push(m)
                root=b.sfen();continue
            if not root or not row.startswith('< info '): continue
            info=parse(row[2:])
            if not info or info.unit!="mate": continue
            if info.score=="-":
                b=c.Board(root)
                check(info.line == ['resign'] and b.is_check() and not list(b.legal_moves), (row, root))
                terminal+=1
                continue
            evaluations+=1
            key=(root,info.score,*info.line)
            if key in checked: continue
            b=c.Board(root)
            attacker=b.turn if info.score>0 else 1-b.turn
            if info.score<0: check(b.is_check(), (row, root))
            check(len(info.line) == abs(info.score), (row, root))
            for u in info.line:
                m=b.move_from_usi(u)
                check(m and b.is_legal(m), (row, u, b.sfen()))
                b.push(m)
                if b.turn!=attacker:
                    check(b.is_check(), (row, u, b.sfen()))
            check(b.is_check(), (row, b.sfen()))
            if any(b.legal_moves):
                # A legal interposition may remain only when filtered. These
                # cases require their own ineffective-interposition proof.
                ends.add(b.sfen())
            else:
                matched+=1
            checked.add(key)
    check(checked or terminal, f"No mate reports to audit in {directory}")
    print(f"Checkmates confirmed at root: {terminal}.")
    print(f"Replayed {len(checked)} unique lines from {evaluations} mate reports, all legal, every attacking ply a check, all lengths matched.")
    print(f"Lines ending with no legal replies: {matched}. Final positions requiring interposition review: {len(ends)}.")
    for last in sorted(ends): print(last)
if __name__=='__main__': audit(Path(sys.argv[1]))
