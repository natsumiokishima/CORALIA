#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""[CORALIA 1.0α6] 2026-12-29 の２局。棋譜履歴を含めて USI で再検査する。"""
import argparse
from pathlib import Path
from verify import Session, check, evaluate, parse

G1 = 'position startpos moves 2g2f 8c8d 6i7h 8d8e 2f2e 4a3b 3i3h 7a7b 9g9f 1c1d 3g3f 8e8f 8g8f 8b8f 5i5h 8f8b P*8g 6c6d 2e2d 2c2d 2h2d 7b6c 2d2f P*2c 3f3e 3a4b 7g7f 6a5b 1g1f 9c9d 3h3g 3c3d 3e3d 2b4d 2f2h 6c5d 1f1e 1d1e P*1c 5d4e 1i1e P*3f 3g4h P*1f 2h2g 3f3g+ 4h3g 2a1c P*1b 1a1b 8h4d 4c4d P*1d 1f1g+ 2i1g P*1f 1d1c+ 1f1g+ 2g1g N*2e 1c2b 3b4c 1g2g B*1f 2g2e 1f2e 1e1b+ R*1i B*2g 1i2i+ 2g3h 2i1h P*2i 4e3f 3g3f 2e3f P*1i 1h1e 4i4h S*3i 4h3g 3f5d N*6f 5d7b N*5f 8b8d 8g8f 8a9c S*7e 8d8b 3d3c+ 4c3c 5f6d 1e1g 3g4f 7b6a P*3d 3c3d 5h6h 3i4h+ 9f9e P*8h 7h8h 9d9e P*9d 6a9d 6h7g 4h3h 9i9e 9d6a P*9d 9c8e 7g8g 5b6c 9d9c+ 8b6b 8f8e 6c6d 7e6d 6b6d 2b3b P*8f 8g8f 1g1b G*4a 5a6b 4a4b P*8d 4f5e B*5i L*6h 5i3g+ S*4f 8d8e 8f7g S*8f 7g7h 3g4f 4g4f 6d8d N*7d 6b6c P*8g 1b1e B*6d L*5b 4b5b 1e5e 6d5e'
G3 = 'position startpos moves 2g2f 8c8d 2f2e 8d8e 9g9f 4a3b 3i3h 7a7b 6i7h 5a5b 2e2d 2c2d 2h2d P*2c 2d2f 7c7d 1g1f 1c1d 7g7f 8e8f 8g8f 8b8f P*8g 8f8e 7i6h 3c3d 8h6f 5b4b 3g3f P*8f 8g8f 8e8f P*8h 6c6d 2i3g 8a7c 6h7g 8f8c 5i5h 7b6c 8h8g 6a6b 6f2b+ 3a2b 4i4h 4c4d 4g4f 8c8a 9f9e 3b4c 3h4g 2a3c 2f2i 6d6e 8g8f 4b3b 5h6h 5c5d 7h8g B*6d 6h7h P*8e 8f8e 8a8e P*8f 8e8a 4h5h 6d5c 5h6h 5c6d 8i9g 9c9d 9e9d P*8d 8g9f 6b5c 2i2g 2c2d 9f9e 7d7e 7f7e 6d7e 1f1e 1d1e P*2e 2d2e P*7f 7e6d P*2d 4d4e 3g2e 3c2e 2g2e P*7e 7f7e P*7f 7g7f 6d5e 7e7d 6c7d P*7g N*6d 5g5f 6d7f 5f5e 7f6h+ 7h6h 6e6f 6g6f S*1d 2d2c+ 2b2c 2e2h G*3g 2h2i 3g4g P*2d 2c1b P*1c 4g3h 2i2g P*2f 2g2f P*2e 2f2g 1b1c 5e5d 5c5d 4f4e P*6g 2g6g 7c6e B*5b S*6c 5b4c+ 3b4c 6f6e 5d4e P*4d 4c4d B*6b P*5c 6g5g P*6g 6h7h B*7e G*6f 8a8b 6b7a+ 8b7b N*5f 4d3c 7a7b 7e6f 5g6g 6f5e N*4g 5e1i+ 7b6a 4e5f N*4e 3c2b 6g6h 1c2d 6a3d N*6f 7h8g 1d2c 3d4d P*3c 4g3e 1i5e 4e3c+ 2d3c 3e2c+ 2b2c S*3d 2c1d 3d3c L*2c R*4a N*7e 8g9f G*1b 6h3h P*3d 4a2a+ N*3b 4d5e 5f5e 9e8d 7d8c 8d8c 9a9d 9f8e B*4i 8e8d 4i3h+ B*5a 1b1c 3c3b P*4b 2a1a R*4d 8d9c 1e1f 3b2c 1d2c S*2b S*2d P*1e'
# ６手を比較して５手を表示する。候補を指定しない短時間試験とは区別する。
CHOICES = '9d9g+ 9d9g 3h6e 9d9f 3h3g 3h4h'.split()
TAIL = 'G*3c 2d3c 1a1c 2c3b 2b3c+ 3b4a 1c1a 4a5b G*6b'.split()


