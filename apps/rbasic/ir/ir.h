// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ir.h
 * @brief RBASIC's intermediate representation: what the checker makes of a program, and what the interpreter runs
 *        and the compiler translates (D319, D323).
 *
 * A program is a list of procedures, each a list of instructions on numbered slots, and the tables they share: the
 * module's global slots, constants, statements, DATA items and user types.
 *
 * **Slots.** A slot is a variable or a temporary, with a storage type (rbir_type). A procedure's slots are its own,
 * made anew at each call: its parameters first, a FUNCTION's result next, then its variables and temporaries. The
 * global slots are the module's variables, the STATIC variables of every procedure, and what SHARED and COMMON name;
 * they live as long as the program. An operand names a slot by its number, with RBIR_GLOBAL for a global one, and
 * RBIR_INDIRECT when the slot holds the address of the storage rather than the storage itself (a parameter, an
 * array's element, a record's element). A slot of type RBIR_FIX, RBIR_REC or RBIR_ARR always holds the address of
 * its fixed-length string, record or array descriptor, so it is never indirect.
 *
 * **Values.** INTEGER is RBIR_I16, LONG RBIR_I32, DOUBLE RBIR_DBL. A SINGLE has two types, as QBasic computes in the
 * x87's registers and rounds only where it stores (D321): RBIR_F32 is a SINGLE in memory (a variable, an element), a
 * float; RBIR_SNG is a SINGLE being computed, held as a double. Converting to RBIR_F32 rounds, with Overflow. A string
 * is a descriptor (rbrt_str) that owns its characters in the string space, or a view of a constant.
 *
 * **Instructions** have an opcode, two types and an extra byte, and three operands a, b and c (rbir_insn). CALL, RT
 * and ON are followed by their arguments, one RBIR_ARG instruction each. Jumps name the index of an instruction of
 * the same procedure. Every statement starts with a STMT mark naming its entry in the statement table: its line, for
 * errors, ERL, the debugger, and ON ERROR's handler (D323).
 *
 * **Errors and events** (D326). Every runtime function and instruction that fails gives QBasic's error number. With
 * an ON ERROR handler (ONERROR), the machine notes the failing statement, its frame and ERR, and runs the handler,
 * which is always an instruction of the main module, in the module's code while the frames of the procedures it was
 * called from stay; RESUME goes back to the statement's STMT, RESUME NEXT to its entry's `next`, RESUME label to the
 * module's label, leaving the procedures. An error within the handler, ON ERROR GOTO 0 in it, and END MODULE reached in
 * it (No RESUME) stop the program. Events (ONEVENT, EVENT) are checked at the STMT marks: a trapped event whose
 * trapping is ON is taken there, before the statement, as a GOSUB of its handler in the main module that returns to
 * that STMT, with the event held (as STOP) until its RETURN. A compiled program does the same in a runtime call at
 * each mark of a program that has ON ERROR or ON event.
 *
 * `rbir_dump()` writes a program as text, one instruction a line, which the tests compare.
 */

#ifndef RBASIC_IR_IR_H
#define RBASIC_IR_IR_H

#include "common/rbasic.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The storage type of a slot or an operand. */
    typedef enum
    {
        RBIR_VOID,  ///< No value.
        RBIR_I16,   ///< INTEGER.
        RBIR_I32,   ///< LONG.
        RBIR_SNG,   ///< SINGLE being computed, held as a double.
        RBIR_DBL,   ///< DOUBLE.
        RBIR_F32,   ///< SINGLE in memory: a float.
        RBIR_STR,   ///< A variable-length string: an rbrt_str descriptor.
        RBIR_FIX,   ///< A fixed-length string: its bytes; the slot holds their address.
        RBIR_REC,   ///< A record of a TYPE: its bytes; the slot holds their address.
        RBIR_ARR,   ///< An array: the slot holds its descriptor's address (rbir_array).
        RBIR_PTR,   ///< An address, which an RBIR_INDIRECT operand goes through.
        RBIR_TYPE_COUNT
    } rbir_type;

/* Operands. */
#define RBIR_GLOBAL    0x40000000  ///< A global slot.
#define RBIR_INDIRECT  0x20000000  ///< The slot holds the address of the storage.
#define RBIR_SLOT_MASK 0x1FFFFFFF  ///< The slot's number.
#define RBIR_NO_OP     (-1)        ///< No operand: a call without a result, RETURN without a label.

/** The largest number of dimensions of an array, as in QBasic. */
#define RBIR_MAX_DIMS 60

