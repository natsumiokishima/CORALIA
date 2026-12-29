#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Windows x64. python Developer/launcher/test_launcher.py --sde <sde.exe>

--native-only runs the path, pipe, process and termination tests without SDE.
This never writes to the installed engine, user's settings or evaluation data.
"""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import release

PATH_TEST_NAME = f"{release.PRODUCT} {release.VERSION} path check"


PROFILES = {
    "-pnr": "unsupported",
    "-nhm": "CORALIA_SSE42.exe",
    "-hsw": "CORALIA_AVX2.exe",
    "-adl": "CORALIA_AVXVNNI.exe",
    "-skx": "CORALIA_AVX2.exe",
    "-clx": "CORALIA_AVX512VNNI.exe",
    "-spr": "CORALIA_AVXVNNI.exe",
}


def require(ok, detail):
    if not ok:
        raise AssertionError(detail)


def selection(command, cwd):
    result = subprocess.run(command + ["--print-engine"], cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            timeout=120)
    # Intel SDE can print its own preamble. The native launcher must emit
    # just the selected filename. Always reject ambiguous selection results.
    lines = result.stdout.decode("utf-8", "replace").splitlines()
    choices = [s.strip() for s in lines if s.strip() in PROFILES.values()]
    require(len(choices) == 1 and (len(command) > 1 or len(lines) == 1)
            and ((result.returncode == 0) == (choices[0] != "unsupported")),
            (command, result.returncode, lines[-12:], result.stderr[-2048:]))
    return choices[0]


class Entry(ct.Structure):
    _fields_ = [("size", wt.DWORD), ("usage", wt.DWORD), ("pid", wt.DWORD),
                ("heap", ct.c_size_t), ("module", wt.DWORD), ("threads", wt.DWORD),
                ("parent", wt.DWORD), ("priority", wt.LONG), ("flags", wt.DWORD),
                ("exe", wt.WCHAR * 260)]


def kernel32():
    k = ct.WinDLL("kernel32", use_last_error=True)
    for name, restype, args in [
        ("CreateToolhelp32Snapshot", wt.HANDLE, (wt.DWORD, wt.DWORD)),
        ("Process32FirstW", wt.BOOL, (wt.HANDLE, ct.POINTER(Entry))),
        ("Process32NextW", wt.BOOL, (wt.HANDLE, ct.POINTER(Entry))),
        ("OpenProcess", wt.HANDLE, (wt.DWORD, wt.BOOL, wt.DWORD)),
        ("CloseHandle", wt.BOOL, (wt.HANDLE,)),
        ("WaitForSingleObject", wt.DWORD, (wt.HANDLE, wt.DWORD)),
        ("TerminateProcess", wt.BOOL, (wt.HANDLE, wt.UINT)),
    ]:
        fn = getattr(k, name)
        fn.restype, fn.argtypes = restype, args
    return k


def current_child(k, pid, expected):
    snap = k.CreateToolhelp32Snapshot(2, 0)  # TH32CS_SNAPPROCESS
    if snap == wt.HANDLE(-1).value:
        raise ct.WinError(ct.get_last_error())
    children = []
    try:
        item = Entry()
        item.size = ct.sizeof(item)
        more = k.Process32FirstW(snap, ct.byref(item))
        while more:
            # Windows may also start a console host for a hidden console.
            # Count every engine, including a mistakenly selected variant.
            if item.parent == pid and item.exe.lower().startswith("coralia_"):
                children.append((item.pid, item.exe))
            more = k.Process32NextW(snap, ct.byref(item))
    finally:
        k.CloseHandle(snap)
    require(len(children) == 1 and children[0][1].lower() == expected.lower(),
            ("Unexpected child of launcher", children, expected))
    # Retain a real process handle across parent death. Process names or
    # post-exit PID scans alone could misidentify another running instance.
    child = k.OpenProcess(0x00100001, False, children[0][0])  # SYNCHRONIZE | TERMINATE
    if not child:
        raise ct.WinError(ct.get_last_error())
    return child


def exercise(k, exe, cwd, expected, force):
    p = subprocess.Popen([str(exe)], cwd=cwd, stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         creationflags=subprocess.CREATE_NO_WINDOW)
    lines = queue.Queue()
    child = None

    def pump():
        for line in p.stdout:
            lines.put(line.decode("utf-8", "replace").strip())
        lines.put(None)

    def send(lines):
        p.stdin.write((lines + "\n").encode("ascii"))
        p.stdin.flush()

    def receive(prefix):
        until = time.monotonic() + 90
        trace = []
        while True:
            try:
                message = lines.get(timeout=max(0, until - time.monotonic()))
            except queue.Empty:
                raise TimeoutError((prefix, trace[-12:]))
            require(message is not None, ("Engine exited", prefix, trace[-12:]))
            trace.append(message)
            if message.startswith(prefix):
                return "\n".join(trace)

    reader = threading.Thread(target=pump, daemon=True)
    reader.start()
    try:
        send("usi")
        hello = receive("usiok")
        require(f"id name {PATH_TEST_NAME}" in hello.splitlines(), hello[:800])
        require("option name Threads type spin default 4 " in hello, hello[:800])
        require([s for s in hello.splitlines() if s.startswith("option name CORALIA")]
                == ["option name CORALIA_AddOn type check default true"], hello)
        require("option name FV_SCALE type spin default 24 " in hello, hello)
        child = current_child(k, p.pid, expected)
        require(k.WaitForSingleObject(child, 0) == 258, "Child exited prematurely")
        if force:
            # Leave the input pipe open: EOF must not hide a leaked process.
            p.kill()
        else:
            send("setoption name USI_Hash value 64\nsetoption name BookFile value no_book\nisready")
            ready = receive("readyok")
            release.check_ready(ready)
            for token in ("name = Threads , value = 1", "name = MultiPV , value = 2"):
                require(token in ready, ("Root-level override not loaded", token, ready[-1500:]))
            send("usinewgame\nposition startpos\ngo depth 3")
            pv = receive("bestmove ")
            require("multipv 2 " in pv, pv[-1000:])
            send("quit")
        status = p.wait(timeout=15)
        require(force or status == 0, ("Launcher exit status", status))
        require(k.WaitForSingleObject(child, 10000) == 0,
                "Engine survived termination of its launcher")
        reader.join(5)
        require(not reader.is_alive(), "A process retained the output pipe")
    finally:
        if p.poll() is None:
            p.kill()
            p.wait(timeout=10)
        if child:
            if k.WaitForSingleObject(child, 2000) == 258:
                k.TerminateProcess(child, 2)
                k.WaitForSingleObject(child, 5000)
            k.CloseHandle(child)
        p.stdin.close()
        if not reader.is_alive():
            p.stdout.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--sde", type=Path)
    mode.add_argument("--native-only", action="store_true")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("This integration test requires Windows x64")
    k = kernel32()
    root = args.root.resolve(strict=True)
    exe = root / "CORALIA.exe"
    with tempfile.TemporaryDirectory(prefix="coralia-test-") as directory:
        cwd = Path(directory)
        name = selection([str(exe)], cwd)
        require(name != "unsupported", "Native Windows CPU is unsupported")
        print("Native launcher selection:", name, flush=True)
        if args.sde:
            sde = str(args.sde.resolve(strict=True))
            for profile, expected in PROFILES.items():
                actual = selection([sde, profile, "--", str(exe)], cwd)
                require(actual == expected, (profile, actual, expected))
                print("PASS SDE", profile, actual, flush=True)
        else:
            print("SKIP Intel SDE profiles (--native-only)", flush=True)
        # Run outside the installation directory, from a copy whose path
        # contains both non-ASCII characters and spaces. No edits in place.
        scratch = cwd / f"将棋 検討用 {release.FOLDER}"
        for folder in ("engine", "eval", "book"):
            (scratch / folder).mkdir(parents=True)
        shutil.copyfile(exe, scratch / exe.name)
        shutil.copyfile(root / "engine" / name, scratch / "engine" / name)
        for item in release.EVAL_SHA256:
            shutil.copyfile(root / item, scratch / item)
        release.check_eval(scratch)
        (scratch / "engine_name.txt").write_text(f"{PATH_TEST_NAME}\nTest\n", encoding="utf-8")
        (scratch / "engine_options.txt").write_text("Threads=1\nMultiPV=2\n", encoding="utf-8")
        exercise(k, scratch / exe.name, cwd, name, force=False)
        print("PASS Japanese path, spaces, USI, root data and options, quit", flush=True)
        exercise(k, scratch / exe.name, cwd, name, force=True)
        print("PASS TerminateProcess removed the engine with stdin still open", flush=True)


if __name__ == "__main__":
    main()
