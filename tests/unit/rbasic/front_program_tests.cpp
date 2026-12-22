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
 * @file front_program_tests.cpp
 * @brief Programs loaded and saved: each expected file is what QBasic 1.1 saved after loading the same file.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "front/program.h"

namespace
{
/** Loads @p typed (lines ending in LF) and saves it; the result with its CR LF made LF. */
std::string load_save(const std::string &typed)
{
    rbf_program *prog = rbf_program_new();
    EXPECT_TRUE(rbf_program_load(prog, typed.data(), typed.size()));
    size_t      len  = 0;
    char       *text = rbf_program_save(prog, &len);
    std::string saved;
    for(size_t i = 0; i < len; i++)
        if(text[i] != '\r') saved += text[i];
    EXPECT_EQ(std::count(text, text + len, '\n'), std::count(text, text + len, '\r'));
    free(text);
    rbf_program_free(prog);
    return saved;
}

const char *const t1_typed = R"bas(print 1+2
?"hi";a$,b
a=1:b =2 :   c= 3
x=1.0
x=1.5
x=1.000000001
x=123456789
x=1e3
x=1.5e-3
x=1d3
x=2.5d0
x=&h1f
x=&o17
x=&17
x=1%
x=70000
x=32767
x=32768
x=-32768
x=1&
x=.5
x=0.5
x=5.
x=1#
x=1.0#
x=100000000
x=1e38
x=12345678
x=1234567
x=3.14159265358979
x=&hffff
x=&h10000
x=&hFFFFFFFF
x=1!
x= -1
x=-  1
x=a-b
x=a- -b
x=not a
x=a mod b
x=a\b
x=a^b
x=a=b
x=a<>b
x=a>=b
x=a=>b
x=a=<b
x=a><b
x=(a+b)*c
y$=chr$(65)+left$(a$ ,2)
x=abs (-1)
dim a(10),b(1 to 5) as integer
dim shared c as string*10
redim a(20)
if a then b=1 else c=1
if a then 100
if a goto 100
if a then
elseif b then
else
end if
for i=1 to 10 step 2:next i
do while a:loop
do:loop until a
while a:wend
select case a
case 1,2 to 3,is>4
case else
end select
gosub 100
on a goto 100,200
on error goto 0
on timer(1) gosub 100
timer on
key(1) on
open "f" for input as #1
open "i",#1,"f"
input "x";a
input ;"x",a
line input "x";a$
line input #1,a$
print #1,a
print using "##.#";a
write #1,a,b
line(0,0)-(10,10),1,bf
line -(5,5)
circle (1,1),5,,,,.5
pset(1,1)
get(0,0)-(10,10),a
put(0,0),a,xor
get #1,,a
put #1,1,a
mid$(a$,1,1)="x"
lset a$="x"
swap a,b
field #1,10 as a$,20 as b$
const pi=3.14
def fna(x)=x*2
call foo(1,a())
foo 1,a()
let a=1
rem hello
' hello
a=1 ' comment
data 1, "two" ,  three  ,4
' $dynamic
rem $static
100 print
label: print
 200   print  a
end
sub foo(a%,b()) static
print a%
end sub
function bar#(x as integer)
bar#=x
end function
)bas";

