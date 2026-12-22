// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file internal.h
 * @brief What the interpreter's files share: the machine, its frames and cells, its handlers and traps (D323, D326).
 */

#ifndef RBASIC_INTERP_INTERNAL_H
#define RBASIC_INTERP_INTERNAL_H

#include "graphics/gfx.h"
#include "interp/interp.h"
#include "io/io.h"
#include "runtime/format.h"
#include "runtime/number.h"
#include "runtime/string.h"

#define RBI_STRING_SPACE  53248   ///< QBasic's string space, about 52 KB of DGROUP
#define RBI_STRING_ORIGIN 0x2000  ///< Where it starts in DGROUP, for SADD: above CALL ABSOLUTE's stack (D327)
#define RBI_FAR_MEMORY    160102  ///< FRE(-1) without arrays: QBasic 1.1's 140102 with 20,000 bytes of them (D332)
#define RBI_STACK_FREE    1048    ///< FRE(-2): the stack QBasic 1.1 had left, whatever the depth (D332)
#define RBI_STACK_USED    56      ///< FRE(-2) after CLEAR ,,n: n less what QBasic's own calls held of it (D339)

/*
 * What the runtime functions of CLEAR, RUN and CHAIN return for the machine to do (D339): they are not errors, and
 * the interpreter's loop and compiled programs' runtime act on them where they handle errors.
 */
#define RBI_DO_CLEAR      1001  ///< CLEAR ran: the GOSUB stack is forgotten, and the program goes on
#define RBI_DO_RUN        1002  ///< RUN: the program starts again at run_pc of the main module, everything cleared
#define RBI_DO_CHAIN      1003  ///< CHAIN or RUN file$: the program chain_name names runs in this one's place
/*
 * Ctrl+Break or Ctrl+C stopped a line being read, as QBasic 1.1 stops (D330): INPUT breaks before its own statement,
 * which asks again when the program goes on; LINE INPUT and RANDOMIZE's question break before the next one. Nothing
 * was read. A compiled program ends, as at Ctrl+Break.
 */
#define RBI_DO_BREAK      1004  ///< Break before the statement, which runs again
#define RBI_DO_BREAK_NEXT 1005  ///< Break before the next statement

#define RBI_FAR_OVERHEAD 5170  ///< SETMEM(0) less FRE(-1) in a program without arrays nor files (D339)
#define RBI_FAR_LEAST    1030  ///< The least FRE(-1) a SETMEM that gives memory back leaves (D339)

typedef union
{
    int16_t  i;
    int32_t  l;
    float    f;
    double   d;
    rbrt_str s;
    void    *p;
} rbi_cell;

/* What a frame is. */
#define RBI_FRAME_PROC  0  ///< A procedure's call, or the main module's
#define RBI_FRAME_EVENT 1  ///< An event's handler run from a procedure: the main module's cells, borrowed
#define RBI_FRAME_ERROR 2  ///< An error's handler run from a procedure: the main module's cells, borrowed

typedef struct rbi_frame rbi_frame;

