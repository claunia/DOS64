// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file keywords.h
 * @brief Every reserved word of QBasic 1.1, as an X-macro list (D320).
 *
 * The list is every word QBasic 1.1 refuses as a name, measured by typing each as `word = 1` in its editor: the words
 * of its statements, functions and operators, and the words it reserves without using them (ALIAS, ANY, BYVAL, CALLS,
 * CDECL, LIST, LOCAL, SIGNAL, UEVENT, ...). ENDIF is not here: the lexer reads it as END IF, as QBasic does. FN is not
 * here either: the lexer joins it to the name that follows. The words are kept in alphabetical order.
 *
 * Each entry is X(id, text, flags): the enumerator's suffix, the word as QBasic lists it, and RBF_KWF_* flags.
 */

#ifndef RBASIC_FRONT_KEYWORDS_H
#define RBASIC_FRONT_KEYWORDS_H

#define RBF_KWF_FUNC    0x01u  ///< A built-in function: starts an operand.
#define RBF_KWF_NOPAREN 0x02u  ///< A built-in function written without parentheses (TIMER, INKEY$, ...).
#define RBF_KWF_STMT    0x04u  ///< Starts a statement.
#define RBF_KWF_TRAIL   0x08u  ///< A statement that keeps a space after its word when nothing follows it but ELSE.

