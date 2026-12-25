# M31: AFP servers

The servers of AFP.IFS's scenarios, and how each was prepared: a Netatalk volume of the host, run without root; Windows
2000 Server's and Windows Server 2003's Services for Macintosh, and Mac OS 9.1's File Sharing in Japanese, Spanish and
Italian, in VMs of the user's beside DOS64's; then DOS64's steps with AFP.IFS against each (below, "DOS64's steps").

None of these is part of DOS64. `afptool.py`, a small AFP client written for these scenarios from Apple's AFP
Programming Guide and Reference and the DSI specification, checks each server from the host: DSI, FPGetSrvrInfo, every
logon method below, Microsoft's too, the volumes, a folder's names, and a file's data fork, resource fork and Finder
information. It needs PyCryptodome (DES and CAST-128), which `/usr/bin/python3` has here.

| Server                              | AFP          | Logon methods                                  | Guest address  |
|-------------------------------------|--------------|------------------------------------------------|----------------|
| Netatalk 4.6.2, on the host         | 2.2, 3.0-3.4 | DHX2, DHCAST128, 2-Way Randnum, Randnum,       | 10.0.2.110:548 |
|                                     |              | Cleartxt Passwrd, No User Authent              |                |
| Windows 2000 Server SP4, Spanish    | 2.0-2.2      | Microsoft V1.0, MS2.0, Randnum Exchange        | 10.0.2.111:548 |
| Windows Server 2003 Std., Spanish   | 2.0-2.2      | Microsoft V1.0, MS2.0, MS3.0, Randnum Exchange | 10.0.2.112:548 |
| Mac OS 9.1 File Sharing, ja, es, it | 2.x          | see below                                      | 10.0.2.113-115 |

Both Windows servers also take 2-Way Randnum exchange, which they do not list.

The guest reaches each server through run-vm.sh's `NET_GUESTFWD`: each connection to the address gets a netcat to the
host's port, which is afpd's own or the VM's forward of its port 548.

```sh
NET_GUESTFWD="$(tests/lemu/m31-afp/serve.sh guestfwd) $(tests/lemu/m31-afp/start-vm.sh guestfwd)"
```

## Netatalk, without root

`serve.sh build` clones Netatalk 4.6.2 (GPL-2.0-or-later) into `build/afp-servers` (`AFP_TOOLS`) and builds it with
Meson, without PAM, Spotlight, Zeroconf, ACLs, quotas, Kerberos, LDAP and printing, its CNID databases in SQLite (in
afpd itself, without cnid_metad), its AFP test suite included; and `fakeid.so` from `fakeid.c`. The tools: Meson,
Ninja, Clang, libgcrypt, libevent, iniparser, SQLite and OpenSSL's command (for the users' password hashes).

`serve.sh start` runs afpd as the user, on 127.0.0.1 port 10548 (`AFP_PORT`):

- **A user namespace of one user.** afpd runs in `unshare -r -m`: the host's user is root there. Its own `/etc/passwd`,
  `/etc/group` and `/etc/shadow` are bound over the system's in the namespace's mount namespace, so `getpwnam` and
  `getspnam` find the scenario's users, and the shadow file's SHA-512 hashes are what Cleartxt Passwrd, DHCAST128 and
  DHX2 check passwords against (uams_passwd, uams_dhx_passwd and uams_dhx2_passwd). PAM is left out: it cannot check
  another user's password without root.
- **Pretended changes of user.** afpd refuses root's logons and becomes the user who logged on with `seteuid`, which a
  namespace of one user cannot do. `fakeid.so`, preloaded into afpd, remembers the ids asked for and reports them back,
  and leaves files with the owner they have. Every file is therefore the host user's, as afpd's root's; the users read
  and write them by their modes, so the volumes' files are made world-writable and the volumes' `file perm` and
  `directory perm` keep new ones so.
