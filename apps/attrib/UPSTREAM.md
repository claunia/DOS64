# ATTRIB

DOS64's ATTRIB is written from scratch, not ported from FreeDOS ATTRIB, which works through DOS's find and attribute
calls on 8.3 names; DOS64's shares its attribute changes and wildcards with COMMAND.COM's internal ATTRIB through
lib/shell, and handles long names (roadmap, FreeDOS-based programs, step 4).

It is the external ATTRIB, for scripts that call `ATTRIB.EXE` directly or run with another shell. Its syntax, listing
and messages follow MS-DOS's ATTRIB (`+R -R +A -A +S -S +H -H`, `/S`), with Windows' `/D` for directories.