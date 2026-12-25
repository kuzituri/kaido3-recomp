# 未実装のメニューとモード（2026-12-25）

コードで確かめた一覧。画面の番号は元のゲームのもの。

## A. 今行ける画面から直接入れて、セーブを書き換えずに作れるもの

すべて実装済み（最後は HOME → KAIDO THEATER、`scenes/kaido_theater.md`）。

## B. 大きいもの（A のあと。順番はユーザーが決める）

- 本物のレース（HOME → GO PASS、0x0B）: 相手の車の走り、勝敗、レース中のメニューの残り、他の車の音
- KAIDO THEATER の RIVAL BATTLE（0x24、レース）
- モード選択の RECORD CHALLENGE、RECORD TOUR、REPLAY THEATER、VS BATTLE
- 社外のホイールとマフラー、ハンドル型コントローラー

## C. 持ち物や設定が変わるもの（元のゲームと同じく、変更はメモリー上に持つ）

ゲームがメモリーカードに書くのは次の場面だけ（2026-12-24 にコードで確認、下の「セーブの書き込み」）。ほかのメニューはメモリー上の
セーブデータ（sys）を変えるだけなので、保存先を決めなくても作れる。アプリを閉じると変更は消える。作る順:

1. HOME の GO DAY TIME: 画面（TODAY'S RESULT、昼の HOME、GO NIGHT TIME）は実装済み。日付が進むときのデータの変化も実装済み（`docs/scenes/day_advance.md`）。残りは昼の HOME のニュースの画面（種類 6 と 7）
2. OPTION と GAME OPTION: 画面は実装済み（`docs/scenes/option.md`）。設定はレースにも反映済み（`docs/scenes/race_options.md`）。LOAD も実装済み（SAVE は作らない。ハンドルの調整は対象外）
3. TUNE UP の SETTING と ROM SETTING は実装済み（`docs/scenes/setting.md`、`docs/scenes/rom_setting.md`）
4. TUNE UP の PARTS LIBRARY（0x17、EQUIPMENT、SCRAP PARTS、TAKE OFF PARTS）: 実装済み（`docs/scenes/parts_library.md`）
5. NUMBER PLATE、GARAGE の DOLL: 実装済み
6. SPONSOR INFO の契約の解除、RIVAL INFO のプロフィールでの決定（車をもらう）: 実装済み
7. HOME の MYSTERIOUS SHOP（買い物）: 実装済み
8. HOME の END GAME（セーブの質問に NO と答える道だけ）: 実装済み
9. NEW GAME と ADVANCE NEW GAME: 名前の入力から最初の昼の HOME まで実装済み（`docs/scenes/new_game.md`）
10. 昼の SHOP: メニューと 3 つの CAR DEALER は実装済み（`docs/scenes/dealers.md`。DEMONSTRATION MODEL、STATE CAR、R1 の一覧は未実装）。PARTS SHOP も実装済み（`docs/scenes/parts_shop.md`。LIGHT のページで点くライトの光は未実装）。残りは DRESS UP SHOP（カッティングシートの編集が画面 8、ステッカーが画面 7、ボディーカラーが画面 6。画面 8 は仕様書だけある: `docs/scenes/dress_up_shop.md`。シートを車に描く処理と画面 6、7 は未解析）と、昼の TIE-UP SPONSOR

GARAGE の CONNECTION NET は元のサービスの状態を含めて未調査。

### セーブの書き込み
libmc の書き込みの関数を呼ぶのは FUN_0014D3C0 だけで、そこへ届くのは FUN_0033F380（引数の先頭のバイト: 0 = 起動時の読み込み、
1 = 読み込み、2 = 書き込み）から。書き込みで開くのは次の 2 つ。
- 画面 0x01（FUN_00369180）。書き込みになるのは依頼が 1 のとき: OPTION（0x16）の SAVE、HOME（0x0C / 0x0D）の END GAME でセーブの質問に YES、
  画面 0x1B と 0x1E（モード選択の別のモード）の終了でセーブの質問に YES。
- レースのあとのリプレイの保存（FUN_001D8770）。セーブとは別のファイル（RCQ、RTA、RCA、REC、T、C）に書く。
どちらも保存先が決まるまで作らない。NEW GAME にはセーブを書く道がない。
