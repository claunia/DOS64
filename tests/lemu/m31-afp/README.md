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