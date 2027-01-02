# M15: networking

Checks the NIC drivers, the TCP/IP stack and its programs, and the SMB client, SMB.IFS: PING through each card, DHCP and
DNS, sockets with NETTEST, IPCONFIG, and NET USE with a share of the host's Samba, as M15's exit criteria ask.

## Setup

Build the uefi-debug preset. Start the host's private Samba with `tests/lemu/m15-network/start-samba.sh`: it shares
`build/uefi-debug/lemu/samba/share` on port 4445 as the user running it, with the password `Dos64Test!`. Start the `net`
variant with KVM: `tests/lemu/vms/run-vm.sh net -accel kvm -cpu host &` (`NIC_MODEL=e1000`, `e1000e` or `rtl8139` for
another card, `rocker` for QEMU's rocker switch with one port, which needs LEMU's QEMU: QEMU 11.0 and 11.1 give the CPU
each frame a byte early, its last byte lost), and wait for `DOS64: shell ready` on COM1. Without a `C:\DOS64\NET.CFG`
the card asks DHCP for its address. Type each command after the last has finished: keys typed while a program runs are
lost when the keyboard buffer fills.

## Steps

1. `DEVLOAD C:\DOS64\VIRTIO.SYS` (or `E1000.SYS`, `E1000E.SYS`, `RTL8139.SYS`, `ROCKER.SYS` for the card chosen):
   COM1 shows the card as `eth0` and `DHCP gave address 10.0.2.15, netmask 255.255.255.0, router 10.0.2.2`.
2. `IPCONFIG /ALL` shows the address, the mask, the gateway, the DHCP server 10.0.2.2, the DNS server 10.0.2.3 and
   when the lease ends. `IPCONFIG /RELEASE` leaves 0.0.0.0, and `IPCONFIG /RENEW` gets 10.0.2.15 again.
3. `PING 10.0.2.2`: four replies and the statistics. `PING -n 14 -l 1400 10.0.2.2` gets every reply (the RTL8139's
   receive ring wraps). `PING -n 2 -l 1473 10.0.2.2`, `-l 8000` and `-l 65500` get every reply, sent and answered in
   fragments, and `PING -l 65501 10.0.2.2` says the valid range is from 0 to 65500. `PING -n 2 -w 500 10.0.2.99`
   times out twice, and `PING -n 1 -i 1 8.8.8.8` says the TTL expired in transit. With the host online,
   `PING example.org` resolves the name and gets replies, and `PING nothing.invalid` cannot find the host.
4. With the host online, `C:\TESTS\NETTEST HTTP example.org` shows `HTTP/1.1 200 OK` and `C:\TESTS\NETTEST DNS 10.0.2.3
   example.org` its answers; both say `NETTEST: passed`. So does `C:\TESTS\NETTEST PORT`, which shows the two ports
   that DOS64 chose for stream sockets bound to port 0.
5. Before SMB.IFS is loaded, `NET USE X: \\10.0.2.100\share` says that the network client is not loaded.
   `DEVLOAD C:\DOS64\SMB.IFS` announces it; a second `DEVLOAD` of it loads nothing again and says it is loaded.
   `NET USE X: \\10.0.2.100\share Dos64Test! /USER:name`, with the host's user name: `The command completed
   successfully.` `DIR X:` shows `Long file name.txt`, `Sub Dir` and the share's free space; `TYPE "X:\Long file
   name.txt"` shows `Hello from Samba`. The aliases work too: `DIR X:\SUBDIR~1` lists `Sub Dir` with `inner.txt`, and
   `TYPE X:\LONGFI~1.TXT` shows `Hello from Samba`.
6. `COPY C:\COMMAND.COM "X:\A long copied name.com"`, `MD "X:\New dir"`, `COPY "X:\A long copied name.com" "X:\New
   dir\back.com"`, `COPY "X:\New dir\back.com" C:\BACK.COM`, then `FC /B C:\COMMAND.COM C:\BACK.COM` finds no
   differences; on the host, `cmp` finds the share's copy the same. `REN`, `DEL` and `RD` on X: work.
7. `NET USE` lists X:, and `NET USE X: /DELETE` disconnects it. `NET USE Y: \\10.0.2.100\share wrong /USER:name`
   gives error 65, `\\10.0.2.100\nothing` error 67, and `NET USE Q: \\10.0.2.99\share` error 53 after ten seconds.
   `NET USE * \\10.0.2.100\share Dos64Test! /USER:name` connects Z:.
