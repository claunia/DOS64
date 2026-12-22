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
 * @file front.h
 * @brief RBASIC's front end: one line of QBasic, its tokens, its tree, its listing and its syntax error (D320).
 *
 * A line is parsed by itself, as QBasic parses a line when the cursor leaves it: rbf_line_parse() turns its text into
 * tokens and a tree of its statements, or into a syntax error with QBasic's message and the column QBasic puts the
 * cursor on. A parsed line is listed again by rbf_line_list() as QBasic re-lists it: keywords in capitals, its spacing,
 * its numbers rewritten, its names spelt as they were last typed anywhere in the program. A line with an error keeps
 * its text as typed.
 *
 * Names are kept in a table the whole program shares (rbf_names), so that a name's spelling is one, as in QBasic. The
 * tree does not decide what a name is: `x(1)` is an RBF_N_VAR with arguments, which the checker makes an array
 * element or a function call once it knows the program's DIMs and FUNCTIONs.
 */

#ifndef RBASIC_FRONT_FRONT_H
#define RBASIC_FRONT_FRONT_H

#include "common/rbasic.h"
#include "front/keywords.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* ---- Keywords ------------------------------------------------------------------------------------------------ */

#define RBF_KW_ENUM(id, text, flags) RBF_KW_##id,

    /** QBasic's reserved words, from keywords.h. */
    typedef enum
    {
        RBF_KW_NONE,
        RBF_KEYWORD_LIST(RBF_KW_ENUM) RBF_KW_COUNT
    } rbf_keyword;

#undef RBF_KW_ENUM

    /** The word of a keyword as QBasic lists it ("PRINT", "CHR$"). */
    const char *rbf_keyword_text(rbf_keyword kw);
    /** A keyword's RBF_KWF_* flags. */
    unsigned    rbf_keyword_flags(rbf_keyword kw);
    /** The keyword spelt by @p len bytes at @p word, whatever their case, or RBF_KW_NONE. */
    rbf_keyword rbf_keyword_find(const char *word, size_t len);

    /* ---- Names --------------------------------------------------------------------------------------------------- */

    /** The table of a program's names: one entry per name whatever its case and its suffix, with its spelling. */
    typedef struct rbf_names rbf_names;

#define RBF_NO_NAME UINT32_MAX

    rbf_names  *rbf_names_new(void);
    void        rbf_names_free(rbf_names *names);
    /** The name spelt @p len bytes at @p text (no suffix), added if new with that spelling. */
    uint32_t    rbf_names_intern(rbf_names *names, const char *text, size_t len);
    /** The name spelt by @p text whatever its case, or RBF_NO_NAME. */
    uint32_t    rbf_names_find(const rbf_names *names, const char *text, size_t len);
    /** Spells a name as @p text: the last spelling typed is the one every line lists, as in QBasic. */
    void        rbf_names_respell(rbf_names *names, uint32_t id, const char *text, size_t len);
    /** A name's spelling, NUL-terminated. */
    const char *rbf_names_text(const rbf_names *names, uint32_t id);
    /** How many names the table holds; their ids are 0 to this less one. */
    uint32_t    rbf_names_count(const rbf_names *names);

    /* ---- Messages ------------------------------------------------------------------------------------------------ */

    /** The syntax errors QBasic gives when a line is entered, with its words, measured on QBasic 1.1. */
