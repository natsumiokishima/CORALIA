# CORALIA R1 Edition 1.0β2 の回帰試験

1.0β2 では、連続王手による詰みの確認条件と通常の読み筋の試験を加えました。Windows の自動ビルドでは、LTO と PGO を適用せずにビルドした 1.0β2 の AVX2 版を基準に、最適化した各 CPU 版と深さ８で結果を照合します。PGO 用の 120 局面と、固定深さで比較する 12 局面は用途が異なります。詳細は [ビルド手順](../BUILD.md) と [1.0β2 の検証記録](../TEST_BETA.md) を参照してください。

ビルド済みの配布フォルダーから、Windows PowerShell で次のコマンドを実行します。Linux では `python` を `python3`、`./CORALIA.exe` を使用する実行ファイルに置き換えます。過去のログの混入を避けるため、実行ごとに新しい記録先を指定してください。

```powershell
python -B Developer/tests/run_all.py ./CORALIA.exe --logs logs/basic
python -B Developer/tests/test_alpha2.py ./CORALIA.exe --logs logs/alpha2
python -B Developer/tests/test_alpha2.py ./CORALIA.exe --logs logs/alpha2 --infinite --widths 5
python -B Developer/tests/test_shorten.py ./CORALIA.exe --csv logs/ply139.csv
```

- 基本試験は固定深さ比較と18本の回帰試験を実行します。Python 3.8 以降の標準ライブラリで動作します。`cshogi` があれば、記録した一部の詰みの読み筋を別の合法手生成器でも再生します。`run_all.py` に `--alpha2` を加えると、上記の２、３行目と同じ25条件も実行します。139手目は別試験です。
- [test_only_blocks.py](test_only_blocks.py) は、実戦３局面の全応手が無駄合と分かったときに評価値付きの投了を１行だけ送ることを確認します。無制限では `stop` より先に候補を送り、停止後に投了を返します。詰み上がり、必至、対象手を絞った検討も区別します。単独では `python -B Developer/tests/test_only_blocks.py ./CORALIA.exe --logs logs/only_blocks` で実行します。[1.0β2 の検証記録](../TEST_BETA.md) を参照してください。
- `test_alpha6.py` は 必至の受けの順位と、成・不成の重複の除去 を検査します。一括試験では `test_035.py` の直後に実行し、上の例では `logs/basic/alpha6` に記録します。単独で調べるには `python -B Developer/tests/test_alpha6.py ./CORALIA.exe --logs logs/alpha6` を実行します。
- `test_alpha2.py` は５局面を初期配置から再現します。各５秒、通常４スレッド、ハッシュ1,024 MB、定跡・先読みなしです。MultiPV １・３・５・10の固定時間20条件と、MultiPV ５で５秒後に `stop` を送る５条件があります。期待する初手・詰み手数、除外後の無駄合の再出現、候補順位の連続性と重複、最終第１候補と `bestmove` の一致を調べます。α5 からは先行判定の `BLOCKTEST` と後続の `CORALIA blocks ply` の双方から確定した除外手を集め、最終候補と着手に残っていないことも検査します。
- `test_shorten.py` は139手目の `3c2d` からの15手詰と、13手以内の詰みを否定したログを確認します。`--stop-on-mate` を指定すると15手詰で停止し、13手の否定までは待ちません。
- 短時間の試験は CPU の負荷に影響されます。`test_short.py` は100ミリ秒の30条件です。一括試験中、時間内に証明を得られなかった場合のみ、同じ制限で１回再試行します。初回の記録は `test_short.first.txt` に残ります。エミュレーター用の `--time-scale` を指定した測定とは区別してください。
- 日本語と空白を含むパスを検査するには、ランチャーを介さず直接エンジンを指定します。例として `python -B Developer/tests/test_paths.py ./engine/CORALIA_AVX2.exe` で、起動時の作業フォルダーが異なる場合の設定ファイル、定跡、評価関数（`eval/nn.bin`）を確認できます。

## 基準エンジンとの比較

`reference_rijin10_linux.json` は、追加機能のない Rijin 1.0 のソースを Linux x86-64 AVX2 用にビルドし、同梱の評価関数で記録したものです。原版の USI 48項目のうち、`Threads`（原版では環境に依存）を４、`ResignValue`（原版は3000）を99999に読み替えて比較します。原版の記録を作る時だけこの２項目を変換します。R1 Edition では変換せず、`FV_SCALE=24` を含む48項目の名前・型・既定値を照合した上で、追加項目が `CORALIA_AddOn` １つで既定値が `true` であることを確認します。次に `false` にして、通常１スレッド、ハッシュ64 MB、定跡なし、深さ８で序盤４局面と中盤８局面を比較します。初手、評価の単位と値、ノード数、読み筋全体が照合対象です。