/** The fast forms of instructions (fast.c): what the loop runs without the runtime's general numbers (D332). */
enum
{
    RBI_F_SLOW,  ///< The general path
    RBI_F_STMT,
    RBI_F_NOP,  ///< NOP, and ARG, which the instruction before it reads
    RBI_F_JMP,
    RBI_F_JZ16,
    RBI_F_JNZ16,
    RBI_F_LDK2,     ///< An INTEGER constant
    RBI_F_LDK4,     ///< A LONG constant
    RBI_F_LDK8,     ///< A SINGLE or DOUBLE constant being computed
    RBI_F_MOV2,     ///< INTEGER to INTEGER
    RBI_F_MOV4,     ///< LONG to LONG
    RBI_F_MOV8,     ///< DOUBLE to DOUBLE, SINGLE to SINGLE being computed
    RBI_F_MOVF,     ///< SINGLE to SINGLE in memory
    RBI_F_MOVN,     ///< Between other numeric types
    RBI_F_I16_I32,  ///< LONG to INTEGER
    RBI_F_I32_I16,  ///< INTEGER to LONG
    RBI_F_D_I16,    ///< INTEGER to a SINGLE or DOUBLE being computed
    RBI_F_D_I32,    ///< LONG to a SINGLE or DOUBLE being computed
    RBI_F_F32_D,    ///< A SINGLE or DOUBLE being computed to a SINGLE in memory
    RBI_F_S_F32,    ///< A SINGLE in memory to one being computed
    RBI_F_D_F32,    ///< A SINGLE in memory to a DOUBLE
    RBI_F_ELEM1,    ///< An element of an array of one dimension
    RBI_F_LEN,      ///< RT LEN: a string's length
    RBI_F_FLD,
    RBI_F_ADD16,
    RBI_F_SUB16,
    RBI_F_MUL16,
    RBI_F_AND16,
    RBI_F_OR16,
    RBI_F_XOR16,
    RBI_F_EQ16,  ///< = <> < <= > >= of INTEGERs, in rbrt_op's order
    RBI_F_NE16,
    RBI_F_LT16,
    RBI_F_LE16,
    RBI_F_GT16,
    RBI_F_GE16,
    RBI_F_ADD32,
    RBI_F_SUB32,
    RBI_F_MUL32,
    RBI_F_AND32,
    RBI_F_OR32,
    RBI_F_XOR32,
    RBI_F_EQ32,
    RBI_F_NE32,
    RBI_F_LT32,
    RBI_F_LE32,
    RBI_F_GT32,
    RBI_F_GE32,
    RBI_F_ADDD,  ///< + - * / of SINGLEs or DOUBLEs being computed
    RBI_F_SUBD,
    RBI_F_MULD,
    RBI_F_DIVD,
    RBI_F_EQD,
    RBI_F_NED,
    RBI_F_LTD,
    RBI_F_LED,
    RBI_F_GTD,
    RBI_F_GED,
};

struct rbi_frame
{
    const rbir_proc *proc;
    const uint8_t   *forms;  ///< Its code's fast forms
    uint32_t         index;  ///< Its procedure's index in the program
    rbi_cell        *cells;
    rbi_frame       *caller;
    uint32_t         ret_pc;    ///< Where the caller goes on
    int32_t          dst;       ///< The caller's slot for a function's result
    uint8_t          dst_type;  ///< Its type
    uint8_t          kind;      ///< RBI_FRAME_*
    uint8_t          trap;      ///< An event frame's trap
    uint32_t         gosub;     ///< The GOSUB stack's depth when the frame was made: its RETURNs go no lower
    uint32_t         stmt;      ///< The statement the frame is at
};

/** A GOSUB's return, or an event's: trap is its trap plus one, 0 for a GOSUB. */
typedef struct
{
    uint32_t pc;
    uint8_t  trap;
} rbi_gosub;

/* The traps: ON TIMER, ON KEY(1 to 31), ON PLAY, ON COM(1, 2), ON STRIG(0 to 7), ON PEN. */
#define RBI_TRAP_TIMER 0
#define RBI_TRAP_KEY   0  ///< Plus the key's number, 1 to 31
#define RBI_TRAP_PLAY  32
#define RBI_TRAP_COM   32  ///< Plus the port, 1 or 2
#define RBI_TRAP_STRIG 35  ///< Plus the button, 0 to 7
#define RBI_TRAP_PEN   43
#define RBI_TRAPS      44

/** A trap: its handler, its state (RBIR_EVENT_*), an event that came and waits, and whether its handler runs. */
typedef struct
{
    int32_t handler;
    uint8_t state;
    bool    pending;
    bool    held;
} rbi_trap;

#define RBI_KEYS 64  ///< The keys the machine keeps, taken from the keyboard and not yet read

struct rbi_machine
{
    const rbir_program *prog;
    uint8_t           **forms;  ///< Each procedure's fast forms
    size_t             *plain;  ///< Each procedure's cells' bytes when it has no strings, records or arrays, else 0
    void              **spare_cells;   ///< A plain procedure's cells, kept from its last return for its next call
    rbi_frame          *spare_frames;  ///< Frames kept for the next calls, through their caller
    uint32_t            nspare_frames;
    rbi_host            host;
    rbrt_heap           heap;
    void               *heap_mem;
    rbrt_rnd_state      rnd;
    rbi_cell           *globals;
    rbi_frame          *frame;
    rbi_frame          *main;  ///< The main module's frame, at the bottom
    uint32_t            depth;
    uint32_t            pc;
    uint32_t            stmt;
    int                 error;
    bool                done;
    bool                system;
    bool                brk;  ///< rbi_break(): stop at the next mark
    rbi_status          done_status;
    bool                resume_mark;  ///< Run the statement at pc without calling the hook for its mark again
    bool                immediate;    ///< rbi_immediate() runs a line: its errors end neither it nor the program
    rbi_gosub          *gosub;
    uint32_t            ngosub;
    uint32_t            cgosub;
    uint32_t            data;  ///< The next DATA item READ reads
    rbrt_using using;
    int using_to;  ///< Where PRINT USING writes: 0 the screen, -1 the printer, else a file
    bool (*hook)(void *ctx, uint32_t stmt);
    void *hook_ctx;

