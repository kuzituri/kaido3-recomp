# VS BATTLE between two PCs

Not part of the original game. Both players run the same program with the same game data; the PCs talk directly over UDP. The race needs no
server; one public STUN server is asked for the address of the PC when a connection is made.

## Playing
Everything happens in a window over the mode select (`scenes/net_panel.h`), with the pad: **START** or F8 opens it.
1. The host (player 1) chooses to be the host. A connection code is on the clipboard: send it to the other player (chat, mail).
2. The other player copies it and chooses to read the code of the host. If the PCs do not find each other, that player sends back the reply code, which is
   now on the clipboard there; the host copies it and chooses to read the reply. Now both PCs send, which opens most firewalls and routers for IPv6.
3. While the PCs are connected the VS icon has a picture of its own and can be chosen with one pad. Both choose VS BATTLE. The host chooses the course, the rules and a car,
   the guest only a car (NORMAL CAR or one of the own save). The race starts when both are ready. Everybody sees the own car on the whole picture and drives with the pad and
   the buttons of player 1 of the own save.
4. START in the race opens the menu for both. After the race either player may press the buttons of the result page (RETRY, REPLAY, EXIT). The window offers to leave the connection.
   A lost connection leads back to the mode select, where the window says why.

The window writes with the fonts of the game. A new character in its texts needs `python native/tools/net_glyphs.py` (and its cell in the rows there). The icon is drawn in
`NetPanel::icon`, not taken from the game.

Without codes: `--net-host` and `--net-join ADDRESS[:PORT]` (numeric address), `--net-port N` (default 27015, UDP).

What works: the same network, a VPN between the PCs, IPv6 on both sides, a forwarded UDP port at the host (the guest then uses `--net-join`), and IPv4 behind routers
that keep the same outside port for every destination: there both codes are needed (step 2), so that both routers let the other one in. Routers that take another outside
port for each destination (some mobile lines and offices) do not work without a VPN. A code contains addresses of the PC: give it only to the opponent.

A new code asks `stun.cloudflare.com` (UDP 3478, RFC 8489) how the PC looks from outside and adds that address to the code. The server gets an empty question and sees the
address of the PC, nothing about the game. While the game waits for the other player the question is repeated every 15 seconds (at most 15 minutes), because routers forget the way.
Without an answer the code holds the addresses the PC itself knows. `--net-ask` tries it. `--net-host`, `--net-join` and `--net-local` ask nobody.

## How it works
- **Only pad inputs travel, and nobody waits for them.** The own input acts in the tick it is made. A tick counts once the inputs of both players for it are there
  (`VersusLink::next`, `VersusRace::net_tick`), so both PCs calculate the same race. What is shown goes on from there up to now with the own inputs and, for the other player,
  what was held last (`VersusLink::ahead`, `VersusRace::net_show`); the next tick starts again from the state that counts (`net_recall`). Only that state has the pause menu, the result page,
  the recording for REPLAY and the hash. `VersusRace::simulate` therefore holds everything that decides the race, `present` everything that is only seen, heard or felt.
- The picture stands still only when the other PC is 20 ticks (a third of a second) behind, and for single ticks while the two clocks come together, mostly before GO (`Session::push`).
- New state that changes the race belongs into `game::Battle`, which is copied and put back, or into `VersusRace::Kept`.
- The stream of inputs goes on over all races of a session (`net/session.h`): both sides have used up the same number of ticks when a race ends.
- Only the race is common. The menus run apart, because they depend on the save and on loading times.
- Host = car 0, guest = car 1 on both PCs. Everything that the physics uses comes from the messages (`net/versus_link.h`): choice of the race, car records, gearbox, key maps
  and stick settings. Only the picture, the view, the dials, the sound and the vibration depend on the PC.
- `MainScene::start_net_race` loads in the tick of the first label on both PCs, so the number of steps before GO is the same.
- The connection starts only between equal programs (hash of the exe) and equal data (hash of `BUILD.TOC` and `SLPM_660.22`).
- Every 30 ticks the PCs compare a hash of both cars, SP and points (`VersusRace::state_hash`). A difference ends the session.
- `_set_FMA3_enable(0)` when a connection is wanted: the sin and cos of the C library would otherwise differ in the last bit between processors with and without FMA3.
- The first tick of a race must not see the pads of the tick that loaded it: they are the local ones (`MainScene::flow_tick`).
- New physics code uses the `ee::` functions, not `std::sin` and friends of the C library: the result must be equal on both PCs. The C library is left only in the
  heading and travel directions (`battle.cpp`, `car_physics.cpp`).
- Messages of the other PC are checked for length and range before use.

## Tests
`--selftest-net`. `--net-fast N` runs the menus N times faster. Two copies on one PC: `--net-local --net-port N`, a bad line with `--net-trouble DELAY,JITTER,LOSS[,PAUSE]` (ms, ms, percent; PAUSE: every 1.5 to 3 s nothing gets through for so many ms, as on wireless networks), `--net-log` prints the hash after every tick.
The way through the codes: two copies without `--net-local`, both with an input script that opens the window; they share the clipboard, so the second one has to come later.
The log has a line `net: race:` with the times the clock stood still, how far the picture was ahead and what the steps cost, and with `--log-scene` how far the other car was off its guess.

Measured on one PC with the session alone (both sides, 12 s each, before = own input delayed until both are there, 2 to 12 ticks):

| line | own input shown after, before | now | ticks without a picture, before | now | longest stop, before | now |
|---|---|---|---|---|---|---|
| 3 ms, jitter 4, loss 1 %, pauses 80 ms | 2.0 ticks | 0 | 3.1 % | 0 % | 67 ms | none |
| the same, pauses 150 ms | 2.0 ticks | 0 | 7.6 % | 0 % | 132 ms | none |
| 40 ms, jitter 15, loss 3 % | 5.5 ticks | 0 | 1.0 % | 0 % | 18 ms | none |

In whole races (3 ms with pauses of 80 ms, and 40 ms; SP with some 400 ticks of contact damage too) the other car was at most 3 cm off its guess from one tick to the next; all steps of a tick took 1 to 2 ms on average.