/** The opcodes: X(id, "name"). The operands' meanings are those of the comment. */
#define RBIR_OP_LIST(X)                                                                                           \
    X(NOP, "nop")         /* nothing */                                                                           \
    X(STMT, "stmt")       /* a: statement index: the start of a statement */                                      \
    X(MOV, "mov")         /* a (type t) = b (type t2), converting; c: FIX widths, dst | src << 16, or REC size */ \
    X(LDK, "ldk")         /* a (type t) = constant b */                                                           \
    X(ELEM, "elem")       /* a (PTR) = address of element of array b; c: first of x INTEGER subscript slots */    \
    X(FLD, "fld")         /* a (PTR) = address in record b (REC or PTR) at offset c */                            \
    X(BIN, "bin")         /* a (type t2) = b op c, op the rbrt_op in x, both operands of type t */                \
    X(NEG, "neg")         /* a = -b, type t */                                                                    \
    X(NOT, "not")         /* a (type t2) = NOT b (type t) */                                                      \
    X(MATH, "math")       /* a (type t2) = the rbrt_fn x of b (type t) */                                         \
    X(JMP, "jmp")         /* go to a */                                                                           \
    X(JZ, "jz")           /* go to b if a (type t) is zero */                                                     \
    X(JNZ, "jnz")         /* go to b if a (type t) is not zero */                                                 \
    X(GOSUB, "gosub")     /* go to a, keeping the next instruction for RETURN */                                  \
    X(RETURN, "return")   /* back from GOSUB, or to a if it is not RBIR_NO_OP */                                  \
    X(ON, "on")           /* by a (type t), from 1 to b: go to (x 0) or GOSUB (x 1) the b ARGs' a */              \
    X(CALL, "call")       /* call procedure a with b ARGs; its result to c (type t) */                            \
    X(RET, "ret")         /* return from the procedure */                                                         \
    X(END, "end")         /* end the program: x 0 END, 1 STOP, 2 SYSTEM */                                        \
    X(RT, "rt")           /* a (type t) = runtime function b (rbir_rt) of c ARGs */                               \
    X(ARG, "arg")         /* an argument: a of type t, by reference if x is 1, c a FIX's width; ON's label */     \
    X(DIM, "dim")         /* dimension array a: c, the first of 2 * x INTEGER bounds; t2 1 for REDIM */           \
    X(ERASE, "erase")     /* erase array a */                                                                     \
    X(BOUND, "bound")     /* a (INTEGER) = LBOUND (x 0) or UBOUND (x 1) of array b, dimension c (INTEGER) */      \
    X(SWAP, "swap")       /* exchange a and b, of type t; c: FIX width or REC size */                             \
    X(READ, "read")       /* a (type t) = the next DATA item; c: FIX width */                                     \
    X(RESTORE, "restore") /* the next READ reads DATA item a */                                                   \
    X(ONERROR, "onerror") /* ON ERROR GOTO: a, the handler's instruction in the main module; NO_OP: GOTO 0 */     \
    X(RESUME, "resume")   /* x: RBIR_RESUME_*; a: RESUME label's instruction in the main module */                \
    X(ONEVENT, "onevent") /* ON event(b) GOSUB a: x the event, a its handler or NO_OP, b (type t) or NO_OP */     \
    X(EVENT, "event")     /* event(b) ON, OFF or STOP: x the event, c RBIR_EVENT_*, b (type t) or NO_OP */

#define RBIR_OP_ENUM(id, text) RBIR_##id,

    typedef enum
    {
        RBIR_OP_LIST(RBIR_OP_ENUM) RBIR_OP_COUNT
    } rbir_opcode;

#undef RBIR_OP_ENUM

/*
 * The runtime functions of the other parts, joined by D326: errors, the console, files, graphics and sound. A first
 * argument named "mask" holds a bit for each optional argument that was given (the first argument after the mask is
 * bit 0); the value of one left out is 0 and is not read. Colours, rows, columns and pages are INTEGERs, coordinates
 * DOUBLEs. A file number is an INTEGER; 0 stands for the screen and -1 for the printer where the comment says so.
 * Records and positions are LONGs, RBIO_NONE (INT32_MIN) when left out. An R argument of type RBIR_FIX carries its
 * width in the ARG's c, one of type RBIR_REC its size.
 */