8. `NET LOGON name Dos64Test!`, then `NET USE X: \\10.0.2.100\share` connects as that user. `NET CONFIG` shows it.
   `NET TIME \\10.0.2.100` shows the host's clock; `NET TIME \\10.0.2.100 /SET /YES` sets DOS64's to it, as `TIME`
   shows, even after starting QEMU with `-rtc base=2020-01-01T00:00:00`. `NET STOP` asks before disconnecting X: and
   keeps the user; `NET LOGOFF` disconnects every drive and forgets it. `NET HELP` and `NET HELP USE` show the syntax.
   `NET VIEW \\10.0.2.100` lists `share` as Disk, before and after NET LOGON. Logged on, `NET PASSWORD wrong
   New64Pass!` gives error 65; `NET PASSWORD`, answering the three questions, changes it, and `NET USE Y:
   \\10.0.2.100\share` then connects with the new password; `NET PASSWORD \\10.0.2.100 name New64Pass! Dos64Test!`
   changes it back.
9. `C:\TESTS\NETTEST PACKET 10.0.2.2` shows a channel address that differs from the card's in its fourth byte, and
   QEMU's answer, `52:55:0A:00:02:02`; `C:\TESTS\NETTEST PACKET 10.0.2.15` gets DOS64's own card's address from its
   stack. On E1000 and RTL8139 the log says `promiscuous on`, then `off`, and PING still works afterwards.
   `C:\TESTS\NETTEST LOOPBACK` with `127.0.0.1`, `localhost` and `10.0.2.15` says `NETTEST: passed`: DOS64 talks to
   itself over TCP and UDP. With no card's driver loaded, the first two and `PING 127.0.0.1` work too.
   `C:\TESTS\NETTEST MANY` says `300 connections at once`, then `NETTEST: passed`, as many times as it is run.
   `tests/lemu/m15-network/multicast.sh` runs by itself `NETTEST MULTICAST` with every emulated card: each says `ok`.
10. `C:\TESTS\PKTTEST` runs in the VDM: it finds the packet driver on INT 60h, shows its card address, and the
    answers of `52:55:0A:00:02:02` and of DOS64's card, then `PKTTEST: passed`.
    `C:\TESTS\NE2KTEST` does the same on the VDM's NE2000 card, which `NE2KTEST.VDM` turns on: `NE2KTEST: passed`.
