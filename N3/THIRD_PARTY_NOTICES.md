# CORALIA N3 Edition 1.0β2 の同梱物とライセンス

CORALIA は、公開されているエンジンと評価データを利用して作られています。作者の皆様に感謝します。全体は [GNU GPL v3](LICENSE) で提供し、別のライセンスが適用されるものは以下に示します。

## エンジン

| 対象 | 作者 | ライセンス | 表示の場所 |
|---|---|---|---|
| CORALIA が加えた部分 | Natsumi Okishima, ChatGPT and Claude | GNU GPL v3 | [LICENSE](LICENSE)、`ORIGIN.md` |
| NAGISA_V3.1 の探索部 | nagisa 氏 | GNU GPL v3 | [notices/NAGISA_V3.1](notices/NAGISA_V3.1/)、https://github.com/keinoda/YaneuraOu/tree/nagisa-v3.1 |
| `tools/build/pgo.py`、`tools/build/pgo-train-ply32-60.txt` | Rijin 1.0（かぶとぅーき氏、Claude Code）。`pgo.py` には CORALIA の変更を加えています | GNU GPL v3 | https://drive.google.com/drive/folders/1JeGB5AjvKJ1jh0qwUgj-e975ig3TLKqs |
| やねうら王 | やねうらお氏 | GNU GPL v3 | [LICENSE](LICENSE)、https://github.com/yaneurao/YaneuraOu |
| Stockfish に由来するコード | The Stockfish developers（Tord Romstad、Marco Costalba、Joona Kiiski、Gary Linscott ほか） | GNU GPL v3 | `source/numa.h`、`source/book/apery_book.h` などの冒頭の表示 |
| Apery に由来するコード | Hiraoka Takuya | GNU GPL v3 | `source/book/apery_book.h`、同 `.cpp` の冒頭の表示 |
| `source/engine/dlshogi-engine/misc/fastmath.h` | The LCZero Authors | GNU GPL v3 と、ファイル冒頭の追加許諾 | ファイル冒頭の表示 |
| `source/misc.cpp` の MurmurHash64A に基づくハッシュ | Austin Appleby | パブリックドメイン | ファイル内の表示 |
| `source/incbin` | Dale Weiler | Unlicense | `source/incbin/UNLICENSE.txt` |

表の `ORIGIN.md`、`source`、`tools` は、ソースコードの ZIP（`CORALIA_N3_1.0-beta2_Source.zip`）の `Developer` の中にあります。

## 評価データ

- 対象　`eval/nn.bin`、`eval/progress.bin`、`eval/eval_options.txt`。NAGISA_V3.1 の配布物から改変せずに使用しています。ソースコードの ZIP の `Developer/source/progress.bin` は、原版のソースに含まれるファイルです。
- 作者　nagisa 氏
- ライセンス　GNU GPL v3。権利者が KifuLens の [THIRD_PARTY_NOTICES.md](notices/KifuLens/THIRD_PARTY_NOTICES.md) で、NAGISA v3 の評価関数と進行度係数に適用しています。NAGISA_V3.1 の評価関数は v3 と同じです。
- ハッシュと参照先　[eval/LICENSE.txt](eval/LICENSE.txt)

## NAGISA_V3.1 から引き継いだ文書

控えの２点を除き、原文のままです。リリース説明にある実行ファイルと棋力の測定値は NAGISA_V3.1 のものです。

| 収録場所 | 内容 |
|---|---|
| [notices/NAGISA_V3.1/release.md](notices/NAGISA_V3.1/release.md) | リリースの説明 |
| [notices/NAGISA_V3.1/LICENSE](notices/NAGISA_V3.1/LICENSE) | GNU GPL v3 の全文 |
| [notices/NAGISA_V3.1/Contact.txt](notices/NAGISA_V3.1/Contact.txt) | NAGISA_V3 のサポート連絡先（CORALIA の連絡先ではありません） |
| [notices/NAGISA_V3.1/YaneuraOu_README.md](notices/NAGISA_V3.1/YaneuraOu_README.md) | ソースのリポジトリの README |
| [notices/NAGISA_V3.1/nagisa-v3-build.md](notices/NAGISA_V3.1/nagisa-v3-build.md) | ビルドと配布の資料 |
| [notices/NAGISA_V3.1/Download_URLs.txt](notices/NAGISA_V3.1/Download_URLs.txt)、[Original_Archives_SHA256.txt](notices/NAGISA_V3.1/Original_Archives_SHA256.txt) | 取得元の URL と SHA-256（CORALIA で作成した控え） |
| [notices/KifuLens](notices/KifuLens/) | 評価データの許諾を示す KifuLens の文書 |
| ソースコードの ZIP の `Developer/NAGISA_V3.1-source.zip` | 原版の `source`（209ファイル） |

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