#define RBIR_RT_LIST_PARTS(X)                                                                                 \
    X(ERR, "err", "I16", "")                  /* ERR */                                                       \
    X(ERL, "erl", "I32", "")                  /* ERL */                                                       \
    X(ERROR, "error", "VOID", "I")            /* ERROR n */                                                   \
    X(CLS, "cls", "VOID", "I")                /* CLS n, -1 when left out */                                   \
    X(SCREEN, "screen", "VOID", "IIIII")      /* mask, mode, colour switch, active page, visual page */       \
    X(COLOR, "color", "VOID", "IIII")         /* mask, up to three colours */                                 \
    X(LOCATE, "locate", "VOID", "IIIIII")     /* mask, row, column, cursor, start, stop */                    \
    X(WIDTH, "width", "VOID", "III")          /* mask, columns, rows */                                       \
    X(WIDTH_FILE, "width#", "VOID", "II")     /* WIDTH #n, width */                                           \
    X(WIDTH_DEVICE, "width$", "VOID", "SI")   /* WIDTH "device", width */                                     \
    X(WIDTH_LPRINT, "widthl", "VOID", "I")    /* WIDTH LPRINT width */                                        \
    X(VIEW_PRINT, "viewprint", "VOID", "III") /* 1 for VIEW PRINT top TO bottom, 0 for VIEW PRINT alone */    \
    X(PCOPY, "pcopy", "VOID", "II")                                                                           \
    X(CSRLIN, "csrlin", "I16", "")                                                                            \
    X(SCREEN_FN, "screen", "I16", "II")    /* SCREEN(row, col) */                                             \
    X(SCREEN_ATTR, "screen", "I16", "III") /* SCREEN(row, col, flag) */                                       \
    X(KEY_SET, "key", "VOID", "IS")        /* KEY n, text */                                                  \
    X(KEY_LINE, "keyline", "VOID", "I")    /* KEY ON (1), KEY OFF (0) */                                      \
    X(KEY_LIST, "keylist", "VOID", "")                                                                        \
    X(DATE, "date$", "STR", "")                                                                               \
    X(TIME, "time$", "STR", "")                                                                               \
    X(DATE_SET, "date$=", "VOID", "S")                                                                        \
    X(TIME_SET, "time$=", "VOID", "S")                                                                        \
    X(INPUT_CHARS, "input$", "STR", "I")       /* INPUT$(n) from the keyboard */                              \
    X(INPUT_CHARS_FILE, "input$", "STR", "II") /* INPUT$(n, #f) */                                            \
    X(SLEEP, "sleep", "VOID", "IL")            /* mask, seconds */                                            \
    X(BEEP, "beep", "VOID", "")                                                                               \
    X(SOUND, "sound", "VOID", "DD") /* frequency, duration in ticks of TIMER */                               \
    X(PLAY, "play", "VOID", "S")                                                                              \
    X(PLAY_FN, "play", "I16", "I") /* PLAY(n) */                                                              \
    X(DRAW, "draw", "VOID", "S")                                                                              \
    X(VARPTR_STR, "varptr$", "STR", "R")      /* what DRAW's and PLAY's X and = name a variable with */       \
    X(RANDOMIZE_ASK, "randomize", "VOID", "") /* RANDOMIZE alone: asks for the seed */                        \
    X(LPRINT_NUM, "lprint_num", "VOID", "N")                                                                  \
    X(LPRINT_STR, "lprint_str", "VOID", "S")                                                                  \
    X(LPRINT_COMMA, "lprint_comma", "VOID", "")                                                               \
    X(LPRINT_TAB, "lprint_tab", "VOID", "I")                                                                  \
    X(LPRINT_SPC, "lprint_spc", "VOID", "I")                                                                  \
    X(LPRINT_END, "lprint_end", "VOID", "")                                                                   \
    X(LPOS, "lpos", "I16", "I")                                                                               \
    X(USING_TO, "using_to", "VOID", "I")      /* where the next PRINT USING writes: 0, -1 or a file number */ \
    X(WRITE_NUM, "write_num", "VOID", "INI")  /* file (0: the screen), value, 1 for the last item */          \
    X(WRITE_STR, "write_str", "VOID", "ISI")  /* file (0: the screen), value, 1 for the last item */          \
    X(WRITE_END, "write_end", "VOID", "I")    /* WRITE without items: file (0: the screen) */                 \
    X(PRINTF_NUM, "printf_num", "VOID", "IN") /* PRINT #n's items, as PRINT's */                              \
    X(PRINTF_STR, "printf_str", "VOID", "IS")                                                                 \
    X(PRINTF_COMMA, "printf_comma", "VOID", "I")                                                              \
    X(PRINTF_TAB, "printf_tab", "VOID", "II")                                                                 \
    X(PRINTF_SPC, "printf_spc", "VOID", "II")                                                                 \
    X(PRINTF_END, "printf_end", "VOID", "I")                                                                  \
    X(INPUT_FILE, "input#", "VOID", "IR") /* one variable of INPUT #n */                                      \
    X(LINE_INPUT_FILE, "lineinput#", "VOID", "IR")                                                            \
    X(OPEN, "open", "VOID", "SIIIIL")   /* name, rbio_mode, access, rbio_share, number, record length */      \
    X(OPEN_OLD, "open", "VOID", "SISL") /* mode$, number, name, record length */                              \
    X(CLOSE, "close", "VOID", "I")                                                                            \
    X(CLOSE_ALL, "close", "VOID", "") /* CLOSE without numbers, RESET */                                      \
    X(FREEFILE, "freefile", "I16", "")                                                                        \
    X(EOF, "eof", "I16", "I")                                                                                 \
    X(LOF, "lof", "I32", "I")                                                                                 \
    X(LOC, "loc", "I32", "I")                                                                                 \
    X(SEEK_FN, "seek", "I32", "I")                                                                            \
    X(SEEK, "seek", "VOID", "IL")                                                                             \
    X(LOCK, "lock", "VOID", "ILL")                                                                            \
    X(UNLOCK, "unlock", "VOID", "ILL")                                                                        \
    X(FIELD, "field", "VOID", "IIIR") /* number, width, 1 for FIELD's first variable, the variable */         \
    X(GET_REC, "get", "VOID", "IL")   /* GET #n, record: a RANDOM file's buffer */                            \
    X(PUT_REC, "put", "VOID", "IL")                                                                           \
    X(GET_VAR, "get", "VOID", "ILR") /* GET #n, record or position, variable */                               \
    X(PUT_VAR, "put", "VOID", "ILR")                                                                          \
    X(KILL, "kill", "VOID", "S")                                                                              \
    X(NAME, "name", "VOID", "SS")                                                                             \
    X(MKDIR, "mkdir", "VOID", "S")                                                                            \
    X(RMDIR, "rmdir", "VOID", "S")                                                                            \
    X(CHDIR, "chdir", "VOID", "S")                                                                            \
    X(FILES, "files", "VOID", "IS") /* mask, pattern */                                                       \
    X(SHELL, "shell", "VOID", "IS") /* mask, command */                                                       \
    X(ENVIRON, "environ", "VOID", "S")                                                                        \
    X(ENVIRON_NAME, "environ$", "STR", "S")                                                                   \
    X(ENVIRON_INDEX, "environ$", "STR", "I")                                                                  \
    X(COMMAND, "command$", "STR", "")                                                                         \
    X(PSET, "pset", "VOID", "IDDI")         /* RBIR_G_* flags, x, y, colour */                                \
    X(LINE, "line", "VOID", "IDDDDII")      /* flags, x1, y1, x2, y2, colour, style */                        \
    X(CIRCLE, "circle", "VOID", "IDDDIDDD") /* flags, x, y, radius, colour, start, end, aspect */             \
    X(PAINT, "paint", "VOID", "IDDISIS")    /* flags, x, y, colour, tile, border, background */               \
    X(VIEW, "view", "VOID", "IDDDDII")      /* flags, x1, y1, x2, y2, colour, border */                       \
    X(WINDOW, "window", "VOID", "IDDDD")    /* flags, x1, y1, x2, y2 */                                       \
    X(PALETTE, "palette", "VOID", "IL")     /* attribute, colour */                                           \
    X(PALETTE_RESET, "palette", "VOID", "")                                                                   \
    X(PALETTE_USING, "palette_using", "VOID", "RR") /* the array, its element */                              \
    X(GGET, "gget", "VOID", "IDDDDRR")              /* flags, x1, y1, x2, y2, the array, its element */       \
    X(GPUT, "gput", "VOID", "IDDIRR")               /* flags, x, y, rbg_put_action, the array, its element */ \
    X(POINT, "point", "I16", "DD")                                                                            \
    X(POINT_CURSOR, "point", "SNG", "I") /* POINT(n) */                                                       \
    X(PMAP, "pmap", "SNG", "DI")                                                                              \
    X(PEEK, "peek", "I16", "L")                                                                               \
    X(POKE, "poke", "VOID", "LL")                                                                             \
    X(DEF_SEG, "defseg", "VOID", "IL") /* 1 when a segment is given, the segment */                           \
    X(VARPTR, "varptr", "I16", "RR")   /* the variable or array holding it, the variable or element */        \
    X(VARSEG, "varseg", "I16", "RR")   /* as VARPTR */                                                        \
    X(SADD, "sadd", "I16", "R")        /* a variable-length string */                                         \
    X(BLOAD, "bload", "VOID", "SIL")   /* file, 1 when an offset is given, the offset */                      \
    X(BSAVE, "bsave", "VOID", "SLL")   /* file, offset, length */                                             \
    X(INP, "inp", "I16", "L")                                                                                 \
    X(OUT, "out", "VOID", "LL")                                                                               \
    X(WAIT, "wait", "VOID", "LLL") /* port, AND mask, XOR mask (0 when left out) */                           \
    X(STICK, "stick", "I16", "I")                                                                             \
    X(STRIG, "strig", "I16", "I")                                                                             \
    X(PEN, "pen", "I16", "I")                                                                                 \
    X(CALL_ABSOLUTE, "absolute", "VOID", "LR*") /* offset, each argument as VARPTR's two references */        \
    X(IOCTL, "ioctl", "VOID", "IS")                                                                           \
    X(IOCTL_FN, "ioctl$", "STR", "I")                                                                         \
    X(FILEATTR, "fileattr", "I32", "II")                                                                      \
    X(ERDEV, "erdev", "I16", "")                                                                              \
    X(ERDEV_STR, "erdev$", "STR", "")                                                                         \
    X(SETMEM, "setmem", "I32", "L")                                                                           \
    X(CLEAR, "clear", "VOID", "IL") /* 1 when a stack size is given, the size */                              \
    X(RUN, "run", "VOID", "*")      /* an ARG whose a is the main module's instruction to start at */         \
    X(RUN_FILE, "run", "VOID", "S") /* RUN file$ */                                                           \
    X(CHAIN, "chain", "VOID", "S")

