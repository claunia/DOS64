# QEMUGA: QEMU's guest agent

Checks QEMUGA.EXE and VIOCON.SYS (D401) from the host, as libvirt drives QEMU's guest agent, through both channels:
the virtio console port `org.qemu.guest_agent.0`, which VIOCON.SYS makes `QEMUGA$`, and COM2. LEMU has no guest agent
support of its own, so a host script, `qga.py`, speaks the agent's protocol through QEMU's socket, as libvirt does.

```sh
tests/lemu/qemuga/run.sh            # both channels
tests/lemu/qemuga/run.sh virtio     # or one of them
tests/lemu/qemuga/run.sh serial
```

`run.sh` makes `build/uefi-debug/lemu/qemuga.img` with `tests/lemu/vms/make-disk.sh` when it is missing, with this
`CONFIG.SYS`:

    DEVICE=C:\DOS64\VIOCON.SYS
    DEVICE=C:\DOS64\VIRTIO.SYS
    HOSTNAME=QGATEST

and an `AUTOEXEC.BAT` of `QEMUGA` for the virtio channel, `QEMUGA /COM:2` for the serial one. It starts LEMU's QEMU
for each, named `qemuga-virtio` and `qemuga-serial`, with a virtio network card on QEMU's user network and the agent's
socket in `build/uefi-debug/lemu/qemuga-<channel>.sock`:

    virtio: -chardev socket,id=qga0,path=...,server=on,wait=off -device virtio-serial-pci,id=vser0
            -device virtserialport,bus=vser0.0,chardev=qga0,name=org.qemu.guest_agent.0
    serial: -chardev socket,id=qga0,path=...,server=on,wait=off -serial chardev:qga0   (COM2; COM1 is the log)

`qga.py` then checks, printing PASS or FAIL for each:

1. **guest-sync-delimited**, sent with 0xFF before it every few seconds until the agent answers, as libvirt does when
   it connects; then guest-sync and guest-ping.
2. **guest-info** lists the commands, guest-ping enabled and guest-get-vcpus disabled; **guest-get-osinfo** says
   `dos64`; **guest-get-host-name** gives `QGATEST`; **guest-get-time** is within two minutes of the host's clock;
   **guest-get-timezone** gives an offset.
3. An unknown command is refused with CommandNotFound, a disabled one as disabled.
4. **Files**: 50,000 bytes of every value written to `C:\QGATEST.BIN` in two pieces of 30,000 and 20,000 (40 KB of
   base64 in one request, more than a serial port's 4 KiB ring), read back 48 KiB at a time, sought to 10 bytes before
   the end, appended to with mode `a`, flushed; a file that cannot be opened gives an error.
5. **guest-get-fsinfo** lists C: as FAT with its used and total bytes; **guest-network-get-interfaces** lists eth0,
   `52:54:00:12:34:56`, with DHCP's 10.0.2.15/24.
6. **guest-exec** runs `VER` with its output captured: exit code 0, DOS64's version; `TYPE` of a missing file with
   `separated` capture and input data: an exit code other than 0 and its message.
7. **guest-shutdown**: the VM switches off within a minute, and `C:\QGATEST.BIN` on the disk, read with mtools, is
   what was written.

The kernel's log of each run is `build/uefi-debug/lemu/qemuga-<channel>-serial.log`: VIOCON.SYS announces `port 1,
org.qemu.guest_agent.0 as QEMUGA$`, and QEMUGA logs `resident`, each guest-exec and the shutdown.

Last run on 2026-12-25, in LEMU's QEMU without KVM (`KVM=0`): every check passed on both channels; the virtio channel
also passed with KVM.

## Cleaning up

Once the scenario has passed, delete the disk it made:

```sh
tests/lemu/vms/clean.sh qemuga.img 'qemuga-*-vars.fd'
```