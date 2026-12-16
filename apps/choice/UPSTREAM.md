# CHOICE

DOS64's CHOICE is written from scratch, not ported from FreeDOS CHOICE. FreeDOS CHOICE reads keys through the BIOS
and DOS console calls and its message catalogue library; what is left once those are replaced by DOS64's console
calls, which already follow redirected input, is the parsing of the switches, which has to accept both MS-DOS's and
Windows' forms here (roadmap, FreeDOS-based programs, step 4).

Its switches, prompt, messages and ERRORLEVEL follow MS-DOS 6's CHOICE (`/C[:]choices`, `/N`, `/S`, `/T[:]c,nn` and
the prompt text), and it also takes Windows' forms where they do not conflict: `/C choices`, `/CS`, `/T nn` with
`/D c`, and `/M text`.