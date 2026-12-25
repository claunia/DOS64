# M32: VMware's shared folders

Checks VMHGFS.IFS in a VMware virtual machine: LEMU's QEMU has no HGFS server (its `vmport` device answers a few
backdoor commands, not the guest RPC's MESSAGE), so this scenario runs DOS64 in VMware Workstation or Player itself,
driven by `vmrun`, rather than in LEMU.

`vmware.sh` makes a virtual machine of its own, `m32-vmhgfs`, in a scratch directory (by default
`build/<preset>/vmware/m32-vmhgfs`): a FAT disk of DOS64 made by `tests/lemu/vms/make-disk.sh`, converted to a VMDK,
whose `AUTOEXEC.BAT` calls `VMHGFS.BAT`; UEFI firmware without Secure Boot; no network card; COM1 to `com1.log`; and a
folder of the scratch directory, `share`, shared as `m32`, writable. It starts the machine without a window
(`vmrun -T ws start ... nogui`), waits for DOS64 to switch it off, and checks COM1's transcript and the folder.

`VMHGFS.BAT`, on DOS64:

1. `DEVLOAD C:\DOS64\VMHGFS.IFS`, `NET CONFIG`, `NET VIEW .host:`.
2. `NET USE V: .host:/m32` and `NET USE W: .host:/`, then `NET USE`.
3. `DIR`, `DIR /S /B`, `TYPE` of a long name.
4. `COPY` from the host and to it, `XCOPY /S /E` of a tree from the host and back to it under another name.
5. `MD`, `COPY`, `REN`, `DIR`, `DEL` and `RD` of a long-named folder; `MD` of one that stays.
6. `ATTRIB +R` of a file, which takes the host's write permissions.
7. The host's root as `W:`: `DIR W:\` and `TYPE W:\m32\RO.TXT`.
8. VMware's URL form: `NET VIEW vmware://`, `NET USE U: vmware://m32/Tree`, `DIR /B U:\`, `NET USE U: /DELETE`.
9. `NET USE V: /DELETE`, `NET USE W: /DELETE`.

The host's side then checks: the share listed by NET VIEW, the host's text read, the file copied to the host equal to
`VMHGFS.IFS`, the tree copied back equal to the original (`diff -r`), the folder made, renamed into and removed gone
and the kept one there, `RO.TXT` without write permission, and the root's drive reading the share's file. After a pass
the machine and its folder are deleted, unless `KEEP=1`.

VMware's kernel module `vmmon` must be loaded (`sudo modprobe vmmon`, or VMware's own service); `vmnet` is not
needed, as the machine has no network card. `VMRUN_T=player` runs it with VMware Player's `vmrun`.