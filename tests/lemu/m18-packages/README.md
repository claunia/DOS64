# M18: packages

PKG's scenario runs in the disk variant, `tests/lemu/vms/run-vm.sh disk`, with a second disk holding a repository:
a FAT image with `\PACKAGES`, holding `DOS64.PKG` and `DEMOS.PKG` from `<build>/packages` and two FreeDOS packages
(`debug.zip`, `cpidos.zip`, as FreeDOS's repositories have them), indexed and signed with a test key by `mkpkg index
--directory <dir> --key test.pem` (`mkpkg key` makes the key), attached with `EXTRA="-drive
if=none,id=r,format=raw,file=repo.img -device ide-hd,drive=r,bus=ahci.2"`; it is D:.

1. **An untrusted signature.** `PKG LIST /AVAILABLE` says repository D's signature does not verify with a key of
   `\DOS64\PKGKEYS`, and offers nothing, with `/UNSIGNED` too.
2. **Trusting the key.** With the test key's public half copied to `C:\DOS64\PKGKEYS\TEST.PEM` (`mcopy` into a disk made
   by `tests/lemu/vms/make-disk.sh`, started with `DISK_IMAGE`), `PKG LIST /AVAILABLE` lists CPIDOS 3.0a, DEBUG 2.51,
   DEMOS and DOS64; `PKG SEARCH editing` finds DEBUG; `PKG INFO DEMOS` shows its licenses, that it is available from D
   and that it depends on DOS64.
3. **Installing what a package needs.** `PKG INSTALL DEMOS` lists DOS64 then DEMOS and asks; `Y` installs both, DOS64's
   files, as the image has them already, taken as its own.
4. **FreeDOS.** `PKG INSTALL DEBUG /Y` installs it in `C:\FREEDOS`; `PKG LIST` lists DOS64, DEMOS and DEBUG; `PKG
   OWNER C:\FREEDOS\BIN\DEBUG.COM C:\DOS64\EDIT.EXE C:\AUTOEXEC.BAT` gives DEBUG, DOS64 and no package; `PKG VERIFY
   DEBUG DEMOS` finds both as installed.
5. **Removing.** `PKG REMOVE DOS64` says DOS64 can be upgraded but not removed. After `ECHO changed>
   C:\DEMOS\README.TXT`, `PKG REMOVE DEBUG DEMOS /Y` removes both, keeping `C:\DEMOS\README.TXT` and saying so;
   `C:\FREEDOS` is gone, and `C:\DEMOS` holds only README.TXT.

6. **Upgrading DOS64.** With a repository of DOS64 0.1.1 (`mkpkg build --version 0.1.1`) and the loader stripped with
   `llvm-objcopy --strip-debug` copied over the boot disk's `\EFI\BOOT\BOOTX64.EFI` on its EFI System partition,
   `PKG INSTALL DOS64 /Y` says the loader on the EFI System partition is updated and names the boot entry; on the host,
   the partition's loader is the build's. `PKG INSTALL DOS64 /Y /FORCE` installs it again and says the loader is up to
   date. `SYS E:` onto a disk with a FAT partition and an empty EFI System partition formats it and writes the loader.