- **Randnum's passwords.** Randnum exchange and 2-Way Randnum exchange (uams_randnum) take the passwords from
  `afppasswd`, which `afppasswd -r` writes in the namespace, DES-encrypted with the key beside it. They are 8
  characters at most.

| User  | Password | Used for                                     |
|-------|----------|----------------------------------------------|
| alice | Alice123 | every method; a user of group `users`        |
| bob   | Bob4567  | another user of the same group               |
|       |          | No User Authent, as `nobody`                 |

Three volumes:

- **Netatalk** is `content.py`'s folder (`AFP_VOLUME`, by default `build/uefi-debug/lemu/afp/volume`): `Long file
  name.txt`, `Sub Dir\inner.txt`, `A name longer than thirty-one characters.txt`, `Café crème.txt`, `日本語.txt`,
  `Русский.txt`, `Case\Name.txt` and `Case\NAME.TXT`, `Deep\Level 1\...\Level 8\deep.txt`, `large.bin` (3,000,000
  bytes), `Many\Entry number 001.txt` to `300.txt`, `empty.txt` and `Empty dir`, all dated 2026-12-24 12:00:00 UTC.
  AFP 3 gives every name in UTF-8. AFP 2.2 gives them in the volume's Macintosh encoding, Mac Roman (afp.conf's `mac
  charset`): names it cannot hold, and names longer than 31 characters, come mangled, such as `???#14.txt` and `A
  name longer than thirt#1A.txt`.
- **Mac** holds `Mac file.txt`, whose resource fork (4,096 bytes) and Finder information (type `TEXT`, creator `ttxt`)
  afptool.py sets when the volume is made. Netatalk keeps Finder information in the extended attribute
  `user.org.netatalk.Metadata` and resource forks in AppleDouble files, `._Mac file.txt`, beside the file; `serve.sh
  nad Mac "ls -l"` shows them with Netatalk's `nad` (Netatalk 4's name for the `ad` tool of earlier versions).

```sh
tests/lemu/m31-afp/serve.sh build
tests/lemu/m31-afp/serve.sh start
tests/lemu/m31-afp/serve.sh check        # every logon method, the volumes, the Mac file's metadata
tests/lemu/m31-afp/serve.sh nad Mac "ls -l"
tests/lemu/m31-afp/serve.sh stop
```

afpd's files (configuration, users, CNID databases, `afpd.log`, pid) go in `build/uefi-debug/lemu/afp` (`AFP_DIR`).
Netatalk's own clients check it as well: `afp_logintest -h 127.0.0.1 -p 10548 -u alice -w Alice123` (DSI, guest and
cleartext logons) and `afp_spectest -h 127.0.0.1 -p 10548 -u alice -w Alice123 -s Netatalk -A dhx2 -f TESTSET`, from
`build/afp-servers/netatalk/bin`.

```sh
a="/usr/bin/python3 -I tests/lemu/m31-afp/afptool.py"
$a status 127.0.0.1:10548
$a ls 127.0.0.1:10548 dhx2 alice Alice123 Netatalk "Sub Dir"
$a cat 127.0.0.1:10548 randnum bob Bob4567 Netatalk "Long file name.txt"
$a put 127.0.0.1:10548 dhx alice Alice123 Netatalk "New file.bin" some-host-file
$a getmeta 127.0.0.1:10548 dhx2 alice Alice123 Mac "Mac file.txt"
AFP_VERSION=AFP2.2 $a ls 127.0.0.1:10548 2wayrandnum alice Alice123 Netatalk
```
## The VMs: Services for Macintosh and Mac OS 9.1

The servers in VMs come from the user's preinstalled VMs in `/mnt/VMs/external/QEMU` and the user's media dumps; the
originals are never changed. Everything is in `/mnt/datos2/dos64/afp-vms` (`AFP_VMS`), outside the repository:

