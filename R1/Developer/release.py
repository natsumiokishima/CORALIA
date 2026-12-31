# SPDX-License-Identifier: GPL-3.0
"""Release only the files listed at development time. Never package private settings or books."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import tempfile
import zipfile

VERSION = "1.0β2"
PRODUCT = "CORALIA R1 Edition"
FOLDER = "CORALIA_R1_1.0-beta2"
CPUS = ("SSE42", "AVX2", "AVXVNNI", "AVX512VNNI")
ZIP = FOLDER + "_Windows.zip"          # for users
SOURCE_ZIP = FOLDER + "_Source.zip"    # same content as the Git repository
BINS = ["CORALIA.exe"] + ["engine/CORALIA_" + cpu + ".exe" for cpu in CPUS]
REPORT = "Developer/verification/build.json"
README = "README.md"
RECORD = "Developer/TEST_BETA.md"
EVAL_SHA256 = {
    "eval/nn.bin": "1b998cf0c5bb7f30eaf86e775f68740d6a972eb88ac88025923675e3688a973d",
}
LIST = "Developer/package.lst"
NN = "eval/nn.bin"
USER_FILES = {"CORALIA.exe", README, "LICENSE", "THIRD_PARTY_NOTICES.md", "CHANGELOG.md", "engine_name.txt"}
USER_FOLDERS = ("engine/", "eval/", "book/", "notices/")
REPOSITORY_FILES = (".gitattributes", ".gitignore")
BOOK = "book/standard_book.db"
EMPTY_BOOK = b"#YANEURAOU-DB2016 1.00\n"


def digest(stream):
    h = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        h.update(chunk)
    return h.hexdigest()


def check_eval(root, nn=None):
    for name, expected in EVAL_SHA256.items():
        path = nn if nn and name == "eval/nn.bin" else root / name
        with path.open("rb") as src:
            actual = digest(src)
        if actual != expected:
            raise ValueError(f"Rijin 1.0 の {name} と一致しません。SHA-256 {actual}")


def check_ready(text):
    """Check the loaded Rijin evaluation filename and completion of USI startup."""
    text = text.replace("\\", "/")
    for pattern in (r"loading eval file : .*\bnn\.bin\s*$",
                    r"^readyok\s*$"):
        if not re.search(pattern, text, re.M):
            raise ValueError("Rijin 1.0 の読み込みを確認できません。" + pattern)
    for line in text.splitlines():
        if re.search(r"Warning\b|falling back|Error!|failed to (?:read|open)|hash mismatch|params read failed", line, re.I):
            raise ValueError("起動または学習時の警告　" + line)


def refresh_list(root):
    """Maintainer action on a clean release tree only. Never run by a build."""
    names = {LIST, *BINS, REPORT, BOOK}
    for path in root.rglob("*"):
        name = path.relative_to(root).as_posix()
        if not path.is_file() or name in names:
            continue
        if (name in ("engine_options.txt", "eval_options.txt")
            or name.startswith((".git/", "build-", "dist/", "engine/", "Developer/build/", "Developer/obj/",
                                "Developer/tools/offline/", "Developer/verification/"))
            or "__pycache__" in path.parts or path.suffix in (".o", ".d", ".pyc", ".rsp", ".exe", ".rej", ".orig")
            or name.startswith("book/") and name != "book/README.txt"
            or name.startswith("eval/") and name not in EVAL_SHA256 and not name.endswith("LICENSE.txt")):
            continue
        if path.is_symlink() or path.stat().st_mode & 0o111 and path.suffix not in (".py", ".sh"):
            raise ValueError("配布対象を確認してください。 " + name)
        names.add(name)
    (root / LIST).write_bytes(("".join(n + "\n" for n in sorted(names))).encode("utf-8"))
    print(len(inventory(root)), LIST)


def inventory(root, nn=None):
    names = (root / LIST).read_text(encoding="utf-8").splitlines()
    # Keep the upstream attribution and the build inputs for this exact engine in the release.
    required = {README, REPORT, *BINS, BOOK, *EVAL_SHA256, "engine_name.txt", LIST,
                "notices/Rijin-1.0/README.md", "notices/Rijin-1.0/LICENSE", "notices/Rijin-1.0/eval/LICENSE.txt", "LICENSE", "eval/LICENSE.txt", "Developer/ORIGIN.md",
                "Developer/BUILD_Rijin.md", "Developer/source/Makefile",
                "Developer/source/eval/nnue/architectures/SFNN_halfkahm2txd_768_15_32_k3k3.h"}
    build_inputs = {"Developer/TEST_BETA.md", "THIRD_PARTY_NOTICES.md", "CHANGELOG.md", "Developer/build_pgo.py",
                    "Developer/tools/build/extended_pgo.py", "Developer/tools/build/pgo.py",
                    "Developer/tools/build/pgo-train-ply32-60.txt",
                    "Developer/tools/build/pgo-train-end-36.txt",
                    "Developer/tools/build/pgo-train-mate-24.txt"}
    if not build_inputs.issubset(names):
        raise ValueError("拡張 PGO の配布ファイル一覧に不足があります。")
    if sorted(set(names)) != names or not required <= set(names):
        raise ValueError("配布ファイル一覧に不足または重複があります。")
    for name in names:
        path = PurePosixPath(name)
        if ("\\" in name or ":" in name or ".." in path.parts or path.is_absolute() or path.as_posix()!=name
            or path.suffix in (".rej", ".orig") or path.name == "CORALIA" or name in ("engine_options.txt", "eval_options.txt")
            or name.startswith("book/") and name not in ("book/README.txt", BOOK)
            or name.startswith("engine/") and name not in BINS):
            raise ValueError("配布対象外のパス " + name)
        source = nn if nn and name == "eval/nn.bin" else root / name
        if name not in BINS + [REPORT, BOOK] and not source.is_file():
            raise FileNotFoundError(source)
    return names


def user_files(names):
    """Files of the Windows ZIP. Everything else must belong to the source ZIP."""
    chosen = [n for n in names if n in USER_FILES or n.startswith(USER_FOLDERS)]
    rest = [n for n in names if n not in chosen and not n.startswith("Developer/") and n not in REPOSITORY_FILES]
    if rest or not USER_FILES <= set(chosen):
        raise ValueError("ユーザー向け ZIP の配布対象を確認してください。" + " ".join(rest))
    return chosen


def source_files(names):
    """The Git repository: no built programs and no nn.bin, which is in the Windows ZIP."""
    return [n for n in names if n not in BINS and n != NN]


def verify(archive, hashes, folder):
    with zipfile.ZipFile(archive) as z:
        wanted = {folder + "/" + name for name in hashes}
        if len(z.namelist()) != len(wanted) or set(z.namelist()) != wanted:
            raise ValueError("ZIP 内のパスが一致しません。")
        for name, expect in hashes.items():
            with z.open(folder + "/" + name) as stream:
                if digest(stream) != expect:
                    raise ValueError("ZIP 検査不一致 " + name)


def check_pe(source):
    """Require x86-64 PE32+ console executables, including builds without SDE."""
    with source.open("rb") as stream:
        dos = stream.read(64)
        offset = int.from_bytes(dos[60:64], "little")
        stream.seek(offset)
        header = stream.read(94)
    if (source.stat().st_size < 8192 or dos[:2] != b"MZ" or offset < 64
            or header[:6] != b"PE\0\0\x64\x86"  # Signature and AMD64 machine
            or header[24:26] != b"\x0b\x02"    # Optional header magic
            or header[92:94] != b"\x03\0"):    # IMAGE_SUBSYSTEM_WINDOWS_CUI
        raise ValueError("Windows x64 の実行ファイルを確認できません。" + str(source))


def package(root, stage, report, note, dest):
    # Any failed comparison aborts before any installation. Only an explicit
    # --no-sde run may omit the VNNI runtime comparisons, recorded as such.
    expected = set(CPUS) if report.get("sde_cpu_selection") else {"SSE42", "AVX2"}
    if set(report.get("fixed_depth_matched", ())) != expected:
        raise ValueError("CPU 別の固定深さ試験が完了していません。")
    names = inventory(root)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix="release-") as tmp:
        cache = Path(tmp)
        files = {n:root/n for n in names}
        # Never read the user's book, even when it has the default filename.
        files[BOOK] = cache / BOOK
        files[BOOK].parent.mkdir(parents=True)
        files[BOOK].write_bytes(EMPTY_BOOK)
        changed = [*BINS, REPORT, RECORD]
        for n in changed:
            files[n] = cache / n
            files[n].parent.mkdir(parents=True, exist_ok=True)
        for n in BINS:
            source = stage / n
            check_pe(source)
            shutil.copy2(source, files[n])
        doc = (root/RECORD).read_text(encoding="utf-8-sig")
        doc, count = re.subn(r"<!-- build:start -->.*?<!-- build:end -->",
                             lambda m:"<!-- build:start -->\n"+note.strip()+"\n<!-- build:end -->",
                             doc, flags=re.S)
        if count != 1:
            raise ValueError("Developer/TEST_BETA.md のビルド記録欄を確認してください。")
        files[RECORD].write_bytes(doc.encode("utf-8"))
        files[REPORT].write_bytes((json.dumps(report, ensure_ascii=False, indent=2)+"\n").encode("utf-8"))
        hashes = {}
        for n in names:
            with files[n].open("rb") as stream:
                hashes[n] = digest(stream)
        if any(hashes[n] != h for n, h in EVAL_SHA256.items()):
            raise ValueError("ビルド中に評価データが変わりました。")
        archives = []
        for target, members in ((dest, user_files(names)), (dest.with_name(SOURCE_ZIP), source_files(names))):
            folder = FOLDER if target == dest else FOLDER + "_Source"
            archive = cache / target.name
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=5) as z:
                for n in sorted(members):
                    z.write(files[n], folder + "/" + n)
            verify(archive, {n: hashes[n] for n in members}, folder)
            archives.append((archive, target))
        # Install the complete, verified result. Keep the previous files for rollback.
        installed = []
        moves = [(files[n], root / n) for n in changed] + archives
        try:
            for i, (source, target) in enumerate(moves):
                target.parent.mkdir(exist_ok=True, parents=True)
                backup = cache / "old" / str(i)
                if target.exists():
                    backup.parent.mkdir(exist_ok=True, parents=True)
                    shutil.copy2(target, backup)
                os.replace(source, target)
                installed.append((backup, target))
        except BaseException:
            for backup, target in reversed(installed):
                if backup.exists():
                    os.replace(backup, target)
                else:
                    target.unlink(missing_ok=True)
            raise
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--refresh-list", action="store_true", help="配布作業用。クリーンな一式だけで実行し、一覧を確認してください。")
    group.add_argument("--check-eval", action="store_true", help="Rijin 1.0 の eval/nn.binを確認します。")
    options = parser.parse_args()
    base = Path(__file__).resolve().parents[1]
    try:
        check_eval(base)
        if options.refresh_list:
            refresh_list(base)
    except (ValueError, OSError) as exc:
        parser.exit(1, str(exc) + "\n")
