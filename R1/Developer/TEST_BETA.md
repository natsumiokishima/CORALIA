# CORALIA R1 Edition 1.0β2 の検証記録

2027年1月1日。1.0β2 は、公開版 1.0β の不具合を直した版です。変更点は [変更履歴](../CHANGELOG.md)、ビルドの手順は [BUILD.md](BUILD.md) にまとめています。

## ソースの照合

Rijin 1.0 の原版に [同梱の差分](Rijin-to-CORALIA.patch) を適用し、`Developer/source` の 249 ファイルと一致することを確認しました。

## Linux x86-64 で実施した試験

AVX2 版（g++ 13.3.0、normal、LTO と PGO なし）で実行しました。実行ファイルの SHA-256 は `53871691e2c198fac89f093c31408b153ccd0bf82f5eb7d8b6466d4d261b3d9f` です。

- [標準試験](results/linux/beta2/run_all.txt)（固定深さ比較と18本の回帰試験）に合格しました。固定深さ比較は、同梱の Rijin 1.0 の基準記録との照合です。cshogi による読み筋の再生は省きました。
- [日本語と空白を含むパスの試験](results/linux/beta2/test_paths.txt)に合格しました。
- [詰み手順の短縮の試験](results/linux/beta2/test_shorten.txt)に合格しました。
- [R1 固有の接続試験](results/linux/beta2/test_r_edition.txt)に合格しました。

1.0β の試験の記録は `results/linux/beta/` にあります。

## Windows でのビルド

<!-- build:start -->
CORALIA.exe と４種類のエンジンを Windows x64 向けに normal でビルドしました。４種類ともフル LTO と拡張 PGO を適用しています。各プロファイルで120局面を計156回探索しました。

PGO なしの AVX2 版を基準に、SSE4.2、AVX2、AVX-VNNI、AVX-512+VNNI の各版で、CORALIA_AddOn をオフにして R1 Edition の USI 既定値と、深さ８の12局面の指し手・評価値・ノード数・読み筋が一致しました。AVX2 版で付属試験に合格しました。

AVX-VNNI 版と AVX-512+VNNI 版の確認には Intel SDE（CPU の命令を再現するツール）を使いました。CORALIA.exe が CPU に合う版を選ぶことも、SDE の７種類の CPU 設定で確かめました。
<!-- build:end -->

詳細は `Developer/verification/build.json` に記録します。どちらもソースコードの ZIP に入ります。スクリプトが実施する試験は [BUILD.md](BUILD.md) を参照してください。
