# M18: packages

PKG's scenario runs in the disk variant, `tests/lemu/vms/run-vm.sh disk`, with a second disk holding a repository:
a FAT image with `\PACKAGES`, holding `DOS64.PKG` and `DEMOS.PKG` from `<build>/packages` and two FreeDOS packages
(`debug.zip`, `cpidos.zip`, as FreeDOS's repositories have them), indexed and signed with a test key by `mkpkg index
--directory <dir> --key test.pem` (`mkpkg key` makes the key), attached with `EXTRA="-drive
if=none,id=r,format=raw,file=repo.img -device ide-hd,drive=r,bus=ahci.2"`; it is D:.

1. **An untrusted signature.** `PKG LIST /AVAILABLE` says repository D's signature does not verify with a key of
   `\DOS64\PKGKEYS`, and offers nothing, with `/UNSIGNED` too.
2. **Trusting the key.** With the test key's public half copied to `C:\DOS64\PKGKEYS\TEST.PEM` (`mcopy` into the
   image), `PKG LIST /AVAILABLE` lists CPIDOS 3.0a, DEBUG 2.51, DEMOS and DOS64; `PKG SEARCH editing` finds DEBUG;
   `PKG INFO DEMOS` shows its licenses, that it is available from D and that it depends on DOS64.
3. **Installing what a package needs.** `PKG INSTALL DEMOS` lists DOS64 then DEMOS and asks; `Y` installs both, DOS64's
   files, as the image has them already, taken as its own.
4. **FreeDOS.** `PKG INSTALL DEBUG /Y` installs it in `C:\FREEDOS`; `PKG LIST` lists DOS64, DEMOS and DEBUG; `PKG
   OWNER C:\FREEDOS\BIN\DEBUG.COM C:\DOS64\EDIT.EXE C:\AUTOEXEC.BAT` gives DEBUG, DOS64 and no package; `PKG VERIFY
   DEBUG DEMOS` finds both as installed.
5. **Removing.** `PKG REMOVE DOS64` says DOS64 can be upgraded but not removed. After `ECHO changed>
   C:\DEMOS\README.TXT`, `PKG REMOVE DEBUG DEMOS /Y` removes both, keeping `C:\DEMOS\README.TXT` and saying so;
   `C:\FREEDOS` is gone, and `C:\DEMOS` holds only README.TXT.

6. **Upgrading DOS64.** With a repository of DOS64 0.1.1 (`mkpkg build --version 0.1.1`) and the floppy build's
   stripped loader copied over the boot disk's `\EFI\BOOT\BOOTX64.EFI` on its EFI System partition, `PKG INSTALL
   DOS64 /Y` says the loader on the EFI System partition is updated and names the boot entry; on the host, the
   partition's loader is the build's. `PKG INSTALL DOS64 /Y /FORCE` installs it again and says the loader is up to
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

10. **The USB images.** `dos64-usb-installer.img` on a USB flash drive (`-device qemu-xhci,id=x -drive
    if=none,id=u0,format=raw,file=usb.img -device usb-storage,bus=x.0,drive=u0,bootindex=0`), with a blank disk on
    AHCI and fresh firmware variables, boots to SETUP's welcome; after F3, `PKG LIST` lists DOS64 alone, `PKG LIST
    /AVAILABLE` DEMOS, DOS64 (installed), SDK and TESTS, and `PKG REPO` repository C, `C:\PACKAGES`, signed.
    `dos64-usb-live.img` boots to the prompt; `PKG LIST` lists DEMOS, DOS64, SDK and TESTS, `PKG VERIFY` finds each
    as installed, and `C:\DOS64\LICENSES` holds their licenses.
11. **SETUP from packages.** From `dos64-usb-installer.img` on the USB flash drive and a blank 2 GB disk on AHCI,
    SETUP's components list DOS64 (always), DOS64 demos, DOS64 SDK and DOS64 test programs, unchosen, each with its
    size; with disk 1 erased and the settings as proposed, Setup shows its slides about DOS64 over the yellow bar
    and the file it writes in the status bar, and ends with DOS64 installed. Started from that disk with the stick
    still in, `PKG LIST` lists DOS64, DEMOS and SDK, `PKG VERIFY DOS64 DEMOS` finds them as installed, and `PKG
    INSTALL TESTS /Y` installs the tests from the stick's `D:\PACKAGES`.
12. **PKG's screens.** From `dos64-usb-installer.img`, after F3 leaves SETUP, `PKG` opens its screens: the groups
    (All, Installed, Upgrades, Marked, Demos, System, Development), the four packages with DOS64 installed, and the
    one chosen described. Typing `test` leaves TESTS alone; Esc clears the search; Space marks DEMOS and TESTS (+),
    F9 asks and applies them, the bar filling as each installs, and the log says both are done; the list then shows
    them installed. Space on TESTS marks it to remove (-), F9 removes it. File, Repositories lists C:\PACKAGES,
    signed, and Add asks for a name and a location.

## Expected result

PKG does what the scenario says, with the messages it gives.