    /* The runtime's parts */
    rbs_console  con;
    rbg_screen   gfx;
    rbio         io;
    rbsnd_state  snd;
    rbsnd_output snd_out;     ///< The machine's own output, which passes the host's on and keeps its clock
    rbhw        *hw;          ///< The PC a program sees: PEEK, POKE, INP, OUT, CALL ABSOLUTE (D327)
    size_t       far_bytes;   ///< The bytes of the arrays of numbers, records and fixed-length strings: FRE(-1)
    int32_t      stack_size;  ///< CLEAR's stack size, 0 for QBasic's own: FRE(-2)
    uint32_t     run_pc;      ///< RUN's instruction in the main module
    char        *chain_name;  ///< CHAIN's or RUN's file, from malloc()
    bool         chain_keep;  ///< CHAIN: the files stay open and COMMON's variables are handed on
    size_t       far_given;   ///< The bytes SETMEM gave back from the far heap's top
    size_t       far_lost;    ///< What SETMEM lost rounding the far heap's least top to a paragraph
    bool         hw_polls;    ///< The host has a joystick or a mouse, which the marks look at now and then
    uint32_t     hw_ticks;    ///< Marks until they look at them again

    /* The keyboard: keys taken from the host, which ON KEY did not trap */
    int    keys[RBI_KEYS];
    size_t nkeys;

    /* ON ERROR */
    int32_t    on_error;    ///< The handler's instruction in the main module, RBIR_NO_OP for none
    bool       in_handler;  ///< The handler runs: until RESUME
    int        err;         ///< ERR
    int32_t    erl;         ///< ERL
    uint32_t   err_stmt;    ///< The statement that failed
    rbi_frame *err_frame;   ///< Its frame
    uint32_t   err_gosub;   ///< The GOSUB stack's depth then

    /* Events */
    rbi_trap traps[RBI_TRAPS];
    bool     trapping;      ///< A trap is ON or STOP: the marks look for events
    bool     returned;      ///< Back from an event's handler: the statement runs before the next event is taken
    int32_t  timer_period;  ///< ON TIMER's seconds
    double   timer_start;   ///< When the period started, in seconds of the console's clock
    size_t   com_seen[2];   ///< The bytes waiting at each serial port when it was last looked at

    /* The music clock, from the console's clock between statements */
    double music_last;   ///< The clock's time when the music last advanced, -1 when not known
    double music_ticks;  ///< The fraction of a tick not yet given

    /* LPRINT */
    void *printer;  ///< The handle of LPT1:, opened by the first LPRINT
    int   lpos;     ///< The printer's column, from 0
    int   lwidth;   ///< WIDTH LPRINT

    /* FIELD's next offset, and the variables VARPTR$ named, by their VARPTR */
    uint32_t field_offset;
    bool     fields_used;  ///< A FIELD ran, whose variables may have to be forgotten

    struct rbi_ref
    {
        void    *p;
        uint8_t  type;
        uint32_t width;
        uint16_t offset;  ///< Its VARPTR
    } *refs;

    uint32_t nrefs;
    uint32_t crefs;
};

/**
 * CLEAR, and the start of RUN: every variable and array of the main module and the procedures' STATIC ones emptied,
 * the files closed (but by CHAIN), the traps and ON ERROR's handler forgotten. The caller forgets the GOSUBs and the
 * procedures' frames, which compiled programs keep themselves.
 */
void rbi_clear(rbi_machine *m, bool close_files);
/**
 * CHAIN or RUN file$: loads the program chain_name names and makes it the machine's (interp.c). An error before the
 * old program is let go leaves @p swapped false, and the old program may trap it; after, the machine cannot go on.
 */
int  rbi_chain(rbi_machine *m, bool *swapped);

/** FRE(-1): the far heap's bytes left for arrays, after what SETMEM gave back. */
int32_t rbi_far_free(const rbi_machine *m);
/** SETMEM(change): gives back or takes again memory of the far heap, and gives its size (D339). */
int32_t rbi_setmem(rbi_machine *m, int32_t change);

