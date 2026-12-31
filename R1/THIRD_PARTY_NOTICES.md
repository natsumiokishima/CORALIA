# CORALIA R1 Edition 1.0β2 の同梱物とライセンス

CORALIA は、公開されているエンジンと評価データを利用して作られています。作者の皆様に感謝します。全体は [GNU GPL v3](LICENSE) で提供し、別のライセンスが適用されるものは以下に示します。

## エンジン

| 対象 | 作者 | ライセンス | 表示の場所 |
|---|---|---|---|
| CORALIA が加えた部分 | Natsumi Okishima, ChatGPT and Claude | GNU GPL v3 | [LICENSE](LICENSE)、`ORIGIN.md` |
| Rijin 1.0 の探索部とビルド用ツール | かぶとぅーき氏（Kabutooki）、Claude Code | GNU GPL v3 | [notices/Rijin-1.0](notices/Rijin-1.0/) |
| やねうら王 | やねうらお氏 | GNU GPL v3 | [LICENSE](LICENSE)、https://github.com/yaneurao/YaneuraOu |
| Stockfish に由来するコード | The Stockfish developers（Tord Romstad、Marco Costalba、Joona Kiiski、Gary Linscott ほか） | GNU GPL v3 | `source/numa.h`、`source/book/apery_book.h` などの冒頭の表示 |
| Apery に由来するコード | Hiraoka Takuya | GNU GPL v3 | `source/book/apery_book.h`、同 `.cpp` の冒頭の表示 |
| `source/engine/dlshogi-engine/misc/fastmath.h` | The LCZero Authors | GNU GPL v3 と、ファイル冒頭の追加許諾 | ファイル冒頭の表示 |
| `source/misc.h` の乱数生成 | Sebastiano Vigna | パブリックドメイン | ファイル内の表示 |
| `source/misc.cpp` の MurmurHash64A に基づくハッシュ | Austin Appleby | パブリックドメイン | ファイル内の表示 |
| `source/incbin` | Dale Weiler | Unlicense | `source/incbin/UNLICENCE` |

表の `ORIGIN.md` と `source` は、ソースコードの ZIP（`CORALIA_R1_1.0-beta2_Source.zip`）の `Developer` の中にあります。Rijin 1.0 の README は、やねうら王が用いているプロジェクトとして Stockfish、Apery、SilentMajority を挙げています。

## 評価関数

**Rijin 1.0 の評価関数 (CC BY 4.0)**

- 対象　`eval/nn.bin`。Rijin 1.0 の配布物から改変せずに使用しています。
- ライセンス　[クリエイティブ・コモンズ 表示 4.0 国際](https://creativecommons.org/licenses/by/4.0/deed.ja)（[法的コード](https://creativecommons.org/licenses/by/4.0/legalcode.ja)）
- 原文　[eval/LICENSE.txt](eval/LICENSE.txt)
- 配布元　https://drive.google.com/drive/folders/1JeGB5AjvKJ1jh0qwUgj-e975ig3TLKqs

学習に用いられたデータは次のとおりです。提供元の条件にも従ってください。

- `Knowledge_distilled_dataset_by_ponkotsuWCSC36`（Hugging Face、penguinkumimanu 氏）。局面は nodchip 氏の公開データ（tanuki-.nnue-pytorch-2024-07-30.1、shogi_hao_depth9、shogi_suisho5_depth9）、評価値は ponkotsu_WCSC36（jj1guj 氏）による。
- `Knowledge_distilled_dataset_by_DLSuisho15b_unique`（Hugging Face、washiun 氏）。評価値は DL 水匠（たややん氏）による。

評価値の提供元は Rijin 1.0 の README の表記に合わせました。原文の `eval/LICENSE.txt` では ponkotsu_WCSC35 と書かれています。学習器の BulletOu（やねうら王プロジェクト、MIT License）は、この配布物には含みません。

## Rijin 1.0 から引き継いだ文書

いずれも配布元のファイルと同じ内容です。原版の README にある実行ファイル、既定値、棋力の測定値は Rijin 1.0 のものです。

| 収録場所 | 原版での場所 |
|---|---|
| [notices/Rijin-1.0/README.md](notices/Rijin-1.0/README.md) | `README.md` |
| [notices/Rijin-1.0/LICENSE](notices/Rijin-1.0/LICENSE) | `LICENSE` |
| [notices/Rijin-1.0/engine_name.txt](notices/Rijin-1.0/engine_name.txt) | `engine_name.txt` |
| [notices/Rijin-1.0/eval/LICENSE.txt](notices/Rijin-1.0/eval/LICENSE.txt) | `eval/LICENSE.txt` |
| [notices/Rijin-1.0/source/BUILD.md](notices/Rijin-1.0/source/BUILD.md) | `source/BUILD.md` |
| ソースコードの ZIP の `Developer/Rijin-1.0-source.zip` | `source/source`（236ファイルを再圧縮） |

## Windows 版の実行ファイルに含まれるライブラリ

LLVM-MinGW 20261215（UCRT、x86-64）で静的リンクします。ツールチェーン本体は同梱していません。原文は [notices/toolchain](notices/toolchain/) にあります。

| 対象 | ライセンス | 原文 |
|---|---|---|
| LLVM（compiler-rt など） | Apache License 2.0 with LLVM Exceptions ほか | [LLVM-MinGW-LICENSE.txt](notices/toolchain/LLVM-MinGW-LICENSE.txt) |
| libc++ | 同上 | [libcxx-LICENSE.txt](notices/toolchain/libcxx-LICENSE.txt) |
| libc++abi | 同上 | [libcxxabi-LICENSE.txt](notices/toolchain/libcxxabi-LICENSE.txt) |
| libunwind | 同上 | [libunwind-LICENSE.txt](notices/toolchain/libunwind-LICENSE.txt) |
| MinGW-w64 ランタイム | Zope Public License 2.1 ほか | [mingw-COPYING.txt](notices/toolchain/mingw-COPYING.txt)、[COPYING.MinGW-w64-runtime.txt](notices/toolchain/COPYING.MinGW-w64-runtime.txt) |
| winpthreads | MIT License、BSD 系ライセンス | [COPYING.winpthreads.txt](notices/toolchain/COPYING.winpthreads.txt) |

Intel SDE と cshogi は、ビルド時の試験で使う場合に別途取得するもので、この配布物には含みません。