#define RBF_MESSAGE_LIST(X)                                                                         \
    X(NONE, "")                                                                                     \
    X(SYNTAX, "Syntax error")                                                                       \
    X(OVERFLOW, "Overflow")                                                                         \
    X(ILLEGAL_NUMBER, "Illegal number")                                                             \
    X(IDENT_TOO_LONG, "Identifier too long")                                                        \
    X(INVALID_IDENT, "Invalid identifier")                                                          \
    X(OUTSIDE_PROC, "Illegal outside of SUB/FUNCTION")                                              \
    X(LINE_TOO_LONG, "Line too long")                                                               \
    X(EXP_EXPRESSION, "Expected: expression")                                                       \
    X(EXP_EOS, "Expected: end-of-statement")                                                        \
    X(EXP_STATEMENT, "Expected: statement")                                                         \
    X(EXP_RPAREN, "Expected: )")                                                                    \
    X(EXP_LPAREN, "Expected: (")                                                                    \
    X(EXP_COMMA, "Expected: ,")                                                                     \
    X(EXP_SEMI, "Expected: ;")                                                                      \
    X(EXP_EQ, "Expected: =")                                                                        \
    X(EXP_MINUS, "Expected: -")                                                                     \
    X(EXP_THEN, "Expected: THEN")                                                                   \
    X(EXP_TO, "Expected: TO")                                                                       \
    X(EXP_AS, "Expected: AS")                                                                       \
    X(EXP_CASE, "Expected: CASE")                                                                   \
    X(EXP_GOTO, "Expected: GOTO")                                                                   \
    X(EXP_GOSUB, "Expected: GOSUB")                                                                 \
    X(EXP_BASE, "Expected: BASE")                                                                   \
    X(EXP_INPUT, "Expected: INPUT")                                                                 \
    X(EXP_GOTO_GOSUB, "Expected: GOTO or GOSUB")                                                    \
    X(EXP_LABEL, "Expected: label or line number")                                                  \
    X(EXP_IDENT, "Expected: identifier")                                                            \
    X(EXP_IDENT_EOS, "Expected: identifier or end-of-statement")                                    \
    X(EXP_VARIABLE, "Expected: variable")                                                           \
    X(EXP_VARIABLE_EOS, "Expected: variable or end-of-statement")                                   \
    X(EXP_VARIABLE_RPAREN, "Expected: variable or )")                                               \
    X(EXP_COMMA_EOS, "Expected: , or end-of-statement")                                             \
    X(EXP_COMMA_RPAREN, "Expected: , or )")                                                         \
    X(EXP_SEMI_COMMA, "Expected: ; or ,")                                                           \
    X(EXP_LET, "Expected: variable=expression")                                                     \
    X(EXP_ON_OFF_STOP, "Expected: ON or OFF or STOP")                                               \
    X(EXP_WHILE_UNTIL_EOS, "Expected: WHILE or UNTIL or end-of-statement")                          \
    X(EXP_END, "Expected: DEF or FUNCTION or IF or SELECT or SUB or TYPE or end-of-statement")      \
    X(EXP_EXIT, "Expected: DEF or FUNCTION or SUB or DO or FOR")                                    \
    X(EXP_TYPE, "Expected: INTEGER or LONG or SINGLE or DOUBLE or STRING or identifier")            \
    X(EXP_TYPE_ANY, "Expected: ANY or INTEGER or LONG or SINGLE or DOUBLE or STRING or identifier") \
    X(EXP_SUB_FUNCTION, "Expected: FUNCTION or SUB")                                                \
    X(EXP_OPEN_MODE, "Expected: APPEND or INPUT or OUTPUT or RANDOM or BINARY")                     \
    X(EXP_OPEN_FOR, "Expected: FOR or ACCESS or LOCK or SHARED or AS or ,")                         \
    X(EXP_OPEN_ACCESS, "Expected: ACCESS or LOCK or SHARED or AS or ,")                             \
    X(EXP_OPEN_LOCK, "Expected: LOCK or SHARED or AS or ,")                                         \
    X(EXP_READ_WRITE, "Expected: READ or WRITE")                                                    \
    X(EXP_HASH_EXPRESSION, "Expected: # or expression")                                             \
    X(EXP_EXPRESSION_COMMA, "Expected: expression or ,")                                            \
    X(EXP_STEP_LPAREN, "Expected: STEP or (")                                                       \
    X(EXP_STEP_LPAREN_MINUS, "Expected: STEP or ( or -")                                            \
    X(EXP_LINE_BOX, "Expected: BF or B or , or end-of-statement")                                   \
    X(EXP_INPUT_ITEM, "Expected: # or ; or string constant or variable")                            \
    X(EXP_RELOP, "Expected: <, <=, >, >=, =, or <>")                                                \
    X(EXP_CASE_ITEM, "Expected: ELSE or expression or IS or <, <=, >, >=, =, or <>")                \
    X(EXP_SHARED, "Expected: SHARED")                                                               \
    X(EXP_SHARED_VARIABLE, "Expected: SHARED or variable")                                          \
    X(EXP_STEP_EOS, "Expected: STEP or end-of-statement")                                           \
    X(EXP_PUT_ACTION, "Expected: AND or OR or PRESET or PSET or XOR")                               \
    X(EXP_KEY, "Expected: OFF or ON or LIST or ( or expression")                                    \
    X(EXP_FN, "Expected: identifier that begins with FN")                                           \
    X(EXP_LPAREN_EOS, "Expected: ( or end-of-statement")                                            \
    X(EXP_ZERO_ONE, "Expected: 0 or 1")                                                             \
    X(EXP_OPEN_WRITE, "Expected: WRITE or LOCK or SHARED or AS or ,")                               \
    X(EXP_LETTER, "Expected: letter")                                                               \
    X(EXP_TO_EOS, "Expected: TO or end-of-statement")                                               \
    X(EXP_STATIC_EOS, "Expected: STATIC or end-of-statement")                                       \
    X(EXP_RESUME, "Expected: NEXT or label or line number or end-of-statement")                     \
    X(EXP_CONSTANT, "Expected: constant")

