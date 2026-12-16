# M11: more hardware

Checks the drivers of M11. Each driver adds its steps here.

## Setup

Build the uefi-debug preset. The steps say which variant of `tests/lemu/vms/run-vm.sh` to start.

## USB

1. **xHCI, enumeration and hubs.** Start the `usb` variant: it has no PS/2 controller, an xHCI controller with a USB
   keyboard on a root port, and a full speed hub with another keyboard on its first port. The kernel log shows the
   controller (`xHCI 1.00, 64 slots, 8 ports`), the keyboard on root port 5 (high speed), the hub on root port 6 with
   8 ports, and the keyboard behind it as `xhci0:6.1` (full speed).
2. **Hot-plugging.** In the QEMU monitor (LEMU's `hmp`), `device_add usb-kbd,bus=xhci.0,port=2.3,id=k2` adds a
   keyboard behind the hub: the log shows `xhci0:6.3`. `device_del k2` logs `xhci0:6.3 disconnected`; `device_del hub`
   logs the hub's and its keyboard's disconnections; `device_add usb-kbd,bus=xhci.0,port=3` gives a root port device
   again. The system goes on as before.