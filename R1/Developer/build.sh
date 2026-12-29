#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0
# Optional build without PGO for developers on Linux. Windows users run build_pgo.py.
set -euo pipefail
cd "$(dirname "$0")"
case "${1:-linux}" in
  linux) os=Linux; cc=${CXX:-g++}; suffix="" ;;
  windows) os=Windows_NT; cc=${CXX:-x86_64-w64-mingw32-clang++}; suffix=.exe ;;
  *) exit 2 ;;
esac
cpu=${2:-AVX2}
case "$cpu" in SSE42|AVX2|AVXVNNI|AVX512VNNI) ;; *) exit 2 ;; esac
python=${PYTHON:-python3}
"$python" -B release.py --check-eval
flags=$(sed -n 's/^.*--cppflags="\(.*\)" .*/\1/p' BUILD_Rijin.md | head -1)
[[ " $flags " == *" -DBULLETOU_RELEASE "* ]]
name="../build/$os/$cpu"
out="CORALIA_$cpu$suffix"
mkdir -p "build/$os/$cpu" ../engine
make -C source -j"${JOBS:-4}" OS="$os" COMPILER="$cc" TARGET_CPU="$cpu" \
 YANEURAOU_EDITION=YANEURAOU_ENGINE_SFNN_halfkahm2txd_768_15_32_k3k3 \
 OBJDIR="$name/obj" TARGET="$name/$out" EXTRA_CPPFLAGS="$flags" LTOFLAGS="" -o run_python_script normal
cp "build/$os/$cpu/$out" "../engine/$out.tmp"
mv "../engine/$out.tmp" "../engine/$out"
if [ "$os" = Windows_NT ]; then
    "$cc" -std=c++17 -O2 -march=x86-64 -static -municode -s launcher/launcher.cpp -o "../CORALIA.exe"
fi