#define RBF_MSG_ENUM(id, text) RBF_MSG_##id,

    /** A syntax error's message. */
    typedef enum
    {
        RBF_MESSAGE_LIST(RBF_MSG_ENUM) RBF_MSG_COUNT
    } rbf_msg;

#undef RBF_MSG_ENUM

    /** A message's words, as QBasic shows them in its dialog. */
    const char *rbf_msg_text(rbf_msg msg);

    /* ---- Tokens -------------------------------------------------------------------------------------------------- */

    /** What a token is. */
    typedef enum
    {
        RBF_TK_END,      ///< The end of the line.
        RBF_TK_KEYWORD,  ///< A reserved word: kw.
        RBF_TK_NAME,     ///< A name: name, and its suffix in type.
        RBF_TK_FNNAME,   ///< A DEF FN function's name, FN included: name, type.
        RBF_TK_NUMBER,   ///< A number: its type in type, its value in num, its radix.
        RBF_TK_STRING,   ///< A string constant: text, without its quotes.
        RBF_TK_PUNCT,    ///< An operator or punctuation: punct.
        RBF_TK_REM,      ///< A comment after REM: text, all that follows the word.
        RBF_TK_QUOTE,    ///< A comment after ': text, all that follows the quote.
        RBF_TK_DATA,     ///< DATA's items, as typed: text, from the word DATA to a colon or the end.
        RBF_TK_BAD,      ///< A character that starts no token.
    } rbf_token_kind;

    /** Operators and punctuation. */
    typedef enum
    {
        RBF_P_NONE,
        RBF_P_LPAREN,  ///< (
        RBF_P_RPAREN,  ///< )
        RBF_P_COMMA,   ///< ,
        RBF_P_SEMI,    ///< ;
        RBF_P_COLON,   ///< :
        RBF_P_HASH,    ///< #, before a file number
        RBF_P_DOT,     ///< ., between a record and its element
        RBF_P_EQ,      ///< =
        RBF_P_NE,      ///< <> (also typed ><)
        RBF_P_LT,      ///< <
        RBF_P_GT,      ///< >
        RBF_P_LE,      ///< <= (also typed =<)
        RBF_P_GE,      ///< >= (also typed =>)
        RBF_P_PLUS,    ///< +
        RBF_P_MINUS,   ///< -
        RBF_P_MUL,     ///< *
        RBF_P_DIV,     ///< /
        RBF_P_IDIV,    ///< backslash
        RBF_P_POW,     ///< ^
    } rbf_punct;

    /* Token flags, set by the lexer and the parser, that the listing reads. */