#define RBF_KEYWORD_LIST(X)                                           \
    X(ABS, "ABS", RBF_KWF_FUNC)                                       \
    X(ACCESS, "ACCESS", 0)                                            \
    X(ALIAS, "ALIAS", 0)                                              \
    X(AND, "AND", 0)                                                  \
    X(ANY, "ANY", 0)                                                  \
    X(APPEND, "APPEND", 0)                                            \
    X(AS, "AS", 0)                                                    \
    X(ASC, "ASC", RBF_KWF_FUNC)                                       \
    X(ATN, "ATN", RBF_KWF_FUNC)                                       \
    X(BASE, "BASE", 0)                                                \
    X(BEEP, "BEEP", RBF_KWF_STMT)                                     \
    X(BINARY, "BINARY", 0)                                            \
    X(BLOAD, "BLOAD", RBF_KWF_STMT)                                   \
    X(BSAVE, "BSAVE", RBF_KWF_STMT)                                   \
    X(BYVAL, "BYVAL", 0)                                              \
    X(CALL, "CALL", RBF_KWF_STMT)                                     \
    X(CALLS, "CALLS", 0)                                              \
    X(CASE, "CASE", RBF_KWF_STMT)                                     \
    X(CDBL, "CDBL", RBF_KWF_FUNC)                                     \
    X(CDECL, "CDECL", 0)                                              \
    X(CHAIN, "CHAIN", RBF_KWF_STMT)                                   \
    X(CHDIR, "CHDIR", RBF_KWF_STMT)                                   \
    X(CHR_S, "CHR$", RBF_KWF_FUNC)                                    \
    X(CINT, "CINT", RBF_KWF_FUNC)                                     \
    X(CIRCLE, "CIRCLE", RBF_KWF_STMT)                                 \
    X(CLEAR, "CLEAR", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(CLNG, "CLNG", RBF_KWF_FUNC)                                     \
    X(CLOSE, "CLOSE", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(CLS, "CLS", RBF_KWF_STMT | RBF_KWF_TRAIL)                       \
    X(COLOR, "COLOR", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(COM, "COM", RBF_KWF_STMT)                                       \
    X(COMMAND_S, "COMMAND$", RBF_KWF_FUNC | RBF_KWF_NOPAREN)          \
    X(COMMON, "COMMON", RBF_KWF_STMT)                                 \
    X(CONST, "CONST", RBF_KWF_STMT)                                   \
    X(COS, "COS", RBF_KWF_FUNC)                                       \
    X(CSNG, "CSNG", RBF_KWF_FUNC)                                     \
    X(CSRLIN, "CSRLIN", RBF_KWF_FUNC | RBF_KWF_NOPAREN)               \
    X(CVD, "CVD", RBF_KWF_FUNC)                                       \
    X(CVDMBF, "CVDMBF", RBF_KWF_FUNC)                                 \
    X(CVI, "CVI", RBF_KWF_FUNC)                                       \
    X(CVL, "CVL", RBF_KWF_FUNC)                                       \
    X(CVS, "CVS", RBF_KWF_FUNC)                                       \
    X(CVSMBF, "CVSMBF", RBF_KWF_FUNC)                                 \
    X(DATA, "DATA", RBF_KWF_STMT)                                     \
    X(DATE_S, "DATE$", RBF_KWF_FUNC | RBF_KWF_NOPAREN | RBF_KWF_STMT) \
    X(DECLARE, "DECLARE", RBF_KWF_STMT)                               \
    X(DEF, "DEF", RBF_KWF_STMT)                                       \
    X(DEFDBL, "DEFDBL", RBF_KWF_STMT)                                 \
    X(DEFINT, "DEFINT", RBF_KWF_STMT)                                 \
    X(DEFLNG, "DEFLNG", RBF_KWF_STMT)                                 \
    X(DEFSNG, "DEFSNG", RBF_KWF_STMT)                                 \
    X(DEFSTR, "DEFSTR", RBF_KWF_STMT)                                 \
    X(DIM, "DIM", RBF_KWF_STMT)                                       \
    X(DO, "DO", RBF_KWF_STMT)                                         \
    X(DOUBLE, "DOUBLE", 0)                                            \
    X(DRAW, "DRAW", RBF_KWF_STMT)                                     \
    X(ELSE, "ELSE", RBF_KWF_STMT)                                     \
    X(ELSEIF, "ELSEIF", RBF_KWF_STMT)                                 \
    X(END, "END", RBF_KWF_STMT)                                       \
    X(ENVIRON, "ENVIRON", RBF_KWF_STMT)                               \
    X(ENVIRON_S, "ENVIRON$", RBF_KWF_FUNC)                            \
    X(EOF, "EOF", RBF_KWF_FUNC)                                       \
    X(EQV, "EQV", 0)                                                  \
    X(ERASE, "ERASE", RBF_KWF_STMT)                                   \
    X(ERDEV, "ERDEV", RBF_KWF_FUNC | RBF_KWF_NOPAREN)                 \
    X(ERDEV_S, "ERDEV$", RBF_KWF_FUNC | RBF_KWF_NOPAREN)              \
    X(ERL, "ERL", RBF_KWF_FUNC | RBF_KWF_NOPAREN)                     \
    X(ERR, "ERR", RBF_KWF_FUNC | RBF_KWF_NOPAREN)                     \
    X(ERROR, "ERROR", RBF_KWF_STMT)                                   \
    X(EXIT, "EXIT", RBF_KWF_STMT)                                     \
    X(EXP, "EXP", RBF_KWF_FUNC)                                       \
    X(FIELD, "FIELD", RBF_KWF_STMT)                                   \
    X(FILEATTR, "FILEATTR", RBF_KWF_FUNC)                             \
    X(FILES, "FILES", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(FIX, "FIX", RBF_KWF_FUNC)                                       \
    X(FOR, "FOR", RBF_KWF_STMT)                                       \
    X(FRE, "FRE", RBF_KWF_FUNC)                                       \
    X(FREEFILE, "FREEFILE", RBF_KWF_FUNC | RBF_KWF_NOPAREN)           \
    X(FUNCTION, "FUNCTION", RBF_KWF_STMT)                             \
    X(GET, "GET", RBF_KWF_STMT)                                       \
    X(GOSUB, "GOSUB", RBF_KWF_STMT)                                   \
    X(GOTO, "GOTO", RBF_KWF_STMT)                                     \
    X(HEX_S, "HEX$", RBF_KWF_FUNC)                                    \
    X(IF, "IF", RBF_KWF_STMT)                                         \
    X(IMP, "IMP", 0)                                                  \
    X(INKEY_S, "INKEY$", RBF_KWF_FUNC | RBF_KWF_NOPAREN)              \
    X(INP, "INP", RBF_KWF_FUNC)                                       \
    X(INPUT, "INPUT", RBF_KWF_STMT)                                   \
    X(INPUT_S, "INPUT$", RBF_KWF_FUNC)                                \
    X(INSTR, "INSTR", RBF_KWF_FUNC)                                   \
    X(INT, "INT", RBF_KWF_FUNC)                                       \
    X(INTEGER, "INTEGER", 0)                                          \
    X(IOCTL, "IOCTL", RBF_KWF_STMT)                                   \
    X(IOCTL_S, "IOCTL$", RBF_KWF_FUNC)                                \
    X(IS, "IS", 0)                                                    \
    X(KEY, "KEY", RBF_KWF_STMT)                                       \
    X(KILL, "KILL", RBF_KWF_STMT)                                     \
    X(LBOUND, "LBOUND", RBF_KWF_FUNC)                                 \
    X(LCASE_S, "LCASE$", RBF_KWF_FUNC)                                \
    X(LEFT_S, "LEFT$", RBF_KWF_FUNC)                                  \
    X(LEN, "LEN", RBF_KWF_FUNC)                                       \
    X(LET, "LET", RBF_KWF_STMT)                                       \
    X(LINE, "LINE", RBF_KWF_STMT)                                     \
    X(LIST, "LIST", 0)                                                \
    X(LOC, "LOC", RBF_KWF_FUNC)                                       \
    X(LOCAL, "LOCAL", 0)                                              \
    X(LOCATE, "LOCATE", RBF_KWF_STMT | RBF_KWF_TRAIL)                 \
    X(LOCK, "LOCK", RBF_KWF_STMT)                                     \
    X(LOF, "LOF", RBF_KWF_FUNC)                                       \
    X(LOG, "LOG", RBF_KWF_FUNC)                                       \
    X(LONG, "LONG", 0)                                                \
    X(LOOP, "LOOP", RBF_KWF_STMT)                                     \
    X(LPOS, "LPOS", RBF_KWF_FUNC)                                     \
    X(LPRINT, "LPRINT", RBF_KWF_STMT | RBF_KWF_TRAIL)                 \
    X(LSET, "LSET", RBF_KWF_STMT)                                     \
    X(LTRIM_S, "LTRIM$", RBF_KWF_FUNC)                                \
    X(MID_S, "MID$", RBF_KWF_FUNC | RBF_KWF_STMT)                     \
    X(MKD_S, "MKD$", RBF_KWF_FUNC)                                    \
    X(MKDIR, "MKDIR", RBF_KWF_STMT)                                   \
    X(MKDMBF_S, "MKDMBF$", RBF_KWF_FUNC)                              \
    X(MKI_S, "MKI$", RBF_KWF_FUNC)                                    \
    X(MKL_S, "MKL$", RBF_KWF_FUNC)                                    \
    X(MKS_S, "MKS$", RBF_KWF_FUNC)                                    \
    X(MKSMBF_S, "MKSMBF$", RBF_KWF_FUNC)                              \
    X(MOD, "MOD", 0)                                                  \
    X(NAME, "NAME", RBF_KWF_STMT)                                     \
    X(NEXT, "NEXT", RBF_KWF_STMT)                                     \
    X(NOT, "NOT", 0)                                                  \
    X(OCT_S, "OCT$", RBF_KWF_FUNC)                                    \
    X(OFF, "OFF", 0)                                                  \
    X(ON, "ON", RBF_KWF_STMT)                                         \
    X(OPEN, "OPEN", RBF_KWF_STMT)                                     \
    X(OPTION, "OPTION", RBF_KWF_STMT)                                 \
    X(OR, "OR", 0)                                                    \
    X(OUT, "OUT", RBF_KWF_STMT)                                       \
    X(OUTPUT, "OUTPUT", 0)                                            \
    X(PAINT, "PAINT", RBF_KWF_STMT)                                   \
    X(PALETTE, "PALETTE", RBF_KWF_STMT | RBF_KWF_TRAIL)               \
    X(PCOPY, "PCOPY", RBF_KWF_STMT)                                   \
    X(PEEK, "PEEK", RBF_KWF_FUNC)                                     \
    X(PEN, "PEN", RBF_KWF_FUNC | RBF_KWF_STMT)                        \
    X(PLAY, "PLAY", RBF_KWF_FUNC | RBF_KWF_STMT)                      \
    X(PMAP, "PMAP", RBF_KWF_FUNC)                                     \
    X(POINT, "POINT", RBF_KWF_FUNC)                                   \
    X(POKE, "POKE", RBF_KWF_STMT)                                     \
    X(POS, "POS", RBF_KWF_FUNC)                                       \
    X(PRESET, "PRESET", RBF_KWF_STMT)                                 \
    X(PRINT, "PRINT", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(PSET, "PSET", RBF_KWF_STMT)                                     \
    X(PUT, "PUT", RBF_KWF_STMT)                                       \
    X(RANDOM, "RANDOM", 0)                                            \
    X(RANDOMIZE, "RANDOMIZE", RBF_KWF_STMT | RBF_KWF_TRAIL)           \
    X(READ, "READ", RBF_KWF_STMT)                                     \
    X(REDIM, "REDIM", RBF_KWF_STMT)                                   \
    X(REM, "REM", RBF_KWF_STMT)                                       \
    X(RESET, "RESET", RBF_KWF_STMT)                                   \
    X(RESTORE, "RESTORE", RBF_KWF_STMT)                               \
    X(RESUME, "RESUME", RBF_KWF_STMT)                                 \
    X(RETURN, "RETURN", RBF_KWF_STMT)                                 \
    X(RIGHT_S, "RIGHT$", RBF_KWF_FUNC)                                \
    X(RMDIR, "RMDIR", RBF_KWF_STMT)                                   \
    X(RND, "RND", RBF_KWF_FUNC)                                       \
    X(RSET, "RSET", RBF_KWF_STMT)                                     \
    X(RTRIM_S, "RTRIM$", RBF_KWF_FUNC)                                \
    X(RUN, "RUN", RBF_KWF_STMT)                                       \
    X(SADD, "SADD", RBF_KWF_FUNC)                                     \
    X(SCREEN, "SCREEN", RBF_KWF_FUNC | RBF_KWF_STMT | RBF_KWF_TRAIL)  \
    X(SEEK, "SEEK", RBF_KWF_FUNC | RBF_KWF_STMT)                      \
    X(SEG, "SEG", 0)                                                  \
    X(SELECT, "SELECT", RBF_KWF_STMT)                                 \
    X(SETMEM, "SETMEM", RBF_KWF_FUNC)                                 \
    X(SGN, "SGN", RBF_KWF_FUNC)                                       \
    X(SHARED, "SHARED", RBF_KWF_STMT)                                 \
    X(SHELL, "SHELL", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(SIGNAL, "SIGNAL", 0)                                            \
    X(SIN, "SIN", RBF_KWF_FUNC)                                       \
    X(SINGLE, "SINGLE", 0)                                            \
    X(SLEEP, "SLEEP", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(SOUND, "SOUND", RBF_KWF_STMT)                                   \
    X(SPACE_S, "SPACE$", RBF_KWF_FUNC)                                \
    X(SPC, "SPC", RBF_KWF_FUNC)                                       \
    X(SQR, "SQR", RBF_KWF_FUNC)                                       \
    X(STATIC, "STATIC", RBF_KWF_STMT)                                 \
    X(STEP, "STEP", 0)                                                \
    X(STICK, "STICK", RBF_KWF_FUNC)                                   \
    X(STOP, "STOP", RBF_KWF_STMT)                                     \
    X(STR_S, "STR$", RBF_KWF_FUNC)                                    \
    X(STRIG, "STRIG", RBF_KWF_FUNC | RBF_KWF_STMT)                    \
    X(STRING, "STRING", 0)                                            \
    X(STRING_S, "STRING$", RBF_KWF_FUNC)                              \
    X(SUB, "SUB", RBF_KWF_STMT)                                       \
    X(SWAP, "SWAP", RBF_KWF_STMT)                                     \
    X(SYSTEM, "SYSTEM", RBF_KWF_STMT)                                 \
    X(TAB, "TAB", RBF_KWF_FUNC)                                       \
    X(TAN, "TAN", RBF_KWF_FUNC)                                       \
    X(THEN, "THEN", 0)                                                \
    X(TIME_S, "TIME$", RBF_KWF_FUNC | RBF_KWF_NOPAREN | RBF_KWF_STMT) \
    X(TIMER, "TIMER", RBF_KWF_FUNC | RBF_KWF_NOPAREN | RBF_KWF_STMT)  \
    X(TO, "TO", 0)                                                    \
    X(TROFF, "TROFF", RBF_KWF_STMT)                                   \
    X(TRON, "TRON", RBF_KWF_STMT)                                     \
    X(TYPE, "TYPE", RBF_KWF_STMT)                                     \
    X(UBOUND, "UBOUND", RBF_KWF_FUNC)                                 \
    X(UCASE_S, "UCASE$", RBF_KWF_FUNC)                                \
    X(UEVENT, "UEVENT", RBF_KWF_STMT)                                 \
    X(UNLOCK, "UNLOCK", RBF_KWF_STMT)                                 \
    X(UNTIL, "UNTIL", 0)                                              \
    X(USING, "USING", 0)                                              \
    X(VAL, "VAL", RBF_KWF_FUNC)                                       \
    X(VARPTR, "VARPTR", RBF_KWF_FUNC)                                 \
    X(VARPTR_S, "VARPTR$", RBF_KWF_FUNC)                              \
    X(VARSEG, "VARSEG", RBF_KWF_FUNC)                                 \
    X(VIEW, "VIEW", RBF_KWF_STMT | RBF_KWF_TRAIL)                     \
    X(WAIT, "WAIT", RBF_KWF_STMT)                                     \
    X(WEND, "WEND", RBF_KWF_STMT)                                     \
    X(WHILE, "WHILE", RBF_KWF_STMT)                                   \
    X(WIDTH, "WIDTH", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(WINDOW, "WINDOW", RBF_KWF_STMT | RBF_KWF_TRAIL)                 \
    X(WRITE, "WRITE", RBF_KWF_STMT | RBF_KWF_TRAIL)                   \
    X(XOR, "XOR", 0)

#endif