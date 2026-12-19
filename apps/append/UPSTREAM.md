# APPEND

DOS64's APPEND is written from scratch, not ported from FreeDOS APPEND, which stays resident and hooks DOS's
interrupts to try each directory when a file is not found; DOS64's kernel keeps the list and opens through it, and
APPEND sets it through its own calls (D179), so none of the FreeDOS code would have remained (roadmap, FreeDOS-based
programs, step 4).

Its syntax and messages follow MS-DOS's APPEND: a list of directories separated by `;`, `APPEND ;` to empty it,
`APPEND` alone to show it as `APPEND=...` or `No Append`, `/X[:ON|:OFF]`, `/PATH:ON|/PATH:OFF` and `/E`. With `/E`,
MS-DOS's APPEND changed the shell's APPEND variable when given a list; DOS64's programs cannot change their parent's
environment, so the list is set with `SET APPEND=` instead, and APPEND says so.