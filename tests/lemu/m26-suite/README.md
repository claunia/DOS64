# M26: RBASIC's suite of programs, compiled on DOS64

The suite of BASIC programs in `tests/unit/rbasic/programs`, each with the output QBasic 1.1 gave under MS-DOS 6.22
(`NAME.OUT`), runs interpreted and compiled on the host in the unit tests. This scenario compiles every one of them on
DOS64 with `RBASIC /EXE` and with `RBASIC /EXE /D`, runs them, and compares what they showed with the same `.OUT`
files, as `tests/unit/rbasic/comp_programs.cpp` does on the host.

## Files

| File            | What it is
|-----------------|-----------
| `make-image.sh` | Makes `build/<preset>/lemu/rbsuite.img`, a disk of `make-disk.sh`, with the programs in
|                 | `C:\RBSUITE\EXE` and `C:\RBSUITE\EXED`, the batch files and this `AUTOEXEC.BAT`
| `AUTOEXEC.BAT`  | Runs `RBSUITE.BAT`, sends `---- RBSUITE END` to COM1 and powers off
| `RBSUITE.BAT`   | Compiles `SAVESCR.BAS`, then calls `RUNONE.BAT` for each program of `EXE` and, with `/D`, of `EXED`
| `RUNONE.BAT`    | Clears the screen and compiles one program, keeping what RBASIC said in `NAME.CMP`; runs it, its
|                 | run-time error sent to `NAME.ERR`; then `SAVESCR` writes the screen it left to `NAME.SCR`
| `SAVESCR.BAS`   | Writes the text screen to the file its command line names, with `SCREEN(row, column)`: a compiled
|                 | program starts with the screen DOS showed
| `check.sh`      | Copies the results from the disk with mtools and runs `check.py`
| `check.py`      | Turns them into the output the unit tests compare (the screen's rows, then `ERROR:` and `AT:` for an
|                 | error found by RBASIC or by the program) and compares it with each `.OUT`

`EXE` leaves out the programs whose error only `/D` catches (`Overflow`, `Subscript out of range`, `Out of stack
space`), which the unit tests skip without `/D` too: some of them run on for ever without it. `INPUT` and `RANDPR` read
lines from the keyboard: `RUNONE.BAT` types them first with `KEYSTACK`. `check.py` skips in both the programs that
load another with `CHAIN` or `RUN file$`, which only the interpreter does, as the unit tests skip them compiled.

## Steps

1. Build the uefi-debug preset, then run `tests/lemu/m26-suite/make-image.sh`.
2. Start the VM on that disk: `DISK_IMAGE=build/uefi-debug/lemu/rbsuite.img tests/lemu/vms/run-vm.sh disk &`.
3. `serial-expect` `---- RBSUITE END`, with a timeout of 25 minutes: each program's name comes on COM1 as it ends,
   `NAME /D` for the second pass. Then `vm-wait` until the VM is gone: it powers off by itself.
4. Run `tests/lemu/m26-suite/check.sh`. When every program passes, it deletes `rbsuite.img` and the outputs it copied
   out, `build/uefi-debug/lemu/rbsuite`; when one fails, they stay, to be examined.

## Expected result

`check.sh` prints `PASS EXE NAME` and `PASS EXED NAME` for every program (`SKIP EXE` for those left out without `/D`,
`SKIP` for those that load another) and ends with `0 failed`. A failure shows the output expected and the output DOS64
gave.

One line tells of the machine rather than of RBASIC, and `check.py` takes either value: `HWCALL` resets the mouse
driver through `CALL ABSOLUTE`, which gives the mouse's buttons, 2 on the machine QBasic was measured on and 3 for the
VM's PS/2 mouse.