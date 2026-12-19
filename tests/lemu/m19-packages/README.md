# M19: packages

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

## Expected result

PKG does what the scenario says, with the messages it gives.