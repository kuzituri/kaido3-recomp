# kaido3-recomp

[English](README.md)

![ネイティブ実行中のオープニングムービー（OpenGL 描画）](docs/screenshot-opening-s15.png)

*Windows 上でネイティブに再生しているオープニングムービー（OpenGL 描画）*

PS2 用の静的リコンパイラ [PS2Recomp](https://github.com/ran-j/PS2Recomp) をベースにしたフォークです。KAIDO-峠の伝説-（`SLPM_660.22`）を Windows 上でネイティブに動作させることを目的とし、そのためにランタイム・IOP・GS まわりの機能を追加しています。

PS2Recomp 本家の README は [PS2Recomp/README.md](PS2Recomp/README.md) にそのまま残しています。リコンパイラ自体の使い方（`ps2xAnalyzer`、`ps2xRecomp`、TOML による設定）については、そちらを参照してください。

> このリポジトリにはゲームのデータは含まれていません。ゲームは各自で正規に入手したものをご用意ください。また、リコンパイラが生成するゲームコード（`ps2xRuntime/src/runner/sub_*.cpp`、`register_functions.cpp`）もリポジトリには含めていません。

## 本家からの主な追加・変更点

- **IOP・サウンド**：ネイティブ実装の SPU2、libsd・cdvdstm モジュール、IOP から EE への `sceSifCallRpc` を実装しました。ゲームのサウンドドライバーはこれらを使ってメニュー BGM をストリーミング再生し、ループさせています。
- **MPEG（HLE）**：ストリーム終端の処理を修正しました。これにより、オープニングムービーが最後まで再生され、「タイトル → PRESS START → ムービー」という流れが繰り返されるようになりました。
- **EE スケジューラー**：SBUS 割り込みがマスクされている間は、RPC 完了時のコールバックを実行せず、割り込みが許可されるまで待たせるようにしました。
- **GS**：**OpenGL 4.3 によるハードウェア描画**を追加し、`run.bat` と `scripts/run.ps1` の既定にしています。ソフトウェア描画（CPU）の不具合も修正しました。OpenGL の描画結果がソフトウェア描画と画素単位で一致することは確認済みです。
- **開発用ツール**：FPS 表示、入力の自動操作（スクリプト）、フレーム画像や音声の書き出し、ホスト側のサンプリングプロファイラーを追加しました。

## フォルダー構成

```text
/              プロジェクトのルート：README、.recomp.json、.gitignore、.github/
/PS2Recomp/    PS2Recomp 本体（ps2xAnalyzer、ps2xRecomp、ps2xRuntime、ps2xIOP、ps2xStudio、ps2xTest など）
/config/       kaido3.toml（このゲーム用のリコンパイラ設定）
/scripts/      ビルド・実行用のスクリプト（build_release.ps1、build_debug.ps1、run.ps1 など）
/tools/        解析用の Python スクリプトと Ghidra スクリプト（tools/ghidra/）
/game/         ゲームのファイルの置き場所（Git 管理外。詳しくは game/README.md）
/build/        ビルドの出力先（Git 管理外）
```

## ビルド方法（Windows）

必要な環境：Visual Studio 2022（MSVC）、CMake、Python 3

```powershell
powershell -NoProfile -File scripts/build_release.ps1
```

ビルドが成功すると、`build/ps2xRuntime/Release/ps2EntryRunner.exe` が生成されます。ビルドの前に、`ps2xRecomp` でゲームコードを生成しておく必要があります（手順は本家の README を参照してください）。

## 実行方法

```powershell
build\ps2xRuntime\Release\ps2EntryRunner.exe <パス>\SLPM_660.22
```

`powershell -NoProfile -File scripts/run.ps1` を実行すると、`game\SLPM_660.22` が起動します。

Windows 10 / 11 では、`run.bat` をダブルクリックしても起動できます。既定では `game\SLPM_660.22` を gl 描画で起動します。`run.bat <SLPM_660.22 のパス> cpu` とすると、別の場所の ELF やソフトウェア描画を指定できます。ログは exe と同じフォルダーの `run.log` と `run_err.log` に出力されます。

## 環境変数

| 変数 | 内容 |
|---|---|
| `PS2X_GS_BACKEND` | 描画方式の切り替え。`gl`（OpenGL 4.3 描画。`run.bat` と `scripts/run.ps1` が設定）または `cpu`（ソフトウェア描画。変数が未設定のときに使用） |
| `PS2X_GS_GL_SHADOW=1` | `gl` のときのみ有効。ソフトウェア描画を並行して動かし、GPU の描画結果と毎回照合します（低速。デバッグ用） |
| `PS2X_GS_THREAD=0` | GS の処理を専用スレッドではなく、ゲーム（EE）のスレッドで行います（既定は専用スレッドを使用） |
| `PS2X_GS_THREAD_VSYNC_AHEAD` | ゲームのスレッドが GS スレッドより何 vsync 先行してよいか（既定 2） |
| `PS2X_GS_SYNCPATH_DRAIN=1` | `sceGsSyncPath` で、GS スレッドがキューを処理し終えるまで待つようにします（以前の動作） |
| `PS2X_FPS_LOG=1` | ゲームとホストの FPS を 1 秒ごとにログに出力します（`[FPS]`） |
| `PS2X_GS_GL_STATS=1` | `gl` のときのみ有効。GPU からの読み戻しの回数と時間を、原因別に 5 秒ごとに表示します（`[GS-GL-STATS]`） |
| `PS2X_GS_GL_MMDBG=1` | `gl` かつ `PS2X_GS_GL_SHADOW=1` のときのみ有効。照合で不一致が出たとき、そのページに触れた直近の GS 操作を書き出します |
| `PS2X_SHOW_FPS=0` | FPS 表示を無効にします（実行中は F3 キーで表示を切り替えられます） |
| `PS2X_INPUT_SCRIPT` | パッド入力を自動で行うスクリプト。書式は `秒:ボタン:押下時間ms[:repeat:回数],...` |
| `PS2X_INPUT_SCRIPT_VSYNC=1` | スクリプトの秒数を、実時間ではなくゲーム内の経過時間（vsync 数 ÷ 60）で数えます |
| `PS2X_FRAME_DUMP_DIR`、`_EVERY`、`_LIMIT` | 表示されたフレームを画像として書き出します |
| `PS2X_AUDIO_DUMP` | 音声出力をファイルに書き出します（48 kHz、ステレオ、16 ビット符号付き・リトルエンディアン） |
| `PS2X_PROFILE_SECONDS`、`PS2X_PROFILE_DELAY` | ホスト側のサンプリングプロファイラーの設定 |

## 現在の状況

- ソフトウェア描画では、起動からオープニングムービー、タイトル、ゲームモード選択画面を経て、CONQUEST モードの HOME 画面まで動作します。メニューの BGM も再生され、正しくループします。
- OpenGL 描画は、ソフトウェア描画と同じ結果を出し（ムービーと HOME で照合の不一致 0 件）、速度もソフトウェア描画を上回りました。

  | 場面 | gl（vsync/s） | cpu（vsync/s） |
  |---|---|---|
  | オープニングムービー | 約 60 | 約 53 |
  | ゲームモード選択画面 | 約 60 | 約 50 |
  | HOME | 約 60 | 約 42 |

- 重なり判定の誤検出（CLUT を使わないテクスチャでの CLUT 読み込み、深度バッファのページ形状の誤り）を直したことで、GPU からの読み戻しが毎秒約 550 回から約 150 回に減りました。
- GS の処理は専用のスレッドで行い、`sceGsSyncPath` でゲームのスレッドが GS の完了を待たないようにしました。デコードしたテクスチャは、パレットの内容をキーにしてキャッシュし、元データが変わっていなければ再利用します。
- 既知の問題：車の 3D 表示（HOME → PLAYER'S CAR）では、崩れたポリゴンが描かれ、どちらの描画方式でも数 vsync/s まで遅くなります。頂点データはゲーム（EE）側のコードの段階で既に壊れており、原因は調査中です。

## ライセンスとクレジット

このリポジトリは、[ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) とそのコントリビューターの成果をもとにしています。ライセンスは本家と同じ GNU GPL です（[LICENSE](LICENSE)）。
