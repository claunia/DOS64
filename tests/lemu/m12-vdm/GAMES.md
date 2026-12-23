# M12: games the tester supplies

Runs two real mode games in the VDM from the DOS64 prompt: The Secret of Monkey Island and Dune II. Both misbehave
even on real hardware unless DOS's environment is much to their liking (memory, timer, mouse, sound card settings),
so they show how close the VDM comes to a real DOS.

DOS64 may not distribute them. The tester supplies their own copies (docs/TESTING.md, "Software that is not
DOS64's"): they go on a disk of their own in the build directory, never in the repository, on DOS64's images or in
published results.

## Setup

1. Build the `uefi-debug` images.
2. Put the installed games in a directory outside the repository, each in a directory of its own, and name it in
   `DOS64_TEST_SOFTWARE`:

   | Directory | Game                                         | Program
   |-----------|----------------------------------------------|-----------
   | `MONKEY`  | The Secret of Monkey Island, VGA, installed  | MONKEY.EXE
   | `DUNE2`   | Dune II 1.07, installed and set up           | DUNE2.EXE

3. `DOS64_TEST_SOFTWARE=<directory> tests/lemu/m12-vdm/make-software.sh` builds `build/uefi-debug/lemu/m12-software.img`
   with the games it finds, and names those it skips. **A game it skips has its scenario skipped, not failed**; when it
   finds none, every scenario here is skipped. Run it again after a scenario to start from the games as supplied,
   since the games write their settings and saved games to the disk.

## Hints

- **Keys:** the games read the keyboard themselves and act for as long as a key is down: a menu keeps moving
  and a held Enter can choose twice. Press keys with `key` and its default `hold-ms` (40), one key a call or with
  `delay-ms` of 500 or more between them.
- **Mouse:** the VDM's mouse is relative and the games draw their own pointer, so there is no hardware cursor for
  `closed-loop`. Use `mouse-click` with `x` and `y` in screen pixels, `home` `always` and `hold-ms` 1500: under TCG
  a game looks at the buttons only a few times a second and misses a shorter press. lemu calibrates its steps on the
  first game; Dune II moves the pointer about 11% less far down than lemu expects, so aim at y / 0.89 there (a
  button at y 718 needs y 799). Check the pointer on a screenshot before clicking; a missed click does no harm.
- **Waiting:** the games draw in graphics, so wait with `wait-screen` (`change-then-stable`, or `stable` with
  `ignore-animation` where something keeps moving) and look with screenshots. The prompt is DOS64's text console:
  read it with the debug monitor's `screen` command on COM1 (docs/TESTING.md).

## Steps

1. Start the VM with LEMU's QEMU (`LEMU_QEMU`, docs/TESTING.md): `tests/lemu/vms/run-vm.sh software -S &`, `vm-wait`
   until `dos64-software` is up, `vm-power resume`, and `serial-expect` `DOS64: shell ready`. The start-up log shows
   `[drives] D: hd1p1` for the games' disk. LEMU's QEMU runs without KVM, so the games run slower than on a real
   machine: allow a minute for each wait.
2. **Monkey Island** (skip it if the disk has no `D:\MONKEY`):
   1. `type-text` `D:\n`, `CD \MONKEY\n` and `MONKEY\n`. The screen turns to the Lucasfilm Games logo, then to the
      title screen, "The Secret of Monkey Island".
   2. Wait for the cutscene on the lookout ("Hi!"); `key` `esc` skips it, and again for "Part One: The Three
      Trials". The game reaches the dock by the Scumm Bar, with Guybrush, the twelve verbs and the cross-shaped
      pointer.
   3. `mouse-click` on the dock, left of Guybrush, with the verb line showing `Walk to`, for example at 400, 510: he
      walks there.
   4. `key` `alt-x`: the game asks "Are you sure you want to quit? (Y/N)". `key` `y`: the prompt `D:\MONKEY>` comes
      back on a cleared text screen (the game sets the text mode, which clears it). `type-text` `ECHO %?\n` shows
      `0`.
3. **Dune II** (skip it if the disk has no `D:\DUNE2`):
   1. `type-text` `CD \DUNE2\n` and `DUNE2\n`. The Westwood Studios logo shows, then the intro: "Home of the Spice
      Melange" over the desert. `key` `esc` skips it to the menu, "Dune II: The Battle for Arrakis", with Play a
      Game, Replay Introduction and Exit Game, and a pointer.
   2. `key` `ret` chooses Play a Game: "Select your House" shows the three houses. `key` `a` chooses Atreides; the
      Mentat speaks over the turning planet Caladan.
   3. `key` `esc`, once for each sentence of the briefing, until "Do you wish to join House Atreides?" shows with
      **Yes** and **No**; `mouse-click` on **Yes** (at 720, 718, so y 799). The Mentat Cyril greets the player;
      `key` `esc` until the buttons **Proceed** and **Repeat** show, and `mouse-click` on Proceed (the pointer
      usually rests on it already: click without `x` and `y`).
   4. The first mission starts: the map with the construction yard and units, the sidebar and the credits. Units move
      as game time passes.
   5. `mouse-click` on **OPTIONS** (585, 33: y 37), then on **Quit playing** (400, 660: y 743), then on **Yes**
      (285, 437: y 490). The game prints "Thank you for playing Dune II." and the prompt `D:\DUNE2>` follows on the
      next line.
4. `vm-power quit`.
5. Once every game run has passed, delete the games' disk, which `make-software.sh` makes again from their directory:
   `tests/lemu/vms/clean.sh m12-software.img`. After a failure, keep it to examine.

## Expected result

Each game that was supplied starts, plays, takes the keyboard and the mouse, and quits to the DOS64 prompt, which
starts on a line of its own. Sound is not checked: the VDM's sound is off until M16.