11. USB network devices, through a Linux USB gadget passed to the VM: `sudo tests/lemu/m15-network/usb-gadget.sh up`
    (CDC-NCM; `FUNCTION=ecm` or `rndis` for the others), `sudo chmod 666` on the `/dev/bus/usb` node it names, then
    the `net` variant with `-device qemu-xhci,id=xhci -device usb-host,bus=xhci.0,vendorid=0x1d6b,productid=0x0104`
    added to QEMU's arguments. `DEVLOAD C:\DOS64\USBNET.SYS` takes the device as `eth0`, a `USB CDC-NCM network
    device`, and DHCP gives it an address from 192.168.77.50 to .60; `PING -l 1400 192.168.77.1` gets every reply.
    After `usb-gadget.sh unplug` the log says `unplugged: eth0 is gone`; after `usb-gadget.sh plug` (and the `chmod`
    again) the device comes back, gets DHCP again and answers PING. `usb-gadget.sh down` removes the gadget.
12. SMB1: a second Samba that speaks only NT LM 0.12, `SAMBA_DIR=$PWD/build/uefi-debug/lemu/samba1 SMB_PORT=4446
    SMB_MIN_PROTOCOL=NT1 SMB_MAX_PROTOCOL=NT1 tests/lemu/m15-network/start-samba.sh`, and the `net` variant started
    with `SMB_PORT=4446`. `NET USE X: \\10.0.2.100\share Dos64Test! /USER:name` connects, and COM1 says
    `dialect 0100`. Steps 5 and 6 work there the same: `DIR X:`, `TYPE`, `COPY` both ways with `FC /B` finding no
    differences, `MD`, `REN`, `DEL` and `RD`. `NET VIEW \\10.0.2.100` lists `share`.
13. Signing: a Samba that requires it, `SAMBA_DIR=$PWD/build/uefi-debug/lemu/samba-sign SMB_PORT=4447
    SMB_SIGNING=mandatory tests/lemu/m15-network/start-samba.sh`, with `SMB_MAX_PROTOCOL=SMB2_10` for SMB 2.1's
    HMAC-SHA256, or with step 12's SMB1 settings, and the `net` variant started with that `SMB_PORT`. NET USE, DIR,
    COPY both ways with FC finding no differences, DEL and NET VIEW work with each.
14. Encryption: a Samba with `SMB_ENCRYPT=required` (another `SAMBA_DIR` and `SMB_PORT`), and the `net` variant
    with that `SMB_PORT`: NET USE, DIR, COPY both ways with FC finding no differences and DEL work; NET VIEW is
    refused anonymously (error 65) and works after `NET LOGON name Dos64Test!`. Samba chooses SMB 3.1.1, and COM1 says
    `dialect 0311` and `encrypted (AES-128-GCM)`; with `server smb3 encryption algorithms = AES-128-CCM` added to its
    `smb.conf`, `encrypted (AES-128-CCM)`; with `SMB_MAX_PROTOCOL=SMB3_02`, `dialect 0302`.
15. TLS: `tests/lemu/m15-network/start-tls-server.sh` (its certificate is for `dos64test.local`, signed by a test CA
    of its own), and `C:\TESTS\TLSTEST 10.0.2.2:4443 /HOST:dos64test.local`: the certificate is refused, shown
    (subject, issuer, validity, SHA-256 fingerprint as `openssl x509 -fingerprint -sha256` gives it) and the user
    asked; `N` fails, `O` connects and the next run asks again, `A` connects and writes
    `C:\DOS64\CERTS\ACCEPTED.TXT`, after which `/ACCEPT:NO` connects without asking. Restarted with another
    `TLS_DIR` (a new certificate), the server is refused as "not the one accepted". With `ACCEPTED.TXT` deleted and
    the server's `testca.pem` copied into `C:\DOS64\CERTS`, it connects as trusted, `www.google.com` still does, and
    `/HOST:wrong.local` is refused for its name.
16. TELNET: `tests/lemu/m15-network/telnet-server.py` (127.0.0.1 port 2323, no shell), and `TELNET 10.0.2.2 2323`:
    the test screen says the terminal types `XTERM, VT100, ANSI` and the size, 80x25 (80x50 after
    `MODE CON LINES=50`); its 16 colours, bold, reverse, 256-colour green and true-colour yellow, box drawing in
    UTF-8 and DEC's set, `café ñ ½`, `?` for the euro, and the arrow and shades show; the cursor report is
    `\x1b[9;1R`. Keys come back as xterm sends them (`a`, `\x1b[A`, `\x1bOP`, `\x1b[15~`, `\x1b[24~`, `\x1b[3~`,
    `\x1b[Z` for Shift+Tab, `\x03` for Ctrl+C, `\x1bx` for Alt+X, `\x7f` for Backspace, `\r\n` for Enter), in
    the scrolling region below row 11. Ctrl+] and `STATUS` describe the connection, `QUIT` ends it, and Q makes the
    host end it, leaving its screen. `TELNET example.org 80`, then `HEAD / HTTP/1.0`, `Host: example.org` and an
    empty line, shows what is typed (no remote echo) and the server's headers.
    With a real TELNET server on the host for the test's length (inetutils' `telnetd`, started for each connection
    to 127.0.0.1 port 2323 by a small accepting script, as inetd would), the host says `TERM` is `xterm` and
    `stty size` is `25 80`; `ls --color`, htop (meters, colours, its function key bar, F10 to quit) and vim with
    syntax colouring show as on a terminal, and the shell's screen comes back after each.
17. FTP: `tests/lemu/m15-network/start-ftp-server.sh` (ProFTPD on 127.0.0.1: port 2121 plain and explicit FTPS,
    2990 implicit FTPS; user `dos64`, password `Dos64Test!`; a self-signed certificate for `dos64test.local`), and
    `FTP 10.0.2.2 2121`: AUTH TLS, the certificate shown and refused for its name and signer, `O` or `A` to accept
    it, then `PBSZ 0`, `PROT P` and `TLS: TLSv1.3`; the user and password log on. `dir` lists over a data connection
    that resumes the control connection's session (ProFTPD refuses others: "client did not reuse TLS session" in its
    `tls.log` otherwise). `binary`, `hash`, `get BIG.BIN` and `put BIG.BIN BIG2.BIN` give two files whose MD5s match
    on the host; `mkdir`, `cd`, `pwd`, `put` to a name in quotes with a space, `rename`, `delete`, `lcd`, `mget *.TXT`
    asking for each, `!TYPE HELLO.TXT`, `quote SYST`, `status` and `bye` work. With `A`, the next connection does not
    ask. A script of commands, `-s:S.TXT` (user, password, commands), runs them; `/FTPS ... 2990` asks about the
    certificate at the console, not from the script, and works; `N` refuses it with its reasons; `/NOTLS` goes
    without TLS. With `FTP_TLS_PROTOCOL=TLSv1.2`, TLS 1.2 sessions are resumed too.
18. SMB server: `tests/lemu/m15-network/make-server-ini.py SERVER.INI` writes a SERVER.INI (share `SHARE` of
    `C:\SHARE`, user `dos64`, password `Dos64Test!`); copy it to `C:\DOS64` and a file or two into `C:\SHARE`
    of a disk made by `tests/lemu/vms/make-disk.sh` (`mcopy -i disk.img@@1M ...`), and start the `net` variant with
    `DISK_IMAGE=disk.img NET_HOSTFWD=tcp:127.0.0.1:4450-:445`. `SERVER` says that DOS64 serves 1 share on port 445.
    From the host, `smbclient //127.0.0.1/SHARE -p 4450 -U 'dos64%Dos64Test!'` lists the share, with each of
    `--option='client max protocol=SMB2_02'` (and `SMB2_10`, `SMB3_00`, `SMB3_02`, `SMB3_11`, as min too); `put` and
    `get` of a 2 MB file give back the same MD5; `mkdir`, `cd`, `put` to a long name with spaces, `rename`,
    `allinfo` (its 8.3 alias), `del` and `rmdir` work. A wrong password, an unknown share and `-N` (a guest) are
    refused. With `FOR %I IN (1 2 3 4 5 6) DO COPY C:\SHARE\BIG.BIN C:\COPY%I.BIN` running in DOS64, three `get`
    and `put` from the host meanwhile give back the same MD5s, FC finds the copies equal, and CHKDSK finds no error.
    From Windows 11 24H2 or later, reached by SSH: `ssh -N -R 127.0.0.1:4450:127.0.0.1:4450 user@windows` lets it
    reach the forward, and in that machine's PowerShell (one session, as mappings belong to their logon)
    `New-SmbMapping -RemotePath \\127.0.0.1\SHARE -TcpPort 4450 -UserName 'DOS64\dos64' -Password 'Dos64Test!'`
    maps the share: `Get-SmbConnection` says dialect 3.1.1 and signed; `Copy-Item` both ways keeps `Get-FileHash`'s
    hashes; `New-Item -ItemType Directory`, `Set-Content`, `Rename-Item`, `IsReadOnly`, `robocopy` and
    `Remove-Item -Recurse` work.
19. SMB server encryption: SERVER.INI with a second share, `ENC=C:\ENC`, and `[encrypt]` `ENC=yes`. smbclient with
    `--option='client smb encrypt=required'` copies a 2 MB file to SHARE and back with the same MD5 in `SMB3_00`,
    `SMB3_02` and `SMB3_11`, and in `SMB3_11` with `client smb3 encryption algorithms=AES-128-CCM` too; `-d 10`
    shows "Encrypted SMB2 message" for each. ENC is encrypted for a client that does not ask, and refused with
    `ACCESS_DENIED` to `client max protocol=SMB2_10`, which can still use SHARE. From Windows, ENC, and SHARE mapped
    with `-RequirePrivacy $true`, show `Encrypted True` in `Get-SmbConnection` and copy both ways with the same
    hashes. With `encrypt=yes` under `[server]`, every session is encrypted, smbclient's and Windows' without asking,
    and an SMB 2.1 client is refused at its logon.
20. SMB server share listing: `smbclient -L //127.0.0.1 -p 4450 -U 'dos64%Dos64Test!'` lists SHARE with its remark,
    ENC and IPC$ ("Remote IPC"), with `client max protocol=SMB2_02` too; `rpcclient //127.0.0.1 --port=4450 -U ...`
    gives `srvinfo` (platform 500, version 10.0), `netshareenum 1` (NetrShareEnumSticky), `netsharegetinfo SHARE 1`,
    and `WERR_NERR_NETNAMENOTFOUND` for a missing share. From Windows, with IPC$ mapped by `New-SmbMapping
    -TcpPort 4450`, `net view \\127.0.0.1 /all` lists the three shares and their comments.
21. Unloading the SMB server: `SERVER /U` says that it is stopped and unloaded, and the kernel log
    `C:\DOS64\SERVER.EXE is unloaded`; `MEM /C > M.TXT` and `FIND /C "SERVER" M.TXT` count 1 before and 0 after; a
    client connected meanwhile is disconnected; the host's smbclient gets `NT_STATUS_CONNECTION_RESET`; `SERVER /U`
    again says that it is not running; `SERVER` starts again on the same port and serves.
22. NET and the SMB server: `NET STOP SERVER` says that the Server service is not started; `NET START SERVER` that
    it is starting and was started successfully, and the host's smbclient lists the share; a second `NET START
    SERVER` that it has already been started; `NET STOP SERVER` that it is stopping and was stopped successfully, and
    smbclient's connection is reset; `NET STOP FOO` that FOO is not a service. With SERVER.INI renamed away,
    `NET START SERVER` shows SERVER's reason and that the service could not be started.
23. NET SHARE: before the server runs, it says that the Server service is not started. After `NET START SERVER`,
    `NET SHARE DOCS=C:\DOCS /REMARK:"My documents"` shares DOCS, which `NET SHARE` lists, `NET SHARE DOCS` details,
    and smbclient lists and reads; sharing DOCS again gives error 2118, `C:\NOPE` 2116, `BAD/NAME` 1215, removing
    NONE 2310. `NET SHARE SECRET=C:\DOCS /ENCRYPT` refuses an SMB 2.1 client. `NET SHARE DOCS /DELETE`, with a client
    connected to DOCS, gives that client `NT_STATUS_NETWORK_NAME_DELETED`. `TYPE C:\DOS64\SERVER.INI` shows SECRET
    added, DOCS and its remark gone and the rest as it was; after `NET STOP SERVER` and `NET START SERVER`, `NET SHARE`
    lists SHARE and SECRET.
24. NET USER: before the server runs, it says that the Server service is not started. After `NET START SERVER`,
    `NET USER alice Secret1 /ADD` adds alice, whom `NET USER` lists beside dos64 and `NET USER alice` shows, and
    smbclient logs on as `alice%Secret1` but not with a wrong password. `NET USER alice *`, typing NewPass2 twice
    (not shown), changes it: Secret1 is refused and NewPass2 taken; typing two different passwords gives error 2245.
    `NET USER dos64 x /ADD` gives 2224, `NET USER bob y` 2221, `NET USER bad/name x /ADD` 1315. `NET USER alice
    /DELETE`, with alice connected, refuses her next request and her new logons, and SERVER.INI's `[users]` keeps
    dos64 alone.
25. TCP's loss recovery: `tests/lemu/m15-network/loss-relay.py` drops TCP segments with data at random, with the
    share given (`0.01` for 1%), and times each way. Two DOS64s on disks of their own, each with a NET.CFG of a fixed
    address (192.168.50.1 and .2, mask 255.255.255.0) and the second with step 18's SERVER.INI and a 16 MB
    `C:\SHARE\BIG.BIN`, started with the `-netdev dgram` arguments its comment gives and
    different MAC addresses: `SERVER` on the second; `NET USE X: \\192.168.50.2\SHARE Dos64Test! /USER:dos64` on
    the first, then `COPY X:\BIG.BIN C:\` and `COPY C:\BIG.BIN X:\A.BIN`, which `FC /B` finds equal. Or one DOS64
    on user networking through the relay's `redirect` mode, and `WGET -q -O NUL --post-file=C:\BIG.BIN
    http://10.0.2.2:<port>/post` to an HTTP server on the host. Both finish, and only about what was lost goes
    again: the relay's count of bytes is the file's and the lost segments'.
26. `vm-power quit`, and stop Samba with `pkill -f build/uefi-debug/lemu/samba`, which ends its spoolss workers too,
    the TLS server with `pkill -f s_server`, the TELNET server with `pkill -f telnet-server.py`, and ProFTPD with
    `kill "$(cat build/uefi-debug/lemu/ftp/proftpd.pid)"`.

## Expected result

Each card answers PING, DHCP and DNS work, NETTEST passes, and the share's files are read, written, renamed and
removed with their long names, and found by their 8.3 aliases. The NET commands log on and off and set the clock, and
packet channels reach the wire and DOS64's own stack, from DOS64's programs and through the VDM's packet driver.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`: the servers' folders, their logs
aside, and the disk of step 18. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh samba samba1 samba-sign ftp tls disk.img
```