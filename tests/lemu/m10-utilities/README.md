# M10: essential utilities

Checks the utilities of M10 and the kernel functions they use. Each utility adds its steps here.

## Setup

Build the uefi-debug preset and start the `disk` variant: `tests/lemu/vms/run-vm.sh disk &`. Test programs report on
AUX, which is COM1.

## Steps

1. **Drive IOCTLs.** At the prompt, with no files open on C:, run `C:\TESTS\DISKIO.EXE`. AUX reports
   `DISKIO.EXE: all passed`: the information of the first disk and of C:, sector reads from both, a volume written
   only once locked, its files out of reach while it is, and a disk written without a lock. Every write puts back
   what was read.
2. `vm-power quit`.

## Expected result

Each step reports as described.