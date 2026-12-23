# M9: COMMAND.COM

Runs a batch test suite that touches every internal command of COMMAND.COM and compares what it writes with
[expected.txt](expected.txt). This is M9's exit criterion.

## Files

| File            | What it is
|-----------------|-----------
| `SHELLTST.BTM`  | The suite: one section per command or group of commands. It works in `C:\STEST`.
| `SUB.BTM` and the others | Batch files the suite calls, for CALL, SHIFT, QUIT, ON and CANCEL
| `AUTOEXEC.BAT`  | Runs the suite into `C:\SHELL.OUT`, sends that to COM2 between markers, and powers off
| `expected.txt`  | The transcript, without the markers
| `make-image.sh` | Makes `build/<preset>/lemu/shell.img`: a disk of `make-disk.sh` with the suite's `AUTOEXEC.BAT`
| `check.sh`      | Compares the transcript in the COM2 log with `expected.txt`

The build puts the `.BTM` files in `C:\TESTS\SHELL` on every image. The markers around the transcript are
`---- SHELL BEGIN` and `---- SHELL END`; `REBOOT /P` powers off.

Commands whose output changes from run to run (DATE, TIME, TIMER, VOL, FREE, MEMORY, VER) write to NUL, and the suite
shows their exit codes instead. Interactive commands (INKEY, INPUT, ESET, PAUSE, SELECT, LIST, DATE and TIME) get
their keys from KEYSTACK. Screen commands (SCRPUT, VSCRPUT, DRAWBOX, DRAWHLINE, DRAWVLINE) are read back with
`@READSCR`. CTTY and EXIT run in a second shell, so that they do not end or redirect the suite.

## Steps

1. Build the uefi-debug preset and run `tests/lemu/shell/make-image.sh`.
2. Start the VM: `tests/lemu/vms/run-vm.sh shell &`.
3. `vm-wait` until the VM stops: the suite takes a few seconds and powers off. COM1 ends with `[power] switching off`.
4. `serial-read` port `serial1` shows the transcript; or run `tests/lemu/shell/check.sh`, which reads
   `build/uefi-debug/lemu/shell-com2.log`. When the transcript is the expected one, `check.sh` deletes `shell.img` and
   keeps the logs; when it differs, the disk stays, to be examined.

## Expected result

`check.sh` prints `PASS shell`. When a change to the shell changes its output on purpose, check the new transcript by
hand and copy it into `expected.txt`.