/* The flags of the graphics statements' first argument. */
#define RBIR_G_STEP   0x01  ///< The (first) point is relative: STEP.
#define RBIR_G_STEP2  0x02  ///< LINE's and GET's second point is relative.
#define RBIR_G_FROM   0x04  ///< LINE: the first point was given. VIEW, WINDOW: the corners were given.
#define RBIR_G_COLOR  0x08  ///< A colour was given (PAINT: a colour, not a tile; VIEW: the fill's).
#define RBIR_G_RESET  0x10  ///< PSET: PRESET. VIEW, WINDOW: SCREEN.
#define RBIR_G_TILE   0x10  ///< PAINT: a tile was given.
#define RBIR_G_START  0x20  ///< CIRCLE: start. LINE: B. PAINT: border.
#define RBIR_G_END    0x40  ///< CIRCLE: end. LINE: BF. PAINT: background. VIEW: border.
#define RBIR_G_ASPECT 0x80  ///< CIRCLE: aspect. LINE: style.

/**
 * The runtime functions of RT: X(id, "name", result, arguments). The arguments are written as letters: N a number of
 * any type (the ARG's type tells), I an INTEGER, L a LONG, D a DOUBLE, S a string, R a reference (an ARG with x 1),
 * and * for any number of what precedes. The result is the type RT's t gives, VOID for none. VARPTR's, VARSEG's and
 * CALL ABSOLUTE's references come in pairs: the variable, record or array that holds the value (its block in the
 * model of the PC, hw/hw.h), then the value itself; an ARG of a FIX or a REC has its width or size in its c.
 */
