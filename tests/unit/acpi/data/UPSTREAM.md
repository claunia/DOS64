# AML test tables

## qemu-q35-fdc-dsdt.aml

- **What:** the DSDT QEMU builds for its `q35` machine, dumped from guest memory with the monitor's `pmemsave`.
- **Origin:** QEMU 11.1.2, `qemu-system-x86_64 -machine q35 -m 512` with OVMF, an AHCI disk, and
  `-device isa-fdc -device floppy,unit=0` with a 1.44 MB image. QEMU generates the table at run time
  (`hw/i386/acpi-build.c` and the device models' AML builders).
- **License:** QEMU is GPL-2.0-or-later; the table it generates is used here only as test data.
- **Use:** `tests/unit/acpi/qemu_tests.cpp` checks that the interpreter loads it, initializes its devices, evaluates
  every `_CRS`, and finds the floppy controller with its `_FDE` and `_FDI`.

To dump it again, boot DOS64 in that machine, read the DSDT's address from the FADT (the kernel's ACPI code reads
it), and save it from the QEMU monitor: `pmemsave <address> <length> qemu-q35-fdc-dsdt.aml`.