/** The bytes an array takes from the far heap that FRE(-1) counts: QBasic gives whole paragraphs of 16 (D339). */
static inline size_t rbi_far_size(const rbir_array *a)
{ return a->etype == RBIR_STR ? 0 : ((size_t)a->count * a->esize + 15) & ~(size_t)15; }

void    *rbi_addr(rbi_machine *m, int32_t op);
void    *rbi_obj(rbi_machine *m, int32_t op);
rbrt_num rbi_num(rbi_machine *m, int32_t op, rbir_type t);
int      rbi_set_num(rbi_machine *m, int32_t op, rbir_type t, rbrt_num n);
int      rbi_runtime(rbi_machine *m, const rbir_insn *in, uint32_t pc);

/* runtime.c: the arguments of RT */
const rbir_insn *rbi_arg(rbi_machine *m, uint32_t pc, uint32_t i);
rbrt_num         rbi_num_arg(rbi_machine *m, uint32_t pc, uint32_t i);
int              rbi_int_arg(rbi_machine *m, uint32_t pc, uint32_t i);
double           rbi_dbl_arg(rbi_machine *m, uint32_t pc, uint32_t i);
rbrt_str        *rbi_str_arg(rbi_machine *m, uint32_t pc, uint32_t i);
/** Assigns a number or text to a variable an ARG names by reference. */
int              rbi_assign_text(rbi_machine *m, const rbir_insn *a, const uint8_t *text, size_t len);
int              rbi_assign_number(rbi_machine *m, const rbir_insn *a, rbrt_num n);
rb_type          rbi_basic_type(rbir_type t);

/* parts.c: the console's, the graphics', the sound's and the files' runtime functions */
int  rbi_runtime_parts(rbi_machine *m, const rbir_insn *in, uint32_t pc, void *dst);
/** LPRINT's output, on LPT1:, opened by the first; the column it leaves is LPOS's. */
int  rbi_lprint(rbi_machine *m, const uint8_t *text, size_t len);
/** A sink of PRINT USING's text on the printer. */
void rbi_lprint_sink(void *ctx, const uint8_t *text, size_t len);

/* fast.c */
/** Each procedure's fast forms, from malloc(); NULL if out of memory. */
uint8_t **rbi_fast_forms(const rbir_program *prog);
void      rbi_fast_free(uint8_t **forms, uint32_t n);

/* hw.c: PEEK, POKE, VARPTR, CALL ABSOLUTE and the rest of the hardware's functions */
int  rbi_runtime_hw(rbi_machine *m, const rbir_insn *in, uint32_t pc, void *dst);
/** VARPTR of the variable an ARG names by reference, as a variable of its own: VARPTR$'s offset. */
int  rbi_hw_varptr(rbi_machine *m, const rbir_insn *a, uint16_t *offset);
/** The model forgets the variables whose storage lies from @p low to before @p high: it is going away. */
void rbi_hw_release(rbi_machine *m, const void *low, const void *high);

/* events.c */
/** Sets up the console, the files, the sound and the traps of a new machine. */
int    rbi_parts_init(rbi_machine *m);
void   rbi_parts_free(rbi_machine *m);
/** The end of the program: files closed, music stopped. */
void   rbi_parts_end(rbi_machine *m);
/** At a statement mark: the music clock, and the events that came. Returns the trap to take, or -1. */
int    rbi_poll(rbi_machine *m);
/** The console's clock, in seconds since midnight. */
double rbi_clock(rbi_machine *m);
int    rbi_sleep(rbi_machine *m, bool has_seconds, long seconds);
/**
 * The music clock, in seconds: the system's clock of microseconds (rbi_host's hw), or the console's when it has none.
 */
double rbi_music_now(rbi_machine *m);
/** Lets the music clock's time since it was last looked at pass for the music: at statement marks and in waits. */
void   rbi_music_sync(rbi_machine *m);
/** After PLAY, SOUND or BEEP: the music's time starts from now, if anything is left to play. */
void   rbi_music_start(rbi_machine *m);
/** Whether music plays or waits in the queue. */
bool   rbi_music_on(const rbi_machine *m);
/** Plays what the queue holds to its end, as QBasic's music goes on after END. */
void   rbi_music_finish(rbi_machine *m);
int    rbi_on_event(rbi_machine *m, const rbir_insn *in);
int    rbi_event(rbi_machine *m, const rbir_insn *in);
/** Forgets the FIELD variables between two addresses: a frame or an array going away. */
void   rbi_forget_fields(rbi_machine *m, const void *from, const void *to);

#endif