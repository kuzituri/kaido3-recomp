# kaido3-recomp

[English](README.md)

KAIDO-峠の伝説-（`SLPM_660.22`）を、エミュレーターより軽く Windows でネイティブに動かすためのプロジェクトです。北米では Tokyo Xtreme Racer: Drift 2 として出たゲームの日本版です。

リポジトリは 2 つの部分からできています。

- **ネイティブ版**（`native/`）: SDL3 と NVRHI（Direct3D 12 または Vulkan）の上で、ゲームを C++ で作り直したものです。実行中に PS2 のコードは使いません（EE、IOP、VU、GS のエミュレーションはありません）。画面ごとに、ゲーム自身のディスクのデータと処理を読み解いて書き直します。これがこのプロジェクトの目標です。
- **オラクル**（`PS2Recomp/`）: 静的リコンパイラ [PS2Recomp](https://github.com/ran-j/PS2Recomp) のフォークに、GS の再現（CPU と OpenGL の描画）を加えたものです。元のゲームのコードを動かし、中の処理を調べるための追跡ログを作ります。画面の正解には、今は PCSX2 の画面を使います。

> ゲームのデータは含まれていません。正規に入手したゲームが必要です。ディスクから抜き出したデータ、生成したゲームのコード（`PS2Recomp/ps2xRuntime/src/runner/sub_*.cpp`）、正解のフレームはコミットしません。ネイティブ版は、すべてを実行時にディスクとメモリーカードから読みます。

![ネイティブ版のレース中の画面。夜の峠で、桜と観客の横を走っているところ](docs/screenshot-native-race.jpg)

*ライバルとの SP BATTLE。ネイティブ版で、4K の画面（4:3 の 2880x2160）用に SSAA を付けて描いたものです。*

| 車内視点とミラー | 前を走るライバル |
|---|---|
| ![車内視点のレース画面。上にミラーが出ている](docs/screenshot-native-race-seat.jpg) | ![紅葉の峠でライバルの車を追っているところ](docs/screenshot-native-race-autumn.jpg) |

*どれもネイティブ版が 4K + SSAA で描いた画面です（実行中に PS2 のコードは使いません）。*

## 現状（ネイティブ版）

2026-12-28 の時点で、CONQUEST は、起動から HOME、昼の買い物、夜の峠でのライバルとのレース、結果、保存までを通して遊べます。

| 部分 | 状態 |
|---|---|
| 起動、オープニングムービー、タイトル、デモのループ、ゲームモード選択、NEW GAME | 実装済み |
| HOME（昼と夜）、GO DAY TIME と日付の進行、KAIDO THEATER、MYSTERIOUS SHOP、END GAME | 実装済み。残り: 昼の HOME のニュースの一部、KAIDO THEATER の RIVAL BATTLE |
| GARAGE: 3D の車、所持車の選択、TUNE UP（SETTING、ROM SETTING、PARTS LIBRARY、TEST RUN）、NUMBER PLATE、DOLL、ライバル・スポンサー・コースの情報 | 実装済み。残り: CONNECTION NET、社外のホイールとマフラー |
| 昼の SHOP: CAR DEALER（3 種類）、PARTS SHOP、DRESS UP SHOP | 実装済み。残り: CAR DEALER の DEMONSTRATION MODEL、STATE CAR、R1 の一覧、昼の TIE-UP SPONSOR |
| 夜のレース（GO PASS）: パーキング、SP / CA / TA / FL / LF の対戦、PRACTICE、ゴースト、結果、パーツや車の獲得、ムービー | 実装済み。残り: リプレイ |
| CATEGORY RACE: NORMAL、ADVANCE、GYMKHANA、MASTER | 実装済み。MASTER は元のゲームとの見比べがまだ。残り: GYMKHANA の COURSE DATA、C-Lv が上がったときの画面 |
| 車の走り: エンジン、ギア、タイヤ、サスペンション、衝突、天候 | 実装済み。FF / FR / MR / 4WD の 6 台で、500 フレームの数値が PCSX2 と一致 |
| 音: BGM、効果音、エンジン音 | 実装済み。残り: ほかの車の音 |
| 保存と読み込み | 実装済み。PCSX2 でそのまま読める形で書く。残り: リプレイの保存 |
| 描画: 4K までの解像度、フルスクリーン、アンチエイリアス（FXAA / MSAA / TAA / SSAA） | 実装済み |
| RECORD CHALLENGE、RECORD TOUR、REPLAY THEATER、VS BATTLE、ハンドル型コントローラー | 未着手 |

わかっている問題:

- 解像度を上げると、レースの結果などの画面でテクスチャの位置がずれることがあります。
- パーキングで、車のいない場所に画面を合わせられません。倒した相手の車が残ることがあります。

開発機では、レース中も 3840x2160 の全画面で 60fps で動きます（Direct3D 12 ではどのアンチエイリアスでも。Vulkan では SSAA 以外で確認済み）。

セーブは `<game フォルダー>/mc0` に書かれます（以前のセーブは先に `<game フォルダー>/mc0_backup/<時刻>/` へ複製されます）。`--memcard` で指定したフォルダーは、`--memcard-write` を付けたときだけ書き込まれます。

画面の合格基準は、元の解像度で PCSX2 の画面に対して PSNR 35dB 以上です（文字も含めた画面全体。インターレースは比べる側で扱います）。残っている作業の一覧は [native/docs/unported.md](native/docs/unported.md)、設計は [native/docs/DESIGN.md](native/docs/DESIGN.md)、形式は [native/docs/FORMATS.md](native/docs/FORMATS.md)、画面ごとの仕様は [native/docs/scenes/](native/docs/scenes/) にあります。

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

PCSX2 の画面との比べ方: [native/docs/pcsx2_compare.md](native/docs/pcsx2_compare.md)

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