#define RBF_TF_UNARY      0x0001u  ///< A - or + that is a sign, not a subtraction or an addition.
#define RBF_TF_SPACE      0x0002u  ///< A ( listed with a space before it (a procedure's header, `CALL`-less call).
#define RBF_TF_TIGHT      0x0004u  ///< A ( or - listed without a space before it (a function, a point's dash).
#define RBF_TF_SEMI       0x0008u  ///< PRINT's implied `;` is listed before this token.
#define RBF_TF_SEMI_AFTER 0x0010u  ///< PRINT's implied `;` is listed after this token (TAB and SPC at the end).
#define RBF_TF_IS         0x0020u  ///< CASE's implied `IS` is listed before this token.
#define RBF_TF_STMT       0x0040u  ///< The first token of a statement after a colon.
#define RBF_TF_ELSE1      0x0080u  ///< The ELSE of an IF in one line.
#define RBF_TF_QMARK      0x0100u  ///< A PRINT typed as `?`.
#define RBF_TF_ENDIF      0x0200u  ///< The END of an ENDIF typed as one word (its IF is the next token).
#define RBF_TF_UPPER   0x0400u  ///< A name QBasic lists in capitals, as a keyword: LINE's B and BF, DEFtype's letters.
#define RBF_TF_NOSPACE 0x0800u  ///< Listed without a space before it: DEFtype's dash.

    /** One token of a line. */
    typedef struct
    {
        uint8_t  kind;   ///< rbf_token_kind
        uint8_t  type;   ///< A name's suffix or a number's type (rb_type), RB_TYPE_NONE without
        uint8_t  radix;  ///< A number's: 10, 16 (&H) or 8 (&O)
        uint8_t  pad;
        uint16_t flags;  ///< RBF_TF_*
        uint16_t col;    ///< Its column in the line as typed, from 0
        uint16_t len;    ///< Its length as typed
        uint16_t gap;    ///< How many blanks were typed before it
        uint16_t lcol;   ///< Its column in the line as listed, from 0
        uint16_t v;      ///< kw (RBF_TK_KEYWORD) or punct (RBF_TK_PUNCT)
        uint32_t name;   ///< The name (RBF_TK_NAME, RBF_TK_FNNAME)
        uint32_t text;   ///< Offset of its text in the line's pool (strings, comments, DATA)
        uint32_t textlen;

        union
        {
            int32_t i;  ///< INTEGER and LONG numbers
            double  d;  ///< SINGLE and DOUBLE numbers (a SINGLE's value, rounded to a float)
        } num;
    } rbf_token;

    /* ---- The tree ------------------------------------------------------------------------------------------------ */

    /** Arithmetic and logical operators of RBF_N_BINARY. */
    typedef enum
    {
        RBF_OP_NONE,
        RBF_OP_POW,
        RBF_OP_MUL,
        RBF_OP_DIV,
        RBF_OP_IDIV,
        RBF_OP_MOD,
        RBF_OP_ADD,
        RBF_OP_SUB,
        RBF_OP_EQ,
        RBF_OP_NE,
        RBF_OP_LT,
        RBF_OP_GT,
        RBF_OP_LE,
        RBF_OP_GE,
        RBF_OP_AND,
        RBF_OP_OR,
        RBF_OP_XOR,
        RBF_OP_EQV,
        RBF_OP_IMP,
    } rbf_op;

    /**
     * The kinds of nodes: X(id, "NAME"). Each kind's children are documented in D320 and by rbf_node_dump()'s tests;
     * an optional part that is left out is a NULL child, so that positions stay fixed.
     */