const char *const t1_saved = R"bas(DECLARE SUB foo (a%, b!())
DECLARE FUNCTION bar# (x AS INTEGER)
PRINT 1 + 2
PRINT "hi"; a$, b
a = 1: b = 2: c = 3
x = 1!
x = 1.5
x = 1.000000001#
x = 123456789
x = 1000!
x = .0015
x = 1000#
x = 2.5#
x = &H1F
x = &O17
x = &O17
x = 1
x = 70000
x = 32767
x = 32768
x = -32768
x = 1&
x = .5
x = .5
x = 5!
x = 1#
x = 1#
x = 100000000
x = 1E+38
x = 12345678
x = 1234567
x = 3.14159265358979#
x = &HFFFF
x = &H10000
x = &HFFFFFFFF
x = 1!
x = -1
x = -1
x = a - b
x = a - -b
x = NOT a
x = a MOD b
x = a \ b
x = a ^ b
x = a = b
x = a <> b
x = a >= b
x = a >= b
x = a <= b
x = a <> b
x = (a + b) * c
y$ = CHR$(65) + LEFT$(a$, 2)
x = ABS(-1)
DIM a(10), b(1 TO 5) AS INTEGER
DIM SHARED c AS STRING * 10
REDIM a(20)
IF a THEN b = 1 ELSE c = 1
IF a THEN 100
IF a GOTO 100
IF a THEN
ELSEIF b THEN
ELSE
END IF
FOR i = 1 TO 10 STEP 2: NEXT i
DO WHILE a: LOOP
DO: LOOP UNTIL a
WHILE a: WEND
SELECT CASE a
CASE 1, 2 TO 3, IS > 4
CASE ELSE
END SELECT
GOSUB 100
ON a GOTO 100, 200
ON ERROR GOTO 0
ON TIMER(1) GOSUB 100
TIMER ON
KEY(1) ON
OPEN "f" FOR INPUT AS #1
OPEN "i", #1, "f"
INPUT "x"; a
INPUT ; "x", a
LINE INPUT "x"; a$
LINE INPUT #1, a$
PRINT #1, a
PRINT USING "##.#"; a
WRITE #1, a, b
LINE (0, 0)-(10, 10), 1, BF
LINE -(5, 5)
CIRCLE (1, 1), 5, , , , .5
PSET (1, 1)
GET (0, 0)-(10, 10), a
PUT (0, 0), a, XOR
GET #1, , a
PUT #1, 1, a
MID$(a$, 1, 1) = "x"
LSET a$ = "x"
SWAP a, b
FIELD #1, 10 AS a$, 20 AS b$
CONST pi = 3.14
DEF fna (x) = x * 2
CALL foo(1, a())
foo 1, a()
LET a = 1
REM hello
' hello
a = 1' comment
DATA 1, "two" ,  three  ,4
' $DYNAMIC
REM $STATIC
100 PRINT
label: PRINT
200   PRINT a
END

FUNCTION bar# (x AS INTEGER)
bar# = x
END FUNCTION

SUB foo (a%, b()) STATIC
PRINT a%
END SUB

)bas";

const char *const t5_typed = R"bas(' main comment
print 1
' comment before sub
sub a
print "a"
end sub
' after end sub
print "main again"
declare sub z()

sub z
end sub
)bas";

const char *const t5_saved = R"bas(' main comment
PRINT 1
' after end sub
PRINT "main again"
DECLARE SUB z ()

' comment before sub
SUB a
PRINT "a"
END SUB

SUB z
END SUB

)bas";

const char *const t2_typed = R"bas(x=3000000000
x=2147483647
x=2147483648
x=-2147483648
x=1.2345678
x=1.234567
x=12345678.9
x=1d300
x=1e-5
x=1e-10
x=0.1
x=123456.7
x=1234567.8
x=1e7
x=1e6
x=9999999
x=10000000.0
x=&h8000
x=&hffff&
x=&o177777
x=1.5!
x=1.5#
x=32767%
x=1.d5
x=.5e2
x=1e+2
x=1E2
x=0
x=00012
x=-0
x=1.10
x=65536
x=3.4e38
x=1.7d308
x=1#+1!
x=&h7fffffff
x=&hfffff
x=1&+2%
x=2.5d-3
x=1234567890123456789
a$="unterminated
print"a""b"
    indented=1
	tabbed=1
