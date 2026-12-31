#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0
# CORALIA 1.0β2　Linux x86-64 から Windows x64 用の実行ファイルを作る。
# 使用例　PATH=/opt/llvm-mingw/bin:$PATH JOBS=4 bash Developer/build_cross.sh ./Developer ./windows-lto
# 使用ツール　LLVM-MinGW 20261215 UCRT, GNU make, Bash, Python 3.10+
# https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215
# llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz
# SHA-256 7f4e94c4c3a22644d55d161c15c3c0cb4aae2373a83af87e460bb8c0af7058be
# full LTO、PGO なし。実機試験・Windows PGO・配布 ZIP 作成には公開手順の build_pgo.py を使用。
# 配布ファイルは更新しない。第２引数は存在しない新規出力先を指定。
set -eu -o pipefail
if [ "$#" -ne 2 ]; then
    echo 'Usage: bash build_cross.sh <Developer directory> <new output directory>' >&2
    exit 2
fi
dev=$(cd "$1" && pwd)
out=$2
cc=x86_64-w64-mingw32-clang++
"$cc" --version
if [ -e "$out" ]; then
    echo "Output path already exists: $out" >&2
    exit 2
fi
if [ -f "$dev/BUILD_Rijin.md" ]; then
    flags=$(sed -n 's/^.*--cppflags="\(.*\)" .*/\1/p' "$dev/BUILD_Rijin.md" | head -1)
    [[ " $flags " == *" -DBULLETOU_RELEASE "* ]]
    arch=YANEURAOU_ENGINE_SFNN_halfkahm2txd_768_15_32_k3k3
elif grep -Fq 'CORALIA N3 Edition' "$dev/release.py"; then
    flags="-DHASH_KEY_BITS=128 -DTT_CLUSTER_SIZE=4 -DUSE_LAZY_EVALUATE"
    arch=YANEURAOU_ENGINE_SFNN_halfkahm2_1024_15_64_ls9
else
    echo 'Unknown edition' >&2
    exit 2
fi
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cp -R "$dev/source" "$dev/launcher" "$work/"
mkdir "$work/engine"
if [[ "$arch" = *_ls9 ]]; then
    rm -f -- "$work/source/eval/nnue/architectures/SFNN_halfkahm2_1024_15_64_ls9.h"
    (cd "$work/source" && python3 -B eval/nnue/architectures/nnue_arch_gen.py SFNN_halfkahm2_1024_15_64_ls9 eval/nnue/architectures)
fi
(
    cd "$work"
    "$cc" -std=c++17 -O2 -march=x86-64 -static -municode -s launcher/launcher.cpp -o CORALIA.exe
    "$cc" -std=c++17 -O2 -march=x86-64 -static launcher/test_cpu.cpp -o test_cpu.exe
    for cpu in AVX2 AVXVNNI AVX512VNNI SSE42; do
        while IFS= read -r -d '' dir; do mkdir -p "obj-$cpu/$dir"; done < <(cd source && find . -type d -print0)
        make -C source -j"${JOBS:-4}" normal CORALIA_PORTABLE=1 OS=Windows_NT COMPILER="$cc" \
            TARGET_CPU="$cpu" YANEURAOU_EDITION="$arch" OBJDIR="../obj-$cpu" LTOFLAGS= \
            TARGET="../engine/CORALIA_$cpu.exe" EXTRA_CPPFLAGS="$flags -flto"
    done
    PYTHONPATH="$dev" python3 -B - <<'PY'
from pathlib import Path
from release import BINS, check_pe
for name in BINS:
    check_pe(Path(name))
PY
)
mkdir "$out"
cp -R "$work/CORALIA.exe" "$work/engine" "$out/"