#define RBF_NODE_LIST(X)                                                                                          \
    /* Expressions */                                                                                             \
    X(NUM, "num")         /* num, type: a number constant */                                                      \
    X(STR, "str")         /* text: a string constant */                                                           \
    X(VAR, "var")         /* name, type; kids: arguments if F_PARENS: variable, array, function or call */        \
    X(FN, "fn")           /* name, type; kids: arguments: a DEF FN function */                                    \
    X(MEMBER, "member")   /* name (the element); kids: record */                                                  \
    X(NEG, "neg")         /* kids: operand */                                                                     \
    X(PLUS, "plus")       /* kids: operand (a unary +) */                                                         \
    X(NOT, "not")         /* kids: operand */                                                                     \
    X(BINARY, "bin")      /* op; kids: left, right */                                                             \
    X(PAREN, "paren")     /* kids: expression: parentheses, which make an argument passed by value */             \
    X(BUILTIN, "builtin") /* kw; kids: arguments (NULL for an omitted one) */                                     \
    /* Parts of statements */                                                                                     \
    X(BLOCK, "block")       /* kids: statements */                                                                \
    X(SEP, "sep")           /* op: RBF_P_SEMI or RBF_P_COMMA: PRINT's separators */                               \
    X(COORD, "coord")       /* F_STEP; kids: x, y: a point (x, y) or STEP(x, y) */                                \
    X(LABEL, "label")       /* F_NUMBER: num.i is a line number; else name: a label */                            \
    X(DECL, "decl")         /* name, type, F_PARENS; kids: AS type or NULL, then BOUNDs */                        \
    X(BOUND, "bound")       /* kids: lower or NULL, upper */                                                      \
    X(ASTYPE, "as")         /* type (or RB_USER with name, or RB_TYPE_NONE for ANY); kids: STRING's * length */   \
    X(PARAM, "param")       /* name, type, F_ARRAY, F_BYVAL; kids: AS type or NULL */                             \
    X(CONSTDEF, "constdef") /* name, type; kids: value */                                                         \
    X(CASE_VALUE, "is")     /* op (RBF_OP_EQ for a value, else the relation of CASE IS); kids: value */           \
    X(CASE_RANGE, "range")  /* kids: from, to */                                                                  \
    X(FIELDDEF, "fielddef") /* kids: width, variable */                                                           \
    /* Statements */                                                                                              \
    X(S_EMPTY, "empty")                                                                                           \
    X(S_LET, "let")              /* F_LET if LET was typed; kids: target, value */                                \
    X(S_CALL, "call")            /* name, type, F_CALL if CALL was typed; kids: arguments */                      \
    X(S_PRINT, "print")          /* kids: file or NULL, USING format or NULL, then items and SEPs */              \
    X(S_LPRINT, "lprint")        /* kids: NULL, USING format or NULL, then items and SEPs */                      \
    X(S_WRITE, "write")          /* kids: file or NULL, then expressions */                                       \
    X(S_INPUT, "input")          /* F_SEMI, F_NOQUESTION; kids: file or NULL, prompt or NULL, then variables */   \
    X(S_LINE_INPUT, "lineinput") /* F_SEMI; kids: file or NULL, prompt or NULL, variable */                       \
    X(S_OPEN, "open")            /* kw: mode; num.i: RBF_OPEN_*; kids: name, number, LEN or NULL */               \
    X(S_OPEN_OLD, "open2")       /* kids: mode, number, name, record length or NULL: OPEN's old form */           \
    X(S_CLOSE, "close")          /* kids: files */                                                                \
    X(S_GET, "get")              /* kids: file, record or NULL, variable or NULL */                               \
    X(S_PUT, "put")              /* kids: file, record or NULL, variable or NULL */                               \
    X(S_GGET, "gget")            /* kids: COORD, COORD, array */                                                  \
    X(S_GPUT, "gput")            /* kw: action or NONE; kids: COORD, array */                                     \
    X(S_LINE, "line")            /* F_BOX, F_FILL; kids: from COORD or NULL, to COORD, color, style */            \
    X(S_PSET, "pset")            /* kids: COORD, color */                                                         \
    X(S_PRESET, "preset")        /* kids: COORD, color */                                                         \
    X(S_CIRCLE, "circle")        /* kids: COORD, radius, color, start, end, aspect */                             \
    X(S_PAINT, "paint")          /* kids: COORD, paint, border, background */                                     \
    X(S_VIEW, "view")            /* F_SCREEN; kids: none, or COORD, COORD, color, border */                       \
    X(S_VIEW_PRINT, "viewprint") /* kids: none, or top, bottom */                                                 \
    X(S_WINDOW, "window")        /* F_SCREEN; kids: none, or COORD, COORD */                                      \
    X(S_PALETTE, "palette")      /* F_USING; kids: none, attribute and color, or the array */                     \
    X(S_PCOPY, "pcopy")                                                                                           \
    X(S_SCREEN, "screen") /* kids: mode, color switch, active page, visual page (NULL if left out) */             \
    X(S_COLOR, "color")   /* kids: up to three, NULL if left out */                                               \
    X(S_CLS, "cls")                                                                                               \
    X(S_LOCATE, "locate") /* kids: up to five, NULL if left out */                                                \
    X(S_WIDTH, "width")   /* op: 0 screen (cols, lines), 1 file, 2 device, 3 LPRINT; kids */                      \
    X(S_BEEP, "beep")                                                                                             \
    X(S_SOUND, "sound")                                                                                           \
    X(S_PLAY, "play")                                                                                             \
    X(S_DRAW, "draw")                                                                                             \
    X(S_IF, "if")            /* F_GOTO for IF ... GOTO; kids: condition, THEN BLOCK, ELSE BLOCK or NULL */        \
    X(S_IF_BLOCK, "ifblock") /* kids: condition: a block IF's first line */                                       \
    X(S_ELSEIF, "elseif")    /* kids: condition */                                                                \
    X(S_ELSE, "else")                                                                                             \
    X(S_END_IF, "endif")                                                                                          \
    X(S_SELECT, "select") /* kids: expression */                                                                  \
    X(S_CASE, "case")     /* kids: CASE_VALUEs and CASE_RANGEs */                                                 \
    X(S_CASE_ELSE, "caseelse")                                                                                    \
    X(S_END_SELECT, "endselect")                                                                                  \
    X(S_FOR, "for")   /* kids: variable, from, to, step or NULL */                                                \
    X(S_NEXT, "next") /* kids: variables */                                                                       \
    X(S_DO, "do")     /* kw: NONE, WHILE or UNTIL; kids: condition, if any */                                     \
    X(S_LOOP, "loop") /* kw: NONE, WHILE or UNTIL; kids: condition, if any */                                     \
    X(S_WHILE, "while")                                                                                           \
    X(S_WEND, "wend")                                                                                             \
    X(S_EXIT, "exit")        /* kw: DEF, DO, FOR, FUNCTION or SUB */                                              \
    X(S_GOTO, "goto")        /* F_IMPLIED for a line number alone after THEN or ELSE; kids: LABEL */              \
    X(S_GOSUB, "gosub")      /* kids: LABEL */                                                                    \
    X(S_RETURN, "return")    /* kids: LABEL, if any */                                                            \
    X(S_ON_GOTO, "ongoto")   /* kids: expression, then LABELs */                                                  \
    X(S_ON_GOSUB, "ongosub") /* kids: expression, then LABELs */                                                  \
    X(S_ON_ERROR, "onerror") /* kids: LABEL (line number 0 for ON ERROR GOTO 0) */                                \
    X(S_ON_EVENT, "onevent") /* kw: COM, KEY, PEN, PLAY, STRIG, TIMER or UEVENT; kids: argument or NULL, LABEL */ \
    X(S_EVENT, "event")      /* kw: the event; num.i: RBF_KW_ON, _OFF or _STOP; kids: argument or NULL */         \
    X(S_KEY, "key")          /* kw: ON, OFF, LIST, or NONE with kids: key number, text */                         \
    X(S_RESUME, "resume")    /* kw: NONE or NEXT; kids: LABEL, if any */                                          \
    X(S_ERROR, "error")                                                                                           \
    X(S_END, "end")                                                                                               \
    X(S_STOP, "stop")                                                                                             \
    X(S_SYSTEM, "system")                                                                                         \
    X(S_DIM, "dim")         /* F_SHARED; kids: DECLs */                                                           \
    X(S_REDIM, "redim")     /* F_SHARED; kids: DECLs */                                                           \
    X(S_STATIC, "static")   /* kids: DECLs */                                                                     \
    X(S_SHARED, "shared")   /* kids: DECLs */                                                                     \
    X(S_COMMON, "common")   /* F_SHARED; kids: DECLs */                                                           \
    X(S_ERASE, "erase")     /* kids: VARs */                                                                      \
    X(S_CONST, "const")     /* kids: CONSTDEFs */                                                                 \
    X(S_DEFTYPE, "deftype") /* type; num.i: the letters, bit 0 for A */                                           \
    X(S_TYPE, "type")       /* name: a TYPE's first line */                                                       \
    X(S_ELEMENT, "element") /* name, type; kids: ASTYPE: a line of a TYPE */                                      \
    X(S_END_TYPE, "endtype")                                                                                      \
    X(S_DECLARE, "declare")   /* kw: SUB or FUNCTION; name, type, F_PARENS; kids: PARAMs */                       \
    X(S_SUB, "sub")           /* name, F_STATIC; kids: PARAMs */                                                  \
    X(S_FUNCTION, "function") /* name, type, F_STATIC; kids: PARAMs */                                            \
    X(S_END_SUB, "endsub")                                                                                        \
    X(S_END_FUNCTION, "endfunction")                                                                              \
    X(S_DEF_FN, "deffn") /* name, type, F_PARENS; kids: body expression or NULL for a block, then PARAMs */       \
    X(S_END_DEF, "enddef")                                                                                        \
    X(S_REM, "rem")   /* F_QUOTE for '; text; op: RBF_META_* for a metacommand */                                 \
    X(S_DATA, "data") /* text: the items as typed */                                                              \
    X(S_READ, "read")                                                                                             \
    X(S_RESTORE, "restore")                                                                                       \
    X(S_SWAP, "swap")                                                                                             \
    X(S_LSET, "lset")                                                                                             \
    X(S_RSET, "rset")                                                                                             \
    X(S_MID, "mid") /* kids: string variable, start, length or NULL, value */                                     \
    X(S_DATE, "date")                                                                                             \
    X(S_TIME, "time")                                                                                             \
    X(S_FIELD, "field") /* kids: file, then FIELDDEFs */                                                          \
    X(S_CLEAR, "clear") /* kids: up to three, NULL if left out */                                                 \
    X(S_CHAIN, "chain")                                                                                           \
    X(S_RUN, "run") /* kids: LABEL or file name, if any */                                                        \
    X(S_SHELL, "shell")                                                                                           \
    X(S_ENVIRON, "environ")                                                                                       \
    X(S_KILL, "kill")                                                                                             \
    X(S_NAME, "name")                                                                                             \
    X(S_FILES, "files")                                                                                           \
    X(S_MKDIR, "mkdir")                                                                                           \
    X(S_CHDIR, "chdir")                                                                                           \
    X(S_RMDIR, "rmdir")                                                                                           \
    X(S_SEEK, "seek")                                                                                             \
    X(S_LOCK, "lock")     /* kids: file, first record or NULL, last record or NULL */                             \
    X(S_UNLOCK, "unlock") /* kids: file, first record or NULL, last record or NULL */                             \
    X(S_POKE, "poke")                                                                                             \
    X(S_DEF_SEG, "defseg")                                                                                        \
    X(S_OUT, "out")                                                                                               \
    X(S_WAIT, "wait")                                                                                             \
    X(S_SLEEP, "sleep")                                                                                           \
    X(S_BLOAD, "bload")                                                                                           \
    X(S_BSAVE, "bsave")                                                                                           \
    X(S_IOCTL, "ioctl")                                                                                           \
    X(S_RESET, "reset")                                                                                           \
    X(S_OPTION_BASE, "optionbase")                                                                                \
    X(S_RANDOMIZE, "randomize")                                                                                   \
    X(S_TRON, "tron")                                                                                             \
    X(S_TROFF, "troff")

