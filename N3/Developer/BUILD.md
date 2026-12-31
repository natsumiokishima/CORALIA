# CORALIA N3 Edition 1.0β2 のビルド

リポジトリを取得するか、Release にあるソースコードの ZIP を展開します。以下のコマンドは `Developer` と `eval` が並ぶ階層で実行してください。ここではビルドと試験の手順を説明します。実際に完了した試験は同梱の記録で確認してください。

## 評価関数 nn.bin を用意する

`eval/nn.bin`（78,442,142 バイト）は、容量が大きいため、Git のリポジトリとソースコードの ZIP には入れていません。[NAGISA_V3.1 のリリース](https://github.com/keinoda/YaneuraOu/releases/tag/nagisa-v3.1) の ZIP にある `eval/nn.bin` を、このフォルダーの `eval` にコピーしてください。CORALIA の Windows 用 ZIP に入っている `eval/nn.bin` も同じファイルです。ビルド時に `--nn` で場所を指定することもできます。スクリプトは SHA-256 を照合してから使います。

## Windows x64 で４種類をまとめて作る

Windows 10／11 x64、64 ビット版 Python 3.10 以降、空き容量 4 GB 以上が必要です。プロファイル収集には AVX2、BMI、BMI2、POPCNT と OS の AVX 対応が必要です。Core i7-10850H で使える構成です。初回はツールの取得にインターネット接続を使います。

既存の CORALIA をこのフォルダーから起動している場合は、先に終了します。PowerShell で次の１行を実行します。

```powershell
python Developer\build_pgo.py
```

スクリプトは作業用のコピーでビルドと試験を行います。失敗した場合は表示された工程と `build-logs` の記録を確認してください。指定した試験の完了と ZIP の検査後に、次のファイルを更新します。

| 出力 | 用途 |
|---|---|
| `CORALIA.exe` | GUI に登録する起動用プログラム |
| `engine\CORALIA_*.exe` | SSE42、AVX2、AVXVNNI、AVX512VNNI の４種類 |
| `Developer\verification\build.json` | コンパイラ、構成、評価データのハッシュ、実行した試験の記録 |
| `Developer\TEST_BETA.md` | ビルドと試験の結果を「Windows でのビルド」の欄に記録 |
| `dist\CORALIA_N3_1.0-beta2_Windows.zip` | ユーザー向けの ZIP |
| `dist\CORALIA_N3_1.0-beta2_Source.zip` | ソースコードの ZIP |

`.\CORALIA.exe --print-engine` で選択される実行ファイル名を表示できます。起動役は CPU の機能と OS のレジスタ保存状態を調べます。両方の VNNI に対応する場合は AVX-VNNI を選びます。実行時の最小構成は SSE4.2 を使える Windows x64 です。

### ビルドのオプション

| 指定 | 動作 |
|---|---|
| `--dry-run` | ソース、配布一覧、学習用の局面、評価データを確認。コンパイル、ツールの取得、実行試験は省略 |
| `--jobs 数` | 並列コンパイル数と追加計測の同時実行数の上限。省略時は論理コア数の半分と空きメモリから決定 |
| `--nn ファイル` | NAGISA_V3.1 の `nn.bin` を照合して `eval` にコピー。`--dry-run` との併用では照合のみ |
| `--llvm フォルダー` | 展開済み LLVM-MinGW のルートまたは `bin` を使用 |
| `--sde ファイル` | 展開済み Intel SDE の `sde.exe` を使用 |
| `--no-sde` | 開発用。VNNI ２版の固定深さ比較と SDE の CPU 選択試験を省略。４版ともユーザー向けの ZIP に入り、省略した試験は検証記録で区別 |

自動取得するのは [LLVM-MinGW 20261215 UCRT x86-64](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) と [Intel SDE 10.17.0](https://www.intel.com/content/www/us/en/download/684897/intel-software-development-emulator.html) です。アーカイブのハッシュを検査して `%LOCALAPPDATA%\CORALIA\tools` に展開します。配布元の同名アーカイブを `Developer\tools\offline` に置いておくこともできます。読み筋の再生には cshogi を使います。未導入なら作業用フォルダーに cshogi 1.3.4 と NumPy を pip で導入します。

## NAGISA の構成と評価データ

検討用のため、計測版と最適化版のどちらも Makefile の `normal` を使います。NAGISA 公式の `nagisa-v3` ターゲットは `tournament` を経由し、千日手判定が変わります。アーキテクチャと追加設定は公式の指定を維持します。

```text
YANEURAOU_EDITION=YANEURAOU_ENGINE_SFNN_halfkahm2_1024_15_64_ls9
EXTRA_CPPFLAGS=-DHASH_KEY_BITS=128 -DTT_CLUSTER_SIZE=4 -DUSE_LAZY_EVALUATE
```

`nnue_arch_gen.py` で LS9 ヘッダーを生成し、`tanuki_progress.cpp` を含めてビルドします。`eval` 内の３ファイルは [NAGISA_V3.1 のリリース](https://github.com/keinoda/YaneuraOu/releases/tag/nagisa-v3.1) と同一です。改行の変更も検査対象です。

| ファイル | SHA-256 |
|---|---|
| `eval/nn.bin` | `e6b0b6ac99e95922ceba11633cc8e329968b152d7a79910156405f8a7ea9cdb9` |
| `eval/progress.bin` | `e7ed0eef88868335f9a46c58a121dccb5ad82a5eb1c8ee12de90365ab351e37d` |
| `eval/eval_options.txt` | `ed066697b8c3dd44c459968408524852552e0b5047fd59545c361870306fb184` |

`FV_SCALE` の既定値は 28 です。起動時には `eval/eval_options.txt` が `LS_BUCKET_MODE progress8kpabs` と `LS_PROGRESS_COEFF eval/progress.bin` を設定します。進行度係数の読み込みに失敗しても `readyok` が返る場合があります。PGO の開始前に設定の反映、評価ファイルと進行度ファイルの読み込み表示を確認し、警告や代替方式への切り替えがあれば中止します。

## Windows 版の LTO と拡張 PGO

計測版と最適化版は、コンパイルとリンクの両方で `-flto` を指定し、複数のソースファイルにまたがる処理をまとめて最適化します。計測版には `-fprofile-update=atomic` も指定して、複数のスレッドから同時に計測用カウンターを更新しても、実行回数の加算が抜け落ちないようにします。コンパイラはこの実行記録を使って配布用のエンジンを最適化します。評価関数の重みは変わりません。

### １プロファイルあたりの計測内容

定跡を使わず、`USI_Hash=64`、`CORALIA_AddOn=true` で計測します。中盤の 60 局面に、終盤と詰みの 60 局面を加えて使います。

| 対象 | 局面数 | 探索の指定 |
|---|---:|---|
| 中盤 | 60 | `Threads=1`、各 30 万ノード |
| 終盤 | 36 | `Threads=1`、各 30 万ノード |
| 詰み | 24 | `Threads=1`、各 30 万ノード |
| 複数候補の検討 | 36 | `Threads=2`、`MultiPV=3`、`go infinite` の５秒後に `stop` |

複数候補の検討では、詰みの 24 局面すべてと終盤の先頭 12 局面をもう一度読みます。１プロファイルで異なる 120 局面を計 156 回探索します。５秒は計測時にスクリプトが `stop` を送るまでの時間です。通常の無制限検討には影響しません。

### CPU 版ごとのプロファイル

N3 Edition では、ビルドごとに 2 種類のプロファイルをこの版のソースから作ります。追加計測は終盤、詰み、検討２組の最大４プロセスで並行します。検討は１組18局面ずつで、２組を同時に動かすと１プロファイルあたり待ち時間は約90秒です。N3 で２回分の約３分に、中盤の計測、コンパイル、試験などの時間が加わります。終盤や詰みの計測が長引く場合もあります。メモリに余裕がない場合は `--jobs 1` で順番に実行できます。学習の局面数、ノード数、１回の検討時間は同じです。

| CPU 版 | 計測に使う版 | 評価計算 |
|---|---|---|
| SSE4.2 | SSE4.2 | POPCNT 命令を要求しない設定 |
| AVX2 | AVX2 | AVX2 の 256 ビット演算 |
| AVX-VNNI | AVX2 | AVX-VNNI の 256 ビット積和命令 |
| AVX-512＋VNNI | AVX2 | AVX-512VL と AVX-512 VNNI の 256 ビット積和命令 |

２種類の VNNI 版は AVX2 版と同じ幅の評価処理を使います。Clang の `-Werror=profile-instr-out-of-date` で古いプロファイルや処理の流れの不一致を検出した場合は、ビルドを中止します。計測から除外された処理や命令の違いは、次の実行試験でも確認します。

## Windows 版の配布試験

1. LTO と PGO の両方を外した 1.0β2 の AVX2 版で基準を作り、NAGISA 原版の記録と USI 項目の名前、型、既定値を照合します。追加項目は `CORALIA_AddOn` １つで、既定値はオンです。
2. `CORALIA_AddOn` をオフにして、１スレッド、深さ８の 12 局面を比較します。最善手、評価値、ノード数、読み筋が基準と一致することを４版で確かめます。VNNI ２版は Intel SDE で確認します。SDE の実行時間は実機の速度比較には使えません。
3. AVX2 版で回帰試験とパスの試験を実行します。起動役は SDE の７種類の CPU 設定で選択結果を確認します。実機では日本語と空白を含むパス、標準入出力、通常終了、起動役を強制終了したときの子プロセスの終了を確認します。
4. `Developer/package.lst` の配布対象だけを、ユーザー向けとソースコードの２つの ZIP に分けて収め、読み戻し、パスと全ファイルの SHA-256 を照合します。配布用の `book/standard_book.db` には毎回、空の定跡のヘッダーだけを書き出します。利用者の定跡は読み込まず、上書きもしません。GUI での表示確認は別途行います。

### N3 Edition 1.0β2 の回帰試験

`Developer` 内からは `python .\build_pgo.py` でも実行できます。工程８では、AVX2 版で [test_only_blocks.py](tests/test_only_blocks.py) を実行します。全合法手が無駄合と分かったときの投了表示を、時間指定と無制限検討の両方で確認します。深さ指定時の受けの順位を調べる `test_depth_settle.py`、確定した無駄合が候補や着手へ戻らないことを調べる `test_confirmed_blocks.py` など、従来の試験も実行します。[試験の説明](tests/README.md) と [1.0β2 の検証記録](TEST_BETA.md) も参照してください。

## Linux の開発用ビルド

Python 3.10 以降、Bash、GNU make、C++17 対応の g++ が必要です。次の例は PGO なしの AVX2 版を作り、原版の Linux AVX2 記録と照合してから回帰試験を行います。

```bash
bash Developer/build.sh linux AVX2
python3 Developer/tests/run_all.py engine/CORALIA_AVX2 --logs build-logs/Linux
python3 Developer/tests/test_paths.py engine/CORALIA_AVX2
```

境界条件の再検証には `run_all.py` の末尾に `--alpha2` を追加します。５局面で候補数を変えた 20 条件と、無制限検討を停止する５条件を追加します。cshogi があれば読み筋の合法性も検査します。

CPU の指定は `SSE42`、`AVX2`、`AVXVNNI`、`AVX512VNNI` から選べます。実行するマシンの命令対応を確認してください。並列コンパイル数は環境変数 `JOBS`、コンパイラは `CXX` で指定できます。Linux では選択した実行ファイルを直接使います。

## リポジトリと Release の対応

GitHub には次のように載せます。ビルドを１回実行すると、`dist` に２つの ZIP ができます。

| 載せる場所 | 載せる物 | 中身 |
|---|---|---|
| Git のリポジトリ | このフォルダー | ソースコード、文書、ライセンス。`.gitignore` により、ビルドで作られる物と `eval/nn.bin` は登録されません |
| Release | `CORALIA_N3_1.0-beta2_Windows.zip` | ユーザー向け。CORALIA.exe、`engine`、`eval`、`book`、README、CHANGELOG、ライセンス類 |
| Release | `CORALIA_N3_1.0-beta2_Source.zip` | ソースコード。リポジトリと同じ構成に、そのビルドの記録を加えたもの |

２つの ZIP は、同じ Release に並べて載せます。README.md、CHANGELOG.md、THIRD_PARTY_NOTICES.md はリポジトリと両方の ZIP で共通です。

## Linux からのクロスビルド

[build_cross.sh](build_cross.sh) で Windows x64 向けにフル LTO、PGO なしでビルドできます。Windows 向けの配布用ビルドと実行試験には上記の build_pgo.py を使います。
