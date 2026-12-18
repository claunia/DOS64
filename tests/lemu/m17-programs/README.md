# M17: the remaining MS-DOS, PC-DOS and DR-DOS programs

Each program's scenario runs in the disk variant, `tests/lemu/vms/run-vm.sh disk`, unless it says otherwise.

## ASSIGN

1. **Assigning.** `ASSIGN Q=C`, then `ASSIGN /STATUS`: `Original Q: set to C:`. `DIR Q:\DOS64\A*.EXE` lists C:'s
   files under `Volume in drive Q is DOS64`.
2. **Its letter current.** `Q:` makes the prompt `Q:\>`; `CD \DOS64` and `CD` show `Q:\DOS64`; `C:` then `CD` show
   `C:\DOS64`, the same directory.
3. **The disk utilities refuse it.** `LABEL Q: FOO`, `CHKDSK Q:`, `FORMAT Q: /Q /AUTOTEST` and `SYS Q:` each say
   they cannot work on a SUBSTed or ASSIGNed drive; `VOL C:` still shows C:'s label.
4. **Errors.** `ASSIGN Q=Q` and `ASSIGN Q=Z` (no Z: drive) say `Invalid drive specification`.
5. **Ending.** `Q:`, then `ASSIGN`: the prompt is `C:\DOS64>`, and `ASSIGN /STATUS` lists nothing.

## Expected result

Each program does what its scenario says, with the messages it gives.