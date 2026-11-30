# kaido3-recomp

[English](README.md)

PS2 の静的リコンパイラ [PS2Recomp](https://github.com/ran-j/PS2Recomp) をもとにした、非公開の作業用フォークです。KAIDO3（`SLPM_660.22`）を Windows でネイティブに動かすことを目的に、ランタイム、IOP、GS の機能を追加しています。

本家の README は [PS2Recomp/README.md](PS2Recomp/README.md) に残しています。リコンパイラの一般的な使い方（`ps2xAnalyzer`、`ps2xRecomp`、TOML 設定）はそちらを見てください。

> ゲームのデータは含みません。ゲームは各自が正規に入手したものを使ってください。生成されたゲームコード（`ps2xRuntime/src/runner/sub_*.cpp`、`register_functions.cpp`）もコミットしていません。

## このフォークで追加したもの

- **IOP・オーディオ**：ネイティブの SPU2、libsd と cdvdstm のモジュール、IOP から EE への `sceSifCallRpc` を実装しました。KAIDO3 のサウンドドライバーがこれを使い、メニューの BGM をストリーミング再生してループさせます。
- **MPEG の HLE**：ストリームの終わりを正しく処理します。オープニングムービーが最後まで流れ、タイトル、PRESS START、ムービーの順に繰り返します。
- **EE スケジューラー**：SBUS 割り込みが無効になっている間は、RPC の終了コールバックを後回しにします。
- **GS**：CPU 描画を修正しました。試験的な **OpenGL 4.3 のハードウェア描画**も追加しています。結果は CPU 描画と画素単位で一致することを確認済みです。
- **ツール**：FPS 表示、入力スクリプト、フレームと音声のダンプ、ホスト側のサンプリングプロファイラーを用意しています。

## フォルダー構成

```text
/              このゲームプロジェクト：README、.recomp.json、.gitignore、.github/
/PS2Recomp/    PS2Recomp 本体：ps2xAnalyzer、ps2xRecomp、ps2xRuntime、ps2xIOP、ps2xStudio、ps2xTest など
/config/       kaido3.toml（このゲームのリコンパイラ設定）
/scripts/      build_release.ps1、build_debug.ps1、run.ps1 などの補助スクリプト
/tools/        Python の解析ツール、tools/ghidra/（Ghidra スクリプト）
/game/         （追跡しない）ゲームのファイルを置く（game/README.md を参照）
/build/        （追跡しない）ビルドの出力
```

## ビルド（Windows）

必要なもの：Visual Studio 2022（MSVC）、CMake、Python 3。

```powershell
powershell -NoProfile -File scripts/build_release.ps1
```

実行ファイルは `build/ps2xRuntime/Release/ps2EntryRunner.exe` にできます。その前に、`ps2xRecomp` でゲームコードを生成しておいてください（手順は本家の README にあります）。

## 実行

```powershell
build\ps2xRuntime\Release\ps2EntryRunner.exe <パス>\SLPM_660.22
```

または `powershell -NoProfile -File scripts/run.ps1` で `game\SLPM_660.22` を実行できます。

## 環境変数

| 変数 | 意味 |
|---|---|
| `PS2X_GS_BACKEND` | `cpu`（既定）または `gl`（試験的な OpenGL 4.3 描画） |
| `PS2X_GS_GL_SHADOW=1` | gl のときだけ有効。CPU の影の描画で、GPU の結果を VRAM と毎回照合する（遅い・デバッグ用） |
| `PS2X_SHOW_FPS=0` | FPS 表示を消す（F3 キーでも切り替えられる） |
| `PS2X_INPUT_SCRIPT` | パッド入力のスクリプト。`秒:ボタン:押す時間ms[:repeat:回数],...` |
| `PS2X_INPUT_SCRIPT_VSYNC=1` | スクリプトの秒数を、実時間ではなくゲーム内時間（vsync/60）として扱う |
| `PS2X_FRAME_DUMP_DIR`、`_EVERY`、`_LIMIT` | 表示したフレームを保存する |
| `PS2X_AUDIO_DUMP` | 音声出力を保存する（48 kHz、ステレオ、s16le） |
| `PS2X_PROFILE_SECONDS`、`PS2X_PROFILE_DELAY` | ホスト側のサンプリングプロファイラー |

## 現状

- CPU 描画では、起動、オープニングムービー、タイトル、メニュー、CONQUEST からガレージまでが動きます。メニューの BGM も再生され、ループします。
- GL 描画は CPU 描画と同じ結果を出しますが、まだ CPU 描画より遅いです（ムービー中で約24 vsync/s、CPU 描画は約60）。残っている主なコストは、転送や CLUT 読み込みのための読み戻しです。
- ガレージ画面は 3D 描画の負荷が高く、CPU 描画では約40 vsync/s に下がります。

## ライセンスとクレジット

このフォークは [ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) とその貢献者の成果にもとづいています。ライセンスは本家と同じです（[LICENSE](LICENSE)、GNU GPL）。
