# JOIN

DOS64's JOIN is written from scratch, not ported from FreeDOS JOIN (part of SWSUBST, as SUBST is), which joins a
drive by changing the entries of DOS's current directory structure (CDS) in memory; DOS64 keeps its joins in the
kernel and JOIN asks for them through its own calls (D178), so none of the FreeDOS code would have remained (roadmap,
FreeDOS-based programs, step 4).

Its syntax, its listing and its messages follow MS-DOS's JOIN: `JOIN drive1: [drive2:]path`, the directory made when
it is not there and refused when it is not empty, `JOIN drive1: /D` and `JOIN` alone to list the drives joined.