別のビルドで基準を作る場合、原版の Rijin 1.0 は別フォルダーに置き、同じ `eval` 一式を用意します。

```powershell
python -B Developer/tests/test_reference.py ../Rijin-1.0/Rijin_AVX2.exe --record reference.json
python -B Developer/tests/test_reference.py ./CORALIA.exe --reference reference.json
```

`--record` に移植版を指定した場合は追加機能を切った結果を記録します。この方法で確認できるのは移植版のビルド間の一致です。原版との独立比較には原版で記録した結果を使います。

## 旧版から変わった試験条件

- 旧版の個別設定は送信しません。並行詰み探索、無駄合の除外、必至の受けの比較が一括で切り替わります。オンでは通常探索と並行する詰み探索の上限が63手・200万ノード、ハッシュ64 MB、無駄合の判定には、局面と探索の指定に応じて計算量を割り当てます。全応手が合駒のときに使う初回確認の枠は、探索の指定によって変わります。[検討機能の動作](../FEATURES.md) に配分方法を記載しています。これらは内部設定です。専用の `go mate` とはハッシュの容量だけを共有します。詳細ログを使う試験は子プロセスにのみ `CORALIA_TRACE=1` を設定します。
- `test_usi034.py` はオンで `go mate` の専用応答、オフで Rijin 1.0 の通常探索の応答、再度オンで専用応答への復帰を調べます。宣言勝ちと１手詰が両立する局面は初手を各々に限定しても検査します。`test_continuity.py` は必至の表示がオンで cp、オフで原版の mate、再度オンで cp に戻ることを調べます。
- `verify.py` は13条件です。必至を受ける局面では、深さ18と22の両方で `L*7h 6h7h` が先頭となることを検査します。深さ22では `8g9f G*9e` の後の短い詰みが候補の比較に反映されることも確認します。別の局面では、王手 `1i2i` を残しながら `P*3b` を優先することを検査します。深さ16と18で候補順と評価値の関係を調べ、同点のときには王手の順位も検査します。
- `test_infinite_blocks.py` は４スレッドの `go infinite` で５条件を検査します。試験専用の短い引き分け手数を設定し、盤上の詰みが確認できた場合に限って、４七歩・４七金の除外、５七歩の保持、初手指定時の候補・着手、停止時の挙動を確認します。別途 block185 では無駄合20手を除いた２手の順位と詰み手数を照合します。引き分けの既定値は変えません。
- `test_confirmed_blocks.py` は４スレッドで無駄合の除外が確定した後の全候補と最終着手を検査します。block185 は100ミリ秒３回・500ミリ秒・１万５千ノード・20万ノード。短い指定では未判定と確定後の再表示を区別し、500ミリ秒と20万ノードでは20手すべての除外と玉の２手の順も検査します。別の局面では `go infinite` で最初の除外通知を受けたところで `stop` を送ります。各条件で第１候補と実際の着手が一致することも確認します。
- `test_depth_settle.py` は通常４スレッド、深さ18で、212手目△５七角までの履歴と同じ局面の SFEN を交互に渡します。候補数５・１・３・５・２・４で、☗６七玉を第１候補とし、順位・手数・読み筋・着手の一致を確認します。１スレッドの従来試験 `test_defense034.py` も実行します。
- `test_short.py` は１スレッド、MultiPV １・５で `go movetime 100` を各局面に指定し、詰みの確認と候補・着手の整合性を検査します。画面の経過時間は、送信から bestmove を読み取るまでの実測値です。判定は詰みの出力内容で行い、実測値が100ミリ秒以内かは別に確認します。
- `test_mate_gate.py` は８七飛成の先の８八歩、龍の王手への金合、初手の合駒、必至、無駄合と有効な合駒が混在する詰み、引き分け手数の境界を調べます。
- `test_blocks.py` は16局面でオフとオンを比較します。旧版の期待値は CASES に保存し、詰みを逃れる手がある５局面（うち旧版で除外があったのは４局面）では合駒を含む全応手が残り、柿木判定を開始しないことを確認します。オフは成・不成の両方を含む合法手、オンは無駄合の除外と同一手順の成・不成の統合を確認します。並行探索が始まる前に深さ３に達することがあるため、オンで香の成・不成を調べる３条件のみ100ミリ秒を割り当てます。
- `test_defense034.py` と `test_resign034.py` では、廃止した個別の手数・ノード数制限や順位付けだけの切り替えを検査しません。代わりに `go nodes 1` で全体の探索量を制限し、未証明の詰みや投了を返さないことを調べます。実際に逃れがある局面と、初手を逃れのない手に限定した同一局面も比較します。後者は並行探索に時間を与えるため、旧版の深さ７指定から100ミリ秒指定に変えました。
- `alpha2_games.csv`、`alpha2_widths.csv`、`alpha2_blocks.csv` は移植元の棋譜・比較資料です。各 CSV にある旧測定値は今回の移植版の成績には含めません。`test_rijin_games.py` による追加検証には `cshogi` が必要です。