def play(e, position, cmd, width):
    e.ask('setoption name MultiPV value ' + str(width))
    e.ask('isready')
    e.collect('readyok')
    e.ask('usinewgame')
    e.ask(position)
    e.ask(cmd)
    return e.collect('bestmove', 180)


def test(binary, logs):
    check(len(G1.split()) == 149 + 3 and len(G3.split()) == 211 + 3, 'history')
    e = Session(binary, logs, trace=True)
    success = False
    try:
        greeting = e.start(dict(Threads=1, USI_Hash=64, USI_OwnBook='false',
                                BookFile='no_book', ResignValue=99999, PvInterval=0))
        n = any(x.startswith('id name CORALIA N3 Edition') for x in greeting)
        check(n or any(x.startswith('id name CORALIA R1 Edition') for x in greeting), greeting[:2])
        lines = play(e, G3, 'go depth 16 searchmoves ' + ' '.join(CHOICES), 5)
        final = evaluate(lines, CHOICES, 5)
        for m in ('9d9g', '9d9g+'):
            check(any('verified defense ' + m + ' remaining 9 line ' in x for x in lines), m)
        check(final[0].line[0] == '3h6e' and len(final[0].line) == 12, final)
        check(all(r.unit == 'cp' and r.score < 0 for r in final), final)
        check({r.line[0] for r in final} == set(CHOICES) - {'9d9g'}, final)
        lance = next(r for r in final if r.line[0] == '9d9g+')
        check(lance.line[1:] == TAIL and final[0].score > lance.score, final)
        print('PASS G3/212: 11 vs 9, promoted lance only, five distinct rows, bestmove consistent')
        e.ask('setoption name Threads value 4')
        e.ask('setoption name NetworkDelay value 0')
        e.ask('setoption name NetworkDelay2 value 0')
        # １秒の未認識を合格の根拠にしない。短時間の後に必要なら同じ履歴で再確認。
        recognized = 0
        for ms in (1000, 3000, 10000):
            lines = play(e, G1 if n else G3, 'go movetime ' + str(ms), 1)
            row = evaluate(lines, [], 1)[0]
            adopted = [x for x in lines if 'CORALIA adopt defense worker' in x]
            check(len(adopted) <= 1 and sum('BLOCKEND ordinary' in x for x in lines)==1, 'finalize')
            known = row.unit=='cp' and row.score <= -35400
            print(ms, 'ms', 'recognized' if known else 'not yet recognized',
                  adopted[-1] if adopted else 'no helper handoff')
            if known:
                check(any('CORALIA observed before ' in x for x in lines) or adopted, 'ranking skipped')
                check(row.line[0] not in (('8f8g+', '8f8g') if n else ('P*9b',)), row)
                recognized += 1
            if recognized and ms>=3000:
                break
        check(recognized, 'no recognized position within the three test runs')
        print('PASS 4 threads, unrestricted, recognized loss uses defensive ranking')
        success = True
    finally:
        e.save('alpha6', not success)
        e.finish()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('engine', type=Path)
    parser.add_argument('--logs', type=Path)
    a = parser.parse_args()
    test(a.engine.resolve(strict=True), a.logs)
