# M21: WGET

Checks WGET, GNU Wget ported to DOS64's API (D256): its connections on DOS64's sockets, peeking with `dos64_peek()`
(D260), and its files on DOS64's calls.

## Setup

Build the uefi-debug preset. A copy of `dos64.img` gets a `CONFIG.SYS` with `DEVICE=C:\DOS64\VIRTIO.SYS`,
`C:\DOS64\WGET.INI` with `user_agent = DOS64-INI-TEST`, and an `AUTOEXEC.BAT` that runs the checks, their output and
exit codes sent to AUX, then `REBOOT /P`; QEMU runs it with KVM, `-netdev user,id=net0 -device
virtio-net-pci,netdev=net0` and COM1 to a file. On the host, `python3 -m http.server 8088 --bind 127.0.0.1` serves a
directory with `A.LOG` (288894 bytes) and `docs/`: `index.html` linking `a.txt` (dated 2020), `b.txt`, `c.zip`,
`sub/d.txt` and `e%3Af.txt`, the file `e:f.txt`. `tests/lemu/m15-network/start-ftp-server.sh` serves `FTP.TXT`, its
`proftpd.conf` given `MasqueradeAddress 10.0.2.2` beside `PassivePorts`, so that passive mode's address is one the
guest reaches through QEMU's NAT. The guest reaches the host at 10.0.2.2. From `C:\WG`:

## WGET over HTTP and FTP

1. `WGET http://10.0.2.2:8088/A.LOG` saves all 288894 bytes, about 16 MB/s, with the server's date, exit code 0;
   `http://10.0.2.2:8088/NONE.TXT` says `ERROR 404: File not found.`, exit code 8; a refused port, exit code 4;
   `-T 2 -t 1` of an address nobody answers says `failed: Connection timed out.`, exit code 4.
2. `WGET -nv -r -np -l 2 -A *.txt http://10.0.2.2:8088/docs/` makes `10.0.2.2+8088\docs` with `a.txt`, `b.txt`,
   `e%3Af.txt` and `sub\d.txt`, and not `c.zip`; `index.html` is fetched to follow its links and deleted. `-A *.TXT
   -X /docs/sub` leaves `sub` out; `-R "*.zip,index.html"` keeps `index.html.tmp`, as Linux's wget does.
3. `WGET -N` of `a.txt` a second time fetches nothing; `-c -O PART.LOG` over a part of `A.LOG` gives the whole file,
   which FC finds the same (Python's server ignores ranges, so it is fetched again); `-q -O -` writes `beta`, and
   `-q -O - ... > PIPE.LOG` of `A.LOG` is byte for byte the file; `-i` of a file of two URLs fetches both.
4. `WGET -nv ftp://dos64:Dos64Test!@10.0.2.2:2121/FTP.TXT` saves `FTP.TXT`; the server's root gives the HTML of its
   listing; `--use-askpass=C:\ASK.BAT` with `ftp://dos64@...`, a batch file that echoes the password, logs in, and
   leaves no temporary file.
5. `WGET -b` says `Output will be written to 'wget-log'.`, which holds the whole download's messages; `-d` writes the
   request and the answer, the request with `User-Agent: DOS64-INI-TEST` from WGET.INI.

Last run on 2026-12-20, in QEMU: as written.