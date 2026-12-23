# 未実装のメニューとモード（2026-12-24）

コードで確かめた一覧。画面の番号は元のゲームのもの。

## A. 今行ける画面から直接入れて、セーブを書き換えずに作れるもの

すべて実装済み（最後は HOME → KAIDO THEATER、`scenes/kaido_theater.md`）。

## B. 大きいもの（A のあと。順番はユーザーが決める）

- 本物のレース（HOME → GO PASS、0x0B）: 相手の車の走り、勝敗、レース中のメニューの残り、他の車の音
- KAIDO THEATER の RIVAL BATTLE（0x24、レース）
- モード選択の RECORD CHALLENGE、RECORD TOUR、REPLAY THEATER、VS BATTLE
- 社外のホイールとマフラー、ハンドル型コントローラー、HOME の曲 3、オープニングを飛ばす音、トンネルの残響

## C. ユーザーの判断待ち（セーブの内容が変わるもの）

- TUNE UP の PARTS LIBRARY（0x17。中の EQUIPMENT、SCRAP PARTS、TAKE OFF PARTS がどれも持ち物を変える）、SETTING、ROM SETTING、NUMBER PLATE、GARAGE の DOLL、SPONSOR INFO の契約の解除、RIVAL INFO のプロフィールでの決定（車をもらう）
- HOME の MYSTERIOUS SHOP（買い物）、GO DAY TIME、OPTION、END GAME（セーブの確認を含む）、モード選択の GAME OPTION
- NEW GAME と ADVANCE NEW GAME（名前の登録からセーブの作成まで）
- GARAGE の CONNECTION NET（元のサービスの状態を含めて未調査）

決めてほしいこと: 変更をアプリの中だけに持つか（搭乗車の変更と同じ）、元のセーブに書くか、別のファイルに書くか。
