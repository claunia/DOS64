# M15: networking

Checks the NIC drivers, the TCP/IP stack and its programs, and the SMB redirector: PING through each card, DHCP and
DNS, sockets with NETTEST, IPCONFIG, and NET USE with a share of the host's Samba, as M15's exit criteria ask.

## Setup

Build the uefi-debug preset. Start the host's private Samba with `tests/lemu/m15-network/start-samba.sh`: it shares
`build/uefi-debug/lemu/samba/share` on port 4445 as the user running it, with the password `Dos64Test!`. Start the
`net` variant with KVM: `tests/lemu/vms/run-vm.sh net -accel kvm -cpu host &` (`NIC_MODEL=e1000`, `e1000e` or
`rtl8139` for another card), and wait for `DOS64: shell ready` on COM1. Without a `C:\NET.CFG` the card asks DHCP for
its address. Type each command after the last has finished: keys typed while a program runs are lost when the
keyboard buffer fills.

## Steps

1. `DEVLOAD C:\DOS64\VIRTIO.SYS` (or `E1000.SYS`, `E1000E.SYS`, `RTL8139.SYS` for the card chosen): COM1 shows the
   card as `eth0` and `DHCP gave address 10.0.2.15, netmask 255.255.255.0, router 10.0.2.2`.
2. `IPCONFIG /ALL` shows the address, the mask, the gateway, the DHCP server 10.0.2.2, the DNS server 10.0.2.3 and
   when the lease ends. `IPCONFIG /RELEASE` leaves 0.0.0.0, and `IPCONFIG /RENEW` gets 10.0.2.15 again.
3. `PING 10.0.2.2`: four replies and the statistics. `PING -n 14 -l 1400 10.0.2.2` gets every reply (the RTL8139's
   receive ring wraps). `PING -n 2 -w 500 10.0.2.99` times out twice, and `PING -n 1 -i 1 8.8.8.8` says the TTL
   expired in transit. With the host online, `PING example.org` resolves the name and gets replies, and
   `PING nothing.invalid` cannot find the host.
4. With the host online, `C:\TESTS\NETTEST HTTP example.org` shows `HTTP/1.1 200 OK` and `C:\TESTS\NETTEST DNS 10.0.2.3
   example.org` its answers; both say `NETTEST: passed`.
5. `NET USE X: \\10.0.2.100\share Dos64Test! /USER:name`, with the host's user name: `The command completed
   successfully.` `DIR X:` shows `Long file name.txt`, `Sub Dir` and the share's free space; `TYPE "X:\Long file
   name.txt"` shows `Hello from Samba`. The aliases work too: `DIR X:\SUBDIR~1` lists `Sub Dir` with `inner.txt`, and
   `TYPE X:\LONGFI~1.TXT` shows `Hello from Samba`.
6. `COPY C:\COMMAND.COM "X:\A long copied name.com"`, `MD "X:\New dir"`, `COPY "X:\A long copied name.com" "X:\New
   dir\back.com"`, `COPY "X:\New dir\back.com" C:\BACK.COM`, then `FC /B C:\COMMAND.COM C:\BACK.COM` finds no
   differences; on the host, `cmp` finds the share's copy the same. `REN`, `DEL` and `RD` on X: work.
7. `NET USE` lists X:, and `NET USE X: /DELETE` disconnects it. `NET USE Y: \\10.0.2.100\share wrong /USER:name`
   gives error 65, `\\10.0.2.100\nothing` error 67, and `NET USE Q: \\10.0.2.99\share` error 53 after ten seconds.
   `NET USE * \\10.0.2.100\share Dos64Test! /USER:name` connects Z:.
8. `vm-power quit`, and stop Samba with `pkill -x smbd`.

## Expected result

Each card answers PING, DHCP and DNS work, NETTEST passes, and the share's files are read, written, renamed and
removed with their long names, and found by their 8.3 aliases.