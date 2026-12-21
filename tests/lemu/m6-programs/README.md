# M6: system calls and programs

Checks that native programs run in ring 3: files, directories, handles and devices, `EXEC` and return codes, the
Program Information Block, console input and Ctrl-C, the critical-error prompt, a TSR with hooks, UEFI variables and
the video services. The test programs are in `tests/programs`; Debug builds stage them in `C:\TESTS`.

## Setup

Build the uefi-debug preset. Every step uses the `disk` variant: `tests/lemu/vms/run-vm.sh disk &`, `vm-wait` until
`dos64-disk` is up, and `serial-expect` `DOS64: kernel ready` from cursor 0. The debug monitor's `exec <path> [args]`
runs a program and logs `ended: code <c>, ending <e>`. Each test program reports `NAME.EXE: all passed`, or
`failed 0x<mask>` with a bit for each failed check, on AUX, which is COM1. Start with `serial-write`
`cd C:\TESTS\r`: programs that run others, such as `PARENT` and `DLLTEST`, name them without a path.

## Steps

1. Run each self-checking program with `serial-write` `exec C:\TESTS\<NAME>.EXE\r`. Every one must report
   `all passed`, then end with code 0 and ending 0: `SYSTEM`, `DIRS`, `FILES`, `HANDLES` (it prints its steps
   instead), `CONSOLE`, `DEVICES`, `UEFIVAR`, `CRITICAL`, `VIDEO`, `GRAPHICS`, `DLLTEST` and `DLLLOOP`. `DLLTEST`
   imports from `TESTDLL.DLL`, which says `attached` and `detached` on AUX around it. `DLLLOOP` runs `DLLTEST` 26
   times, with the DLL starting and refusing to start, and `NODLL` as often, and writes the free memory and the kernel
   heap in use before and after the last 25 rounds: they must be the same.
2. `exec C:\TESTS\PIBTEST.EXE one two  three\r` ends with code 0: the PIB holds the program's path, its command line
   as typed, its environment, image and stack.
3. `exec C:\TESTS\PARENT.EXE\r` ends with code 0: it runs `CHILD.EXE` and checks its return code, the handles it
   inherits, and that `WXTEST.EXE`, which writes to its own code, ends with ending 4 (fault). The log shows that page
   fault; it is expected.
4. `exec C:\TESTS\TSR.EXE\r` ends with ending 3 (resident). `exec C:\TESTS\QUERY.EXE\r`, run twice, reports
   `all passed` each time: the TSR's timer hook keeps counting about 18 ticks a second and answers its multiplex
   service. With the TSR resident, typing `aqbq` on the keyboard at the monitor gives `ab`: its keyboard filter
   swallows `q`.
5. Keyboard input, with `type-text` and `key` on the VM screen:
   - `exec C:\TESTS\LINEIN.EXE\r`, then type a line and Enter: it writes the line to AUX.
   - `exec C:\TESTS\CTRLC.EXE\r`, then Ctrl-C when AUX says `press Ctrl-C`: the screen shows `^C` and AUX
     `the handler went on`. Ctrl-C again, with no handler now, ends it with ending 1.
   - Ctrl-C while the monitor's `exec` of `LINEIN.EXE` waits for a line ends that program with ending 1 too.
   - `exec C:\TESTS\CRITICAL.EXE prompt\r`: the screen shows `Not ready writing device LPT2` and
     `Abort, Retry, Ignore, Fail?`; `f` makes AUX report `CRITICAL.EXE: answered Fail`.
6. Video, with `screenshot` while each runs for five seconds:
   - `exec C:\TESTS\VIDEO.EXE 40\r`, `mono`, `page` and `colours`: 40-column cells twice as wide; normal, intense,
     underlined, reverse and invisible monochrome text; page 1 shown; bright backgrounds, white turned orange and the
     letter A drawn as a box.
   - `exec C:\TESTS\GRAPHICS.EXE 13\r`, `12`, `cga` and `native`: the 256 default colours; the 16 EGA colours crossed
     by an XOR line; CGA palette 1 (cyan, magenta, white); a gradient over the whole display. Each mode carries a
     line of text drawn into its pixels.
   After each, the text screen comes back as it was.
7. `vm-power quit`.

## Expected result

Every program passes, the TSR keeps counting after it exits, and the prompts and screens look as described.