x = a  +  b
print ,a,,b;;c
print tab(5);"x";spc(2)
print a$;
locate 1,1
color 1,,2
def fn b(x)=1
x=fnb(1)
x=y(1)+z
if a=1 and b<>2 or not c then print "x" else print "y"
if a then print else 10
if a then goto 10 else gosub 20
x=-a^2
x=a*-b
x=-(a)
x=2^-1
x=a or b xor c eqv d imp e
print a;-b
print -1
x=a+-b
x = a.b.c
x=type1.field
DIM t AS mytype
dim a as integer, b as long
declare function f%(byval x)
on key(1) gosub 10
on com(1) gosub 10
on pen gosub 10
on play(3) gosub 10
on strig(0) gosub 10
on error resume next
resume next
resume 10
resume
error 5
open "com1:9600,n,8,1" for random as #1 len=128
open "f" for binary access read write lock read write as #1
close
close #1,#2
x=input$(1)
x$=inkey$
x=lbound(a,1)
x=peek(0)
def seg=&hb800
def seg
poke 0,1
screen 13
screen 1,0,0,1
view (0,0)-(10,10),1,2
view screen (0,0)-(10,10)
window screen (0,0)-(1,1)
window
view print 1 to 10
palette 1,2
palette using a(0)
paint (1,1),1,2
paint (1,1),"abc",2
draw "u10"
play "abc"
sound 440,1
beep
x=point(1,1)
x=pmap(1,0)
circle step(1,1),5,2,0,3.14
pset step(1,1)
line step(1,1)-step(2,2),,b,&hff00
get (0,0)-step(10,10),a(0)
put (1,1),a(0),pset
randomize timer
randomize
x=rnd
x=rnd(1)
erase a,b
x=varptr(a)
x=sadd(a$)
call absolute(a,b,varptr(c))
chain "x"
common shared a,b()
shell "dir"
x$=environ$("PATH")
environ "a=b"
kill "x"
name "a" as "b"
files
files "*.bas"
seek #1,1
lock #1,1 to 2
unlock #1
width 80
width "lpt1:",80
width #1,80
lprint "x"
lprint using "#";1
key on
key 1,"x"
key list
x=csrlin
x=pos(0)
stop
system
sleep 1
wait &h3da,8
out &h3c8,1
x=inp(&h60)
x$=date$
date$="01-01-2000"
time$="00:00:00"
x$=mid$(a$,2)
x$=string$(5,"x")
x$=space$(5)
x=instr(1,a$,"x")
x=instr(a$,"x")
read a,b$
restore 10
restore
clear
clear ,,2000
x=fre(0)
x=fre("")
x$=ioctl$(1)
ioctl #1,"x"
pcopy 0,1
x=strig(0)
x=stick(0)
x=pen(0)
pen on
play on
strig(0) on
com(1) off
key(1) stop
uevent=1
x$=ucase$(a$)+lcase$(a$)+ltrim$(a$)+rtrim$(a$)
x=cvi(a$)+cvl(a$)+cvs(a$)+cvd(a$)+cvsmbf(a$)+cvdmbf(a$)
x$=mki$(1)+mkl$(1)+mks$(1)+mkd$(1)+mksmbf$(1)+mkdmbf$(1)
x$=hex$(1)+oct$(1)+str$(1)
x=val("1")+asc("a")+len(a$)
x=int(1)+fix(1)+cint(1)+clng(1)+csng(1)+cdbl(1)+sgn(1)
x=sqr(1)+log(1)+exp(1)+sin(1)+cos(1)+tan(1)+atn(1)
x=timer
x=eof(1)+loc(1)+lof(1)+freefile
x=err+erl
x=erdev
x$=erdev$
x$=command$
x=setmem(0)
x=varseg(a)
on a gosub 10,20
x$=right$(a$,1)+left$(a$,1)
tron
troff
x=ubound(a)
x=abs(-1)
data   lead,  "a,b"  ,
data
DATA x:print 1
rem x:print 1
x=1:rem y
x=1:'y
for i%=10 to 1 step -1
next i%,j
next
do until a
loop while b
exit do
exit for
exit sub
exit function
exit def
end def
static a,b
shared a
)bas";

const char *const t2_saved = R"bas(x = 3000000000#
x = 2147483647
x = 2147483648#
x = -2147483648#
x = 1.2345678#
x = 1.234567
x = 12345678.9#
x = 1D+300
x = .00001
x = 1E-10
x = .1
x = 123456.7
x = 1234567.8#
x = 1E+07
x = 1000000!
x = 9999999
x = 10000000#
x = &H8000
x = &HFFFF&
x = &O177777
x = 1.5
x = 1.5#
x = 32767
x = 100000#
x = 50!
x = 100!
x = 100!
x = 0
x = 12
x = -0
x = 1.1
x = 65536
x = 3.4E+38
x = 1.7D+308
x = 1# + 1!
x = &H7FFFFFFF
x = &HFFFFF
x = 1& + 2
x = .0025#
x = 1.234567890123457D+18
a$ = "unterminated"
PRINT "a"; "b"
    indented = 1
	tabbed = 1
