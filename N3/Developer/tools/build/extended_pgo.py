# SPDX-License-Identifier: GPL-3.0
"""CORALIA の追加計測。各 USI プロセスは独立したログとプロファイルを持つ。"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import queue
import re
import subprocess
import threading
import time

HERE = Path(__file__).resolve().parent
EXTRA = {"end": ("pgo-train-end-36.txt", 36), "mate": ("pgo-train-mate-24.txt", 24)}
REVIEW_SECONDS = 5
NODES = 300000


def positions(middle):
    data = {}
    for key, (name, n) in EXTRA.items():
        rows = (HERE / name).read_text(encoding="utf-8-sig").splitlines()
        if len(rows) != n or any(len(x.split()) != 4 or x.count("/") != 8
                                 or x.split()[1] not in ("b", "w") or not x.split()[3].isdigit()
                                 for x in rows):
            raise ValueError(f"{name} の学習局面を確認してください。必要な局面数は {n} です。")
        data[key] = rows
    if len({tuple(x.split()[:3]) for x in middle + data["end"] + data["mate"]}) != 120:
        raise ValueError("中盤、終盤、詰みの学習局面に重複があります。")
    review = data["mate"] + data["end"][:12]
    # 同じ局面を２回読まないよう、２組に振り分ける。
    return {"review0": review[::2], "review1": review[1::2], **data}


def describe():
    return dict(positions=120, searches=156, hash_mb=64, addon=True,
                fixed_nodes=dict(middle=60, end=36, mate=24, nodes=NODES, threads=1),
                review=dict(mate=24, end=12, threads=2, multipv=3,
                            command="go infinite", stop_after_seconds=REVIEW_SECONDS))


def _session(ctx, binary, label, rows, review, check_ready, advance, cancelled):
    path = ctx.logs / (label + "-training.log")
    env = dict(os.environ, LLVM_PROFILE_FILE=label + "-%p.profraw")
    output = queue.Queue()
    with path.open("w", encoding="utf-8") as log:
        engine = subprocess.Popen([str(binary)], cwd=ctx.stage, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env,
                                  text=True, encoding="utf-8", errors="replace", bufsize=1)

        def read():
            try:
                for line in engine.stdout:
                    output.put(line)
            finally:
                output.put(None)

        def send(command):
            print(">", command, file=log, flush=True)
            print(command, file=engine.stdin, flush=True)

        def receive(expected):
            deadline = time.monotonic() + 300
            response = []
            while True:
                if cancelled.is_set():
                    raise RuntimeError("学習を中断しました。")
                if time.monotonic() >= deadline:
                    raise RuntimeError(f"{expected} の受信期限を超えました。")
                try:
                    line = output.get(timeout=1)
                except queue.Empty:
                    continue
                if line is None:
                    raise RuntimeError(f"{expected} の前にエンジンが終了しました。")
                log.write(line)
                if re.search(r"Error!|params read failed|unknown command|No such option|LLVM Profile Error", line, re.I):
                    raise RuntimeError(line.strip())
                response.append(line)
                if line.strip() == expected or (expected == "bestmove" and line.startswith("bestmove ") and line[9:].strip()):
                    return "".join(response)

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        try:
            send("usi")
            usi = receive("usiok")
            if "option name CORALIA_AddOn type check default true" not in usi.splitlines():
                raise RuntimeError("CORALIA_AddOn の既定値を確認できません。")
            options = dict(USI_Hash=64, Threads=2 if review else 1, BookFile="no_book",
                           USI_OwnBook="false", MultiPV=3 if review else 1)
            for key, value in options.items():
                if f"option name {key} type " not in usi:
                    raise RuntimeError("USI オプションがありません。" + key)
                send(f"setoption name {key} value {value}")
            for i, sfen in enumerate(rows):
                send("isready")
                reply = receive("readyok")
                if i == 0:
                    check_ready(reply)
                send("usinewgame")
                send("position sfen " + sfen)
                if review:
                    send("go infinite")
                    if cancelled.wait(REVIEW_SECONDS):
                        raise RuntimeError("学習を中断しました。")
                    send("stop")
                else:
                    send(f"go nodes {NODES}")
                receive("bestmove")
                advance()
            send("quit")
            if engine.wait(timeout=60):
                raise RuntimeError("計測版が異常終了しました。")
        except Exception as exc:
            cancelled.set()
            raise RuntimeError(f"{label} の学習に失敗しました。記録 {path}　{exc}") from exc
        finally:
            if engine.poll() is None:
                engine.kill()
                engine.wait()
            reader.join(timeout=5)
            engine.stdin.close()
            engine.stdout.close()
    profiles = list(ctx.stage.glob(label + "-*.profraw"))
    if len(profiles) != 1 or not profiles[0].stat().st_size:
        raise RuntimeError(f"{label} の学習結果を確認できません。記録 {path}")
    return profiles[0].name


def collect(ctx, cpu, binary, check_ready, progress):
    batches = positions((ctx.stage / "train.txt").read_text(encoding="utf-8-sig").splitlines())
    done = 0
    lock = threading.Lock()
    cancelled = threading.Event()

    def advance():
        nonlocal done
        with lock:
            done += 1
            progress(done)

    # --jobs 1 の場合は順次実行。各プロセス内の USI 設定は変えない。
    with ThreadPoolExecutor(max_workers=min(4, ctx.jobs)) as pool:
        try:
            tasks = [pool.submit(_session, ctx, binary, cpu + "-" + name, rows,
                                 name.startswith("review"), check_ready, advance, cancelled)
                     for name, rows in batches.items()]
            raw = [task.result() for task in tasks]
        except BaseException:
            cancelled.set()
            raise
    if done != 96:
        raise RuntimeError(f"{cpu} の追加学習は {done}/96 回です。")
    return raw