#define RBIR_RT_LIST(X)                                                                                       \
    X(UNSUPPORTED, "unsupported", "VOID", "I") /* a statement or function RBIR cannot run yet: its keyword */ \
    X(PRINT_NUM, "print_num", "VOID", "N")     /* PRINT a number, with its space */                           \
    X(PRINT_STR, "print_str", "VOID", "S")     /* PRINT a string */                                           \
    X(PRINT_COMMA, "print_comma", "VOID", "")  /* PRINT's comma: the next zone of 14 columns */               \
    X(PRINT_TAB, "print_tab", "VOID", "I")     /* TAB(n) */                                                   \
    X(PRINT_SPC, "print_spc", "VOID", "I")     /* SPC(n) */                                                   \
    X(PRINT_END, "print_end", "VOID", "")      /* the end of a PRINT without ; or , at its end */             \
    X(USING_BEGIN, "using_begin", "VOID", "S") /* PRINT USING's format */                                     \
    X(USING_NUM, "using_num", "VOID", "N")     /* a number in PRINT USING */                                  \
    X(USING_STR, "using_str", "VOID", "S")     /* a string in PRINT USING */                                  \
    X(USING_END, "using_end", "VOID", "I")     /* the end of PRINT USING: 1 when a new line follows */        \
    X(INPUT, "input", "VOID", "SIR*")          /* INPUT: prompt, flags (RBIR_INPUT_*), variables */           \
    X(LINE_INPUT, "line_input", "VOID", "SIR") /* LINE INPUT: prompt, flags, variable */                      \
    X(LEFT, "left$", "STR", "SI")                                                                             \
    X(RIGHT, "right$", "STR", "SI")                                                                           \
    X(MID, "mid$", "STR", "SIL")    /* the length is RBRT_NO_LENGTH when it is left out */                    \
    X(INSTR, "instr", "I16", "ISS") /* start, string, what to find */                                         \
    X(LCASE, "lcase$", "STR", "S")                                                                            \
    X(UCASE, "ucase$", "STR", "S")                                                                            \
    X(LTRIM, "ltrim$", "STR", "S")                                                                            \
    X(RTRIM, "rtrim$", "STR", "S")                                                                            \
    X(SPACE, "space$", "STR", "I")                                                                            \
    X(STRING_CODE, "string$", "STR", "II")                                                                    \
    X(STRING_CHAR, "string$", "STR", "IS")                                                                    \
    X(CHR, "chr$", "STR", "I")                                                                                \
    X(ASC, "asc", "I16", "S")                                                                                 \
    X(LEN, "len", "I16", "S")                                                                                 \
    X(STR, "str$", "STR", "N")                                                                                \
    X(VAL, "val", "DBL", "S")                                                                                 \
    X(HEX, "hex$", "STR", "N")                                                                                \
    X(OCT, "oct$", "STR", "N")                                                                                \
    X(MKI, "mki$", "STR", "I")                                                                                \
    X(MKL, "mkl$", "STR", "L")                                                                                \
    X(MKS, "mks$", "STR", "N") /* a SINGLE value, rounded */                                                  \
    X(MKD, "mkd$", "STR", "D")                                                                                \
    X(MKSMBF, "mksmbf$", "STR", "N")                                                                          \
    X(MKDMBF, "mkdmbf$", "STR", "D")                                                                          \
    X(CVI, "cvi", "I16", "S")                                                                                 \
    X(CVL, "cvl", "I32", "S")                                                                                 \
    X(CVS, "cvs", "SNG", "S")                                                                                 \
    X(CVD, "cvd", "DBL", "S")                                                                                 \
    X(CVSMBF, "cvsmbf", "SNG", "S")                                                                           \
    X(CVDMBF, "cvdmbf", "DBL", "S")                                                                           \
    X(MID_ASSIGN, "mid$=", "VOID", "RILS") /* MID$(v, start, length) = s */                                   \
    X(LSET, "lset", "VOID", "RS")                                                                             \
    X(RSET, "rset", "VOID", "RS")                                                                             \
    X(RND, "rnd", "SNG", "")                                                                                  \
    X(RND_ARG, "rnd", "SNG", "N")                                                                             \
    X(RANDOMIZE, "randomize", "VOID", "D")                                                                    \
    X(TIMER, "timer", "SNG", "")                                                                              \
    X(POS, "pos", "I16", "I")                                                                                 \
    X(INKEY, "inkey$", "STR", "")                                                                             \
    X(FRE, "fre", "I32", "N")     /* FRE of a number */                                                       \
    X(FRE_STR, "fre", "I32", "S") /* FRE of a string: the string space, collected */                          \
    RBIR_RT_LIST_PARTS(X)

