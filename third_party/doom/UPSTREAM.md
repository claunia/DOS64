# DOOM shareware 1.9

The shareware episode of id Software's DOOM, "Knee-Deep in the Dead", version 1.9. DOS64 ships it in `C:\DEMOS\DOOM`
as a demo of the VDM (D368).

| Item         | Value
|--------------|-------
| Package      | DOOM 1.9 shareware (1995-02-01), id Software's `doom19s.zip`
| Origin       | https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/doom/doom19s.zip
| MD5          | `244d181457c9be5f28b91b488e67e042`
| SHA-256      | `cacf0142b31ca1af00796b4a0339e07992ac5f21bc3f81e7532fe1b5e1b486e6`
| Copyright    | id Software, 1993-1995
| License      | id Software's shareware terms: free copies, no charge
| Distribution | With DOS64, free of charge
| Imported     | 2026-12-23

The origin is id Software's FTP site, `ftp.idsoftware.com`, as GWDG mirrors it.

`doom19s.zip` holds an installer: `INSTALL.BAT` runs `DEICE.EXE`, which joins `DOOMS_19.1` and `DOOMS_19.2` into the
self-extracting archive `DOOMS_19.EXE`, runs it to unpack the game, deletes it, and starts `SETUP`. The files here are
the 20 that archive holds, read with 7-Zip and unmodified, as the installer leaves them before `SETUP` writes its
settings: `DOOM.EXE`, `DOOM1.WAD`, `SETUP.EXE`, the network and modem programs (`IPXSETUP.EXE`, `SERSETUP.EXE`,
`DM.EXE`, `DWANGO.EXE` and their files), the DOOM FAQ (`DMFAQ66A.TXT` to `DMFAQ66D.TXT`), `README.TXT`, `HELPME.TXT`
and `ORDER.FRM`. `DOOM1.WAD`'s SHA-256 is `1d7d43be501e67d927e415e0b8f3e29c3bf33075e859721816f652a526cac771`.

The license: the shareware version is made to be copied and given away free of charge, as its installer says
("SHAREWARE VERSION", "PLEASE DISTRIBUTE!!!", in `DOOMS_19.DAT`), and John Carmack confirmed in 1999: "The DOOM
shareware wad is freely distributable."