x = a + b
PRINT , a, , b; ; c
PRINT TAB(5); "x"; SPC(2);
PRINT a$;
LOCATE 1, 1
COLOR 1, , 2
DEF fnb (x) = 1
x = fnb(1)
x = y(1) + z
IF a = 1 AND b <> 2 OR NOT c THEN PRINT "x" ELSE PRINT "y"
IF a THEN PRINT  ELSE 10
IF a THEN GOTO 10 ELSE GOSUB 20
x = -a ^ 2
x = a * -b
x = -(a)
x = 2 ^ -1
x = a OR b XOR c EQV d IMP e
PRINT a; -b
PRINT -1
x = a + -b
x = a.b.c
x = type1.field
DIM t AS mytype
DIM a AS INTEGER, b AS LONG
DECLARE FUNCTION f% (BYVAL x)
ON KEY(1) GOSUB 10
ON COM(1) GOSUB 10
ON PEN GOSUB 10
ON PLAY(3) GOSUB 10
ON STRIG(0) GOSUB 10
on error resume next
RESUME NEXT
RESUME 10
RESUME
ERROR 5
OPEN "com1:9600,n,8,1" FOR RANDOM AS #1 LEN = 128
OPEN "f" FOR BINARY ACCESS READ WRITE LOCK READ WRITE AS #1
CLOSE
CLOSE #1, #2
x = INPUT$(1)
x$ = INKEY$
x = LBOUND(a, 1)
x = PEEK(0)
DEF SEG = &HB800
DEF SEG
POKE 0, 1
SCREEN 13
SCREEN 1, 0, 0, 1
VIEW (0, 0)-(10, 10), 1, 2
VIEW SCREEN (0, 0)-(10, 10)
WINDOW SCREEN (0, 0)-(1, 1)
WINDOW
VIEW PRINT 1 TO 10
PALETTE 1, 2
PALETTE USING a(0)
PAINT (1, 1), 1, 2
PAINT (1, 1), "abc", 2
DRAW "u10"
PLAY "abc"
SOUND 440, 1
BEEP
x = POINT(1, 1)
x = PMAP(1, 0)
CIRCLE STEP(1, 1), 5, 2, 0, 3.14
PSET STEP(1, 1)
LINE STEP(1, 1)-STEP(2, 2), , B, &HFF00
GET (0, 0)-STEP(10, 10), a(0)
PUT (1, 1), a(0), PSET
RANDOMIZE TIMER
RANDOMIZE
x = RND
x = RND(1)
ERASE a, b
x = VARPTR(a)
x = SADD(a$)
CALL absolute(a, b, VARPTR(c))
CHAIN "x"
COMMON SHARED a, b()
SHELL "dir"
x$ = ENVIRON$("PATH")
ENVIRON "a=b"
KILL "x"
NAME "a" AS "b"
FILES
FILES "*.bas"
SEEK #1, 1
LOCK #1, 1 TO 2
UNLOCK #1
WIDTH 80
WIDTH "lpt1:", 80
WIDTH #1, 80
LPRINT "x"
LPRINT USING "#"; 1
KEY ON
KEY 1, "x"
KEY LIST
x = CSRLIN
x = POS(0)
STOP
SYSTEM
SLEEP 1
WAIT &H3DA, 8
OUT &H3C8, 1
x = INP(&H60)
x$ = DATE$
DATE$ = "01-01-2000"
TIME$ = "00:00:00"
x$ = MID$(a$, 2)
x$ = STRING$(5, "x")
x$ = SPACE$(5)
x = INSTR(1, a$, "x")
x = INSTR(a$, "x")
READ a, b$
RESTORE 10
RESTORE
CLEAR
CLEAR , , 2000
x = FRE(0)
x = FRE("")
x$ = IOCTL$(1)
IOCTL #1, "x"
PCOPY 0, 1
x = STRIG(0)
x = STICK(0)
x = PEN(0)
PEN ON
PLAY ON
STRIG(0) ON
COM(1) OFF
KEY(1) STOP
uevent=1
x$ = UCASE$(a$) + LCASE$(a$) + LTRIM$(a$) + RTRIM$(a$)
x = CVI(a$) + CVL(a$) + CVS(a$) + CVD(a$) + CVSMBF(a$) + CVDMBF(a$)
x$ = MKI$(1) + MKL$(1) + MKS$(1) + MKD$(1) + MKSMBF$(1) + MKDMBF$(1)
x$ = HEX$(1) + OCT$(1) + STR$(1)
x = VAL("1") + ASC("a") + LEN(a$)
x = INT(1) + FIX(1) + CINT(1) + CLNG(1) + CSNG(1) + CDBL(1) + SGN(1)
x = SQR(1) + LOG(1) + EXP(1) + SIN(1) + COS(1) + TAN(1) + ATN(1)
x = TIMER
x = EOF(1) + LOC(1) + LOF(1) + FREEFILE
x = ERR + ERL
x = ERDEV
x$ = ERDEV$
x$ = COMMAND$
x = SETMEM(0)
x = VARSEG(a)
ON a GOSUB 10, 20
x$ = RIGHT$(a$, 1) + LEFT$(a$, 1)
TRON
TROFF
x = UBOUND(a)
x = ABS(-1)
DATA   lead,  "a,b"  ,
DATA
DATA x: PRINT 1
REM x:print 1
x = 1: REM y
x = 1: 'y
FOR i% = 10 TO 1 STEP -1
NEXT i%, j
NEXT
DO UNTIL a
LOOP WHILE b
EXIT DO
EXIT FOR
EXIT DEF
EXIT DEF
EXIT DEF
END DEF
STATIC a, b
shared a

)bas";