| Path                          | What it is                                                                         |
|-------------------------------|------------------------------------------------------------------------------------|
| `base/<VM name>/`             | the original VMs, unpacked from their `.7z` and `.qcow2.xz` and made read-only     |
| `w2000/disk.qcow2`            | Windows 2000 Server SP4 (Spanish), prepared; an overlay of `base/`'s `work.qcow2`  |
| `w2003/disk.qcow2`            | Windows Server 2003 Standard (Spanish), prepared; an overlay of `base/`'s disk     |
| `macos91/host.qcow2`          | the English Mac OS 9.1 VM, an overlay, that installed the three below              |
| `macos91/macos91-ja.qcow2`    | Mac OS 9.1 Japanese, installed from the Developer CD Series March 2001 Disk 2      |
| `macos91/macos91-es.qcow2`    | Mac OS 9.1 Spanish, from Disk 3                                                    |
| `macos91/macos91-it.qcow2`    | Mac OS 9.1 Italian, from Disk 1                                                    |
| `logs/`                       | the VMs' QEMU logs                                                                 |

`start-vm.sh VM` starts one in LEMU (`w2000`, `w2003`, `macos91-ja`, `macos91-es`, `macos91-it`), with its port 548
forwarded to the host's 127.0.0.1:15481 to 15485, or from `AFP_VM_PORT` on, so that two agents' VMs do not take each
other's ports (QEMU fails to start when its port is taken, and the port then answers with the other's VM). By default a
run starts from the prepared disk and forgets what it wrote (QEMU's `-snapshot`): `WRITE=1` keeps it. `start-vm.sh
guestfwd` prints the guest's addresses for run-vm.sh's `NET_GUESTFWD`. The Windows VMs run on LEMU's
`qemu-system-x86_64` with KVM, the Macintoshes on LEMU's `build/qemu-system-ppc`, machine `mac99`, 512 MiB.

```sh
tests/lemu/m31-afp/start-vm.sh w2003
a="/usr/bin/python3 -I tests/lemu/m31-afp/afptool.py"
$a status 127.0.0.1:15482
$a ls 127.0.0.1:15482 randnum macuser Mac12345 DOS64
```

### Windows 2000 Server and Windows Server 2003

Both log on as `Administrador` without a password (Ctrl+Alt+Del, Enter). Their keyboards are Spanish: LEMU's
`type-text` with `layout: es` types everything but the characters AltGr gives (`\`, `|`, `@`), which come out as
nothing or as other keys; press `ctrl-alt-grave_accent` for `\` and `ctrl-alt-1` for `|` with the `key` tool, and
dead keys for accents (`apostrophe`, `e` gives é; `bracket_left`, `e` gives è).

- **Services for Macintosh.** Windows 2000 Server had File Server for Macintosh installed and running already, with
  AFP over TCP. Windows Server 2003 had its files in `system32` but not the service: Add or Remove Windows Components
  (`sysocmgr /i:C:\WINDOWS\inf\sysoc.inf`) → Other Network File and Print Services → Details → File Services for
  Macintosh installed it without asking for the CD. No Windows Server media is in the user's dumps (only Windows .NET
  Server 2003 Enterprise RC1 and RC2, in English, under `/mnt/dumps/PC/Operating Systems`); none was needed.
- **Windows Server 2003's clock.** Its activation's grace period started on 2010-03-18 and lasts 60 days; at today's
  date it refuses every logon until activated. `start-vm.sh` gives it `-rtc base=2010-03-20T12:00:00,clock=vm`, so its
  files are dated March 2010. Its disk also lacks `WZCSvc.dll`, so `ipconfig` fails and a service fails at start-up
  (a dialog to dismiss); the network works.
- **The volume and the user.** On each, from `cmd`: `net user macuser Mac12345 /add`, `net accounts
  /maxpwage:unlimited`, `mkdir C:\DOS64VOL`, `macfile volume /add /name:DOS64 /path:C:\DOS64VOL` (on NTFS: a folder
  of a FAT volume is refused with error 123), and in it `Long file name.txt` ("Hello from SFM", "Hello from SFM
  2003"), `Café crème.txt` and `Sub Dir`. The Microsoft UAM Volume is there too, as Services for Macintosh makes it.
- **The logon methods.** Computer Management → Shared Folders → (right-click) Configure File Server for Macintosh →
  Enable authentication: "Apple Encrypted or Microsoft" (Cifrado de Apple o Microsoft). It needs the passwords kept
  with reversible encryption: Local Security Policy → Account Policies → Password Policy → Store passwords using
  reversible encryption: Enabled; then `gpupdate /force` (Windows Server 2003) and `net user macuser Mac12345` again,
  so the password is stored so. The servers then offer Microsoft V1.0, MS2.0 (and MS3.0 on 2003) and Randnum
  Exchange, and take 2-Way Randnum exchange too, unlisted. The other choices: Microsoft only (the default), Apple
  Clear Text, Apple Encrypted, Apple Clear Text or Microsoft.
- **Shutting down.** Windows 2000 hibernates on QEMU's power button: shut it down from the Start menu (Win+D,
  Alt+F4, Enter). Windows Server 2003: `shutdown -s -t 0 -d p:4:1`.

### Mac OS 9.1 in Japanese, Spanish and Italian

The Developer CD Series March 2001 System Software Volume II's three discs (Aaru images, which LEMU's QEMU opens with
`format=aaruformat`) are bootable Mac OS 9.1 install CDs. Each language was installed into a fresh 2 GiB qcow2 from the
English Mac OS 9.1 VM, `start-vm.sh macos91-install ja|es|it` with `WRITE=1`, which gives the English system first,
the empty disk second and the disc third:

1. The disc's Utilities folder → Drive Setup → the disk `<not initialized>` (ATA bus 0, ID 1) → Initialize →
   Initialize: one Mac OS Extended volume, "名称未設定", "sin título" or "senza titolo".
2. The disc's Mac OS Install → Continue → Destination Disk: the new volume (a pop-up menu: press and hold) → Select →
   Continue → Continue → Agree → Start. The Spanish and Italian installs finish without a fault; the Japanese one,
   run from an English system, could not install Apple Remote Access and Mac OS Runtime for Java (Next Step skips
   each), which File Sharing does not need.
3. Special → Shut Down. Restart hangs on a black screen under QEMU's `mac99`: always shut down, then start again.
   A shutdown sometimes stalls on the desktop ("the command cannot be completed, Shut Down was already chosen"):
   pressing and releasing the application menu, at the right of the menu bar, lets it finish.

Then each disk boots alone (`start-vm.sh macos91-ja`), and its Mac OS Setup Assistant runs: name `macuser`, computer
name `macuser のコンピュータ` (Japanese) or the assistant's default, password `Mac12345`, a shared folder ("Yes"),
`macuser の共有ファイル` on the desktop. Then Control Panels → File Sharing: Start, and "Enable File Sharing clients
to connect over TCP/IP" checked; TCP/IP is already DHCP on Ethernet (QEMU's sungem, 10.0.2.15). The server then
offers AFP 1.1 to 2.2 and No User Authent, Cleartxt passwrd, Randnum exchange and 2-Way Randnum exchange: `macuser`
sees the whole disk as a volume, a guest the shared folder. The Japanese one gives every name in Mac Japanese
(`AFP_ENCODING=shift_jis` for afptool.py).

- **macos91-ja**: computer `macuser のコンピュータ`, the owner's volume `名称未設定`, the guest's `macuser の共有ファイル`,
  holding `Long file name.txt` and `日本語のファイル.txt`.
- **macos91-es**: computer `macuser`, the owner's volume `sin título`, the guest's `macuser (carpeta compartida`,
  holding `Long file name.txt`, `Café crème.txt` and `Año nuevo.txt`.
- **macos91-it**: computer `macuser (computer)`, the owner's volume `senza titolo`, the guest's `macuser (cartella
  condivisa`, holding `Long file name.txt` and `Città già più.txt`.

AFP 2 cuts volume names at 27 characters, as the guests' show. The shared folder is the desktop's: the owner reaches
it as `Desktop Folder/macuser (...)` on the disk's volume. Each file holds "Hello from Mac OS 9.1" and a carriage
return, 22 bytes, written with afptool.py.

Driving the Macintoshes: the mouse is relative and Mac OS accelerates it, so a move lands tens of pixels off. Before
every click, LEMU's `pointer-locate`, then a small relative `mouse-move` to correct, then the click without
coordinates. Menus need press and hold (`mouse-button` down, moves, up). In the Japanese system, Cmd+Space switches
Kotoeri to roman input before typing names and passwords. Finder type-selects icons by name. A `screenshot` with
`pointer: true` crashed LEMU's `qemu-system-ppc` once ("double free or corruption"), and the disk it was writing
needed its Users & Groups Data File removed from the Preferences folder.

## DOS64's steps: AFP.IFS

AFP.IFS against Netatalk, then against Services for Macintosh and Mac OS 9.1's File Sharing. The servers above run
(here with `AFP_VM_PORT=15581` for the Windows VMs, as another agent's took 15481 and 15482), and a disk of DOS64 has
`COUNTRY=081` in its CONFIG.SYS, so that `CHCP` takes 850 and 932:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/m31-afp/serve.sh start
AFP_VM_PORT=15581 VM_NAME=m31-afpifs-w2000 tests/lemu/m31-afp/start-vm.sh w2000
AFP_VM_PORT=15581 VM_NAME=m31-afpifs-w2003 tests/lemu/m31-afp/start-vm.sh w2003
for l in ja es it; do VM_NAME=m31-afpifs-$l tests/lemu/m31-afp/start-vm.sh macos91-$l; done
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-afpifs.img
printf 'FILES=40\r\nCOUNTRY=081\r\n' > CONFIG.SYS
mcopy -o -i build/uefi-debug/lemu/m31-afpifs.img@@1M CONFIG.SYS ::/CONFIG.SYS
NET_GUESTFWD="10.0.2.110:548-10548 10.0.2.111:548-15581 10.0.2.112:548-15582 10.0.2.113:548-15483"
NET_GUESTFWD="$NET_GUESTFWD 10.0.2.114:548-15484 10.0.2.115:548-15485"
DISK_IMAGE=build/uefi-debug/lemu/m31-afpifs.img NET_GUESTFWD="$NET_GUESTFWD" \
    LEMU_QEMU=$HOME/Development/lemu/build-x86_64/qemu-system-x86_64 tests/lemu/vms/run-vm.sh net -name m31-afpifs &
```

`serial-expect` `shell ready` from cursor 0; type each group of commands with `type-text`, after `CLS`, and read the
console with the debug monitor's `screen` command (`serial-write` `screen\r`); its dump shows bytes past ASCII as dots,
which a `screenshot` shows as they are.

### Netatalk

1. **No client.** `NET USE X: afp://alice;AUTH=DHX2@10.0.2.110/Netatalk Alice123`: `Error 280: The AFP client is not
   loaded`. `DEVLOAD C:\DOS64\VIRTIO.SYS`, `DEVLOAD C:\DOS64\AFP.IFS` (`AFP.IFS: drives of AFP volumes, AFP 2.1 to
   3.3, for NET USE X: server:volume`); `NET CONFIG` lists `Redirector  AFP.IFS: AFP 2.1 to 3.3, over TCP`.
2. **The URL, DHX2.** The same NET USE; `NET USE` lists `OK  X:  afp://alice;AUTH=DHX2@10.0.2.110/Netatalk`; COM1
   `afp: X: is ..., AFP3.3, DHX2 as alice`. `DIR X:\`: volume `Netatalk`, the five folders, `A name longer than
   thirty-one characters.txt`, `Café crème.txt` (Netatalk's decomposed name, composed), `large.bin` of 3,000,000 bytes,
   `Long file name.txt` of 20, the Japanese and Russian names as `???.txt` in code page 437, every one 12-24-2026 12:00.
   `DIR X:\Many | FIND "bytes"`: 300 files.
3. **Copies.** `TYPE "X:\Long file name.txt"` (`Hello from Netatalk`), `TYPE "X:\Sub Dir\inner.txt"`; `COPY
   C:\COMMAND.COM "X:\A long copied name.com"`, back to `C:\BACK.COM`, `FC /B`: no differences; `COPY X:\large.bin
   C:\` (3,000,000 bytes); `XCOPY X:\Deep C:\DEEP /S /E /I` (deep.txt eight levels down), `XCOPY C:\EFI X:\EFI /S /E
   /I` and `FC /B` of BOOTX64.EFI: no differences.
4. **Names and attributes.** `MD "X:\New folder"`, `REN "X:\A long copied name.com" "Renamed command.com"`, `MOVE` it
   into the folder, `DIR /B` shows it; `ATTRIB +R` gives `R__A_`; `DEL` of it says `Can't delete`, `ECHO x>` over it
   `Cannot create`; `ATTRIB -R`, `DEL`, `RD "X:\New folder"`.
5. **The resource fork kept.** `NET USE M: 10.0.2.110:Mac Alice123 /USER:alice`, `ECHO Rewritten by DOS64> "M:\Mac
   file.txt"`, `TYPE` shows it. On the host: `serve.sh nad Mac "ls -l"` still `TEXT ttxt`, and `afptool.py getmeta ...
   Mac "Mac file.txt"` gives type `TEXT`, creator `ttxt`, the resource fork's 4,096 bytes with the same MD5,
   `2bcd3c4de20c918e19fab5c36249c70d`; the data fork is 20 bytes.
6. **Locks and sharing.** `ECHO hello world from a shared file> X:\SHARE.TXT`; `C:\TESTS\HOLDTEST X:\SHARE.TXT 42 0 10
   C:\TESTS\HOLDTEST X:\SHARE.TXT 42 0 10`: `open 5`, `read 10`, `lock 0`, then `open 6`, `read -33`, `lock -33`;
   `HOLDTEST X:\SHARE.TXT 12 0 0 C:\TESTS\HOLDTEST X:\SHARE.TXT 40 0 0`: the second `open -32`; `... 42 0 10 ... 42 20
   5`: the second's lock elsewhere `lock 0`.
7. **The volume password.** `NET USE L: afp://alice@10.0.2.110/Locked Alice123`: `Password for volume Locked:`; a wrong
   one gives `Error 86: The volume's password is not correct.`, `Vol12345` connects, `TYPE L:\Secret.txt`.
8. **The guest, NET LOGON, NET VIEW, NET TIME, NET PASSWORD.** `NET USE G: 10.0.2.110:Netatalk` (COM1 `as a guest`),
   `DIR G:\Case` lists `Name.txt` and `NAME.TXT`. After a restart, `NET LOGON alice Alice123` and `NET USE X:
   10.0.2.110:Netatalk`: COM1 `DHX2 as alice`. `NET VIEW afp://10.0.2.110` lists `Locked` (`Has a volume password`),
   `Mac` and `Netatalk`; `NET TIME afp://10.0.2.110` the host's UTC time. `NET PASSWORD
   afp://bob;AUTH=Randnum%%20exchange@10.0.2.110 bob Bob4567 Bob9999`, then back from Bob9999 to Bob4567: both
   `completed successfully`. `DIR \\10.0.2.110\Netatalk` is refused: UNC names are SMB's.
9. **Reconnection.** `serve.sh stop` and `start` while X: is connected: the next `TYPE "X:\Long file name.txt"` works,
   COM1 `afp: 10.0.2.110 shuts down in 0 minutes` (afpd's attention) and `... connected again`.

### Services for Macintosh and Mac OS 9.1

`NLSFUNC`, `CHCP 850`:

1. **Windows 2000 Server, Randnum Exchange.** `NET USE V: 10.0.2.111:DOS64 Mac12345 /USER:macuser`, `DIR V:\`: `Sub
   Dir`, `Café crème.txt`, `Long file name.txt`. `COPY C:\COMMAND.COM "V:\Copia de command.com"` and `FC /B` against
   it: no differences; `XCOPY C:\EFI "V:\Carpeta EFI" /S /E /I`.
2. **Windows Server 2003.** `NET USE W: afp://macuser@10.0.2.112/DOS64 Mac12345`; the same names; `XCOPY C:\EFI
   "W:\Carpeta EFI" /S /E /I`, `FC /B` of BOOTX64.EFI there, `XCOPY "W:\Carpeta EFI" C:\EFIW /S /E /I` and `FC /B`: no
   differences. Its files show today's date, as its clock is set back to 2010 and its offset taken away.
   **Microsoft's UAMs.** Since AFP.IFS knows them, the two NET USE above log on with MS2.0 (Windows 2000) and MS3.0
   (Windows Server 2003), as COM1 says (`AFP2.2, MS3.0 as macuser`); `NET USE M:
   afp://macuser;AUTH=Microsoft%%20V1.0@10.0.2.112/DOS64 Mac12345` and `TYPE "M:\Long file name.txt"` use Microsoft
   V1.0; `NET PASSWORD afp://macuser@10.0.2.112 macuser Mac12345 Mac67890` and back, and the same on 10.0.2.111,
   complete successfully (COM1: `with MS3.0: changed`, `with MS2.0: changed`); `COPY C:\COMMAND.COM V:\MSUAM.COM`,
   `FC /B`: no differences.
3. **Mac OS 9.1, Spanish.** `NET USE S: afp://macuser@10.0.2.114/sin%%20t%%C3%%ADtulo Mac12345` (the owner's disk,
   volume `sin título`), `NET USE G: afp://10.0.2.114/macuser%%20(carpeta%%20compartida` (the guest's folder): `DIR
   G:\` shows `Año nuevo.txt`, `Café crème.txt`, `Long file name.txt`; `DIR S:\Not*` `Noticias de última hora` (a file
   of a resource fork alone, size 0). `XCOPY C:\EFI "G:\Carpeta EFI" /S /E /I` and `FC /B`: no differences; `XCOPY G:\
   C:\MACES /S /E /I` copies the three names to FAT's long names.
4. **Mac OS 9.1, Italian.** `NET USE I: afp://10.0.2.115/macuser%%20(cartella%%20condivisa`: `DIR I:\` shows `Città già
   più.txt`.
5. **Mac OS 9.1, Japanese.** `CHCP 932`, `NET USE J:
   afp://10.0.2.113/macuser%%20%%E3%%81%%AE%%E5%%85%%B1%%E6%%9C%%89%%E3%%83%%95%%E3%%82%%A1%%E3%%82%%A4%%E3%%83%%AB`
   (`macuser の共有ファイル`): `DIR J:\` shows the volume `macuser の共有ファイル` and `日本語のファイル.txt`, from Mac
   Japanese.

Then `vm-power quit` each VM, `serve.sh stop`, and `tests/lemu/vms/clean.sh`.

Expected result: AFP.IFS loads by DEVLOAD and attaches Netatalk's volumes with DHX2, its guest and NET LOGON's user, by
both forms of names; long names, aliases and attributes show; copies come back the same both ways; a rewritten file
keeps its resource fork and Finder information; DOS64's programs meet each other's sharing modes and locks; a volume's
own password is asked for; and the AFP 2 servers' names show in the code page's Macintosh encoding.

## Microsoft's UAMs: the clients that captured them

The Macintosh clients are unpacked in `base/`: Mac OS 7.6.1 and 8.1 on LEMU's `build-q800/qemu-system-m68k` (`-M q800
-bios Quadra800.rom`, the PRAM as an `if=mtd` drive and the disk on SCSI ID 1, as their `run.sh` says), Mac OS 9.2.2
and Mac OS X 10.2.8 on `build/qemu-system-ppc -M mac99`. Microsoft's UAM needs a PowerPC, so the captures were Mac OS
9.2.2's. `start-vm.sh mac922` and `osx1028` start the two PowerPC clients with the servers at their usual addresses:
QEMU's user network sends each connection to 10.0.2.111:548 or 10.0.2.112:548 through a netcat to the host's forward
of that server's port, so no bridge and no root are needed, and `CAPTURE=file.pcap` keeps every frame of the client's
card, its AFP sessions included. Both servers must be running.

```sh
tests/lemu/m31-afp/start-vm.sh w2000
tests/lemu/m31-afp/start-vm.sh w2003
CAPTURE=/tmp/msuam.pcap WRITE=1 tests/lemu/m31-afp/start-vm.sh mac922
tshark -r /tmp/msuam.pcap -Y afp
```

- **mac922** (`mac922/disk.qcow2`, an overlay of `base/`'s disk) runs with `-M mac99,via=pmu`: its USB mouse goes
  where LEMU's pointer tools put it (slowly: a count moves 0.15 pixels), where the default machine's ADB mouse jumps.
  Restart hangs on a black screen under QEMU: always Special → Shut Down, which ends QEMU, and start it again; a disk
  run with `-snapshot` therefore cannot keep a UAM, which is loaded only at start-up.
- **Installing Microsoft's UAM**: Chooser → AppleShare → Server IP Address → `10.0.2.111`, `macuser` and `Mac12345`
  with Encrypted Password (Randnum), the Microsoft UAM Volume; its MS UAM Installer fails on this English system
  (error -35 or -120), so `MS UAM para AppleShare 3.8:Carpeta AppleShare:MS UAM 5.0` is dragged into the System
  Folder's AppleShare Folder (which the first AppleShare connection creates), then Shut Down and start again. Chooser
  then asks "Select a log on method": Apple Standard UAMs or Microsoft Authentication V5.0, whose dialog logs on (with
  MS2.0 on both servers) and changes passwords. Windows Server 2003's UAM 5.0.11 ("Microsoft Authentication V5.0
  (v2)", the one that knows MS3.0) is not offered by AppleShare Client 3.9.2 when installed the same way. The prepared
  disk has 5.0.11 in the AppleShare Folder and 5.0.4, renamed "AppleShare UAM", in the Trash: to capture again, drag
  it back into the AppleShare Folder and start again.
- **osx1028**: Mac OS X 10.2.8's client offers no method these servers share (`mount_afp` ends with -5002 after
  FPGetSrvrInfo), and neither server's volume has Microsoft's UAM for Mac OS X. Its Terminal opens with Cmd+Shift+A,
  `Utilities`, Cmd+O, `Terminal`, Cmd+O; the PMU's USB tablet does not move its pointer.

`afptool.py`'s `ms1`, `ms2` and `ms3` log on with Microsoft V1.0, MS2.0 and MS3.0, and `passwd` changes a password with
them (Microsoft V1.0's change is refused by both servers):

```sh
a="/usr/bin/python3 -I tests/lemu/m31-afp/afptool.py"
$a ls 127.0.0.1:15482 ms3 macuser Mac12345 DOS64
$a passwd 127.0.0.1:15481 ms2 macuser Mac12345 Mac67890
$a passwd 127.0.0.1:15481 ms2 macuser Mac67890 Mac12345
```