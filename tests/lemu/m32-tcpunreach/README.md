# M32: ICMP's errors in TCP and UDP

Checks that DOS64's TCP/IP stack heeds ICMP's errors: a connection a router answers with "network unreachable" fails
at once with "No route to host", as one a closed port resets fails with "Connection refused", and a lookup whose DNS
servers cannot be reached fails at once. VirtualBox's NAT answers a SYN to 10.0.2.2 that way when it cannot reach the
host's loopback, where WGET used to wait out its connect's timeout while TCP sent its SYN again.

`unreach.sh` runs it all by itself. QEMU runs in a network namespace of its own (`unshare -rn`, no root needed) that has
only its loopback: QEMU's user network reaches the host's 127.0.0.1 through 10.0.2.2, where a Python HTTP server
answers on port 8088 and nothing on 8099, and nothing else, so that slirp answers a connection to any other address,
and a datagram to the DNS servers of the host's `resolv.conf`, with ICMP's network unreachable.

## Running it

Build the uefi-debug preset's images, then:

```sh
LEMU_QEMU=~/Development/lemu/build-x86_64/qemu-system-x86_64 tests/lemu/m32-tcpunreach/unreach.sh
```

It runs with TCG (`ACCEL` to change it). The VM, `m32-tcpunreach`, boots a disk made by `tests/lemu/vms/make-disk.sh`
whose `AUTOEXEC.BAT` loads `VIRTIO.SYS`, runs the checks with `TIMER`, their output on COM1, and switches off.

## Expected result

1. `WGET http://10.0.2.2:8088/` gets `200 OK`, exit code 0.
2. `WGET http://10.0.2.2:8099/` says `failed: Connection refused.`, exit code 4, in a fraction of a second.
3. `WGET http://192.0.2.1/` says `failed: No route to host.`, exit code 4, in a fraction of a second.
4. `FTP 10.0.2.2 8099` says `> ftp: connect :Connection refused`, and `FTP 192.0.2.1` `> ftp: connect :No route to
   host`, neither saying it connected.
5. `PING -n 1 192.0.2.1` says `Reply from 10.0.2.2: Destination net unreachable.`
6. `WGET http://unreach.example/` says `failed: Temporary failure in name resolution.` in a fraction of a second, where
   it waited 4 seconds for the server before.

The script prints the lines between its markers and `passed`, then deletes the disk and its files; the log stays in
`build/uefi-debug/lemu/m32-tcpunreach-serial.log`. The host's unit tests (`tests/unit/net`) cover what the VM cannot
show: errors that do not name a connection, or are sent to a broadcast address, ignored; an open connection that goes
on, and gives the error if it times out; fragmentation needed lowering the MSS; and connected UDP ports' errors.

Last run on 2026-12-25, in QEMU with TCG: as written; each failure took 0.04 to 0.19 s.