#define RBIR_RT_ENUM(id, text, result, args) RBIR_RT_##id,

    typedef enum
    {
        RBIR_RT_LIST(RBIR_RT_ENUM) RBIR_RT_COUNT
    } rbir_rt;

#undef RBIR_RT_ENUM

/* RT_INPUT's and RT_LINE_INPUT's flags. */
#define RBIR_INPUT_SEMI       0x01  ///< A ; after INPUT: the cursor stays on the line after Enter.
#define RBIR_INPUT_NOQUESTION 0x02  ///< The prompt was followed by a comma: no question mark.

/* END's kinds. */
#define RBIR_END_END    0
#define RBIR_END_STOP   1
#define RBIR_END_SYSTEM 2
#define RBIR_END_MODULE 3  ///< The end of the main module's code: as END, but No RESUME in an error handler

/* RESUME's kinds. */
#define RBIR_RESUME_RETRY 0  ///< RESUME, RESUME 0: the statement that failed, again
#define RBIR_RESUME_NEXT  1  ///< RESUME NEXT: the statement table's next of the one that failed
#define RBIR_RESUME_LABEL 2  ///< RESUME label: a, in the main module

/* The events of ONEVENT and EVENT, and their argument: what QBasic takes. */
#define RBIR_EV_TIMER 0  ///< ON TIMER(seconds): a LONG of 1 to 86400
#define RBIR_EV_KEY   1  ///< ON KEY(n): 1 to 25, 30 or 31; KEY(0) ON, OFF and STOP are every key's
#define RBIR_EV_PLAY  2  ///< ON PLAY(notes): 1 to 32
#define RBIR_EV_COM   3  ///< ON COM(port): 1 or 2
#define RBIR_EV_STRIG 4  ///< ON STRIG(button): 0, 2, 4 or 6; STRIG ON alone is every button's
#define RBIR_EV_PEN   5  ///< ON PEN: no argument
#define RBIR_EV_COUNT 6

