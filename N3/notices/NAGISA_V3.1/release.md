# NAGISA_V3 v3.1

NAGISA_V3は、やねうら王をベースとしたNNUE将棋エンジンです。

v3.1では、探索パラメータをSPSAによって再調整しました。評価関数やNNUE構成はv3から変更していません。

このGitHub配布版には、BOOTHで配布している無料版と同一のエンジン・評価関数を収録しています。内容は変更せず、利用環境ごとにアーカイブを分けています。

## ダウンロード

| ファイル | 対象環境 |
|---|---|
| `NAGISA_V3-Windows-AVX2.zip` | AVX2対応のWindows PC。通常はこちらを使用してください。 |
| `NAGISA_V3-Windows-SSE42.zip` | AVX2に対応していないSSE4.2対応のWindows PC |
| `NAGISA_V3-macOS-AppleSilicon.zip` | Apple Silicon（M1以降）のMac |

各アーカイブには、対応する実行ファイルと同一の`eval/nn.bin`、`eval/progress.bin`、`eval/eval_options.txt`が入っています。定跡は同梱していません。

アーカイブを展開し、将棋GUIから`NAGISA_V3`フォルダ内の実行ファイルをエンジンとして登録してください。

## v3.1の変更内容

- 探索パラメータをSPSAによって再調整
- 評価関数とNNUE構成はv3から変更なし

## エンジン情報

- エンジン名: `NAGISA_V3`
- 作者名: `nagisa`
- バージョン: `9.60`
- NNUE構成: `HalfKA_hm2 1024x16x64 / LayerStack 9`
- FV_SCALE: `28`
- 既定のbucket mode: `progress8kpabs`
- ソースブランチ: `nagisa_v3`
- ソースコミット: `640f46561455436641b2eafb6fb75dfbeaf21f3f`
- NNUE Edition: `YANEURAOU_ENGINE_SFNN_halfkahm2_1024_15_64_ls9`

## 棋力比較

対局は40秒＋1手0.4秒加算、1スレッド、Hash 256MB、Ponderなしで実施しました。指定局面集から開始し、エンジンの定跡機能は使用していません。

勝率は引き分けを除いて算出しています。Elo差はNGSv3.1基準で、±は95%信頼区間です。

| 対戦相手 | 対局数 | 勝–敗–引分 | 勝率 | Elo差（95%信頼区間） |
|---|---:|---:|---:|---:|
| AobaNNUE | 1,058 | 617–342–99 | 64.3% | +92.43 ± 20.72 |
| 奏乗（TSEC7版） | 1,054 | 439–454–161 | 49.2% | −4.94 ± 18.33 |
| 水匠11β | 1,030 | 609–355–66 | 63.2% | +87.48 ± 20.99 |
| 水匠11 | 1,054 | 474–458–122 | 50.9% | +5.27 ± 19.20 |
| 水匠11（v9.40dev） | 1,002 | 427–470–105 | 47.6% | −14.92 ± 19.82 |

奏乗は有料で販売されているTSEC7第3位の将棋AIです。今回の比較対象の中では唯一、本家やねうら王とは異なる探索部を使用しています。水匠11は有料のFANBOXで配布されている評価関数です。

## ソースコードとサポート

このリリースに対応するソースコードは、このReleaseのタグから取得できます。エンジンのソースコードはGPL-3.0ライセンスです。

日本語での導入相談が必要な場合は、BOOTHのサポート付きプランを利用できます。サポートは導入時に詰まった場合の相談や、別Editionのビルド方法に関する相談を対象とし、動作保証やこちらからの設定作業を行うものではありません。

https://ngs436.booth.pm/items/8639574

---

## English

NAGISA_V3 is a free NNUE shogi engine based on YaneuraOu.

Version 3.1 applies newly SPSA-tuned search parameters. The evaluation network and NNUE architecture are unchanged from version 3.

- `NAGISA_V3-Windows-AVX2.zip`: Windows PCs with AVX2 support
- `NAGISA_V3-Windows-SSE42.zip`: Windows PCs with SSE4.2 support but without AVX2
- `NAGISA_V3-macOS-AppleSilicon.zip`: Apple Silicon Macs (M1 or later)

Each archive includes the corresponding engine binary and the required `eval/` directory. No opening book is included. Extract the archive and register the executable in a USI-compatible shogi GUI.

Linux binaries are not included. To build the engine for Linux, use this Release tag and the following edition:

```text
YANEURAOU_ENGINE_SFNN_halfkahm2_1024_15_64_ls9
```

The source code for the engine is licensed under GPL-3.0. Optional setup support is available in Japanese only through the BOOTH page above.
