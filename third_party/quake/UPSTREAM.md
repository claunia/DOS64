# Quake shareware 1.06

The shareware episode of id Software's Quake, "Dimension of the Doomed", version 1.06. DOS64 ships it in
`C:\DEMOS\QUAKE` as a demo of the VDM (D368).

| Item         | Value
|--------------|-------
| Package      | Quake 1.06 shareware (1996-10-01), id Software's `quake106.zip`
| Origin       | https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake/quake106.zip
| MD5          | `8cee4d03ee092909fdb6a4f84f0c1357`
| SHA-256      | `ec6c9d34b1ae0252ac0066045b6611a7919c2a0d78a3a66d9387a8f597553239`
| Copyright    | id Software, 1996
| License      | id Software's shareware end user license, `SLICNSE.TXT`
| Distribution | With DOS64, free of charge, the Software as a whole, with `SLICNSE.TXT`
| Imported     | 2026-12-23

The origin is id Software's FTP site, `ftp.idsoftware.com`, as GWDG mirrors it.

`quake106.zip` holds an installer: `INSTALL.BAT` runs `DEICE.EXE`, which turns `RESOURCE.1` into the self-extracting
LHA archive `RESOURCE.EXE`, runs it to unpack the game, deletes it and starts Quake. The files here are the 16 that
archive holds, read with 7-Zip and unmodified, as the installer leaves them: `QUAKE.EXE`, `ID1/PAK0.PAK`,
`CWSDPMI.EXE`, the Windows 95 and network files (`Q95.BAT`, `QLAUNCH.EXE`, `QUAKEUDP.DLL`, `GENVXD.DLL`,
`MGENVXD.VXD`, `PDIPX.COM`), and the documents `README.TXT`, `READV106.TXT`, `TECHINFO.TXT`, `HELP.TXT`, `ORDER.TXT`,
`LICINFO.TXT` and `SLICNSE.TXT`. `PAK0.PAK`'s SHA-256 is
`35a9c55e5e5a284a159ad2a62e0e8def23d829561fe2f54eb402dbc0a9a946af`.

The license: sections 6 and 7 of `SLICNSE.TXT` let the end user distribute the Software as a whole, free of charge
only, and make copies to give to others, with the license accompanying the Software at all times. DOS64 ships it so,
by the user's decision (D368).

## CWSDPMI

`CWSDPMI.EXE` is Charles W. Sandmann's DPMI host, `CWSDPMI V0.90+ (r1)` of 1995, which Quake starts when no other DPMI
host runs. CWSDPMI's source is available from its author, at http://sandmann.dotster.com/cwsdpmi/ (`csdpmi7s.zip`,
release 7, the current one), and from DJGPP's archive:
https://www.delorie.com/pub/djgpp/current/v2misc/csdpmi7s.zip. The source of release 1 itself is no longer
published; the oldest DJGPP keeps is release 3's: https://www.delorie.com/pub/djgpp/deleted/v2misc/csdpmi3s.zip.