7. **A network repository.** With the network variant's card (`DEVLOAD C:\DOS64\VIRTIO.SYS`) and the repository's
   directory served on the host with Range support at port 8765, a partial `debug.zip` of 40000 bytes put in
   `C:\DOS64\PKGCACHE\NET`: `PKG REPO ADD NET http://10.0.2.2:8765/`, `PKG UPDATE` (NET: 4 packages, signed),
   `PKG INSTALL DEBUG /Y` resumes the download from byte 40000 (the server's log) and installs it, adding
   `PATH %PATH%;C:\FREEDOS\BIN` to `C:\AUTOEXEC.BAT`; `PATH` shows `C:\DOS64` alone; `PKG REMOVE DEBUG /Y` takes the
   line out, and the file, left empty, goes. With `cpidos.zip`'s signature copied over `debug.zip.SIG` and
   `cpidos.zip.SIG` deleted: `PKG INSTALL DEBUG /Y` says its signature does not verify and installs nothing, with
   `/UNSIGNED` too; `PKG INSTALL CPIDOS /Y` says it is not signed; with `debug.zip.SIG` put back, DEBUG installs.
8. **DOS64's repository.** Without PKG.INI and with the network up, `PKG UPDATE` lists DOS64's own repository,
   `https://claunia.com/dos64/packages`, signed, with its packages; `PKG INSTALL TREE /Y` installs FreeDOS's TREE,
   and `C:\FREEDOS\BIN\TREE C:\DEMOS` draws C:\DEMOS's directories in the VDM.
9. **FreeDOS's repositories and packages' files.** With `debug.zip` and its `.SIG` and `cpidos.zip` copied to `C:\`:
   `PKG INSTALL C:\DEBUG.ZIP /Y` installs DEBUG 2.51; `PKG INSTALL C:\CPIDOS.ZIP /Y` says it is not signed, and installs
   it with `/UNSIGNED`. `PKG REPO ADD FDBASE https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/
   repositories/1.3/base` (one word), then `PKG UPDATE` says FreeDOS's repositories are used only with `/UNSIGNED`; `PKG
   UPDATE /UNSIGNED` lists FDBASE with 57 packages. Without DOS64's repository, `PKG INSTALL CHOICE /UNSIGNED /Y`
   installs it from FDBASE, its size shown as `?`, and `C:\FREEDOS\BIN\CHOICE /C:YN Works` asks. `PKG REPO ADD FD
   http://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/fdnpkg.cfg` adds FD-BASE to FD-UTIL, 14
   repositories; with `PKG REPO ADD DOS64 https://claunia.com/dos64/packages` after them, `PKG UPDATE /UNSIGNED` lists
   all 16, `PKG INFO CHOICE DEBUG /UNSIGNED` gives CHOICE 4.4a from FDBASE, the first of the four with that version, and
   DEBUG 2.51 from DOS64, newer than FreeDOS's 2.50; `PKG LIST /AVAILABLE /UNSIGNED` lists CHOICE once.

10. **The USB image.** `dos64-usb.img` on a USB flash drive, with a blank 2 GB disk on AHCI and fresh firmware
    variables (`tests/lemu/vms/run-vm.sh install-usb`), shows the start-up menu, `Start live demonstration` chosen,
    counting down from 10, and the log says `the [MENU] menu shows 2 items, choosing LIVE in 10 s`. Live, after the ten
    seconds, the prompt follows `Type SETUP to install DOS64 on this computer`; `PKG LIST` lists DEMOS, DOCS, DOS64, SDK
    and TESTS, and `DIR C:\ /B | SORT` lists `PACKAGES` among the root's files. The DVD, `dos64-dvd.iso`
    (`install-dvd`), shows the same menu, and Enter starts it live: RAMDRIVE.SYS makes D:, `ECHO %TEMP% %TMP%` shows
    `D:\ D:\`, `DIR C:\ /B | SORT` works, `ECHO x > C:\X.TXT` and `COPY C:\CONFIG.SYS C:\C2.SYS` cannot create their
    files, and `ECHO hello > D:\H.TXT` and `TYPE D:\H.TXT` work; with the SDK, `CLANG -o HELLO.EXE HELLO.C` builds
    `\DEV\SAMPLES\HELLO.C`, copied to D:, which runs.
11. **SETUP from packages.** From the live USB image, `SETUP`: with one other disk, Setup goes from its welcome to
    where DOS64 goes on disk 1 (QEMU HARDDISK), the stick not offered; the settings propose a GPT, FAT32, all the room,
    DOS64, DEMOS, DOCS and SDK and the first boot entry, and Y installs DOS64; its last screen asks to remove the DVD
    or the USB stick, and says CONFIGURE runs first. Started from that disk alone (`installed`), CONFIGURE shows its
    categories; Esc twice leaves it with `CONFIGURE: nothing was changed`, after which `C:\AUTOEXEC.BAT` holds
    `@ECHO OFF` alone and `C:\1STBOOT` is gone; `PKG LIST` lists DOS64, DEMOS, DOCS and SDK. `REBOOT` starts DOS64 to
    the prompt, without CONFIGURE. The same from the DVD, `SETUP` at its live prompt, installs DOS64 from the disc; at
    its first start, Ctrl+End and Write in CONFIGURE say `CONFIGURE: nothing changes`, and leave the same AUTOEXEC.BAT.
12. **PKG's screens.** From `dos64-usb.img` on AHCI (`disk`), started live, `PKG` opens its screens: the groups (All,
    Installed, Upgrades, Marked, Demos, Documentation, System, Development), the five packages, every one installed and
    available from C, and the one chosen described. File, Repositories lists C, signed, `C:\PACKAGES`.

## Expected result

PKG does what the scenario says, with the messages it gives.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`: the repository, the blank disk SETUP
installed on, and the disk of step 2. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh repo.img install.img <the disk>
```