#define RBF_NODE_ENUM(id, text) RBF_N_##id,

    /** What a node is. */
    typedef enum
    {
        RBF_NODE_LIST(RBF_NODE_ENUM) RBF_N_COUNT
    } rbf_node_kind;

#undef RBF_NODE_ENUM

    /** S_OPEN's ACCESS and lock, in num.i. */
#define RBF_OPEN_READ       0x01  ///< ACCESS READ (with RBF_OPEN_WRITE: ACCESS READ WRITE)
#define RBF_OPEN_WRITE      0x02  ///< ACCESS WRITE
#define RBF_OPEN_SHARED     0x08  ///< SHARED
#define RBF_OPEN_LOCK_READ  0x10  ///< LOCK READ (with RBF_OPEN_LOCK_WRITE: LOCK READ WRITE)
#define RBF_OPEN_LOCK_WRITE 0x20  ///< LOCK WRITE

    /** S_REM's metacommands, in op. */
#define RBF_META_STATIC  1  ///< $STATIC
#define RBF_META_DYNAMIC 2  ///< $DYNAMIC

    /* Node flags. */
#define RBF_F_PARENS     0x0001u    ///< VAR, DECL, DECLARE, DEF_FN: written with parentheses, maybe empty: `a()`.
#define RBF_F_DOTTED     0x0002u    ///< VAR: the name has periods; the checker decides between a name and elements.
#define RBF_F_LET        0x0004u    ///< S_LET: LET was typed.
#define RBF_F_CALL       0x0008u    ///< S_CALL: CALL was typed.
#define RBF_F_GOTO       0x0010u    ///< S_IF: IF condition GOTO label.
#define RBF_F_SEMI       0x0020u    ///< S_INPUT, S_LINE_INPUT: a ; after INPUT keeps the cursor on the line.
#define RBF_F_NOQUESTION 0x0040u    ///< S_INPUT: the prompt is followed by a comma, so no question mark.
#define RBF_F_SHARED     0x0080u    ///< S_DIM, S_REDIM, S_COMMON: SHARED.
#define RBF_F_STATIC     0x0100u    ///< S_SUB, S_FUNCTION: STATIC.
#define RBF_F_ARRAY      0x0200u    ///< PARAM: an array, `a()`.
#define RBF_F_BYVAL      0x0400u    ///< PARAM: BYVAL.
#define RBF_F_STEP       0x0800u    ///< COORD: STEP.
#define RBF_F_BOX        0x1000u    ///< S_LINE: B.
#define RBF_F_FILL       0x2000u    ///< S_LINE: BF.
#define RBF_F_SCREEN     0x4000u    ///< S_VIEW, S_WINDOW: SCREEN.
#define RBF_F_USING      0x8000u    ///< S_PALETTE: USING.
#define RBF_F_NUMBER     0x10000u   ///< LABEL: a line number in num.i.
#define RBF_F_QUOTE      0x20000u   ///< S_REM: a comment after '.
#define RBF_F_IMPLIED    0x40000u   ///< S_GOTO: a line number alone after THEN or ELSE.
#define RBF_F_FRACTION   0x80000u   ///< LABEL: a number with a fraction, which no line has (GOTO 1.5).
#define RBF_F_HASH       0x100000u  ///< S_PRINT, S_WRITE, S_INPUT, S_LINE_INPUT, S_GET, ...: the file was given with #.

    /** A node of a line's tree. Nodes live in the line's arena and go with it. */
    typedef struct rbf_node rbf_node;

    struct rbf_node
    {
        uint16_t kind;   ///< rbf_node_kind
        uint8_t  type;   ///< A name's suffix, a number's type, an AS type, DEFtype's type (rb_type)
        uint8_t  op;     ///< rbf_op, a separator's rbf_punct, a mode keyword: see the kind
        uint16_t tok;    ///< Its first token's index in the line
        uint16_t kw;     ///< A keyword: BUILTIN's function, S_EXIT's block, S_EVENT's event, ...
        uint32_t flags;  ///< RBF_F_*
        uint32_t name;   ///< A name, or RBF_NO_NAME

        union
        {
            int32_t i;
            double  d;
        } num;

        const char *text;  ///< A string constant's, a comment's or DATA's text (not NUL-terminated)
        uint32_t    textlen;
        uint32_t    nkids;
        rbf_node  **kids;
    };

    /* ---- Lines --------------------------------------------------------------------------------------------------- */

    /** Where a line is, for the statements that depend on it. */
