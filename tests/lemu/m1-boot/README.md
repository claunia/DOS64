# M1: loader boots the stub kernel

Checks that the loader reads and lays out `\DOS64.SYS`, collects the machine information, leaves the boot services
and starts the kernel.

## Steps

For the `disk` and `usb-boot` variants:

1. Start the VM paused: `tests/lemu/vms/run-vm.sh <variant> -S &`.
2. `vm-wait` until `dos64-<variant>` is up, then `vm-power resume`.
3. `serial-expect` each of these patterns in order, with a 60 second timeout for the first and 10 seconds for the
   rest:
   1. `\[boot\] read \\DOS64\.SYS, \d+ bytes`
   2. `\[boot\] kernel laid out at [0-9a-f]+, \d+ KiB, to run at ffffffff80000000`
   3. `\[boot\] graphics mode \d+: 1280x800`
   4. `\[boot\] page tables: 4 GiB mapped twice`
   5. `\[boot\] boot services left`
   6. `\[boot\] runtime services moved to the direct map`
   7. `\[boot\] jumping to the kernel at ffffffff8[0-9a-f]{7}`
   8. `\[kernel\] DOS64 kernel starting`
4. `vm-power quit`.

## Expected result

Every pattern matches.

The `cdrom` variant does not get past reading `\DOS64.SYS` yet: the CD's El Torito boot image holds only the EFI
folder, and the loader cannot read ISO9660 until milestone M5.