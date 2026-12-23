# M26: RBASIC's environment: a program written, opened, edited, run, debugged and compiled

Checks RBASIC's IDE (D330, D336) from start to end on DOS64: a program typed and saved, opened again and edited,
run, stopped at a breakpoint, stepped through, a variable changed in the Immediate window, the help on a keyword,
and the program compiled with Make EXE File to an executable that runs from the prompt. The User's Guide's pictures of
RBASIC's manual (`docs/rbasic/images/rbasic-ide-*.png`, `rbasic-debug-*.png`, `rbasic-make-exe.png`) are taken in
these steps, with `screenshot` at 1280 by 800 and the mouse pointer moved to the screen's bottom right corner.

## Setup

Build the uefi-debug preset's images, make a test disk with `tests/lemu/vms/make-disk.sh scores.img` and boot it,
`tests/lemu/vms/run-vm.sh disk`. The screen is DOS64's graphics console: look at it with `screenshot`. Type at a
key a step, waiting for the screen to settle after each: a key typed while a program runs goes to the program.

## Writing and saving

1. `RBASIC`: the environment, `Untitled` in the View window's title, the Immediate window below it, the status line
   `<Shift+F1=Help> <F6=Window> <F2=Subs> <F5=Run> <F8=Step>` and `00001:001`.
2. Type, each line ended with Enter, in small letters:
   `cls`, `total% = 0`, `for round% = 1 to 3`, `points% = round% * 100`, `call bonus(points%)`,
   `total% = total% + points%`, `print "Round"; round%; "points"; points%`, `next round%`, `print "Total"; total%`,
   `end`, `sub bonus (points%)`. Each line is listed again as it is left, its keywords in capitals and coloured
   (keywords bright white, numbers green, strings yellow, names grey). The `SUB` line opens the view
   `Untitled:bonus`, with `SUB bonus (points%)`, an empty line and `END SUB`.
3. On the empty line, `if points% > 150 then points% = points% + 50`, Down. File, Save As..., `SCORES.BAS`, Enter:
   the title is `SCORES.BAS:bonus`. F2 lists `SCORES.BAS` and `bonus`; Esc.
4. File, Exit: DOS's prompt. `C:\SCORES.BAS` starts with `DECLARE SUB bonus (points%)`, which saving added.

## Opening and editing

5. `RBASIC`, File, Open..., `SCORES.BAS`, Enter: the module's view, `DECLARE SUB bonus (points%)` first.
6. Down four times, End, Backspace, Down: `points% = round% * 10`. Shift+F2 shows `bonus`; Down, Ctrl+Y, Ctrl+N and
   `IF points% > 15 THEN points% = points% + 5`. Home, Shift+Down, Tab: the line moves 8 columns right and stays
   selected; Shift+Tab moves it back. Shift+F2 goes back to the module.
7. F6 goes to the Immediate window (its title highlighted, the status line `<Enter=Execute Line>`). Type
   `PRINT 3 * 4.5, SQR(2)` (picture `rbasic-ide-screen.png`), Enter: the output screen shows ` 13.5  1.414214`
   and `Press any key to continue` on its last row; a key comes back.

## Running

8. F6 back to the View window, Shift+F5: the output screen shows `Round 1 points 10`, `Round 2 points 25`,
   `Round 3 points 35`, `Total 70` and `Press any key to continue`; a key comes back to the editor. F4 shows the
   output screen again until a key.

## Debugging

9. Ctrl+Home, Down six times, F9: the line `total% = total% + points%` turns red across the window. F5: the program
   stops before it, the line's statement in bright white on red, the status line
   `<Shift+F1=Help> <F5=Continue> <F9=Toggle Bkpt> <F8=Step>`. F5 again stops at it in the second round.
10. F8: the `PRINT` after it is the next statement, highlighted on dark grey (picture `rbasic-debug-breakpoint.png`).
    F8 again: `NEXT round%`; F8 on `CALL bonus(points%)` shows the view `SCORES.BAS:bonus` with its `IF` highlighted;
    F10 on a `CALL` runs it whole instead.
11. With the program stopped at the `PRINT` (step 10's first F8), F6, `PRINT points%, total%`, Enter: the output
    screen shows the round's values (` 25  35` in the second round, its bonus added) and `Press any key to continue`;
    a key. `points% = 100`, Enter: the editor stays (an assignment writes nothing). Alt+Plus twice (the keypad's)
    makes the Immediate window two rows taller, Ctrl+Up shows both lines (picture `rbasic-debug-immediate.png`).
12. F6, Debug, Clear All Breakpoints: the red line goes. F5: the round prints `Round 2 points 100`, the third
    `Round 3 points 35`, and `Total 70`, as the total had the round's points from before the change.
13. Stopped in the loop, the cursor on `PRINT "Total"; total%` and Debug, Set Next Statement: F5 skips the rest of the
    loop;
    Debug, Trace On (a bullet before it) shows each statement as it runs. Restart shows `CLS` as the next statement.

## Help

14. On a `PRINT`, F1: the help window `HELP: PRINT, LPRINT Statements` over rows 2 to 21, the View window keeping its
    title and one row, the Immediate window its title alone; the cursor stays in the program. Shift+F6 goes into the
    help (picture `rbasic-ide-help.png`, after Tab to `Index`); Enter shows the index, `p` goes to `PAINT`, Alt+F1
    back, Esc closes the help. Help, Topic: shows `Topic: PRINT` with the cursor on `PRINT`.
15. With `RBASIC.HLP` renamed, F1 says `File RBASIC.HLP not found.` with Retry and Cancel.

## Compiling

16. Run, Make EXE File...: the dialog shows `C:\SCORES.EXE`, Produce Debug Code unchecked (picture
    `rbasic-make-exe.png`). Enter: `C:\SCORES.EXE made.`; OK.
17. File, Exit, then `SCORES` at the prompt: `Round 1 points 10`, `Round 2 points 25`, `Round 3 points 35`,
    `Total 70`, and the prompt at once, without `Press any key to continue`.
18. Run, Modify COMMAND$..., `names.txt /r`: a program printing `COMMAND$` prints `NAMES.TXT /R`; so does
    `RBASIC /RUN ARGS.BAS names.txt /r` from the prompt.

## Other pictures

19. A program with every syntax class, loaded with `RBASIC COLOURS.BAS` (a `REM $DYNAMIC` line, a comment, `DIM ...
    AS INTEGER`, a label, a `FOR` loop with `INT(RND * 100)`, `GOTO` the label, `SQR`, and `PRINT "Done" +`, which has
    a syntax error and shows in red): picture `rbasic-ide-colours.png`. Options, Display...: picture
    `rbasic-ide-display.png`.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh scores.img
```