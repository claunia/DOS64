' SPDX-License-Identifier: GPL-3.0-or-later
'
' This file is part of DOS64.
' Copyright (c) 2026 Natalia Portillo.
'
' This program is free software: you can redistribute it and/or modify
' it under the terms of the GNU General Public License as published by
' the Free Software Foundation, either version 3 of the License, or
' (at your option) any later version.
'
' This program is distributed in the hope that it will be useful, but
' WITHOUT ANY WARRANTY; without even the implied warranty of
' MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
' General Public License for more details.
'
' You should have received a copy of the GNU General Public License
' along with this program. If not, see <https://www.gnu.org/licenses/>.
'
' INPUT, LINE INPUT, INKEY$, INPUT$ and SLEEP, typed at: each step waits for keys, which LEMU typed.
' Step 6 and 7: abc then 12, 40000 then 5; 8: 1 then 1,2; 11 to 17: the editing keys; 25: keys for INKEY$.
DEFINT A-Z
DECLARE SUB DUMP (N$)
DECLARE SUB STP (N)
COMMON SHARED NR, NC, E
ON ERROR GOTO EH
OPEN "C:\OUT\SCREEN5.TXT" FOR OUTPUT AS #1
NR = 25: NC = 80
STP 1: INPUT "Name"; A$: PRINT #1, "[" + A$ + "]": DUMP "I1"
STP 2: INPUT "Name", A$: PRINT #1, "[" + A$ + "]": DUMP "I2"
STP 3: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I3"
STP 4: INPUT ; "Q"; A$: PRINT "after";: PRINT #1, "[" + A$ + "]": DUMP "I4"
STP 5: LINE INPUT "LI> "; A$: PRINT #1, "[" + A$ + "]": DUMP "I5"
STP 6: INPUT X!: PRINT #1, X!: DUMP "I6"
STP 7: INPUT X%: PRINT #1, X%: DUMP "I7"
STP 8: INPUT A!, B!: PRINT #1, A!; B!: DUMP "I8"
STP 9: INPUT A$, B$: PRINT #1, "[" + A$ + "][" + B$ + "]": DUMP "I9"
STP 10: INPUT X!: PRINT #1, X!: DUMP "I10"
STP 11: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I11"
STP 12: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I12"
STP 13: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I13"
STP 14: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I14"
STP 15: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I15"
STP 16: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I16"
STP 17: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I17"
STP 18: LOCATE 1, 75: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I18"
KEY 1, "fk"
STP 19: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I19"
STP 20: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I20"
STP 21: LINE INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I21"
STP 22: INPUT X!: PRINT #1, X!: DUMP "I22"
STP 23: INPUT A$, X!: PRINT #1, "[" + A$ + "]"; X!: DUMP "I23"
STP 24: LOCATE 24, 1: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I24"
STP 25: N = 0
DO
K$ = INKEY$
IF K$ <> "" THEN
L$ = "": FOR I = 1 TO LEN(K$): L$ = L$ + STR$(ASC(MID$(K$, I, 1))): NEXT
PRINT #1, "K"; L$: N = N + 1
END IF
LOOP UNTIL K$ = "q" OR N > 40
STP 26: A$ = INPUT$(3): L$ = "": FOR I = 1 TO LEN(A$): L$ = L$ + STR$(ASC(MID$(A$, I, 1))): NEXT: PRINT #1, "IN$"; L$
DUMP "I26"
STP 27: T! = TIMER: DO: LOOP UNTIL TIMER > T! + 3: T! = TIMER: SLEEP 3
PRINT #1, "SLEEPBUF"; TIMER - T!; "["; INKEY$; "]"
STP 28: T! = TIMER: SLEEP 2: PRINT #1, "SLEEP2"; TIMER - T!; "["; INKEY$; "]"
STP 29: T! = TIMER: SLEEP: PRINT #1, "SLEEP"; TIMER - T!; "["; INKEY$; "]"
STP 30: T! = TIMER: SLEEP 0: PRINT #1, "SLEEP0"; TIMER - T!; "["; INKEY$; "]"
STP 31: T! = TIMER: SLEEP 5: PRINT #1, "SLEEP5"; TIMER - T!; "["; INKEY$; "]"
E = 0: SLEEP -1: PRINT #1, "SLEEPM"; E
STP 32: T! = TIMER: DO: LOOP UNTIL TIMER > T! + 3: A$ = INPUT$(1): PRINT #1, "BUF["; A$; "]": T! = TIMER: SLEEP 2
PRINT #1, "SLEEPB2"; TIMER - T!; "["; INKEY$; "]"
STP 33: INPUT A$: PRINT #1, "[" + A$ + "]": DUMP "I33"
STP 34: LINE INPUT ; A$: PRINT "z";: PRINT #1, "[" + A$ + "]": DUMP "I34"
CLOSE #1
SYSTEM
EH:
E = ERR: RESUME NEXT

SUB STP (N)
CLS: LOCATE 20, 1: PRINT "STEP"; N: LOCATE 1, 1
END SUB

SUB DUMP (N$)
R0 = CSRLIN: C0 = POS(0)
PRINT #1, "S "; N$; R0; C0
FOR R = 1 TO NR
L$ = "": A$ = "": AD = 0
FOR C = 1 TO NC
CH = SCREEN(R, C): AT = SCREEN(R, C, 1)
IF CH < 32 OR CH > 126 THEN L$ = L$ + "{" + LTRIM$(STR$(CH)) + "}" ELSE L$ = L$ + CHR$(CH)
A$ = A$ + RIGHT$("0" + HEX$(AT), 2)
IF AT <> 7 THEN AD = 1
NEXT
L$ = RTRIM$(L$)
IF L$ <> "" THEN PRINT #1, "R"; R; ":"; L$
IF AD THEN PRINT #1, "A"; R; ":"; A$
NEXT
END SUB