/* EVENT's actions. */
#define RBIR_EVENT_OFF  0
#define RBIR_EVENT_ON   1
#define RBIR_EVENT_STOP 2

    /** An instruction: 16 bytes. */
    typedef struct
    {
        uint8_t op;  ///< rbir_opcode
        uint8_t t;   ///< rbir_type: the result's, or the operation's
        uint8_t t2;  ///< rbir_type: a source's, or the result's (see the opcode)
        uint8_t x;   ///< An extra small operand (see the opcode)
        int32_t a;
        int32_t b;
        int32_t c;
    } rbir_insn;

/* Slot flags. */
#define RBIR_SF_PARAM  0x01  ///< A parameter: it holds the address the caller passed.
#define RBIR_SF_TEMP   0x02  ///< A temporary of a statement.
#define RBIR_SF_STATIC 0x04  ///< An array allocated with the slot, from its bounds (a $STATIC array).
#define RBIR_SF_RESULT 0x08  ///< A FUNCTION's or DEF FN's result.
#define RBIR_SF_HIDDEN 0x10  ///< Made by the checker: a FOR's limit and step, a SELECT CASE's value.

    /** A slot. */
    typedef struct
    {
        uint8_t  type;   ///< rbir_type: what the slot holds (RBIR_PTR for a scalar parameter)
        uint8_t  etype;  ///< An array's elements' type, a parameter's target type
        uint8_t  ndims;  ///< A $STATIC array's dimensions
        uint8_t  flags;  ///< RBIR_SF_*
        uint32_t size;   ///< The width of a FIX, the size of a REC, the size of an array's element
        uint32_t name;   ///< The variable's name in the program's names, UINT32_MAX for a temporary
        uint8_t  btype;  ///< Its QBasic type (rb_type), for the debugger: a name with its suffix
        uint8_t  pad[3];
        uint32_t utype;   ///< A record's (or an array of records') user type, UINT32_MAX for none
        uint32_t bounds;  ///< A $STATIC array's bounds: index of 2 * ndims numbers in the program's bounds
    } rbir_slot;

