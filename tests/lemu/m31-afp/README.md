# M31: AFP servers

The servers of AFP.IFS's scenarios, and how each was prepared: a Netatalk volume of the host, run without root; Windows
2000 Server's and Windows Server 2003's Services for Macintosh, and Mac OS 9.1's File Sharing in Japanese, Spanish and
Italian, in VMs of the user's beside DOS64's. DOS64's own steps come with AFP.IFS.

None of these is part of DOS64. `afptool.py`, a small AFP client written for these scenarios from Apple's AFP
Programming Guide and Reference and the DSI specification, checks each server from the host: DSI, FPGetSrvrInfo, every
logon method below but Microsoft's, the volumes, a folder's names, and a file's data fork, resource fork and Finder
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

Two volumes:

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
forwarded to the host's 127.0.0.1:15481 to 15485. By default a run starts from the prepared disk and forgets what it
wrote (QEMU's `-snapshot`): `WRITE=1` keeps it. `start-vm.sh guestfwd` prints the guest's addresses for run-vm.sh's
`NET_GUESTFWD`. The Windows VMs run on LEMU's `qemu-system-x86_64` with KVM, the Macintoshes on LEMU's
`build/qemu-system-ppc`, machine `mac99`, 512 MiB.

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

## Microsoft's UAMs: what is still to do

The Macintosh clients for the captures are unpacked in `base/` and boot in LEMU straight from there with `-snapshot`
(checked to the Finder): Mac OS 7.6.1 and 8.1 on LEMU's `build-q800/qemu-system-m68k` (`-M q800 -bios
Quadra800.rom`, the PRAM as an `if=mtd` drive and the disk on SCSI ID 1, as their `run.sh` says), Mac OS 9.2.2 and Mac
OS X 10.2.8 on `build/qemu-system-ppc -M mac99`. Mac OS 9.1 (`base/Mac OS 9.1`) is the English one above. Mac OS X
10.3.9 and 10.4.11 are not unpacked yet (10.4.11 is 5.5 GB).

Capturing Microsoft's UAM logons needs a Macintosh client with the Microsoft UAM (from the server's Microsoft UAM
Volume) talking to a Services for Macintosh server. `start-vm.sh`'s `LAN=1` gives each VM a second card on one QEMU
multicast network (230.0.0.1:15400) for that, and `CAPTURE=file.pcap` keeps every frame of the VM's first card;
neither has been tried with a Macintosh client yet, and the guests' addresses on that network are still to be set by
hand.