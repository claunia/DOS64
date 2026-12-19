# SMARTDRV

DOS64's SMARTDRV is written from scratch: FreeDOS has no SMARTDRV, and its disk cache, LBAcache, is a resident 16-bit
program that hooks the BIOS's disk calls. DOS64's disk cache is the kernel's (D188), so SMARTDRV only shows and changes
its settings (D189) and stays nowhere in memory (D190).

Its syntax, switches and status table follow MS-DOS 6.22's SMARTDRV: drives with `+` and `-`, `/X`, `/U`, `/C`, `/R`,
`/F`, `/N`, `/S`, `/V`, `/Q` and the cache size in KB. `/L`, the size while Windows runs, `/E:` and `/B:` are accepted,
as DOS64 has nothing for them to set.