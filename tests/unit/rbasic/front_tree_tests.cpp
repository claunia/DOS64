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
 * @file front_tree_tests.cpp
 * @brief The tree of every statement of QBasic 1.1, in each of its forms, and its listing.
 *
 * Each line is written as QBasic lists it, so its listing is itself, but where QBasic adds to it: the `;` after a TAB
 * or SPC that ends a PRINT, and IS before a CASE's relation.
 */

#include <gtest/gtest.h>

#include "front_helpers.h"

namespace
{
struct Statement
{
    const char *typed;
    const char *listed;
    const char *tree;
};

const Statement statements[] = {
    // clang-format off
    {"x = -a ^ 2 + b * c \\ d MOD e",
     "x = -a ^ 2 + b * c \\ d MOD e",
     "(let (var x) (+ (neg (^ (var a) (num 2))) (MOD (\\ (* (var b) (var c)) (var d)) (var e))))"},
    {"x = NOT a = b AND c OR d XOR e EQV f IMP g",
     "x = NOT a = b AND c OR d XOR e EQV f IMP g",
     "(let (var x) (IMP (EQV (XOR (OR (AND (not (= (var a) (var b))) (var c)) (var d)) (var e)) (var f"
     ")) (var g)))"},
    {"x = a(1, 2).b.c + fna(1) + fnb",
     "x = a(1, 2).b.c + fna(1) + fnb",
     "(let (var x) (+ (+ (member b.c (var a (num 1) (num 2))) (fn fna (num 1))) (fn fnb)))"},
    {"x = 2 ^ -1 + a * -b - -c",
     "x = 2 ^ -1 + a * -b - -c",
     "(let (var x) (- (+ (^ (num 2) (neg (num 1))) (* (var a) (neg (var b)))) (neg (var c))))"},
    {"x$ = MID$(a$, 2) + CHR$(65) + INPUT$(1, #2) + STRING$(5, \"x\")",
     "x$ = MID$(a$, 2) + CHR$(65) + INPUT$(1, #2) + STRING$(5, \"x\")",
     "(let (var x$) (+ (+ (+ (MID$ (var a$) (num 2)) (CHR$ (num 65))) (INPUT$ :hash (num 1) (num 2))) "
     "(STRING$ (num 5) \"x\")))"},
    {"x = INSTR(1, a$, \"x\") + LBOUND(a, 2) + UBOUND(a) + RND + RND(1) + TIMER + POINT(1, 2) + SCREEN"
     "(1, 1)",
     "x = INSTR(1, a$, \"x\") + LBOUND(a, 2) + UBOUND(a) + RND + RND(1) + TIMER + POINT(1, 2) + SCREEN"
     "(1, 1)",
     "(let (var x) (+ (+ (+ (+ (+ (+ (+ (INSTR (num 1) (var a$) \"x\") (LBOUND (var a) (num 2))) (UBOU"
     "ND (var a))) (RND)) (RND (num 1))) (TIMER)) (POINT (num 1) (num 2))) (SCREEN (num 1) (num 1))))"},
    {"LET a.b = 1", "LET a.b = 1", "(let :let (var :dotted a.b) (num 1))"},
    {"a(1).b = 2", "a(1).b = 2", "(let (member b (var a (num 1))) (num 2))"},
    {"fna = 3", "fna = 3", "(let (fn fna) (num 3))"},
    {"to$ = name$ + x$", "to$ = name$ + x$", "(let (var to$) (+ (var name$) (var x$)))"},
    {"foo 1, a(), (b)", "foo 1, a(), (b)", "(call foo (num 1) (var :parens a) (paren (var b)))"},
    {"foo", "foo", "(call foo)"},
    {"x (1)", "x (1)", "(call x (paren (num 1)))"},
    {"CALL foo(1, a())", "CALL foo(1, a())", "(call :call foo (num 1) (var :parens a))"},
    {"CALL bar", "CALL bar", "(call :call bar)"},
    {"PRINT", "PRINT", "(print nil nil)"},
    {"PRINT #1, a; b, ; c", "PRINT #1, a; b, ; c", "(print :hash (num 1) nil (var a) ; (var b) , ; (var c))"},
    {"PRINT USING \"##.#\"; a; b", "PRINT USING \"##.#\"; a; b", "(print nil \"##.#\" (var a) ; (var b))"},
    {"PRINT TAB(5); \"x\"; SPC(2)",
     "PRINT TAB(5); \"x\"; SPC(2);",
     "(print nil nil (TAB (num 5)) ; \"x\" ; (SPC (num 2)) ;)"},
    {"LPRINT USING \"#\"; 1", "LPRINT USING \"#\"; 1", "(lprint nil \"#\" (num 1))"},
    {"WRITE #1, a, b", "WRITE #1, a, b", "(write :hash (num 1) (var a) (var b))"},
    {"WRITE", "WRITE", "(write nil)"},
    {"INPUT ; \"x\", a, b$", "INPUT ; \"x\", a, b$", "(input :semi :noquestion nil \"x\" (var a) (var b$))"},
    {"INPUT #1, a", "INPUT #1, a", "(input :hash (num 1) nil (var a))"},
    {"LINE INPUT #1, a$", "LINE INPUT #1, a$", "(lineinput :hash (num 1) nil (var a$))"},
    {"LINE INPUT ; \"p\"; a$", "LINE INPUT ; \"p\"; a$", "(lineinput :semi nil \"p\" (var a$))"},
    {"OPEN \"f\" FOR INPUT AS #1", "OPEN \"f\" FOR INPUT AS #1", "(open :hash INPUT \"f\" (num 1) nil)"},
    {"OPEN \"f\" FOR BINARY ACCESS READ WRITE LOCK READ WRITE AS #1 LEN = 128",
     "OPEN \"f\" FOR BINARY ACCESS READ WRITE LOCK READ WRITE AS #1 LEN = 128",
     "(open :hash BINARY =51 \"f\" (num 1) (num 128))"},
    {"OPEN \"f\" FOR RANDOM SHARED AS 1",
     "OPEN \"f\" FOR RANDOM SHARED AS 1",
     "(open RANDOM =8 \"f\" (num 1) nil)"},
    {"OPEN \"i\", #1, \"f\", 64", "OPEN \"i\", #1, \"f\", 64", "(open2 :hash \"i\" (num 1) \"f\" (num 64))"},
    {"CLOSE", "CLOSE", "(close)"},
    {"CLOSE #1, 2", "CLOSE #1, 2", "(close :hash (num 1) (num 2))"},
    {"GET #1, , a", "GET #1, , a", "(get :hash (num 1) nil (var a))"},
    {"PUT 1, 2", "PUT 1, 2", "(put (num 1) (num 2) nil)"},
    {"GET (0, 0)-STEP(10, 10), a(0)",
     "GET (0, 0)-STEP(10, 10), a(0)",
     "(gget (coord (num 0) (num 0)) (coord :step (num 10) (num 10)) (var a (num 0)))"},
    {"PUT (1, 1), a, XOR", "PUT (1, 1), a, XOR", "(gput XOR (coord (num 1) (num 1)) (var a))"},
    {"FIELD #1, 10 AS a$, 20 AS b$",
     "FIELD #1, 10 AS a$, 20 AS b$",
     "(field :hash (num 1) (fielddef (num 10) (var a$)) (fielddef (num 20) (var b$)))"},
    {"SEEK #1, 5", "SEEK #1, 5", "(seek :hash (num 1) (num 5))"},
    {"LOCK #1, 1 TO 2", "LOCK #1, 1 TO 2", "(lock :hash (num 1) (num 1) (num 2))"},
    {"UNLOCK 1, TO 5", "UNLOCK 1, TO 5", "(unlock (num 1) nil (num 5))"},
    {"LINE (0, 0)-(10, 10), 1, BF",
     "LINE (0, 0)-(10, 10), 1, BF",
     "(line :bf (coord (num 0) (num 0)) (coord (num 10) (num 10)) (num 1) nil)"},
    {"LINE -(5, 5), , B, &HFF00",
     "LINE -(5, 5), , B, &HFF00",
     "(line :b nil (coord (num 5) (num 5)) nil (num -256))"},
    {"LINE STEP(1, 1)-STEP(2, 2)",
     "LINE STEP(1, 1)-STEP(2, 2)",
     "(line (coord :step (num 1) (num 1)) (coord :step (num 2) (num 2)) nil nil)"},
    {"PSET (1, 1), 2", "PSET (1, 1), 2", "(pset (coord (num 1) (num 1)) (num 2))"},
    {"PRESET STEP(1, 1)", "PRESET STEP(1, 1)", "(preset (coord :step (num 1) (num 1)))"},
    {"CIRCLE (1, 1), 5, , , , .5",
     "CIRCLE (1, 1), 5, , , , .5",
     "(circle (coord (num 1) (num 1)) (num 5) nil nil nil (num .5))"},
    {"PAINT (1, 1), \"abc\", 2", "PAINT (1, 1), \"abc\", 2", "(paint (coord (num 1) (num 1)) \"abc\" (num 2))"},
    {"VIEW", "VIEW", "(view)"},
    {"VIEW SCREEN (0, 0)-(10, 10), 1, 2",
     "VIEW SCREEN (0, 0)-(10, 10), 1, 2",
     "(view :screen (coord (num 0) (num 0)) (coord (num 10) (num 10)) (num 1) (num 2))"},
    {"VIEW PRINT 1 TO 10", "VIEW PRINT 1 TO 10", "(viewprint (num 1) (num 10))"},
    {"WINDOW SCREEN (0, 0)-(1, 1)",
     "WINDOW SCREEN (0, 0)-(1, 1)",
     "(window :screen (coord (num 0) (num 0)) (coord (num 1) (num 1)))"},
    {"WINDOW", "WINDOW", "(window)"},
    {"PALETTE", "PALETTE", "(palette)"},
    {"PALETTE 1, 2", "PALETTE 1, 2", "(palette (num 1) (num 2))"},
    {"PALETTE USING a(0)", "PALETTE USING a(0)", "(palette :using (var a (num 0)))"},
    {"SCREEN 1, , 0, 1", "SCREEN 1, , 0, 1", "(screen (num 1) nil (num 0) (num 1))"},
    {"COLOR , 2", "COLOR , 2", "(color nil (num 2))"},
    {"LOCATE 1, , 1", "LOCATE 1, , 1", "(locate (num 1) nil (num 1))"},
    {"WIDTH 80, 25", "WIDTH 80, 25", "(width (num 80) (num 25))"},
    {"WIDTH #1, 80", "WIDTH #1, 80", "(width :hash =1 (num 1) (num 80))"},
    {"WIDTH \"lpt1:\", 80", "WIDTH \"lpt1:\", 80", "(width =2 \"lpt1:\" (num 80))"},
    {"WIDTH LPRINT 80", "WIDTH LPRINT 80", "(width =3 (num 80))"},
    {"CLS 1", "CLS 1", "(cls (num 1))"},
    {"IF a THEN b = 1 ELSE c = 1",
     "IF a THEN b = 1 ELSE c = 1",
     "(if (var a) (block (let (var b) (num 1))) (block (let (var c) (num 1))))"},
    {"IF a THEN 100 ELSE 200",
     "IF a THEN 100 ELSE 200",
     "(if (var a) (block (goto :implied (label 100))) (block (goto :implied (label 200))))"},
    {"IF a GOTO 100 ELSE PRINT",
     "IF a GOTO 100 ELSE PRINT",
     "(if :goto (var a) (block (goto (label 100))) (block (print nil nil)))"},
    {"IF a THEN IF b THEN c ELSE d",
     "IF a THEN IF b THEN c ELSE d",
     "(if (var a) (block (if (var b) (block (call c)) (block (call d)))) nil)"},
    {"IF a THEN x = 1: y = 2 ELSE z = 3",
     "IF a THEN x = 1: y = 2 ELSE z = 3",
     "(if (var a) (block (let (var x) (num 1)) (let (var y) (num 2))) (block (let (var z) (num 3))))"},
    {"IF a THEN", "IF a THEN", "(ifblock (var a))"},
    {"IF a THEN ' comment", "IF a THEN ' comment", "(ifblock (var a)) (rem :quote \" comment\")"},
    {"ELSEIF b THEN", "ELSEIF b THEN", "(elseif (var b))"},
    {"ELSE", "ELSE", "(else)"},
    {"END IF", "END IF", "(endif)"},
    {"SELECT CASE a", "SELECT CASE a", "(select (var a))"},
    {"CASE 1, 2 TO 3, IS > 4, < 5",
     "CASE 1, 2 TO 3, IS > 4, IS < 5",
     "(case (is = (num 1)) (range (num 2) (num 3)) (is > (num 4)) (is < (num 5)))"},
    {"CASE ELSE", "CASE ELSE", "(caseelse)"},
    {"END SELECT", "END SELECT", "(endselect)"},
    {"FOR i% = 10 TO 1 STEP -1", "FOR i% = 10 TO 1 STEP -1", "(for (var i%) (num 10) (num 1) (neg (num 1)))"},
    {"NEXT i%, j", "NEXT i%, j", "(next (var i%) (var j))"},
    {"NEXT", "NEXT", "(next)"},
    {"DO WHILE a", "DO WHILE a", "(do WHILE (var a))"},
    {"LOOP UNTIL b", "LOOP UNTIL b", "(loop UNTIL (var b))"},
    {"DO", "DO", "(do)"},
    {"WHILE a", "WHILE a", "(while (var a))"},
    {"WEND", "WEND", "(wend)"},
    {"EXIT FOR", "EXIT FOR", "(exit FOR)"},
    {"GOTO 100", "GOTO 100", "(goto (label 100))"},
    {"GOSUB lab", "GOSUB lab", "(gosub (label lab))"},
    {"RETURN", "RETURN", "(return)"},
    {"RETURN 10", "RETURN 10", "(return (label 10))"},
    {"ON a GOTO 10, 20", "ON a GOTO 10, 20", "(ongoto (var a) (label 10) (label 20))"},
    {"ON a GOSUB 10", "ON a GOSUB 10", "(ongosub (var a) (label 10))"},
    {"ON ERROR GOTO 0", "ON ERROR GOTO 0", "(onerror (label 0))"},
    {"ON TIMER(1) GOSUB 10", "ON TIMER(1) GOSUB 10", "(onevent TIMER (num 1) (label 10))"},
    {"ON KEY(1) GOSUB 10", "ON KEY(1) GOSUB 10", "(onevent KEY (num 1) (label 10))"},
    {"ON PEN GOSUB 10", "ON PEN GOSUB 10", "(onevent PEN nil (label 10))"},
    {"TIMER ON", "TIMER ON", "(event TIMER ON nil)"},
    {"KEY(1) STOP", "KEY(1) STOP", "(event KEY STOP (num 1))"},
    {"STRIG(0) ON", "STRIG(0) ON", "(event STRIG ON (num 0))"},
    {"PLAY OFF", "PLAY OFF", "(event PLAY OFF nil)"},
    {"UEVENT ON", "UEVENT ON", "(event UEVENT ON nil)"},
    {"KEY ON", "KEY ON", "(key ON)"},
    {"KEY LIST", "KEY LIST", "(key LIST)"},
    {"KEY 1, \"x\"", "KEY 1, \"x\"", "(key (num 1) \"x\")"},
    {"RESUME", "RESUME", "(resume)"},
    {"RESUME NEXT", "RESUME NEXT", "(resume NEXT)"},
    {"RESUME 10", "RESUME 10", "(resume (label 10))"},
    {"ERROR 5", "ERROR 5", "(error (num 5))"},
    {"END", "END", "(end)"},
    {"STOP", "STOP", "(stop)"},
    {"SYSTEM", "SYSTEM", "(system)"},
    {"DIM a(10), b(1 TO 5, 3) AS INTEGER",
     "DIM a(10), b(1 TO 5, 3) AS INTEGER",
     "(dim (decl :parens a nil (bound nil (num 10))) (decl :parens b (as INTEGER) (bound (num 1) (num "
     "5)) (bound nil (num 3))))"},
    {"DIM SHARED c AS STRING * 10, d AS mytype",
     "DIM SHARED c AS STRING * 10, d AS mytype",
     "(dim :shared (decl c (as STRING* (num 10))) (decl d (as mytype)))"},
    {"REDIM a(20)", "REDIM a(20)", "(redim (decl :parens a nil (bound nil (num 20))))"},
    {"STATIC a, b()", "STATIC a, b()", "(static (decl a nil) (decl :parens b nil))"},
    {"COMMON SHARED a, b()", "COMMON SHARED a, b()", "(common :shared (decl a nil) (decl :parens b nil))"},
    {"ERASE a, b", "ERASE a, b", "(erase (var a) (var b))"},
    {"CONST pi = 3.14, e# = 2.7",
     "CONST pi = 3.14, e# = 2.7",
     "(const (constdef pi (num 3.14)) (constdef e# (num 2.7)))"},
    {"DEFINT A-Z", "DEFINT A-Z", "(deftype INTEGER ABCDEFGHIJKLMNOPQRSTUVWXYZ)"},
    {"DEFSTR a, c-e", "DEFSTR A, C-E", "(deftype STRING ACDE)"},
    {"TYPE mytype", "TYPE mytype", "(type mytype)"},
    {"x AS INTEGER", "x AS INTEGER", "(element x (as INTEGER))"},
    {"s AS STRING * 5", "s AS STRING * 5", "(element s (as STRING* (num 5)))"},
    {"END TYPE", "END TYPE", "(endtype)"},
    {"DECLARE SUB foo (a%, b(), BYVAL c AS LONG)",
     "DECLARE SUB foo (a%, b(), BYVAL c AS LONG)",
     "(declare :parens SUB foo (param a% nil) (param :array b nil) (param :byval c (as LONG)))"},
    {"DECLARE FUNCTION f% (x AS ANY)",
     "DECLARE FUNCTION f% (x AS ANY)",
     "(declare :parens FUNCTION f% (param x (as ANY)))"},
    {"DECLARE SUB z ()", "DECLARE SUB z ()", "(declare :parens SUB z)"},
    {"SUB foo (a%, b()) STATIC",
     "SUB foo (a%, b()) STATIC",
     "(sub :parens :static foo (param a% nil) (param :array b nil))"},
    {"FUNCTION bar# (x AS INTEGER)",
     "FUNCTION bar# (x AS INTEGER)",
     "(function :parens bar# (param x (as INTEGER)))"},
    {"END SUB", "END SUB", "(endsub)"},
    {"END FUNCTION", "END FUNCTION", "(endfunction)"},
    {"DEF fna (x, y) = x * y",
     "DEF fna (x, y) = x * y",
     "(deffn :parens fna (* (var x) (var y)) (param x nil) (param y nil))"},
    {"DEF fnb", "DEF fnb", "(deffn fnb nil)"},
    {"END DEF", "END DEF", "(enddef)"},
    {"DEF SEG = &HB800", "DEF SEG = &HB800", "(defseg (num -18432))"},
    {"DEF SEG", "DEF SEG", "(defseg)"},
    {"REM hello", "REM hello", "(rem \" hello\")"},
    {"' $DYNAMIC", "' $DYNAMIC", "(rem :quote $DYNAMIC \" $DYNAMIC\")"},
    {"DATA 1, \"two\", three", "DATA 1, \"two\", three", "(data \" 1, \"two\", three\")"},
    {"READ a, b$", "READ a, b$", "(read (var a) (var b$))"},
    {"RESTORE", "RESTORE", "(restore)"},
    {"RESTORE 10", "RESTORE 10", "(restore (label 10))"},
    {"SWAP a, b", "SWAP a, b", "(swap (var a) (var b))"},
    {"LSET a$ = \"x\"", "LSET a$ = \"x\"", "(lset (var a$) \"x\")"},
    {"RSET a$ = \"x\"", "RSET a$ = \"x\"", "(rset (var a$) \"x\")"},
    {"MID$(a$, 1, 1) = \"x\"", "MID$(a$, 1, 1) = \"x\"", "(mid (var a$) (num 1) (num 1) \"x\")"},
    {"DATE$ = \"01-01-2000\"", "DATE$ = \"01-01-2000\"", "(date \"01-01-2000\")"},
    {"TIME$ = \"00:00:00\"", "TIME$ = \"00:00:00\"", "(time \"00:00:00\")"},
    {"CLEAR , , 2000", "CLEAR , , 2000", "(clear nil nil (num 2000))"},
    {"CHAIN \"x\"", "CHAIN \"x\"", "(chain \"x\")"},
    {"RUN", "RUN", "(run)"},
    {"RUN 100", "RUN 100", "(run (label 100))"},
    {"RUN \"x.bas\"", "RUN \"x.bas\"", "(run \"x.bas\")"},
    {"SHELL", "SHELL", "(shell)"},
    {"KILL \"x\"", "KILL \"x\"", "(kill \"x\")"},
    {"NAME \"a\" AS \"b\"", "NAME \"a\" AS \"b\"", "(name \"a\" \"b\")"},
    {"FILES", "FILES", "(files)"},
    {"MKDIR \"d\"", "MKDIR \"d\"", "(mkdir \"d\")"},
    {"POKE 0, 1", "POKE 0, 1", "(poke (num 0) (num 1))"},
    {"OUT &H3C8, 1", "OUT &H3C8, 1", "(out (num 968) (num 1))"},
    {"WAIT &H3DA, 8, 1", "WAIT &H3DA, 8, 1", "(wait (num 986) (num 8) (num 1))"},
    {"SLEEP", "SLEEP", "(sleep)"},
    {"BLOAD \"f\", 0", "BLOAD \"f\", 0", "(bload \"f\" (num 0))"},
    {"BSAVE \"f\", 0, 100", "BSAVE \"f\", 0, 100", "(bsave \"f\" (num 0) (num 100))"},
    {"IOCTL #1, \"x\"", "IOCTL #1, \"x\"", "(ioctl :hash (num 1) \"x\")"},
    {"RESET", "RESET", "(reset)"},
    {"OPTION BASE 1", "OPTION BASE 1", "(optionbase (num 1))"},
    {"RANDOMIZE TIMER", "RANDOMIZE TIMER", "(randomize (TIMER))"},
    {"TRON", "TRON", "(tron)"},
    {"TROFF", "TROFF", "(troff)"},
    {"BEEP", "BEEP", "(beep)"},
    {"SOUND 440, 1", "SOUND 440, 1", "(sound (num 440) (num 1))"},
    {"PLAY \"abc\"", "PLAY \"abc\"", "(play \"abc\")"},
    {"DRAW \"u10\"", "DRAW \"u10\"", "(draw \"u10\")"},
    {"PCOPY 0, 1", "PCOPY 0, 1", "(pcopy (num 0) (num 1))"},
    {"ENVIRON \"a=b\"", "ENVIRON \"a=b\"", "(environ \"a=b\")"},
    {"100 PRINT", "100 PRINT", "(print nil nil)"},
    {"lab: PRINT", "lab: PRINT", "(print nil nil)"},
    {"x = 1: ' c", "x = 1: ' c", "(let (var x) (num 1)) (rem :quote \" c\")"},
    {"x = 1 ' c", "x = 1 ' c", "(let (var x) (num 1)) (rem :quote \" c\")"},
    // clang-format on
};
}  // namespace

TEST(FrontTree, EveryStatement)
{
    for(const Statement &s : statements)
    {
        FrontFixture f;
        EXPECT_EQ(f.list(s.typed), s.listed) << s.typed;
        EXPECT_EQ(f.stmt(s.typed), s.tree) << s.typed;
    }
}