# 未実装のメニューとモード（2026-12-24）

コードで確かめた一覧。番号の小さいものから実装する。画面の番号は元のゲームのもの。

## A. 今行ける画面から直接入れて、セーブを書き換えずに作れるもの（この順に実装する）

| 順 | 項目 | 画面 | 内容 |
|---|---|---|---|
| 1 | GARAGE → STATE PLAYER | 0x29 | プレイヤーの成績（15 行） |
| 2 | GARAGE → PRIZE INFO | 0x1B | メダルの一覧と説明 |
| 3 | GARAGE → COURSE INFO | 0x04 | LONG / SHORT のコース情報 |
| 4 | GARAGE → RIVAL INFO | 0x24 | ライバルの一覧、並べ替え、詳しいページ |
| 5 | GARAGE → SPONSOR INFO | 0x28 | スポンサーの一覧（見るところまで。契約の解除は C） |
| 6 | PLAYER'S CAR の STATE CAR のページと R1 の一覧 | 0x19 | 車の詳しい情報 |
| 7 | TUNE UP → PARTS LIBRARY | 0x17 | パーツの一覧 |
| 8 | HOME → KAIDO THEATER | 0x0E | 見たイベントの再生（中身は未調査） |

## B. 大きいもの（A のあと。順番はユーザーが決める）

- 本物のレース（HOME → GO PASS、0x0B）: 相手の車の走り、勝敗、レース中のメニューの残り、他の車の音
- モード選択の RECORD CHALLENGE、RECORD TOUR、REPLAY THEATER、VS BATTLE
- 社外のホイールとマフラー、ハンドル型コントローラー、HOME の曲 3、オープニングを飛ばす音、トンネルの残響

## C. ユーザーの判断待ち（セーブの内容が変わるもの）

- TUNE UP の SETTING、ROM SETTING、NUMBER PLATE、GARAGE の DOLL、SPONSOR INFO の契約の解除
- HOME の MYSTERIOUS SHOP（買い物）、GO DAY TIME、OPTION、END GAME（セーブの確認を含む）、モード選択の GAME OPTION
- NEW GAME と ADVANCE NEW GAME（名前の登録からセーブの作成まで）
- GARAGE の CONNECTION NET（元のサービスの状態を含めて未調査）

決めてほしいこと: 変更をアプリの中だけに持つか（搭乗車の変更と同じ）、元のセーブに書くか、別のファイルに書くか。
