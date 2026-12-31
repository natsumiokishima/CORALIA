# CORALIA N3 Edition 1.0β2 追加確認

このフォルダーには、1.0β2 で加えた試験を収録しています。Python 3.10 以上と cshogi 1.3.7 を使います。ビルド後、展開先の最上位で実行してください。新しい出力先を指定してください。Linux では実行ファイルのパスを読み替えてください。

```powershell
python -B Developer/tests/beta2/test_inherited.py N3 engine/CORALIA_AVX2.exe --out logs/inheritance
python -B Developer/tests/beta2/terminal_tree.py --out logs/tree.json
python -B Developer/tests/beta2/verify_no_precheck.py N3 engine/CORALIA_AVX2.exe --out logs/gate
python -B Developer/tests/beta2/verify_bulk.py N3 engine/CORALIA_AVX2.exe --out logs/bulk --seconds 53
python -B Developer/tests/beta2/matrix51.py Developer/tests engine/CORALIA_AVX2.exe logs/matrix
```

各試験の入力局面はテスト内の SFEN、または平手初期局面からの全手順で指定しています。1.0β との照合には [基準値](baselines.json) に記載した記録から抽出した N3_fixtures.jsonl を使います。通常の回帰試験は [こちら](../README.md) を参照してください。
