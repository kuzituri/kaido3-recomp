# 未実装のメニューとモード（2026-12-27）

コードで確かめた一覧。画面の番号は元のゲームのもの。

## A. 今行ける画面から直接入れて、セーブを書き換えずに作れるもの

すべて実装済み（最後は HOME → KAIDO THEATER、`scenes/kaido_theater.md`）。

## B. 大きいもの（A のあと。順番はユーザーが決める）

- 本物のレース（HOME → GO PASS、0x0B）: パーキング → SP BATTLE → 結果 → パーキングは一周できる（`scenes/parking.md`、`scenes/battle_hud.md`、`scenes/rival_drive.md`）。SP / CA / TA / FL / LF の対戦、PRACTICE、TIRE EXCHANGE、勝敗でパーツや車が動くところも実装済み（`scenes/go_pass.md`、`scenes/practice.md`）。CA / TA の相手のゴーストも実装済み（ディスクの記録）。勝ったあとの獲得の画面（パーツ、車、賞品、仲間）も実装済み（`scenes/go_pass.md` 6.5）。コースの初訪問、ボス戦の前、ボスに勝ったあとのムービーも実装済み（6.6）。残りは CATEGORY RACE の一部（下の行）。リプレイの再生と保存も実装済み（`scenes/replay.md`）
- KAIDO THEATER の RIVAL BATTLE（0x24）は実装済み（rival_battle.md）。勝ったレース、SP と FL、夜と雨、サーキットは元の画面と比べていない
- モード選択の RECORD CHALLENGE（TIME ATTACK と RECORD POINT EXCHANGE は実装済み。CA ATTACK、GYMKHANA ATTACK、RANKING、CUSTOM FACTORY はまだ。`scenes/record_challenge.md`）。RECORD TOUR（`scenes/record_tour.md`、リプレイはまだ）、VS BATTLE（`scenes/vs_battle.md`、REPLAY と 2 枚目のメモリーカードはまだ）、REPLAY THEATER は実装済み（`scenes/replay.md`）
- ハンドル型コントローラー（社外のホイールとマフラーは実装済み: 1b75114、29d10a2）

## C. 持ち物や設定が変わるもの（元のゲームと同じく、変更はメモリー上に持つ）

ゲームがメモリーカードに書くのは次の場面だけ（2026-12-24 にコードで確認、下の「セーブの書き込み」）。ほかのメニューはメモリー上の
セーブデータ（sys）を変えるだけなので、保存先を決めなくても作れる。アプリを閉じると変更は消える。作る順:

1. HOME の GO DAY TIME: 画面（TODAY'S RESULT、昼の HOME、GO NIGHT TIME）は実装済み。日付が進むときのデータの変化も実装済み（`docs/scenes/day_advance.md`）。昼の HOME のニュースの画面（種類 6 と 7）も実装済み
2. OPTION と GAME OPTION: 画面は実装済み（`docs/scenes/option.md`）。設定はレースにも反映済み（`docs/scenes/race_options.md`）。LOAD と SAVE も実装済み（`docs/scenes/save_system_data.md`。ハンドルの調整は対象外）
3. TUNE UP の SETTING と ROM SETTING は実装済み（`docs/scenes/setting.md`、`docs/scenes/rom_setting.md`）
4. TUNE UP の PARTS LIBRARY（0x17、EQUIPMENT、SCRAP PARTS、TAKE OFF PARTS）: 実装済み（`docs/scenes/parts_library.md`）
5. NUMBER PLATE、GARAGE の DOLL: 実装済み
6. SPONSOR INFO の契約の解除、RIVAL INFO のプロフィールでの決定（車をもらう）: 実装済み
7. HOME の MYSTERIOUS SHOP（買い物）: 実装済み
8. HOME の END GAME: 実装済み（セーブの質問の YES も）
9. NEW GAME と ADVANCE NEW GAME: 名前の入力から最初の昼の HOME まで実装済み（`docs/scenes/new_game.md`）
10. 昼の SHOP: メニューと 3 つの CAR DEALER は実装済み（`docs/scenes/dealers.md`。DEMONSTRATION MODEL、STATE CAR、R1 の一覧を含む）。PARTS SHOP も実装済み（`docs/scenes/parts_shop.md`）。DRESS UP SHOP も実装済み（`docs/scenes/dress_up_shop.md`、`body_color.md`、`sticker_tune.md`）。TIE-UP SPONSOR は 11
11. 昼の HOME のニュースと TIE-UP SPONSOR（スポンサーテストのレースを含む）: 実装済み（`docs/scenes/tieup_sponsor.md`。勝ったあとの画面の流れは元のゲームと見比べていない）

GARAGE の CONNECTION NET は元のサービスの状態を含めて未調査。

### セーブの書き込み
libmc の書き込みの関数を呼ぶのは FUN_0014D3C0 だけで、そこへ届くのは FUN_0033F380（引数の先頭のバイト: 0 = 起動時の読み込み、
1 = 読み込み、2 = 書き込み）から。書き込みで開くのは次の 2 つ。
- 画面 0x01（FUN_00369180）。書き込みになるのは依頼が 1 のとき: OPTION（0x16）の SAVE、HOME（0x0C / 0x0D）の END GAME でセーブの質問に YES、
  画面 0x1B と 0x1E（モード選択の別のモード）の終了でセーブの質問に YES。
- レースのあとのリプレイの保存（FUN_001D8770）。セーブとは別のファイル（RCQ、RTA、RCA、REC、T、C）に書く。
画面 0x01 は実装済み（2026-12-26。`<ゲームのフォルダー>/mc0` に書き、直前のセーブを `mc0_backup/<日時>/` に残す）。リプレイの保存も実装済み（RCQ だけ。`scenes/replay.md`）。NEW GAME にはセーブを書く道がない。

- CATEGORY RACE（`scenes/category_race.md` 10 章）: NORMAL と ADVANCE（CA / TA / TAC）、GYMKHANA（`scenes/gymkhana.md` 7 章）、スポンサーボーナスは移植済み。MASTER（FL / LF）も移植済み（元のゲームとの見比べはまだ）。GYMKHANA の COURSE DATA と C-Lv が上がったときの画面も移植済み。レースのあとのリプレイの保存は元のゲームにもない。残り: PADDOCK（元のゲームでも選べるようにならない）。