/* Procedure kinds. */
#define RBIR_PROC_MAIN     0
#define RBIR_PROC_SUB      1
#define RBIR_PROC_FUNCTION 2
#define RBIR_PROC_DEFFN    3

    /** A procedure: the main module's code, a SUB, a FUNCTION or a DEF FN. */
    typedef struct
    {
        uint32_t   name;   ///< Its name, UINT32_MAX for the main module
        uint8_t    kind;   ///< RBIR_PROC_*
        uint8_t    rtype;  ///< A function's result's storage type
        uint16_t   pad;
        uint32_t   nparams;  ///< Its parameters: slots 0 to nparams - 1
        uint32_t   result;   ///< A function's result slot
        uint32_t   source;   ///< The index of its procedure in the program (rbf_program's procs)
        rbir_slot *slots;
        uint32_t   nslots;
        uint32_t   cslots;
        rbir_insn *code;
        uint32_t   ncode;
        uint32_t   ccode;
    } rbir_proc;

    /** A constant: a number of type type, or a string of the pool. */
    typedef struct
    {
        uint8_t  type;  ///< RBIR_I16, RBIR_I32, RBIR_SNG, RBIR_DBL or RBIR_STR
        uint8_t  pad[3];
        uint32_t len;  ///< A string's length

        union
        {
            int32_t  i;    ///< INTEGER and LONG
            double   d;    ///< SINGLE and DOUBLE
            uint32_t off;  ///< A string's offset in the pool
        };
    } rbir_const;

    /** A statement: where it is, for errors, ERL, the debugger and RESUME. */
    typedef struct
    {
        uint32_t proc;  ///< Its procedure in the program (rbf_program's procs)
        uint32_t line;  ///< Its line in that procedure
        uint16_t col;   ///< Its column in the line as listed
        uint16_t pad;
        int32_t  erl;     ///< The number of the last numbered line at or before it, 0 if none: ERL
        uint32_t irproc;  ///< The IR procedure it is in
        uint32_t insn;    ///< Its STMT instruction
        uint32_t next;    ///< Where RESUME NEXT goes on after it: the instruction after its own, in its procedure
    } rbir_stmt;

    /** A DATA item, as typed: its text in the pool. */
    typedef struct
    {
        uint32_t off;
        uint32_t len;
        uint8_t  quoted;  ///< It was in quotes: a string, never a number
        uint8_t  pad[3];
    } rbir_data;

    /** An element of a user type. */
    typedef struct
    {
        uint32_t name;    ///< Its name
        uint32_t offset;  ///< Its offset in the record
        uint8_t  type;    ///< rbir_type: I16, I32, F32, DBL, FIX or REC
        uint8_t  btype;   ///< rb_type
        uint8_t  pad[2];
        uint32_t size;   ///< Its size: a FIX's width, a REC's size
        uint32_t utype;  ///< A REC's type
    } rbir_element;

    /** A user type, TYPE ... END TYPE. */
    typedef struct
    {
        uint32_t      name;
        uint32_t      size;
        rbir_element *elements;
        uint32_t      nelements;
    } rbir_utype;

    /** A program. */
    typedef struct
    {
        rbir_proc **procs;  ///< procs[0] is the main module
        uint32_t    nprocs;
        uint32_t    cprocs;
        rbir_slot  *globals;
        uint32_t    nglobals;
        uint32_t    cglobals;
        rbir_const *consts;
        uint32_t    nconsts;
        uint32_t    cconsts;
        char       *pool;  ///< String constants' and DATA's text
        uint32_t    npool;
        uint32_t    cpool;
        rbir_stmt  *stmts;
        uint32_t    nstmts;
        uint32_t    cstmts;
        rbir_data  *data;
        uint32_t    ndata;
        uint32_t    cdata;
        int32_t    *bounds;  ///< $STATIC arrays' bounds, lower and upper of each dimension
        uint32_t    nbounds;
        uint32_t    cbounds;
        rbir_utype *utypes;
        uint32_t    nutypes;
        uint32_t    cutypes;
        uint32_t   *common;  ///< The global slots COMMON names, in its order: what CHAIN hands on (D339)
        uint32_t    ncommon;
        uint32_t    ccommon;
    } rbir_program;

    /**
     * An array's descriptor, which an RBIR_ARR slot points to. Its elements are in column-major order, the first
     * subscript varying fastest, as QBasic keeps them; their storage types are those of slots (a SINGLE is a float, a
     * string a descriptor).
     */
    typedef struct
    {
        uint8_t  etype;    ///< The elements' rbir_type
        uint8_t  ndims;    ///< 0 while not dimensioned
        uint8_t  dynamic;  ///< ERASE frees it and REDIM may dimension it again
        uint8_t  pad;
        uint32_t esize;  ///< An element's size in bytes
        uint32_t count;  ///< How many elements
        void    *data;
        int32_t  lower[RBIR_MAX_DIMS];
        int32_t  upper[RBIR_MAX_DIMS];
    } rbir_array;

    /* Building a program. Every function that adds returns the new thing's index, or UINT32_MAX if out of memory. */
    rbir_program *rbir_program_new(void);
    void          rbir_program_free(rbir_program *p);
    uint32_t      rbir_add_proc(rbir_program *p, uint8_t kind, uint32_t name);
    uint32_t      rbir_add_slot(rbir_program *p, rbir_proc *proc, const rbir_slot *slot);  ///< proc NULL: global
    uint32_t      rbir_emit(rbir_proc *proc, rbir_opcode op, rbir_type t, rbir_type t2, uint8_t x, int32_t a, int32_t b,
                            int32_t c);
    uint32_t      rbir_add_number(rbir_program *p, rbir_type type, double value);
    uint32_t      rbir_add_string(rbir_program *p, const char *text, size_t len);
    uint32_t      rbir_add_stmt(rbir_program *p, const rbir_stmt *stmt);
    uint32_t      rbir_add_data(rbir_program *p, const char *text, size_t len, bool quoted);
    uint32_t      rbir_add_bounds(rbir_program *p, const int32_t *bounds, uint32_t n);
    uint32_t      rbir_add_utype(rbir_program *p, uint32_t name);
    uint32_t      rbir_add_common(rbir_program *p, uint32_t slot);  ///< A global slot COMMON names, once
    uint32_t      rbir_add_element(rbir_utype *u, const rbir_element *e);

    /** The bytes a value of a storage type takes in memory (an array's element, a record's element). */
    uint32_t    rbir_type_size(rbir_type t);
    const char *rbir_type_name(rbir_type t);
    const char *rbir_op_name(rbir_opcode op);
    const char *rbir_rt_name(rbir_rt fn);
    /** A runtime function's arguments, as RBIR_RT_LIST writes them. */
    const char *rbir_rt_args(rbir_rt fn);

    /**
     * Writes a program as text, one procedure after another and one instruction a line, into @p buf of @p size
     * bytes (NUL-terminated if @p size is not 0). Returns the length the whole text needs.
     */
    size_t rbir_dump(const rbir_program *p, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif