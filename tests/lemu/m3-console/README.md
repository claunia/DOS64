# M3: console

Checks the text screen, the PS/2 keyboard, CON line editing and the debug monitor's screen dump, using the
temporary test session that runs after start-up.

## Steps

1. Start the VM: `tests/lemu/vms/run-vm.sh disk &`, `vm-wait` until `dos64-disk` is up, and `serial-expect`
   `DOS64: kernel ready`.
2. `screenshot`: the screen shows the ` DOS64 ` banner, white on blue, and the `DOS64>` prompt with a blinking
   underline cursor.
3. `type-text` `Hello, DOS64!\n` and `serial-expect` `\[session\] line: Hello, DOS64!`.
4. Line editing: `key` `f3`, `bksp`, `bksp`, `x`, `ret`, and `serial-expect` `\[session\] line: Hello, DOS6x`. Then
   `key` `a`, `esc`, `b`, `ctrl-c`, `f1`, `f1`, `ret` and `serial-expect` `\[session\] line: He`.
5. `screenshot`: each typed line is echoed on the next line in a colour, cycling from light blue.
6. Scrolling: `type-text` fifteen lines `line 1\n` to `line 15\n`, then `serial-write` `screen\r` and
   `serial-expect`
   `screen 80x25 begin\r?\n(\[screen\] .*\r?\n){24}\[screen\] DOS64>\r?\n\[monitor\] screen end`.
   The last rows must be `DOS64>line 15`, `line 15` and `DOS64>`.
7. Text modes: `type-text` `lines 50\n`, `screenshot` (small 8x8 characters, the screen cleared to a prompt), then
   `type-text` `lines 25\n`.
8. `serial-write` `keys\r` and `serial-expect` `shift flags 20` (Num Lock on).
9. `vm-power quit`.

## Expected result

Every pattern matches and the screenshots look as described.