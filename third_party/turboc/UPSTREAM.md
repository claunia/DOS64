# Turbo C 2.01

Borland's C compiler for DOS, with its integrated environment, command line compiler, linker, librarian, run-time
libraries and examples. DOS64 ships it in `C:\DEMOS\TC` as a demo of the VDM (D094).

| Item         | Value
|--------------|-------
| Package      | Turbo C 2.01 (1989-05-11), its three disks from Borland's Antique Software museum (`tc201.zip`)
| Origin       | https://archive.org/download/tc201_202512/tc201.zip (MD5 `840998ad3c2eebec11fb5045089dfb19`)
| Copyright    | Borland International, now Embarcadero Technologies
| Distribution | With DOS64 by permission of the copyright holder (D094)
| Imported     | 2026-12-17

The `Disk1`, `Disk2` and `Disk3` folders are the package's contents, unmodified. `unpacked/` holds the contents of
the four ARC archives on `Disk1`, which INSTALL unpacks, unpacked with `arc x` so that the build needs no ARC tool:

- `unpacked/BGI`: the BGI graphics drivers and fonts, BGIOBJ and BGIDEMO.C, from `Disk1/BGI.ARC`.
- `unpacked/EXAMPLES`: examples of mixing Turbo C with Turbo Pascal and Turbo Prolog, from `Disk1/EXAMPLES.ARC`.
- `unpacked/MCALC`: the MicroCalc spreadsheet example, from `Disk1/MCALC.ARC`.
- `unpacked/STARTUP`: the startup code's sources, from `Disk1/STARTUP.ARC`.