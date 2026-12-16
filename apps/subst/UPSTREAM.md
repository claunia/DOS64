# SUBST

DOS64's SUBST is written from scratch, not ported from FreeDOS SUBST (SWSUBST), which makes and removes SUBST drives
by changing the entries of DOS's current directory structure (CDS) in memory; DOS64 keeps its drives in the kernel and
SUBST asks for them through its own calls (D044), so none of the FreeDOS code would have remained (roadmap,
FreeDOS-based programs, step 4).

Its syntax, listing and messages follow MS-DOS's SUBST: `SUBST drive1: [drive2:]path`, `SUBST drive1: /D` and
`SUBST` alone to list the SUBST drives.