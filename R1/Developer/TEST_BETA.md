# CORALIA R1 Edition 1.0β の検証記録

2026年12月30日。1.0β は、開発版 1.0α9 のエンジンをそのまま公開版にしたものです。ここでは、1.0α9 と動作が同じことと、公開用に整えた一式からビルドできることを確かめました。

## 1.0α9 との比較

- エンジンのソースの違いは、`misc.cpp` の版名１行だけです。`Rijin 1.0` のソースに同梱の差分を適用すると、`Developer/source` と同じ内容になります。
- 1.0α9 と 1.0β を、同じコンパイラと設定で Linux x86-64 の AVX2 用にビルドしました（Clang 18.1.3、normal、LTO と PGO なし）。56個のオブジェクトファイルのうち、版名を含む `misc.o` を除く55個がバイト単位で一致しました。
- 評価データは 1.0α9 と Rijin 1.0 の配布物のどちらとも一致しました。

## Linux x86-64 で実施した試験

上記の 1.0β の AVX2 版で実行しました。

- [標準試験](results/linux/beta/run_all.txt)（固定深さ比較と17本の回帰試験）に合格しました。100ミリ秒の詰みの試験も再試行なしで合格しました。固定深さ比較は同梱の Rijin 1.0 の基準記録（`Threads` と `ResignValue` を R1 Edition の既定値に読み替えたもの）との照合で、12局面の指し手、評価値、ノード数、読み筋が一致しました。cshogi による読み筋の再生は省きました。
- [日本語と空白を含むパスの試験](results/linux/beta/paths.txt)に合格しました。
- R1 Edition の接続試験に[合格しました](results/linux/beta/r_edition.txt)。

## Windows x64 向けのビルド（Linux 上でのクロスビルド）

LLVM-MinGW 20261202（Clang 23.1.7、msvcrt）で、build_pgo.py のコンパイルと配布の処理を呼び出しました。Windows の build_pgo.py が使う 20261215（UCRT）とは別の版です。

- LTO を適用した計測版の AVX2、PGO と LTO を適用しない SSE4.2、AVX2、AVX-VNNI、AVX-512＋VNNI の４種類、`CORALIA.exe` のコンパイルとリンクが完了しました。
- できた実行ファイルを使い、ユーザー向けとソースコードの２つの ZIP の作成と、全ファイルの SHA-256 の照合が完了しました。

## Windows でのビルド

<!-- build:start -->
CORALIA.exe と４種類のエンジンを Windows x64 向けに normal でビルドしました。４種類ともフル LTO と拡張 PGO を適用しています。各プロファイルで120局面を計156回探索しました。

PGO なしの AVX2 版を基準に、SSE4.2、AVX2、AVX-VNNI、AVX-512+VNNI の各版で、CORALIA_AddOn をオフにして R1 Edition の USI 既定値と、深さ８の12局面の指し手・評価値・ノード数・読み筋が一致しました。AVX2 版で付属試験に合格しました。

AVX-VNNI 版と AVX-512+VNNI 版の確認には Intel SDE（CPU の命令を再現するツール）を使いました。CORALIA.exe が CPU に合う版を選ぶことも、SDE の７種類の CPU 設定で確かめました。
<!-- build:end -->

詳細は `Developer/verification/build.json` に記録します。どちらもソースコードの ZIP に入ります。スクリプトが実施する試験は [BUILD.md](BUILD.md) を参照してください。
