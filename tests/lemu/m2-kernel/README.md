# M2: kernel core

Checks that the kernel comes up with memory management, ACPI, interrupts, the timer and the clock, that its debug
monitor answers on COM1, that a fault ends in a readable panic, and that it can restart and switch off.

## Steps

1. Start the VM: `tests/lemu/vms/run-vm.sh disk &`, and `vm-wait` until `dos64-disk` is up.
2. `serial-expect`, with a 60 second timeout, the start-up in this order:
   1. `\[mm\] \d+ MiB of RAM, \d+ MiB free`
   2. `\[mm\] virtual memory ready, identity map removed`
   3. `\[acpi\] \d+ CPUs, local APIC at [0-9a-f]+, \d+ I/O APICs`
   4. `\[irq\] interrupts through the APICs`
   5. `\[timer\] local APIC timer tick at 1000 Hz`
   6. `\[rtc\] \d{4}-\d\d-\d\d \d\d:\d\d:\d\d from the UEFI clock`
   7. `\[mm\] reclaimed \d+ KiB of boot memory`
   8. `DOS64: kernel ready`
3. `serial-write` `help\r`, `mem\r`, `time\r` and `uptime\r`, and `serial-expect`
   `\[monitor\] up \d+\.\d+ s, \d+ DOS ticks`.
4. `serial-write` `fault\r`, and `serial-expect` `Page fault at ffff900000000000: page not present, write access, in
   kernel mode[\s\S]*Stack trace:[\s\S]*The system is halted`.
5. `screenshot`: the screen is blue with the same panic text in white. The display may lag a moment behind; take the
   screenshot again if it is still plain blue.
6. `vm-power reset`, `serial-expect` `DOS64: kernel ready`, then `serial-write` `reboot\r` and `serial-expect`
   `\[power\] restarting[\s\S]*DOS64: kernel ready`.
7. `serial-write` `poweroff\r`, then `vm-wait` until `gone` with a 20 second timeout.

## Expected result

Every pattern matches, the panic screen is readable, and the VM ends by itself after `poweroff`.