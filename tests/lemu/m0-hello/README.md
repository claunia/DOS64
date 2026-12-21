# M0: UEFI hello

Checks that the toolchain produces a UEFI application OVMF boots, from every boot device variant.

## Steps

For each variant (`disk`, `cdrom`, `usb-boot`):

1. Start the VM paused: `tests/lemu/vms/run-vm.sh <variant> -S &`.
2. `vm-wait` until `dos64-<variant>` is up, then `vm-power resume`.
3. `serial-expect` the pattern `\[boot\] DOS64 loader: hello` with a 60 second timeout.
4. `vm-power quit`.

## Expected result

The loader's greeting appears on serial within the timeout for all three variants. Afterwards OVMF returns to its boot
menu, because the loader returns to the firmware.