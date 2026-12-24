# M31: TCP connections from reserved ports

Checks `dos64k_tcp_connect_reserved()`, the driver function that opens a TCP connection from a free port between 1023
and 512, as NFS's servers want (D397's `Secure=Yes`): the test driver `C:\TESTS\RESVTEST.SYS` opens two connections at
once with it and a third with `dos64k_tcp_connect()` to a server on the host. QEMU's user network gives the server
connections from ports of its own, so the ports the guest used are read from a capture of the VM's network that QEMU's
`filter-dump` writes. The host's unit tests (`tests/unit/net/tcp_tests.cpp`) cover the order of the ports, the ports
passed over and TIME-WAIT.

## Setup

Build the uefi-debug preset's images, make a disk, start the server on the host's port 5111 (no root needed), and start
the VM with the capture:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-resvport.img
tests/lemu/m31-resvport/resv-server.py serve 5111 > build/uefi-debug/lemu/m31-resvport-server.log &
DISK_IMAGE=build/uefi-debug/lemu/m31-resvport.img tests/lemu/vms/run-vm.sh net -name m31-resvport \
    -object filter-dump,id=dump0,netdev=net0,file=build/uefi-debug/lemu/m31-resvport.pcap &
```

`vm-wait` `m31-resvport`, then `serial-expect` `shell ready` from cursor 0. Type each command with `type-text` after the
last has finished.

## Steps

1. **The network.** `DEVLOAD C:\DOS64\VIRTIO.SYS`: COM1 `eth0: DHCP gave address 10.0.2.15`.
2. **Reserved ports.** `DEVLOAD C:\TESTS\RESVTEST.SYS 10.0.2.2 5111`: the console and COM1 show `RESVTEST.SYS:
   connection 1, reserved: OK 1`, `connection 2, reserved: OK 2`, `connection 3: OK 3` and `RESVTEST.SYS: done`; the
   server's log `RESVTEST 1` to `RESVTEST 3`.
3. **Again**, at once: the same `DEVLOAD` line gives the same lines. The two connections of each run that came before
   are in TIME-WAIT or closed, and the ports go on downward.
4. `vm-power quit`, stop the server (by its pid), and check the capture:

   ```sh
   tests/lemu/m31-resvport/resv-server.py check build/uefi-debug/lemu/m31-resvport.pcap 5111
   ```

   `connections to 5111 came from [1023, 1022, n, 1021, 1020, m]`, with `n` and `m` from 49152 up, and `passed`.

## Expected result

A driver's connections made with `dos64k_tcp_connect_reserved()` come from reserved ports, downward from 1023, never one
taken twice while its connection is open or in TIME-WAIT with the same server, and those made with
`dos64k_tcp_connect()` still from the ephemeral ports.

## Cleaning up

Once the scenario has passed, delete the disk and the capture:

```sh
tests/lemu/vms/clean.sh m31-resvport.img m31-resvport.pcap
```