# CORALIA N3 Edition 1.0β2 の由来と変更点

変更日　2027年1月1日  
CORALIA　Natsumi Okishima, ChatGPT and Claude

この版は NAGISA_V3.1 の改変版です。1.0β2 では、柿木方式による無駄合の判定を、連続王手の詰みを確認した局面に限りました。変更履歴は [CHANGELOG.md](../CHANGELOG.md)、同梱物のライセンスは [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) をご覧ください。

## 使用した版

- [NAGISA_V3.1](https://github.com/keinoda/YaneuraOu/tree/640f46561455436641b2eafb6fb75dfbeaf21f3f)（nagisa 氏）。タグは nagisa-v3.1。原版の source ディレクトリーを [NAGISA_V3.1-source.zip](NAGISA_V3.1-source.zip) に収録しました。原版の LICENSE は [notices/NAGISA_V3.1](../notices/NAGISA_V3.1/) にあり、配布ルートの LICENSE と同じ内容です。原版の [ビルド資料](../notices/NAGISA_V3.1/nagisa-v3-build.md) と [リリース説明](../notices/NAGISA_V3.1/release.md) は参考資料です。
- 移植した検討機能は、公開前の開発版で Rijin 1.0 を基にしていた CORALIA 1.0α2 に由来します。Windows 用の起動役、ビルド手順、試験、PGO 用の局面も同版に由来します。旧版のビルド資材の由来には Rijin 1.0（Kabutooki and Claude Code）とやねうら王が含まれます。参照したビルド用一式の SHA-256 は f8e61406f67e759330a8b6dc59675964006419fb84b430133edea8491a7565e3 です。Rijin の実行ファイル、評価関数、原版アーカイブは収録していません。
- 設定のまとめ方は開発版 0.4.x の CORALIA_AddOn に合わせました。通常探索と評価関数は NAGISA を基にしています。AddOn オンでの指定時間とノード数の管理を α4 で変更しました。評価データ３点は [公式リリース](https://github.com/keinoda/YaneuraOu/releases/tag/nagisa-v3.1) と同一です。許諾の資料は [eval/LICENSE.txt](../eval/LICENSE.txt) を参照してください。
- やねうら王、Stockfish、Apery、SilentMajority などの権利表示は原版に従います。使用するツールチェーンに関するライセンスは [notices/toolchain](../notices/toolchain/) に収録しています。Intel SDE、LLVM-MinGW などのビルドツール本体は同梱していません。

## 変更した処理

原版 source の209ファイルのうち193ファイルをそのまま使用し、16ファイルを変更しました。island 以下に13ファイルを追加しました。ビルドで生成する LS9 ヘッダーは含めません。

| ファイル（Developer/source 内） | 変更内容 |
|---|---|
| engine/yaneuraou-engine/yaneuraou-search.cpp、同 .h | 単一オプション登録、局面ごとの有効化、専用探索の開始と終了、候補比較に必要な情報取得、停止時の読み筋と着手、入玉宣言・終局の出力。補助スレッドによる選択と候補補充も扱います。 |
| thread.h、island/quota.h | 通常探索と専用探索の共有ノード枠を管理します。 |
| search.h、thread.cpp | 初手・読み筋・確定した反復の情報と、追加探索のノード数・停止処理を接続。 |
| mate/mate.h、mate/mate_dfpn.hpp、mate/mate_move_picker.h | 詰みの証明木の取得、応手の列挙、探索の制御。証明した分岐から合法手を復元して再確認します。 |
| usi.cpp、usioption.cpp | 通常探索と go mate の応答を分け、空白を含む AddOn の入力にも対応します。 |
| types.h | NAGISA の内部値の閾値に従う mate 判定を追加。優等・劣等局面を区別。 |
| main.cpp、misc.cpp、misc.h | パッケージの基準フォルダーと名前の解決。 |
| numa.h | std::inserter に必要な `<iterator>` の読み込みを追加。LLVM-MinGW 20261215（Clang 23、libc++）でコンパイルするために必要です。処理は変えていません。 |
| Makefile | CPU４種類のビルド、Windows 用の引数・生成物と LS9 ヘッダーの扱い。 |
| island/settings.h、session.h | 既定値、並行探索、候補の確定・補充、再検証、停止と着手を管理。 |
| island/lines.h、guide.h、refine.h | 証明と読み筋の検査、局面・手番・履歴・設定が一致するときの引き継ぎ、より短い詰みと応手の比較。 |
| island/blocks.h、economy.h | 柿木方式を参考にした無駄合の判定、駒の収支と持ち駒、千日手の判定。参考文献は柿木義一『コンピュータ将棋』4.4.2、94–96頁。 |
| island/policy.h、continuation.h、resistance.h、defense.h | 必至での抵抗の効果、観測した寄せの初手数、途中の候補、全合法手を検証した上での投了。 |
| island/gomate.h | 専用の go mate の探索と checkmate 応答。 |

NAGISA の手を生成してから、確定した候補と証明を比較します。受けの途中で短い詰みが証明できたときは、短縮した手数を同じ順位規則に戻して再計算します。移植中の試験で、☗９六玉に対する短い詰みが判明しても順位に古い手数が残る例を確認し、表示と着手の両方に反映しました。特定の局面や手をエンジンに登録する処理はありません。

並行探索の設定は [settings.h](source/island/settings.h) にあります。個別の設定を USI から取り除いたため、旧版で使用した診断用のログだけは環境変数 CORALIA_TRACE=1 で試験用プロセスに出力します。履歴・無駄合の照合では NAGISA の128ビットのキーを使用します。Rijin 用の NNUE 設定と最適化プロファイルは流用しません。

## 差分の再現

[NAGISA-to-CORALIA.patch](NAGISA-to-CORALIA.patch) は NAGISA_V3.1-source.zip の内容に対する差分です。空のフォルダーに原版を展開し、Makefile のある場所で `git apply --whitespace=nowarn ../NAGISA-to-CORALIA.patch` を実行すると、同梱の source と同じ内容になります。パッチを１つ上のフォルダーに置き、展開時には改行コードを変換しないでください。通常のビルドではパッチを適用する必要はありません。

Windows の起動役、ビルドおよび試験のスクリプトは source の外にあります。これらは同梱の Developer 以下を使用してください。
