#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
r"""CORALIA N3 Edition 1.0β2 の CORALIA.exe と４種類の CPU 用エンジンをフル LTO と拡張 PGO でビルドする（Windows x64）。

使い方（CORALIA_N3_1.0-beta2 のフォルダーで実行する）
    python Developer\build_pgo.py

GUI に登録するのは CORALIA.exe だけ。CORALIA.exe が CPU を調べ、engine フォルダーの
CORALIA_SSE42.exe / CORALIA_AVX2.exe / CORALIA_AVXVNNI.exe / CORALIA_AVX512VNNI.exe
から合うものを起動する。

すること
    1. ファイル、CPU、メモリ、空き容量の確認
    2. ツールの用意（LLVM-MinGW と Intel SDE。取得済みならそれを使う）
    3. 比較の基準にする、PGO なしの AVX2 版のビルド
    4. AVX2 版の LTO と拡張 PGO（計測版のビルド、120局面・計156回の学習、最適化版のビルド）
    5. AVX-512+VNNI 版と AVX-VNNI 版の LTO と拡張 PGO（学習結果は AVX2 版と共用）
    6. SSE4.2 版の LTO と拡張 PGO
    7. CORALIA.exe のビルドと、CPU の選択・起動・終了の確認
    8. ４種類が基準と同じ指し手・評価値・ノード数を返すかの確認と、付属試験
    9. 配布用 ZIP の作成

すべて合格したときだけ、CORALIA.exe と engine フォルダー、dist の ZIP を更新する。
詳しい説明は BUILD.md。
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import ssl
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.error
import urllib.request
import zipfile
from types import SimpleNamespace

import release
from tools.build import extended_pgo, pgo

SCRIPT_VERSION = "1.1.0"
EDITION = "YANEURAOU_ENGINE_SFNN_halfkahm2_1024_15_64_ls9"
POSITIONS = "pgo-train-ply32-60.txt"
NAGISA_FLAGS = "-DHASH_KEY_BITS=128 -DTT_CLUSTER_SIZE=4 -DUSE_LAZY_EVALUATE"
NN_SOURCE = "https://github.com/keinoda/YaneuraOu/releases/tag/nagisa-v3.1"
USER_AGENT = "build_pgo.py/" + SCRIPT_VERSION
MIN_FREE_GB = 4.0
STEPS = 9

DEV = Path(__file__).resolve().parent
ROOT = DEV.parent
START = time.monotonic()

# [CORALIA] NAGISA_V3.1 の 256 bit カーネルで VNNI の積和を選ぶ。
# 新たに採取した同一ソースの AVX2 プロファイルを使用し、制御フローの不一致は
# -Werror=profile-instr-out-of-date、探索結果の差は固定深さ比較で検出する。
PROFILE_OF = {"SSE42": "SSE42", "AVX2": "AVX2", "AVXVNNI": "AVX2", "AVX512VNNI": "AVX2"}
# この PC の CPU に関係なく、Intel SDE で動かして確かめる版
EMULATE = {"AVXVNNI": "-adl", "AVX512VNNI": "-clx"}
SDE_WATCHDOG = 20      # SDE での応答待ちの上限を延ばす倍率。探索の深さは変えない


# ---- 表示 ----

# Progress / Heartbeat と画面幅の処理は build_coralia.py 0.8.0 と同じもの。
class Progress:
    """Single-line, in-place progress indicator, throttled to ~1 second.

    Drawn on stderr so that ``2>/dev/null`` hides it while the stdout summary
    survives.  ``update(n)`` is cheap: it consults a monotonic clock and only
    redraws once per ``interval``, except at ``n == total`` which always draws.
    """

    def __init__(self, total: int, label: str, interval: float = 1.0, stream=sys.stderr):
        self.total = max(int(total), 0)
        self.label = label
        self.interval = interval
        self.stream = stream
        self.start = time.monotonic()
        self.last_draw = self.start
        self.width = 0

    def update(self, n: int, note: str = "") -> None:
        now = time.monotonic()
        if n < self.total and (now - self.last_draw) < self.interval:
            return
        self.last_draw = now
        elapsed = now - self.start
        rate = n / elapsed if elapsed > 0 else 0.0
        pct = (n / self.total * 100.0) if self.total else 100.0
        eta_s = int((self.total - n) / rate) if rate > 0 else 0
        line = (
            f"{self.label} {n}/{self.total} ({pct:5.1f}%) "
            f"{rate:7.1f} it/s ETA {eta_s // 60:02d}:{eta_s % 60:02d}"
        )
        if note:
            line += f"  {note}"
        pad = max(self.width - len(line), 0)
        self.width = len(line)
        self.stream.write("\r" + line + " " * pad)
        self.stream.flush()

    def clear(self) -> None:
        """Erase the progress line so a message can be printed cleanly."""
        if self.width:
            self.stream.write("\r" + " " * self.width + "\r")
            self.stream.flush()
            self.width = 0
            self.last_draw = 0.0  # force a redraw on the next update

    def done(self) -> None:
        """Close the progress line with a newline."""
        if self.width:
            self.stream.write("\n")
            self.stream.flush()
            self.width = 0


class Heartbeat:
    """Show, in place, that a blocking wait is still running.

    Nothing in this script may sit silent for more than a second. Loading an
    evaluation function can take a while before `readyok`, so it is shown ticking rather
    than left to look like a hang. stderr, so redirected stdout stays clean.
    """

    def __init__(self, label: str, interval: float = 1.0, stream=sys.stderr):
        self.label, self.interval, self.stream = label, interval, stream
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._width = 0

    def _run(self) -> None:
        start = time.monotonic()
        while not self._stop.wait(self.interval):
            line = f"{self.label} {time.monotonic() - start:5.1f}s"
            self._width = len(line)
            self.stream.write("\r" + line)
            self.stream.flush()

    def __enter__(self) -> "Heartbeat":
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()
        return self

    def __exit__(self, *exc) -> None:
        self._stop.set()
        if self._thread:
            self._thread.join(timeout=self.interval)
        if self._width:
            self.stream.write("\r" + " " * self._width + "\r")
            self.stream.flush()
            self._width = 0


def visible_columns() -> int:
    """Width of the visible console window. On Windows the console's buffer can be
    wider than its window, and a line longer than the window wraps, so that each
    redraw adds a new row; the window width is read from the console itself."""
    if os.name == "nt":
        try:
            import ctypes
            from ctypes import wintypes

            class CSBI(ctypes.Structure):
                _fields_ = [("dwSize", wintypes._COORD), ("dwCursorPosition", wintypes._COORD),
                            ("wAttributes", wintypes.WORD), ("srWindow", wintypes.SMALL_RECT),
                            ("dwMaximumWindowSize", wintypes._COORD)]
            h = ctypes.windll.kernel32.GetStdHandle(-12)   # STD_ERROR_HANDLE
            info = CSBI()
            if ctypes.windll.kernel32.GetConsoleScreenBufferInfo(h, ctypes.byref(info)):
                return info.srWindow.Right - info.srWindow.Left + 1
        except Exception:
            pass
    return shutil.get_terminal_size((80, 24)).columns


def label_width() -> int:
    # Heartbeat adds " 1234.5s" (8 columns); keep the whole line inside the window,
    # read again for every new label so that a resized window is followed.
    return max(min(visible_columns(), 120) - 10, 20)


def fit(text: str) -> str:
    """ASCII only (one column per char) and padded, so the in-place line is
    always fully rewritten and never wraps."""
    w = label_width()
    text = "".join(c if 32 <= ord(c) < 127 else "?" for c in text)
    return text[:w].ljust(w)


current = "準備"


def step(number, text):
    global current
    current = text
    t = int(time.monotonic() - START)
    print(f"[{t // 60:02d}:{t % 60:02d}] {number}/{STEPS} {text}", flush=True)


def note(text):
    print("        " + text, flush=True)


def remove_tree_with_retries(path: Path) -> None:
    def onerror(func, p, _exc):
        try:
            os.chmod(p, 0o700)
            func(p)
        except OSError:
            pass
    for _ in range(5):
        if not path.exists():
            return
        shutil.rmtree(path, onerror=onerror)
        if not path.exists():
            return
        time.sleep(1.0)


def gb(n: float) -> str:
    return f"{n / 1024 ** 3:.1f} GB"


def ram_bytes() -> int:
    """Free physical memory."""
    try:
        import ctypes

        class MEMORYSTATUSEX(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                        ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                        ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                        ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                        ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
        st = MEMORYSTATUSEX()
        st.dwLength = ctypes.sizeof(MEMORYSTATUSEX)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(st))
        return int(st.ullAvailPhys)
    except Exception:
        return 0


# ---- 1. 確認 ----

# NAGISA_V3.1 の SFNN 構成は、原版の Makefile にある定義と一致すること。
def preflight(dev):
    files = [
        "source/tanuki_progress.cpp", "source/tanuki_progress.h",
        "tools/build/pgo.py", "tools/build/" + POSITIONS,
        "source/Makefile", "source/engine/yaneuraou-engine/yaneuraou-search.cpp",
        "source/eval/nnue/architectures/nnue_arch_gen.py",
        "source/island/policy.h", "source/island/session.h", "source/island/economy.h",
        "source/island/blocks.h", "source/island/lines.h", "source/island/refine.h",
        "source/island/resistance.h", "source/island/gomate.h",
        "source/island/guide.h", "source/island/continuation.h", "source/island/settings.h",
        "tests/test_reference.py", "tests/reference_nagisa31_linux.json",
        "tests/run_all.py", "tests/test_only_blocks.py", "tests/test_paths.py", "launcher/launcher.cpp", "launcher/cpu.h",
        "launcher/test_cpu.cpp", "launcher/test_launcher.py",
    ]
    for name in files:
        p = dev / name
        if not p.is_file() or p.stat().st_size == 0:
            raise ValueError(f"ファイルが見つからないか、空です。{p.resolve()}")
    text = (dev / "source/Makefile").read_text(encoding="utf-8-sig")
    for var, value in (("NAGISA_V3_EDITION", EDITION), ("NAGISA_V3_EXTRA_CPPFLAGS", NAGISA_FLAGS)):
        if re.findall(r"^" + var + r"\s*:=\s*(.+)$", text, re.M) != [value]:
            raise ValueError("Makefile の設定が NAGISA_V3.1 と異なります。" + var)
    training = (dev / "tools/build" / POSITIONS).read_text(encoding="utf-8-sig").splitlines()
    if len(training) != 60 or any(row.count("/") != 8 for row in training):
        raise ValueError(f"{POSITIONS} に学習用の60局面がそろっていません。")
    extended_pgo.positions(training)
    return NAGISA_FLAGS


def check_network(source, dry_run=False):
    """--nn で指定した場合も、NAGISA の３点をすべて照合する。"""
    target = ROOT / "eval/nn.bin"
    if target.is_file() and not source:
        with Heartbeat(fit("[eval sha256]")):
            release.check_eval(ROOT)
        return
    if not source:
        raise FileNotFoundError(
            "eval/nn.bin がありません。NAGISA_V3.1 の eval フォルダーの nn.bin をコピーするか、"
            f"--nn でその場所を指定してください。\n配布元 {NN_SOURCE}")
    source = source.resolve(strict=True)
    with Heartbeat(fit("[eval sha256]")):
        release.check_eval(ROOT, nn=source)
    if source != target and not dry_run:
        target.parent.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
            part = Path(tmp) / target.name
            with Heartbeat(fit("[copy nn.bin]")):
                shutil.copyfile(source, part)
            release.check_eval(ROOT, nn=part)
            os.replace(part, target)


def resources(jobs):
    """ほかの作業に影響しないよう、論理コアの半分と、空きメモリ 1.5 GB につき１本までにする。"""
    free = shutil.disk_usage(ROOT).free
    if free < MIN_FREE_GB * 1024 ** 3:
        raise RuntimeError(f"空き容量が {gb(free)} です。{MIN_FREE_GB:.0f} GB 以上必要です。")
    memory, cores = ram_bytes(), os.cpu_count() or 2
    if not jobs:
        jobs = max(1, min(cores // 2, int(memory / (1.5 * 1024 ** 3)) if memory else 2))
    note(f"論理コア {cores}、空きメモリ {gb(memory)}、空き容量 {gb(free)}、並列コンパイル {jobs}")
    return jobs


# ---- 2. ツール ----

def certifi_context():
    """SSL context with the certifi CA list (pip installs certifi when it is missing)."""
    import ssl
    try:
        import certifi
    except ImportError:
        print("  installing certifi with pip")
        with Heartbeat(fit("[pip install certifi]")):
            subprocess.run([sys.executable, "-m", "pip", "install", "certifi"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        import importlib
        importlib.invalidate_caches()
        import certifi
    return ssl.create_default_context(cafile=certifi.where())


def open_url(req):
    """Open with Windows' certificate store; if the server's certificate cannot be
    verified with it (a root certificate not yet in the store),
    verify again with the certifi CA list. Verification is never turned off."""
    import ssl
    try:
        return urllib.request.urlopen(req, timeout=60)
    except urllib.error.URLError as e:
        if not isinstance(getattr(e, "reason", None), ssl.SSLCertVerificationError):
            raise
        print(f"  certificate check failed with the Windows certificate store ({e.reason.verify_message}); "
            "checking with the certifi CA list")
    return urllib.request.urlopen(req, timeout=60, context=certifi_context())


LLVM = ("llvm-mingw-20261215-ucrt-x86_64", "bin/clang++.exe",
        "https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip",
        "sha256", "3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797")
SDE = ("sde-external-10.17.0-2026-12-02-win", "sde.exe",
       "https://downloadmirror.intel.com/934942/sde-external-10.17.0-2026-12-02-win.tar.xz",
       "sha512", "3d1e79e3c3506664eedcddd7d7c107a6806beb25ed5d21ec10a389af19f25c487cabd1d722dfeafac0741578b28a94dd7af178fe5bc837363cf4ada29b17104f")


def unpack(archive, folder):
    # Only the two pinned archives, no links or device files.
    def safe(name):
        if not name or ":" in name or "\\" in name or name.startswith("/") or ".." in name.split("/"):
            raise ValueError("展開できないパス " + name)
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as z:
            for entry in z.infolist():
                safe(entry.filename)
            z.extractall(folder)
    else:
        with tarfile.open(archive, "r:xz") as t:
            for entry in t:
                safe(entry.name)
                if not (entry.isdir() or entry.isfile()):
                    raise ValueError("未対応のエントリー " + entry.name)
                t.extract(entry, folder, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))


def fetch(tool, archive):
    """公式の配布ファイルを取得し、記載したハッシュと照合する。証明書の検証は切らない。"""
    directory, _, url, algo, expected = tool
    local = DEV / "tools" / "offline" / archive.name
    for trial in range(1, 4):
        h = hashlib.new(algo)
        try:
            if local.is_file():
                note(f"{local.name} を Developer/tools/offline から使います。")
                stream, size = local.open("rb"), local.stat().st_size
            else:
                note(f"{directory} を取得します。{url}")
                stream = open_url(urllib.request.Request(url, headers={"User-Agent": USER_AGENT}))
                size = int(stream.headers.get("Content-Length") or 0)
            total = max(size // 1048576, 1)
            bar, got = Progress(total, "download MB"), 0
            try:
                with stream as src, archive.open("wb") as out:
                    for part in iter(lambda: src.read(1 << 18), b""):
                        h.update(part)
                        out.write(part)
                        got += len(part)
                        bar.update(min(got // 1048576, total - 1))
            finally:
                bar.clear()
            if size and got != size:
                raise OSError(f"{size} バイトのうち {got} バイトで切れました。")
        except urllib.error.HTTPError as exc:
            raise RuntimeError(f"取得できません。HTTP {exc.code} {exc.reason}\n{url}\n"
                               f"{dict(exc.headers)}\n{exc.read(400)!r}") from exc
        except OSError as exc:
            if trial == 3 or local.is_file():
                raise RuntimeError(f"取得できません。{exc}\n{url} を Developer/tools/offline に置くと、"
                                   "そのファイルを使います。") from exc
            note(f"{exc} 再試行します（{trial + 1}/3）。")
            time.sleep(3)
            continue
        if h.hexdigest() != expected:
            raise ValueError(f"{archive.name} の {algo.upper()} が一致しません。展開を中止しました。")
        return


def bootstrap(cache, tool):
    directory, key, _, _, expected = tool
    dest = cache / directory
    marker = dest / ".coralia-verified"
    if (dest / key).is_file() and marker.is_file() and marker.read_text().strip() == expected:
        note(directory + " は取得済みです。")
        return dest
    if dest.exists():
        raise FileExistsError(f"展開が途中のツールがあります。このフォルダーを消してから再実行してください。{dest}")
    cache.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=cache, prefix="get-") as tmp:
        archive = Path(tmp) / tool[2].rsplit("/", 1)[-1]
        fetch(tool, archive)
        with Heartbeat(fit("[extract] " + archive.name)):
            unpack(archive, Path(tmp))
        source = Path(tmp) / directory
        if not (source / key).is_file():
            raise FileNotFoundError(key)
        (source / marker.name).write_text(expected, encoding="ascii")
        source.rename(dest)
    return dest


# ---- 3〜6. ビルド ----

def prepare(stage):
    stage.mkdir(parents=True)
    shutil.copytree(DEV / "source", stage / "source")
    for sub in ("eval", "book", "engine"):
        (stage / sub).mkdir()
    (stage / release.BOOK).write_bytes(release.EMPTY_BOOK)
    for name in release.EVAL_SHA256:
        shutil.copyfile(ROOT / name, stage / name)
    release.check_eval(stage)
    # Windows 単体の GNU make からシェルを呼び出さず、現在の Python で生成する。
    arch = Path("eval/nnue/architectures")
    model = EDITION.removeprefix("YANEURAOU_ENGINE_")
    header = stage / "source" / arch / (model + ".h")
    header.unlink(missing_ok=True)
    subprocess.run([sys.executable, str(arch / "nnue_arch_gen.py"), model, str(arch)],
                   cwd=stage / "source", check=True)
    if not header.is_file() or not header.stat().st_size:
        raise RuntimeError("LS9 ヘッダーを生成できませんでした。")
    shutil.copyfile(ROOT / "engine_name.txt", stage / "engine_name.txt")
    shutil.copyfile(DEV / "tools/build" / POSITIONS, stage / "train.txt")


def error_lines(path, limit=5):
    """記録から、コンパイラとリンカーのエラーを前後の行と一緒に取り出す。

    末尾だけを出すと、並列コンパイルのほかのファイルの警告に隠れて原因の行が見えない。
    """
    rows = path.read_text(encoding="utf-8", errors="replace").splitlines()
    found, seen = [], set()
    for i, row in enumerate(rows):
        hit = re.search(r"(?:fatal )?error: .*|^LLVM ERROR.*", row)
        if hit and hit[0] not in seen and "linker command failed" not in row:
            seen.add(hit[0])
            found.append("\n".join(rows[i:i + 3]))
    if not found:
        return "\n".join(rows[-30:])
    text = "\n".join(found[:limit])
    if len(found) > limit:
        text += f"\nほか {len(found) - limit} 種類のエラーは記録にあります。"
    return text


def compile_engine(ctx, cpu, kind):
    """kind は plain（PGO なし）、instrument（計測版）、pgo（最適化版）。"""
    src = ctx.stage / "source"
    obj = ctx.stage / ("obj-" + cpu + "-" + kind)
    for unit in src.rglob("*.cpp"):
        (obj / unit.relative_to(src).parent).mkdir(parents=True, exist_ok=True)
    # portable の CPPFLAGS はコンパイルとリンクの両方に渡る。計測と適用で同じフル LTO を使用する。
    switch = {"plain": "",
              "instrument": " -flto -fprofile-generate -fprofile-update=atomic",
              "pgo": " -flto -fprofile-use=../" + PROFILE_OF[cpu] + ".profdata -Werror=profile-instr-out-of-date"}[kind]
    suffix = ".exe" if ctx.win else ""
    target = ctx.stage / ({"plain": "engine/REFERENCE_", "instrument": "instrument-",
                           "pgo": "engine/CORALIA_"}[kind] + cpu + suffix)
    # [CORALIA 変更] 計測版と最適化版を含め、検討用の通常ルールを保つため normal で統一する。
    args = [ctx.make, "-j" + str(ctx.jobs), "normal", "CORALIA_PORTABLE=1",
            "OS=" + ("Windows_NT" if ctx.win else "Linux"), "COMPILER=" + ctx.cc, "TARGET_CPU=" + cpu,
            "YANEURAOU_EDITION=" + EDITION, "OBJDIR=../" + obj.name, "LTOFLAGS=",
            "TARGET=../" + target.relative_to(ctx.stage).as_posix(), "EXTRA_CPPFLAGS=" + ctx.flags + switch]
    path = ctx.logs / (cpu + "-" + kind + ".log")
    done = 0
    with path.open("wb") as log, Heartbeat(fit(f"[{cpu} {kind}]")) as beat:
        proc = subprocess.Popen(args, cwd=src, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        for raw in proc.stdout:
            log.write(raw)
            hit = re.search(rb"@\S*?([\w-]+)\.o\.rsp", raw)
            if hit:
                done += 1
                beat.label = fit(f"[{cpu} {kind}] {done} files, {hit[1].decode()}.cpp")
        code = proc.wait()
    if code:
        print(error_lines(path), flush=True)
        raise RuntimeError(f"{cpu} のコンパイルに失敗しました。記録 {path}")
    if not target.is_file() or not target.stat().st_size:
        raise RuntimeError(f"出力を確認できません。{target}")
    shutil.rmtree(obj, ignore_errors=True)
    return target


class TrainingMeter:
    """pgo.train が出す "Position: 12/60 ..." の行を、１行の進捗表示に変える。"""

    def __init__(self, cpu):
        self.bar = Progress(60, f"[{cpu} training]")

    def write(self, text):
        hit = re.match(r"Position: (\d+)/60", text)
        if hit:
            self.count = int(hit[1]) - 1
        self.bar.update(getattr(self, "count", 0))
        return len(text)

    def flush(self):
        pass


def train(ctx, cpu):
    instrument = compile_engine(ctx, cpu, "instrument")
    note(f"{cpu} 拡張 PGO　中盤60局面 × 30万ノード")
    settings = SimpleNamespace(bench="64 1 300000 train.txt nodes", eval_dir=None, timeout=7200,
                               check_ready=release.check_ready)
    meter = TrainingMeter(cpu)
    try:
        with contextlib.redirect_stdout(meter):
            pgo.train(settings, dict(binary=str(instrument), cwd=ctx.stage, run_dir=ctx.logs,
                                     brief=True, pattern=cpu + "-middle-%p.profraw"))
    finally:
        meter.bar.clear()
    record = ctx.logs / (cpu + "-training.log")
    (ctx.logs / "training.log").replace(record)
    text = record.read_text(encoding="utf-8")
    if re.findall(r"^Position: (\d+)/60 ", text, re.M) != [str(n) for n in range(1, 61)]:
        raise RuntimeError(cpu + " の学習が60局面完了していません。")
    release.check_ready(text)
    raw = [p.name for p in ctx.stage.glob(cpu + "-middle-*.profraw") if p.stat().st_size]
    if len(raw) != 1:
        raise RuntimeError(cpu + " の中盤の学習結果を確認できません。")
    note(f"{cpu} 終盤36局面・詰み24局面 × 30万ノード、複数候補の検討36回 × 5秒")
    with Heartbeat(fit(f"[{cpu} extended PGO] 0/96")) as beat:
        def progress(count):
            beat.label = fit(f"[{cpu} extended PGO] {count}/96")
        raw += extended_pgo.collect(ctx, cpu, instrument, release.check_ready, progress)
    subprocess.run([ctx.prof, "merge", "-o", cpu + ".profdata", *raw], cwd=ctx.stage, check=True)
    note(f"{cpu} 学習完了　120局面、計156回　プロファイル {len(raw)} 件を統合")


# ---- 7〜8. 確認 ----

def check_host(ctx):
    # ベースライン命令だけで起動し、OS の AVX 状態、POPCNT、BMI、BMI2 まで検査する。
    cpu_test = ctx.stage / "test_cpu.exe"
    subprocess.run([ctx.cc, "-std=c++17", "-O2", "-march=x86-64", "-static",
                    str(DEV / "launcher/test_cpu.cpp"), "-o", cpu_test], cwd=ctx.stage, check=True)
    selected = subprocess.check_output([cpu_test], cwd=ctx.stage, text=True).strip()
    if selected not in {"CORALIA_" + c + ".exe" for c in release.CPUS if c != "SSE42"}:
        raise RuntimeError("この PC では AVX2 の PGO 学習ができません。")
    note("CPU 判定　" + selected)


def compile_launcher(ctx):
    subprocess.run([ctx.cc, "-std=c++17", "-O2", "-march=x86-64", "-static", "-municode",
                    "-s", str(DEV / "launcher/launcher.cpp"), "-o", "CORALIA.exe"],
                   cwd=ctx.stage, check=True)


def check_replay(ctx):
    """cshogi が無いときだけ、作業フォルダーの中に入れる。"""
    probe = [sys.executable, "-B", "-c", "import cshogi; cshogi.Board()"]
    if subprocess.run(probe, cwd=ctx.stage, stderr=subprocess.DEVNULL).returncode:
        deps = ctx.stage / "pydeps"
        with Heartbeat(fit("[pip install cshogi]")):
            subprocess.run([sys.executable, "-m", "pip", "install", "--quiet", "--disable-pip-version-check",
                            "--only-binary=:all:", "--target", str(deps), "cshogi==1.3.4", "numpy"],
                           cwd=ctx.stage, check=True)
        os.environ["PYTHONPATH"] = os.pathsep.join(filter(None, [str(deps), os.environ.get("PYTHONPATH")]))
        subprocess.run(probe, cwd=ctx.stage, check=True)


def script(ctx, label, name, *params, env=None, show=r"PASS\b|FAIL\b|WARNING\b"):
    """試験を実行し、全出力を記録に、show に合う行だけを画面に出す。"""
    argv = [sys.executable, "-B", "-u", str(DEV / name), *map(str, params)]
    path = ctx.logs / (label + ".txt")
    tail = []
    with path.open("w", encoding="utf-8") as log, Heartbeat(fit(f"[{label}]")) as beat:
        proc = subprocess.Popen(argv, cwd=ctx.stage, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding="utf-8", errors="replace",
                                env=dict(os.environ, **(env or {})))
        for line in proc.stdout:
            log.write(line)
            log.flush()
            tail = [*tail[-30:], line]
            beat.label = fit(f"[{label}] " + line.strip())
            if re.match(show, line):
                sys.stderr.write("\r" + " " * (label_width() + 9) + "\r")
                sys.stderr.flush()
                note(line.strip())
        code = proc.wait()
    if code:
        print("".join(tail), flush=True)
        raise RuntimeError(f"{label} が不合格です。記録 {path}")


def test_engines(ctx, sde, reference):
    fixture = ctx.logs / "reference.json"
    script(ctx, "reference", "tests/test_reference.py", reference, "--record", fixture)
    # 同じ変更を含む各 CPU 版どうしの比較だけでは、全版に共通する設定変更を検出できない。
    stock = DEV / "tests/reference_nagisa31_linux.json"
    if json.loads(stock.read_text(encoding="utf-8"))["options"] != json.loads(fixture.read_text(encoding="utf-8"))["options"]:
        raise RuntimeError("USI の項目または既定値が NAGISA_V3.1 の normal 版と異なります。")
    checked = []
    for cpu in release.CPUS:
        engine = ctx.stage / "engine" / ("CORALIA_" + cpu + ".exe")
        env = {}
        if cpu in EMULATE:
            if not sde:
                continue
            env = {"CORALIA_TEST_PREFIX": json.dumps([str(sde), EMULATE[cpu], "--"]),
                   "CORALIA_TEST_TIME_SCALE": str(SDE_WATCHDOG)}
        note(cpu + (" を Intel SDE で確認" if cpu in EMULATE else " を確認"))
        script(ctx, cpu + "-fixed", "tests/test_reference.py", engine, "--reference", fixture, env=env)
        checked.append(cpu)
    note("AVX2 版で付属試験")
    engine = ctx.stage / "engine/CORALIA_AVX2.exe"
    script(ctx, "paths", "tests/test_paths.py", engine)
    script(ctx, "AVX2-suites", "tests/run_all.py", engine, "--reference", fixture, "--logs", ctx.logs / "AVX2",
           show=r"\[\d+/\d+\]|WARNING\b|PASS CORALIA_AVX2\.exe")
    return checked, (ctx.logs / "AVX2/test_short.first.txt").is_file()


def summary(sde, checked, retried):
    names = {"SSE42": "SSE4.2", "AVX2": "AVX2", "AVXVNNI": "AVX-VNNI", "AVX512VNNI": "AVX-512+VNNI"}
    text = ["CORALIA.exe と４種類のエンジンを Windows x64 向けに normal でビルドしました。４種類ともフル LTO と拡張 PGO を適用しています。各プロファイルで120局面を計156回探索しました。",
            "PGO なしの AVX2 版を基準に、" + "、".join(names[c] for c in checked) + " の各版で、CORALIA_AddOn をオフにして NAGISA の USI 既定値と、"
            "深さ８の12局面の指し手・評価値・ノード数・読み筋が一致しました。AVX2 版で付属試験に合格しました。"]
    if sde:
        text.append("AVX-VNNI 版と AVX-512+VNNI 版の確認には Intel SDE（CPU の命令を再現するツール）を使いました。"
                    "CORALIA.exe が CPU に合う版を選ぶことも、SDE の７種類の CPU 設定で確かめました。")
    else:
        text.append("AVX-VNNI 版と AVX-512+VNNI 版の固定深さ比較、SDE の CPU 選択試験は省きました（--no-sde）。")
    if retried:
        text.append("0.1秒の詰みの試験は、同じ条件の再試験で合格しました。")
    return "\n\n".join(text)


# ---- 全体 ----

def build(args):
    step(1, "ファイルと PC の確認")
    flags = preflight(DEV)
    check_network(args.nn, args.dry_run)
    release.inventory(ROOT, nn=args.nn if args.dry_run else None)
    if args.dry_run:
        print("必要なファイルがそろっています。ビルドは実行していません。")
        return
    if os.name != "nt" or sys.maxsize <= 2 ** 32 or sys.version_info < (3, 10):
        raise RuntimeError("Windows x64 の 64 ビット版 Python 3.10 以降で実行してください。")
    jobs = resources(args.jobs)

    step(2, "ツールの用意")
    cache = Path(os.environ.get("LOCALAPPDATA", str(Path.home()))) / "CORALIA" / "tools"
    toolchain = args.llvm.resolve() if args.llvm else bootstrap(cache, LLVM)
    tools = toolchain / "bin" if (toolchain / "bin").is_dir() else toolchain
    sde = None if args.no_sde else args.sde.resolve() if args.sde else bootstrap(cache, SDE) / "sde.exe"
    compiler = "x86_64-w64-mingw32-clang++"
    for program in filter(None, (sde, tools / (compiler + ".exe"), tools / "llvm-profdata.exe",
                                 tools / "mingw32-make.exe")):
        if not program.is_file():
            raise FileNotFoundError(program)
    for key in ("MAKEFLAGS", "MAKEFILES", "MFLAGS", "GNUMAKEFLAGS", "MAKELEVEL", "MSYSTEM",
                "LLVM_PROFILE_FILE", "CORALIA_TEST_PREFIX", "CORALIA_TEST_TIME_SCALE", "CORALIA_TRACE", "PGO_CSPGO"):
        os.environ.pop(key, None)
    os.environ.update(PATH=str(tools) + os.pathsep + os.environ["PATH"], PYTHONUTF8="1",
                      PYTHONDONTWRITEBYTECODE="1", PYTHONIOENCODING="utf-8")
    work = ROOT / "build-work"
    remove_tree_with_retries(work)
    try:
        ctx = SimpleNamespace(stage=work / "stage", logs=args.logs, cc=compiler, win=True, flags=flags, jobs=jobs,
                              make=str(tools / "mingw32-make.exe"), prof=str(tools / "llvm-profdata.exe"))
        prepare(ctx.stage)
        check_host(ctx)
        check_replay(ctx)
        make_all(ctx, sde)
    finally:
        with Heartbeat(fit("[clean up]")):
            remove_tree_with_retries(work)


def make_all(ctx, sde):
    step(3, "比較の基準（PGO なしの AVX2 版）")
    reference = compile_engine(ctx, "AVX2", "plain")
    step(4, "AVX2 版の LTO と拡張 PGO")
    train(ctx, "AVX2")
    compile_engine(ctx, "AVX2", "pgo")
    step(5, "AVX-512+VNNI 版と AVX-VNNI 版の LTO と拡張 PGO")
    compile_engine(ctx, "AVX512VNNI", "pgo")
    compile_engine(ctx, "AVXVNNI", "pgo")
    step(6, "SSE4.2 版の LTO と拡張 PGO")
    train(ctx, "SSE42")
    compile_engine(ctx, "SSE42", "pgo")
    step(7, "CORALIA.exe")
    compile_launcher(ctx)
    script(ctx, "launcher", "launcher/test_launcher.py", "--root", ctx.stage,
           *(["--sde", sde] if sde else ["--native-only"]), show=r"PASS\b|Native launcher")
    step(8, "４種類の一致と付属試験")
    checked, retried = test_engines(ctx, sde, reference)
    step(9, "配布用 ZIP")
    report = dict(product=release.PRODUCT, version=release.VERSION, script=SCRIPT_VERSION, platform="Windows x64", target="normal",
                  toolchain=subprocess.check_output([ctx.cc, "--version"], text=True, errors="replace").splitlines()[0],
                  edition=EDITION, flags=ctx.flags, eval_sha256=release.EVAL_SHA256,
                  lto="full", training=extended_pgo.describe(),
                  builds={c: "full LTO + extended PGO (profile: " + PROFILE_OF[c] + ")" for c in release.CPUS},
                  baseline="non-PGO AVX2 build of the same source, CORALIA_AddOn=false", fixed_depth=8, positions=12,
                  fixed_depth_matched=checked, suites="run_all.py passed on AVX2", short_retry=retried,
                  sde_cpu_selection=bool(sde), kill_test="passed", gui="not tested")
    dest = ROOT / "dist" / release.ZIP
    with Heartbeat(fit("[zip]")):
        release.package(ROOT, ctx.stage, report, summary(sde, checked, retried), dest)
    t = int(time.monotonic() - START)
    print(f"\nすべて合格しました（{t // 60}分{t % 60}秒）。\nGUI に登録するファイル　{ROOT / 'CORALIA.exe'}\nユーザー向けの ZIP　{dest}\nソースコードの ZIP　{dest.with_name(release.SOURCE_ZIP)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--nn", type=Path, help="eval/nn.bin が無いときに使う、NAGISA_V3.1 の nn.bin の場所")
    parser.add_argument("--jobs", type=int, default=0, help="並列コンパイル数と追加学習の同時実行上限（省略時は自動設定）")
    parser.add_argument("--llvm", type=Path, help="LLVM-MinGW の展開先（省略時は自動で取得）")
    parser.add_argument("--sde", type=Path, help="Intel SDE の sde.exe（省略時は自動で取得）")
    parser.add_argument("--no-sde", action="store_true",
                        help="Intel SDE を使わない。AVX-VNNI 版と AVX-512+VNNI 版の実行の確認を省く")
    parser.add_argument("--dry-run", action="store_true", help="ファイルの確認だけを行う")
    args = parser.parse_args()
    if args.jobs < 0:
        parser.error(f"--jobs は正の整数にしてください。渡された値 {args.jobs}")
    if args.no_sde and args.sde:
        parser.error("--sde と --no-sde は同時に指定できません。")
    print(f"{release.PRODUCT} {release.VERSION}　build_pgo.py {SCRIPT_VERSION}", flush=True)
    try:
        if not args.dry_run:
            args.logs = ROOT / "build-logs" / time.strftime("%Y%m%d-%H%M%S")
            args.logs.mkdir(parents=True)
        build(args)
    except KeyboardInterrupt:
        sys.exit("\n中止しました。既存の exe と ZIP は元のままです。")
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError, tarfile.TarError,
            zipfile.BadZipFile) as exc:
        sys.exit(f"\n停止した工程　{current}\n{exc}")


if __name__ == "__main__":
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(errors="replace")
    main()