#define RBF_CTX_PROC 0x01u  ///< In a SUB or FUNCTION: SHARED is allowed.

    typedef struct rbf_arena rbf_arena;

    /** A line of a program: its text as typed, and its tokens and tree once parsed, or its error. */
    typedef struct
    {
        char      *typed;  ///< The line as typed, NUL-terminated
        uint32_t   typed_len;
        rbf_msg    error;       ///< RBF_MSG_NONE if the line parsed
        uint16_t   error_col;   ///< Where QBasic puts the cursor for the error: a column of the typed line, from 0
        uint8_t    label_kind;  ///< RBF_LABEL_*
        uint32_t   label;       ///< The line number, or the label's name
        rbf_token *tokens;      ///< Its tokens, the last RBF_TK_END
        uint32_t   ntokens;
        char      *pool;    ///< The texts of strings, comments and DATA
        uint32_t   first;   ///< The first token after the line number or label
        uint32_t   indent;  ///< Offset in typed of the blanks before the first statement, kept as typed
        uint32_t   indent_len;
        rbf_node  *body;  ///< An RBF_N_BLOCK of its statements, NULL if it has an error
        rbf_arena *arena;
    } rbf_line;

#define RBF_LABEL_NONE   0
#define RBF_LABEL_NUMBER 1
#define RBF_LABEL_NAME   2

    /**
     * Parses a line. The line's names are added to @p names; their spelling changes only if the line parses, as the
     * last spelling typed is every line's. @p ctx holds RBF_CTX_*. Never fails for want of a syntax: a line with an
     * error is returned with its message and column; NULL only if memory runs out.
     */
    rbf_line *rbf_line_parse(rbf_names *names, const char *text, size_t len, unsigned ctx);
    void      rbf_line_free(rbf_line *line);

    /**
     * Lists a line as QBasic shows it, in @p buf of @p size bytes, NUL-terminated if @p size is not 0. A line with an
     * error lists as it was typed. Returns the listing's length, which may exceed @p size less one.
     */
    size_t rbf_line_list(const rbf_line *line, const rbf_names *names, char *buf, size_t size);

    /** Lists a line in memory from malloc(), which the caller frees; NULL if memory runs out. */
    char *rbf_line_list_alloc(const rbf_line *line, const rbf_names *names);

    /** Writes the tree of a line in a compact text, for the tests: `(print nil nil (num 1) (sep ;) (var a))`. */
    size_t rbf_line_dump(const rbf_line *line, const rbf_names *names, char *buf, size_t size);
    /** The same for one node. */
    size_t rbf_node_dump(const rbf_node *node, const rbf_names *names, char *buf, size_t size);

    /** A node kind's name as rbf_node_dump() writes it. */
    const char *rbf_node_kind_name(rbf_node_kind kind);

    /* ---- Numbers ------------------------------------------------------------------------------------------------- */

    /**
     * Writes a SINGLE (@p is_double false) or a DOUBLE as QBasic lists a constant of that type, without its suffix:
     * 7 or 16 significant digits, no 0 before the point, an exponent (E or D, a sign and two digits at least) when the
     * number takes more digits than that. Returns the length; @p buf needs 32 bytes.
     */
    size_t rbf_format_real(double value, bool is_double, char *buf);

#ifdef __cplusplus
}
#endif

#endif