# M26: TANKS.BAS, RBASIC's example, plays a round

`TANKS.BAS`, staged as `C:\DOS64\TANKS.BAS`, is played in RBASIC's interpreter, then compiled, on the disk variant,
`tests/lemu/vms/run-vm.sh disk`, with its PS/2 mouse. Each step looks at the screen with `screenshot`: the game runs in
`SCREEN 12`, 640 by 480 pixels. The hills, the wind and the computer's aim are random, so the steps check what every
round shows, not where shells land.

## Interpreted

1. **The title.** `RBASIC /RUN \DOS64\TANKS`: after the title tune, the screen shows `TANKS` in large yellow letters
   over a blue sky, `An artillery duel on the hills` under it, and a black box with the menu, `1  Two players` marked
   by a yellow arrow, `2  One player and the computer` and `3  Quit`, and the keys; with a mouse, the box's last line is
   `Mouse: point to aim, click to fire` and the pointer shows. Two tanks, red on the left and yellow on the right, stand
   on green-edged brown hills over grey rock.
2. **A round against the computer.** `2`: the tanks drop from the top of the sky onto flat places on new hills; the
   first row shows `Red 0`, `Round 1   first to 5` and `Computer 0`; the second `Red to fire:  angle 45  power 50`
   and the wind, `wind n` with arrows the way it blows or `no wind`, which the white flag on its pole in the middle of
   the sky shows: its length grows with the wind, and it hangs down the pole in a calm.
3. **Aiming with the keyboard.** `Left` three times: the red tank's gun turns up and the status says `angle 48`;
   `PgUp` twice and `Up`: `power 71`. `Right` and `Down` turn it back by one.
4. **Firing.** `Space`: a high and a low tone, then a white shell flies in an arc, leaving red dots, pushed by the wind;
   where it lands a ball of fire grows, with crackling, and leaves a round crater, the earth above it fallen in and
   without grass; a tank on its edge settles into it. A shell that leaves the screen by a side is lost.
5. **The computer's turn.** A tone; the yellow tank's gun turns a few degrees at a time, its power changes, and it
   fires within a few seconds, leaving yellow dots. Its first shots miss by more than its later ones.
6. **Aiming with the mouse.** On red's turn, moving the pointer up and to the right of the red tank turns its gun to
   point at it, the power growing with the distance; a click fires.
7. **The round's end.** Turns go on until a tank is hit (`Space` with the gun at `angle 90` and `power 20` makes red
   hit itself at once): the tank goes up in a larger fireball with pieces thrown out and a deeper crater, and a box says
   `Computer wins the round!` (or `Red wins the round!`), `Red 0  -  Computer 1` and `Press a key`, to a short tune.
   The status's scores agree.
8. **The next round.** A key: new hills, a new wind, both tanks back, `Round 2`, the other tank firing first.
9. **Leaving.** `Esc` on red's turn: a box asks `Leave this match?`; `N` takes it away and leaves the field as it was;
   `Esc` again and `Y` go back to the title, and `3` ends the game: the screen DOS64 had comes back with
   `Thank you for playing TANKS.`, and `Press any key to continue`.
10. **Without a mouse.** With the mouse driver not loaded, step 1's box has no mouse line and steps 2 to 9, but 6, play
    the same.

## Compiled

11. `RBASIC /EXE \DOS64\TANKS` makes `TANKS.EXE`, which, run from the prompt, plays steps 1 to 10 the same, at the
    same speed; `1` there plays two players, Red and Gold, each aiming in turn.