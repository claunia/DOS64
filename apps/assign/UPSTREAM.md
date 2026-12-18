# ASSIGN

DOS64's ASSIGN is written from scratch, not ported from FreeDOS ASSIGN, which stays resident and hooks DOS's
interrupts to change the drive in each request; DOS64 keeps the assignments in the kernel and ASSIGN asks for them
through its own calls (D177), so none of the FreeDOS code would have remained (roadmap, FreeDOS-based programs, step 4).

Its syntax, its listing and its messages follow MS-DOS's ASSIGN: `ASSIGN x=y [...]`, the colons and blanks around `=`
optional, `ASSIGN /STATUS` to list the drives assigned, and `ASSIGN` alone to end every assignment.