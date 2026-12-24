# M21: NTP and the time zone

NTP.EXE (D254) and the kernel's clock with IANA's time zones (D255). A disk made by `tests/lemu/vms/make-disk.sh` with a
`CONFIG.SYS` of the step's, started in LEMU's QEMU with a virtio card on QEMU's user network:

    qemu-system-x86_64 -name dos64-ntp -machine q35 -m 512 -display none <the firmware's two pflash drives> \
        -serial file:ntp-serial.log -device ahci,id=ahci -drive if=none,id=disk0,format=raw,file=ntp.img \
        -device ide-hd,drive=disk0,bus=ahci.0 -netdev user,id=net0 -device virtio-net-pci,netdev=net0

and `DEVLOAD C:\DOS64\VIRTIO.SYS` at the prompt. `tests/lemu/m21-ntp/sntpd.py <seconds>` is a time server on the
host, which the guest reaches as `10.0.2.2:1123`, giving the UTC second it is started with.

1. **The zone, and a wrong one.** `CONFIG.SYS` with `TZ=Europe/Madrid` and `TIMEZONE=Nowhere/Atlantis`: the log says
   `time zone Europe/Madrid, CET, UTC+60 min; the RTC holds local time`, then that Nowhere/Atlantis is no zone in
   `C:\DOS64\ZONEINFO` and `Error in CONFIG.SYS line 2`. `SET TZ` shows `CET-1CEST,M3.5.0,M10.5.0/3`.
2. **Summer time ends by itself.** With `sntpd.py` started for 2026-10-25 00:59:50 UTC just before it is asked,
   `NTP 10.0.2.2:1123` says `Clock set to 2026-10-25 02:59:5x CEST`; `TIME /T` some seconds later gives 2:59:5x,
   then, past 01:00 UTC, 2:00:xx, and the log says `CET: the RTC moves from UTC+120 to UTC+60 min`.
3. **An RTC in UTC.** `CONFIG.SYS` with `RTC=UTC`, `TZ=America/New_York` and `RTC=SOMETIMES`, QEMU's RTC started at
   2026-07-04 16:00 UTC (`-rtc base=2026-07-04T16:00:00`): the log says the RTC holds UTC, and `Error in CONFIG.SYS
   line 3`; `TIME /T` gives 12:00, New York's summer time.
4. **Resident.** With `TZ=Europe/Madrid` and `sntpd.py` started at the host's time: `NTP 10.0.2.2:1123 /R:1` sets the
   clock and says it is resident, setting it every minute; `NTP 10.0.2.2:1123 /R` again says it is already resident.
   After a minute `NTP /S` says it was last set less than a minute ago from 10.0.2.2, and the log has a second
   `clock set from`; `NTP /U` unloads it, and `NTP /S` then says it is not resident.
5. **Public servers.** With no server named, `NTP` asks NTP.INI's, the NTP Pool's first, through QEMU's network, and
   sets the clock from one of them.
6. **Programs' time (D257).** `CONFIG.SYS` with `TZ=Europe/Madrid` and `RTC=UTC`: `C:\TESTS\TIMETEST` says the
   zone is Europe/Madrid, CET, offset 3600, and `TIMETEST: passed`, its time(), localtime(), gmtime() and mktime()
   agreeing with the kernel and its fixed times of 2026 right; `TIME /T` gives UTC plus an hour.
7. **Files' times in UTC.** With `TZ=Europe/Lisbon` and `RTC=UTC`, and files copied in with `mcopy -m` from a host in
   that zone: `GZIP -k BIG.TXT` writes the header time gzip on Linux writes for it; SERVER, with `VIRTIO.SYS`, a share
   and the host forward of the network scenario, gives smbclient a file of 08:08 summer time as 07:08 UTC; with
   `SMB.IFS` and the host's Samba, `NET USE` and `DIR` list a file Samba keeps at 07:08 UTC at 8:08.

Last run on 2026-12-20, in LEMU's QEMU: as written.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh ntp.img
```