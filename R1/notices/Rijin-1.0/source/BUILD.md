# ビルドの手順

同梱の exe は、次の手順で作ったものです (Windows、MSYS2 の MinGW64 環境、clang++、PGO)。

## 必要なもの

- MSYS2 (mingw64) の clang++ と make、Python 3
- PGO の学習に使う評価関数: 同梱の `eval/nn.bin` のフォルダ

## コマンド

`source/` で、CPU ごとに次を実行します (`<CPU>` は `AVXVNNI` または `AVX2`、`<EVALDIR>` は `eval` フォルダの絶対パス)。

```
python ../tools/build/pgo.py --make 'make -j8' --compiler clang++ \
  --edition YANEURAOU_ENGINE_SFNN_halfkahm2txd_768_15_32_k3k3 --cpu <CPU> \
  --target <出力先>/YaneuraOu-by-gcc.exe --work-dir <作業フォルダ> \
  --cppflags="-DUSE_LAZY_EVALUATE=4 -DUSE_FINNY_TABLES -DUSE_FINNY_RESET -DNNUE_THREAT_INT8 -DNNUE_THREAT_REFRESH -DNNUE_THREAT_WIDTH=256 -DNNUE_THREAT_FASTIDX -DNNUE_THREAT_FUSED_ROWS -DNNUE_THREAT_EARLY_PF -DNNUE_THREAT_PAIR8 -DENG_REP2 -DENG_YP1 -DENG_YP2 -DENG_YP3 -DENG_YP4 -DENG_HISTPF -DENG_QDECAY -DENG_QDECAY_DEFAULT=1 -DBULLETOU_RELEASE" \
  --ldflags='' --eval-dir <EVALDIR> \
  --bench "64 1 300000 <このフォルダ>/tools/build/pgo-train-ply32-60.txt nodes" --timeout 1800 --profdata '' all
```

- `pgo.py` は、計測用のビルド → 局面集 (`tools/build/pgo-train-ply32-60.txt`、60 局面 × 30 万ノード) で探索 → 計測結果を使ったビルド、の順に行います。
- `-DBULLETOU_RELEASE` を外すと、エンジンオプションの初期値がやねうら王の既定に戻ります (探索は同じ)。
- 出力した `YaneuraOu-by-gcc.exe` を `Rijin_<CPU>.exe` に改名したものが同梱の exe です。