## 実戦譜60局から抽出した448局面を再検査する

以下はパッケージのルートから実行します。追加で `cshogi` が必要です。事前に新規フォルダー `logs/recheck` を作成してください。最初の３コマンドが初回と条件付きの追試です。最後のコマンドは別に用意した Rijin 1.0 原版（通常ビルド）との比較例です。

```powershell
python -B Developer/tests/test_rijin_games.py ./CORALIA.exe logs/recheck/first.csv
python -B Developer/tests/test_rijin_games.py ./CORALIA.exe logs/recheck/retry.csv --retry logs/recheck/first.csv
python -B Developer/tests/audit_rijin.py logs/recheck/first.csv logs/recheck/retry.csv --length logs/recheck/length.csv --material logs/recheck/material.csv --recheck ./CORALIA.exe
python -B Developer/tests/test_rijin_games.py ./CORALIA.exe logs/recheck/normal.csv --stock ../Rijin-1.0/Rijin_AVX2.exe
```

初回は１スレッド、MultiPV １、128 MB、通常局面100 ms、それ以外は440 ms。ここで未証明、基準初手との相違、既知の無駄合、最終表示との不一致がある局面を５秒で再検査します。次に旧版の保存値と手数が異なる局面、駒の使い方の異なる局面をそれぞれ５秒で検査します。固定時間で選ばれる追試対象は CPU と負荷により変わります。

上記の検査で保存した CSV を再集計するには、次のコマンドを実行します。

```powershell
python -B Developer/tests/audit_rijin.py logs/recheck/first.csv logs/recheck/retry.csv --length logs/recheck/length.csv --material logs/recheck/material.csv
```

集計末尾の True / False は順に「基準初手のうちの１つ」「旧版記録と同じ手数」「旧版記録と同じ駒の比較項目」を満たすかどうかを示します。旧版の比較先には tests/alpha2_games.csv の１スレッド５秒の記録があればその値、空欄なら初回の値を使います。比較は候補手の評価に使った駒の収支や打ち駒の価値・枚数が対象です。着手列全体の同一性や全応手への最短詰みを保証する検査ではありません。

## R1 Edition の接続試験と短時間での測定

```powershell
python -B Developer/tests/test_r_edition.py ./engine/CORALIA_AVX2.exe
python -B Developer/tests/measure_185.py ./engine/CORALIA_AVX2.exe time185.csv --runs 10
```

- 接続試験は Windows 自動ビルドにも含めています。検討モードでの順位・読み筋と着手、候補の補充、無効な初手の限定、空白を含む設定名での切り替えを確認します。
- 185手目の測定は任意です。通常１・４スレッド、候補１・５、100・200・500ミリ秒で各10回、各回の前に `isready` と `usinewgame` を送ります。診断出力を使わず、最初の詰み表示と応答までの時間を記録します。`correct=1` は最終の最善手が２三玉から１二玉で、候補が１二玉（候補５なら続いて１三玉）に絞られ、各候補の詰み手数と読み筋の長さが一致したことを示します。実測時間が指定を超えた分は `over_ms` に別記します。

### 追加の測定

PowerShell でパッケージのルートから実行します。出力先は新しい名前を指定してください。

```powershell
python -B Developer/tests/measure_blocks.py ./engine/CORALIA_AVX2.exe logs/blocks4
python -B Developer/tests/measure_long.py ./engine/CORALIA_AVX2.exe logs/long.csv
```

- `measure_blocks.py` は診断出力を使い、４スレッド・MultiPV ５・64 MB で調べます。既知の51局面の各500ミリ秒と未完了の追試、４局面のノード指定、２局面の無制限検討と停止が対象です。CSV と元の USI 応答（JSONL）を保存します。判定の完了数を数え、既知の無駄合が着手や候補に残るケースと、判定済みの手が再び表示されたケースを区別します。
- `measure_long.py` は cshogi を使います。１スレッド・MultiPV １・128 MB で４局面を各３回確認します。7.5秒から始め、３回とも詰み表示、基準初手（指定がある場合）、無駄合を指さないこと、先頭と着手の一致がそろわない場合は10秒、15秒と延ばします。詰みの最短手数の証明を要求する試験ではありません。

- 第22局198手目だけを測定する場合は、別の出力名にして `--only198` を追加します。