const char *const t10_typed = R"bas(defint a-z
x = 1
call bar(1)
sub foo (b)
end sub
sub bar (c)
end sub
function f(d)
end function
)bas";

const char *const t10_saved = R"bas(DECLARE SUB bar (c%)
DECLARE FUNCTION f% (d%)
DEFINT A-Z
x = 1
CALL bar(1)

SUB bar (c)
END SUB

FUNCTION f (d)
END FUNCTION

SUB foo (b)
END SUB

)bas";

const char *const t11_typed = R"bas(x = 1
foo 1
sub foo (b)
defint a-z
end sub
defstr s
sub zed (s)
end sub
)bas";

const char *const t11_saved = R"bas(DECLARE SUB foo (b!)
x = 1
foo 1

SUB foo (b)
DEFINT A-Z
END SUB

DEFSTR S
SUB zed (s)
END SUB

)bas";
}  // namespace

TEST(FrontProgram, ProceduresSortedAndDeclared) { EXPECT_EQ(load_save(t1_typed), t1_saved); }

TEST(FrontProgram, CommentsAroundProcedures) { EXPECT_EQ(load_save(t5_typed), t5_saved); }

TEST(FrontProgram, NoProcedures) { EXPECT_EQ(load_save(t2_typed), t2_saved); }

TEST(FrontProgram, SavingTwiceChangesNothing)
{
    std::string once = load_save(t1_typed);
    EXPECT_EQ(load_save(once), once);
    once = load_save(t5_typed);
    EXPECT_EQ(load_save(once), once);
}

TEST(FrontProgram, DeftypesAndDeclares)
{
    EXPECT_EQ(load_save(t10_typed), t10_saved);
    EXPECT_EQ(load_save(t11_typed), t11_saved);
}

TEST(FrontProgram, Editing)
{
    rbf_program *prog = rbf_program_new();
    rbf_proc    *main = prog->procs[0];
    ASSERT_NE(rbf_program_insert_line(prog, main, 0, "print a", 7), nullptr);
    rbf_line *bad = rbf_program_insert_line(prog, main, 1, "x =", 3);
    EXPECT_EQ(bad->error, RBF_MSG_EXP_EXPRESSION);
    EXPECT_EQ(rbf_program_replace_line(prog, main, 1, "x = 1", 5)->error, RBF_MSG_NONE);
    uint32_t  name = rbf_names_intern(prog->names, "go", 2);
    rbf_proc *sub  = rbf_program_add_proc(prog, RBF_KW_SUB, name);
    EXPECT_EQ(rbf_program_find(prog, name), sub);
    rbf_program_insert_line(prog, sub, 0, "sub go", 6);
    EXPECT_EQ(rbf_program_insert_line(prog, sub, 1, "shared a", 8)->error, RBF_MSG_NONE);
    rbf_program_insert_line(prog, sub, 2, "end sub", 7);
    rbf_program_insert_line(prog, main, 2, "go", 2);
    rbf_program_delete_line(main, 0);
    size_t len  = 0;
    char  *text = rbf_program_save(prog, &len);
    EXPECT_STREQ(text, "DECLARE SUB go ()\r\nx = 1\r\ngo\r\n\r\nSUB go\r\nSHARED a\r\nEND SUB\r\n\r\n");
    free(text);
    rbf_program_remove_proc(prog, sub);
    EXPECT_EQ(prog->nprocs, 1u);
    rbf_program_free(prog);
}