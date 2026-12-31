# CORALIA R1 Edition 1.0β2 の由来と変更点

変更日　2027年1月1日  
CORALIA　Natsumi Okishima, ChatGPT and Claude

この版は Rijin 1.0 の改変版です。1.0β2 では、柿木方式による無駄合の判定を、連続王手の詰みを確認した局面に限りました。変更履歴は [CHANGELOG.md](../CHANGELOG.md)、同梱物のライセンスは [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) をご覧ください。

## 使用した原版

R1 Edition の元となるエンジンは、かぶとぅーき氏（Kabutooki）の [Rijin 1.0](https://drive.google.com/drive/folders/1JeGB5AjvKJ1jh0qwUgj-e975ig3TLKqs) です。原版の作者欄は「Kabutooki&Claude code」です。Rijin は、やねうらお氏のやねうら王を改造したもので、Stockfish、Apery、SilentMajority に由来するコードを含みます。各プロジェクトの権利表示は原版の各ファイルにあります。

R1 Edition のソースは、開発版の R Edition 1.0α5 で訂正版 `Rijin-1.0-20261227T140632Z-1-001.zip` の `Rijin-1.0/source/source/` に変更を加えたものです。N3 Edition と共通の検討機能を取り入れています。通常探索と評価関数は Rijin 1.0 のものです。

| 資料 | 内容 |
|---|---|
| [notices/Rijin-1.0](../notices/Rijin-1.0/) | 訂正版に含まれる README.md、LICENSE、engine_name.txt、eval/LICENSE.txt、source/BUILD.md の原文。原版の性能、既定値、配布構成は README.md にあります。 |
| [BUILD_Rijin.md](BUILD_Rijin.md) | 原版のビルド手順（notices/Rijin-1.0/source/BUILD.md と同じ内容）。ビルド用スクリプトがコンパイルオプションを読み込みます。R1 Edition のビルドは [BUILD.md](BUILD.md) を参照してください。 |
| [Rijin-1.0-source.zip](Rijin-1.0-source.zip) | 原版のソース236ファイルを再圧縮したもの。展開先の直下に Makefile があります。 |
| [Rijin-1.0.sha256](Rijin-1.0.sha256) | 変更前の上記236ファイルの SHA-256 一覧。展開先を基準に照合します。 |
| [Rijin-to-CORALIA.patch](Rijin-to-CORALIA.patch) | 原版のソースから [source](source/) への変更。起動役、ビルド用スクリプト、試験は差分の対象外です。 |

### 訂正版で変わった箇所

CORALIA 1.0α に保存されていた Rijin 1.0 の原版と照合しました。ソース236ファイルの内容がすべて一致し、Visual Studio の `YaneuraOu.vcxproj.filters` だけが今回の配布物では `YaneuraOu.vcxproj.filters.txt` という名前になっています。原版のビルド手順、GNU GPL v3 の本文、`eval/nn.bin`、`eval/LICENSE.txt` もバイト単位で一致しました。

訂正版の README では、学習データの謝辞のうち、評価値の提供元が `ponkotsu_WCSC35` から `ponkotsu_WCSC36` に訂正されています。添付の `eval/LICENSE.txt` には旧表記の `ponkotsu_WCSC35` が残っています。この配布物では両方の原文をそのまま収録し、下記のクレジットは訂正版の README に合わせています。

## CORALIA が加えた変更

原版のソース236ファイルのうち220ファイルをそのまま使用し、16ファイルを変更しました。`island` 以下に13ファイルを追加しました。変更したファイルは `Makefile`、`book/book.cpp`、`engine.cpp`、`engine/yaneuraou-engine/yaneuraou-search.cpp`、同 `.h`、`eval/nnue/evaluate_nnue.cpp`、`mate/mate.h`、`mate/mate_dfpn.hpp`、`mate/mate_move_picker.h`、`misc.cpp`、`movepick.cpp`、`search.h`、`thread.cpp`、`thread.h`、`usi.cpp`、`usioption.cpp` です。

| 対象 | 機能 |
|---|---|
| 通常探索と専用探索の連携 | `CORALIA_AddOn` で独自機能を一括して切り替えます。通常探索の既定スレッド数を４に設定しています。オンでは通常探索と並行して連続王手の詰みを調べ、専用探索が確認した場合に `score mate` を使います。 |
| 詰みの候補と読み筋 | 攻めは短い詰み、受けは無駄合を除いて長く粘れる手を優先し、同手数の場合には駒の収支や持ち駒の使い方を比較します。攻めの詰み候補で MultiPV の枠が埋まらないときは、通常探索の候補を補います。 |
| 必至の受け | 王手とその応手だけで延びた手数を補正し、相手に残る寄せの初手や実質の手数などを比較します。受けとして効果を持つ王手は残します。 |
| 検討の継続 | 履歴や設定の一致を確認して詰みの証明を引き継ぎます。深さだけを指定したときは、通常探索が先に終わっても専用探索に受けを比較する時間を与えます。無制限検討では、初回に判定しきれなかった合駒を引き続き調べます。 |
| USI とファイル配置 | 追加機能オンでの専用の `go mate` 応答、通常対局の入玉宣言、詰み上がりの通知に対応します。起動役が CPU と OS に合わせて実行ファイルを選び、起動役と同じ階層の設定と評価データを使います。 |
| ビルド | 原版の評価関数向け設定を使い、`BULLETOU_RELEASE` を維持します。検討用の千日手判定を保つため、PGO の計測・最適化には `normal` を使います。 |

エンジンのソースは [source](source/)、CPU ごとの実行ファイルを選ぶ Windows 用の起動役は [launcher](launcher/)、ビルドと試験の手順は [BUILD.md](BUILD.md) と [tests/README.md](tests/README.md) に収録しています。

### ソースを確認する際の手がかり

CORALIA の検討機能は [source/island](source/island/) にまとめています。無駄合の判定は `blocks.h`、計算時間・ノードの配分は `quota.h`、詰み手順の比較は `refine.h` と `economy.h`、通常探索の候補と必至の受けの扱いは `policy.h`、`resistance.h`、`defense.h` を参照してください。

Rijin 1.0 の評価関数は、駒の利きの組に対応する入力を使います。AVX-512+VNNI 版も、この入力の並び順を正しく読むために AVX2 版と同じ処理を使い、積和演算に AVX-512 VNNI の256ビット命令を使います。[Makefile](source/Makefile) の `TARGET_CPU=AVX512VNNI` に指定があります。PGO 用の実行記録は AVX2 版と共用します。

## ライセンスと表示

- エンジンと対応するソースは [GNU GPL v3](../LICENSE) で提供します。再配布の際は改変を明示し、ライセンス、権利表示、対応するソースとビルドに必要なスクリプトを併せて提供してください。
- **Rijin 1.0 の評価関数 (CC BY 4.0)**　`eval/nn.bin` は改変していません。[評価関数の原文](../eval/LICENSE.txt) と [クリエイティブ・コモンズ 表示 4.0 国際](https://creativecommons.org/licenses/by/4.0/deed.ja) を参照してください。原版の記載に従い、以下に学習データの提供元を示します。提供元の利用条件にも従ってください。
  - `Knowledge_distilled_dataset_by_ponkotsuWCSC36`（Hugging Face、penguinkumimanu 氏）。局面は nodchip 氏の公開データ（tanuki-.nnue-pytorch-2024-07-30.1、shogi_hao_depth9、shogi_suisho5_depth9）、評価値は ponkotsu_WCSC36（jj1guj 氏）。
  - `Knowledge_distilled_dataset_by_DLSuisho15b_unique`（Hugging Face、washiun 氏）。評価値は DL 水匠（たややん氏）。
  - 学習器は BulletOu（やねうら王プロジェクト、MIT License）。原版での学習に用いたもので、この配布物には含まれません。
- `tools/build/pgo.py` と `tools/build/pgo-train-ply32-60.txt` は Rijin 1.0 の `source/tools/build` に由来します。`pgo.py` には CORALIA の変更を加えています。
- Windows のビルドで使用するツールチェーンとライブラリの権利表示は [notices/toolchain](../notices/toolchain/) にあります。LLVM-MinGW や Intel SDE の本体は同梱していません。

## 照合用の SHA-256

| ファイル | SHA-256 |
|---|---|
| 訂正版の ZIP | `3638120a5eac86da9c4ec971471f34d43fceaa635e52d2ccf0dec6bf0c76012b` |
| Rijin-1.0-source.zip | `b96755b85233cff4ae445afc441349dcf408c143520242c8f7f1b32b44d2b893` |
| notices/Rijin-1.0/README.md | `854ed281a7b00ce752a7c5988fe0bac1b413c449ac8c271a63c6636b92f2f8ed` |
| eval/nn.bin | `1b998cf0c5bb7f30eaf86e775f68740d6a972eb88ac88025923675e3688a973d` |
