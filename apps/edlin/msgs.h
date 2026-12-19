// SPDX-License-Identifier: GPL-2.0-or-later
/* edlin.en - English-language messages file                                   */
/*                                                                             */
/* Author: Gregory Pietsch                                                     */
/*                                                                             */
/* DESCRIPTION:                                                                */
/*                                                                             */
/* This file contains #defines for all the message strings in edlin.           */
/* For internationalization fun, just translate the messages in this           */
/* file.                                                                       */
/*                                                                             */
/* The strings were generated using ESR's cstrings program and moved           */
/* here.                                                                       */

#ifndef MSGS_H
#define MSGS_H

#define YES    "Yy"
#define G00001 "\040:\040"
#define G00002 "O.K.?\040"
#define G00003 "Entry error"
#define G00004 "%s: %lu line read\n"
#define G00005 "%s: %lu lines read\n"
#define G00006 "%s: %lu line written\n"
#define G00007 "%s: %lu lines written\n"
#define G00008 "%8lu:%c%s\n"
#define G00009 "Press <Enter> to continue"
#define G00010 "%8lu:*"
#define G00011 "Not found"
#define G00012 "%lu: %s\n"
#define G00013 "\nEdit line                   line#"
#define G00014 "Append                      [#lines]A"
#define G00015 "Copy                        [startline],[endline],toline[,times]C"
#define G00016 "Delete                      [startline][,endline]D"
#define G00017 "End (save file)             E[filename]"
#define G00018 "Insert                      [line]I"
#define G00019 "List                        [startline][,endline]L"
#define G00020                                                                                \
    "Move                        [startline],[endline],tolineM\nPage                        " \
    "[startline][,endline]P\nQuit (throw away changes)   Q"
#define G00021                                                                                                    \
    "Replace                     [startline][,endline][?]R[oldtext][CTRL+Znewtext]\nSearch                      " \
    "[startline][,endline][?]Stext"
#define G00022 \
    "Transfer                    [toline]T[drive:][path]filename\nWrite                       [#lines]W[filename]"
#define G00023                                                                                                     \
    "\nA line is a number, . (the current line), # (after the last), $ (the last),\nor +n or -n from the current " \
    "line.\n"
#define G00024 ", copyright (c) 2003 Gregory Pietsch"
#define G00025 "This program comes with ABSOLUTELY NO WARRANTY."
#define G00026 "It is free software, and you are welcome to redistribute it"
#define G00027 "under the terms of the GNU General Public License -- either"
#define G00028 "version 2 of the license, or, at your option, any later"
#define G00029 "version.\n"
#define G00030 "Insufficient memory"
#define G00031 "String length error"
#define G00032 "String position error"
#define G00033 "Entry error"
#define G00034 "No filename"
#define G00035 "Buffer too big"
#define G00036 "Invalid buffer position"
#define G00037 "%s\n"
#define G00038 "New file"
#define G00039 "Abort edit (Y/N)?\040"
#define G00040 "WARNING: Backup file is read-only -- backup will not be made."
#define G00041 "End of input file"
#define G00042 "File name must be specified"
#define G00043 "Cannot edit .BAK file--rename file"
#define G00044 "File is READ-ONLY"
#define G00045 "Must specify destination line number"
#define G00046 "File not found"
#define G00047 "Unable to write %s - edits kept\n"
#define G00048 "Invalid path or file name"
#define G00049                                                                                             \
    "Line editor.\n\nEDLIN [drive:][path]filename [/B]\n\n  /B   Loads the whole file, Ctrl+Z characters " \
    "included.\n\nType ? at the * prompt for its commands."

/* END OF FILE                                                                 */

#endif

/* END OF FILE */