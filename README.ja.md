# kaido3-recomp

[English](README.md)

KAIDO-峠の伝説-（`SLPM_660.22`）を、エミュレーターより軽く Windows でネイティブに動かすためのプロジェクトです。北米では Tokyo Xtreme Racer: Drift 2 として出たゲームの日本版です。

リポジトリは 2 つの部分からできています。

- **ネイティブ版**（`native/`）: SDL3 と NVRHI（Direct3D 12 または Vulkan）の上で、ゲームを C++ で作り直したものです。実行中に PS2 のコードは使いません（EE、IOP、VU、GS のエミュレーションはありません）。画面ごとに、ゲーム自身のディスクのデータと処理を読み解いて書き直します。これがこのプロジェクトの目標です。
- **オラクル**（`PS2Recomp/`）: 静的リコンパイラ [PS2Recomp](https://github.com/ran-j/PS2Recomp) のフォークに、GS の再現（CPU と OpenGL の描画）を加えたものです。元のゲームのコードを動かし、ネイティブ版の画面と見比べるための正解のフレームと追跡ログを作ります。

> ゲームのデータは含まれていません。正規に入手したゲームが必要です。ディスクから抜き出したデータ、生成したゲームのコード（`PS2Recomp/ps2xRuntime/src/runner/sub_*.cpp`）、正解のフレームはコミットしません。ネイティブ版は、すべてを実行時にディスクとメモリーカードから読みます。

![ネイティブ版で TEST COURSE を走っているところ](docs/screenshot-native-test-course.png)

*TEST COURSE（TUNE UP → TEST RUN）を走っているところ。ネイティブ版が描いた画面です。*

| タイトル画面 | GARAGE |
|---|---|
| ![ネイティブ版が描いたタイトル画面](docs/screenshot-native-title.png) | ![ネイティブ版が描いた GARAGE](docs/screenshot-native-garage.png) |

*どれもネイティブ版が描いた画面です（実行中に PS2 のコードは使いません）。*

## 現状（ネイティブ版）

| 画面 | 状態 |
|---|---|
| LOAD SYSTEM DATA、著作権表示、オープニングムービー、タイトル、デモのループ | 完成、オラクルと照合済み |
| ゲームモード選択画面、CONQUEST の小メニュー | 完成 |
| HOME（画面 0x0D）: セーブから組み立て、カーソル、GARAGE で決定 | 完成 |
| GARAGE（画面 0x0A）: 3D の車（車体、セーブにもとづくホイール、後ろのナンバープレート）、床への映り込み、影、2D メニュー。前向きと後ろ向き | 完成、35dB 以上（車の範囲は約 37dB） |
| TUNE UP（0x2C）→ TEST RUN（0x2A）: コースの選択、向き・天候、シフトアシストの確認、フェード | 完成、35dB 以上 |
| TEST COURSE（レース 0x34）: コースと車、START YOUR ENGINE・カウントダウン・GO、HUD（速度、ギア、回転計、TIRE と BRAKE のゲージ） | スタートの画面は 35dB 以上。走行できる |
| TEST COURSE の走行: エンジン、ギア（MT）、アクセル・ブレーキ・ABS、ステアリング、タイヤの力、サスペンション、路面、壁との衝突、タイヤスモーク、スキッドマーク、土ぼこり、ブレーキの赤熱 | 作業中: ゲームのコードから書き起こし、オラクルの追跡ログと照合。一部の定数はまだ合わせ込み |
| それ以外（ほかのコース、ライバルとのレース、ショップなど） | 未着手 |

- HOME までは、開発機で 60fps、CPU は 1 コアの数 % で動きます（3D の場面は未計測）。Direct3D 12 と Vulkan の出力は一致します。
- セーブは `<game フォルダー>/mc0` に書かれます（以前のセーブは先に `<game フォルダー>/mc0_backup/<時刻>/` へ複製されます）。`--memcard` で指定したフォルダーは、`--memcard-write` を付けたときだけ書き込まれます。
- BGM と効果音はまだありません（音が出るのはオープニングムービーだけで、サウンドドライバーは移植していません）。

画面ごとの合格基準は、オラクルのフレームに対して PSNR 35dB 以上です（インターレースは比べる側で扱い、文字の部分は目視で確かめます）。詳しくは [native/docs/DESIGN.md](native/docs/DESIGN.md)、形式は [native/docs/FORMATS.md](native/docs/FORMATS.md)、画面ごとの仕様は [native/docs/scenes/](native/docs/scenes/) にあります。

## 構成

```text
/native/       ネイティブ版: src/（formats, render, scenes, ui, input, platform）、shaders/（HLSL）、tools/（Python の参照実装と比較の道具）、docs/
/PS2Recomp/    オラクル: PS2Recomp のエンジン（ps2xAnalyzer, ps2xRecomp, ps2xRuntime, ps2xIOP など）
/config/       kaido3.toml（オラクル用のリコンパイラの設定）
/scripts/      build_native.ps1、build_release.ps1、run.ps1 などの補助
/tools/        Python の解析用の道具と Ghidra のスクリプト
/game/         （追跡しない）ゲームのファイル。game/README.md を参照
/build/        （追跡しない）ビルドの出力、正解のフレーム、追跡ログ
```

## ネイティブ版

### ビルド（Windows）

必要なもの: Visual Studio（MSVC と付属の CMake）、Python 3。SDL3 は、インストールされていなければ CMake が取得します。オープニングムービーには FFmpeg の LGPL 版の共有ビルドを使います（`native/tools/fetch_ffmpeg.ps1`）。シェーダーは DXC でコンパイルします（`native/tools/fetch_dxc.ps1`、`native/tools/compile_shaders.ps1`。生成したヘッダーはコミット済み）。

```powershell
powershell -NoProfile -File scripts/build_native.ps1
```

出力: `build/native/Release/kaido_native.exe`

### 実行

```powershell
build\native\Release\kaido_native.exe --game game --memcard <メモリーカードのデータのフォルダー>
```

| オプション | 意味 |
|---|---|
| `--game <フォルダーまたは ISO>` | ゲームのファイル。抜き出したフォルダーか ISO イメージ（省略するとゲームのフォルダーを探す） |
| `--memcard DIR` | メモリーカードのフォルダー（`--memcard-write` がないときは読むだけ） |
| `--memcard-write` | `--memcard` で指定したフォルダーへのセーブを許可する（`--memcard` なしのときは `<game フォルダー>/mc0` に書き、以前のセーブは先に `<game フォルダー>/mc0_backup/<時刻>/` へ複製される） |
| `--driver direct3d12\|vulkan` | GPU の API。既定は `direct3d12` |
| `--show-fps` | FPS の表示（F3 で切り替え） |
| `--fullscreen` | フルスクリーンで始める（F11 か Alt+Enter で切り替え） |
| `--render-scale auto\|1..5` | 描画の解像度（640x448 の倍数。5 = 3200x2240 で 4K の画面用）。既定は `auto`（ウィンドウの大きさに合わせる）、1 = 元の解像度で、`--fixed-step` と `--input-script` の実行の既定。F10 で順に切り替え |
| `--aa none\|fxaa\|msaa\|taa\|ssaa` | 3D のアンチエイリアス。既定は `none`。`msaa` は 4 サンプル、`ssaa` は縦横 2 倍の解像度で描く。F9 で順に切り替え |
| `--fixed-step --frames N --capture-dir DIR [--capture-from F]` | 比較用にフレームを書き出す、決まった進み方の実行 |
| `--input-script SCRIPT` | 入力の台本 `秒:ボタン:押す時間ms,...`（オラクルの `PS2X_INPUT_SCRIPT` と同じ時刻の単位） |
| `--log-scene` | 場面の切り替えと入力の時刻をログに出す |
| `--dev-garage3d` | 開発用: GARAGE の決まった状態から始める |
| `--dev-race` | 開発用: TEST COURSE から始める |

オラクルとの比較: `python -I native/tools/compare_native.py --help`

## オラクル

### ビルドと実行

```powershell
powershell -NoProfile -File scripts/build_release.ps1
build\ps2xRuntime\Release\ps2EntryRunner.exe <パス>\SLPM_660.22
```

先に `ps2xRecomp` でゲームのコードを生成してください。手順は、元の README を残した [PS2Recomp/README.md](PS2Recomp/README.md) にあります。`run.bat` と `scripts/run.ps1` は、`game\SLPM_660.22` を OpenGL の描画で動かします。

このフォークで PS2Recomp に加えたもの:

- IOP 側のネイティブの SPU2 / libsd / cdvdstm（メニューの BGM がストリーム再生されループする）
- MPEG のストリーム終端の扱い
- OpenGL 4.3 の GS の描画。CPU の描画と画素単位で照合済みで、3D の場面のパースペクティブ付きテクスチャや、Z 付きのアルファテストの描画も扱う
- GARAGE の 3D の車を正しく出す修正（`sceVu0ecossin` のスタブ、VU1 の `JR`/`JALR`）
- VU1 のマイクロコードを C++ に変換する仕組み（ゲーム内でインタプリタとビット単位で一致）
- ゲームを調べるための、環境変数で有効にする追跡（GS、VU1、関数呼び出し、メモリーの監視）

3D の場面は遅く、VU1 のマイクロコードを変換したもの（`PS2X_VU1_TRANSLATED=1`）を使っても GARAGE は約 16〜18 ゲーム fps、走行中は約 18fps で、EE のスレッドが律速です。

### 環境変数（抜粋）

| 変数 | 意味 |
|---|---|
| `PS2X_GS_BACKEND` | `gl`（OpenGL の描画）または `cpu`（ソフトウェアの描画。未設定のときの既定） |
| `PS2X_INPUT_SCRIPT`、`PS2X_INPUT_SCRIPT_VSYNC=1` | 入力の台本。VSYNC=1 のとき時刻はエミュレーション上の秒（vsync/60） |
| `PS2X_EXIT_AFTER_VSYNC` | 指定した vsync で終了 |
| `PS2X_FRAME_DUMP_DIR`、`_FROM`、`_EVERY`、`_LIMIT` | 表示したフレームの書き出し |
| `PS2X_TRACE_GS`（`_FROM`、`_TO`、`_DUMPTEX`、`_HOSTDUMP`） | vsync の区間を指定した GS の描画・レジスタ・転送の追跡 |
| `PS2X_TRACE_VU`（`_FROM`、`_TO`、`_RUNMEM` など） | VIF1 / VU1 の追跡（UNPACK、実行、XGKICK のパケット） |
| `PS2X_FPS_LOG=1`、`PS2X_GS_GL_STATS=1` | FPS と OpenGL の描画の統計 |
| `PS2X_GS_THREAD=0` | GS の処理を EE のスレッドで行う |

## ライセンスとクレジット

オラクルは [ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) とその貢献者の成果にもとづき、同じライセンスで配布しています。[LICENSE](LICENSE)（GNU GPL）を参照してください。ネイティブ版の設計は [GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)（MIT）のやり方にならっています。native/docs/DESIGN.md を参照してください。
