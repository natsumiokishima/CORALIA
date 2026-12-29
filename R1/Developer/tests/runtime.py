# SPDX-License-Identifier: GPL-3.0
"""Start engines in the release root. Optional SDE argv is supplied by run_all.py."""
import json
import math
import os
import re
import subprocess


def open_engine(binary, with_prefix=True, cwd=None, trace=False):
    root = binary.parent
    if root.name.lower() == "engine" and (root.parent / "eval" / "nn.bin").is_file():
        root = root.parent
    prefix = json.loads(os.getenv("CORALIA_TEST_PREFIX", "[]")) if with_prefix else []
    # The trace switch is process-local, never an advertised USI option.
    env = os.environ.copy()
    env.pop("CORALIA_TRACE", None)
    if trace:
        env["CORALIA_TRACE"] = "1"
    return subprocess.Popen([*prefix, str(binary)], cwd=str(cwd or root), env=env,
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def limit(seconds):
    """Wall-clock allowance for emulation. Never scale search depth or nodes."""
    return seconds * float(os.getenv("CORALIA_TEST_TIME_SCALE", "1"))


def timed(command):
    if not command.startswith("go "):
        return command
    return re.sub(r"\bmovetime (\d+)\b",
                  lambda m: "movetime " + str(math.ceil(limit(int(m[1])))), command)
