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
' TANKS.BAS: an artillery duel on the hills, the example program of Claunia's Rapid BASIC.
'
' Two tanks face each other across hills that are made anew each round. The players take turns: each
' turns its gun and chooses the power of its shot, and the shell flies under gravity, pushed by the wind
' that the flag shows. Where it lands it leaves a crater; a tank it reaches is blown up, and the other
' player wins the round. The first to win five rounds wins the match. One player can play against the
' computer, which aims by trying shots in its head before it fires.
'
' Keys: Left and Right turn the gun, Up and Down change the power by 1, PgUp and PgDn by 10, Space or
' Enter fires, Esc leaves the match. With a mouse, the gun points at the pointer, the farther the
' stronger, and a click fires.
'
' The program is written to be read. It shows:
'   - TYPE for a record (a tank), arrays (the ground's height in each column of the screen), constants
'   - SUBs and FUNCTIONs, which share the game's state through DIM SHARED
'   - SCREEN 12's graphics: LINE, CIRCLE, PAINT, DRAW, PSET, POINT, PALETTE, and GET and PUT to move
'     pictures over the scenery without spoiling it
'   - sound with PLAY's music language and SOUND's tones
'   - the keyboard with INKEY$, and the mouse through its driver (INT 33h), which a BASIC program reaches
'     with a few bytes of machine code and CALL ABSOLUTE
'   - ON ERROR, which lets the game carry on with the keyboard alone where the mouse cannot be used
'
' It runs in Claunia's Rapid BASIC, interpreted or compiled, and in QBasic 1.1.

' Every variable without a suffix is an INTEGER: fast, and enough for pixels and scores. The few that
' need fractions (the shell's flight) carry the ! of SINGLE. It comes first, so that the DECLAREs
' below are of INTEGER functions and parameters too.
DEFINT A-Z

DECLARE SUB AddTrail (i, x!, y!)
DECLARE SUB AimGun (i, angle, power)
DECLARE SUB BlowUp (i)
DECLARE SUB CenterText (row, text$, colour)
DECLARE SUB ChangeWind ()
DECLARE SUB CloseBox ()
DECLARE SUB ComputerAim (i)
DECLARE SUB Crater (x, y, radius)
DECLARE SUB DrawField ()
DECLARE SUB DrawFlag ()
DECLARE SUB DrawTankShape (ox, oy, body, track, wheel)
DECLARE SUB DrawTitle ()
DECLARE SUB EraseTrail (i)
DECLARE SUB Explode (x, y, radius)
DECLARE SUB FireShell (i, result, hitX, hitY)
DECLARE SUB HideShell ()
DECLARE SUB HideTank (i)
DECLARE SUB MakeHills ()
DECLARE SUB MakeTankPictures ()
DECLARE SUB MouseCall (ax, bx, cx, dx)
DECLARE SUB MouseHide ()
DECLARE SUB MouseRead (buttons, x, y)
DECLARE SUB MouseShow ()
DECLARE SUB MoveShell (x!, y!, vx!, vy!)
DECLARE SUB OpenBox (title$, line1$, line2$, colour)
DECLARE SUB PaintColumns (x1, x2)
DECLARE SUB Pause (seconds!)
DECLARE SUB PlayMatch (vsComputer)
DECLARE SUB RepaintAround (x1, x2)
DECLARE SUB SetColours ()
DECLARE SUB SettleTanks ()
DECLARE SUB ShowShell (x!, y!)
DECLARE SUB ShowStatus (turn)
DECLARE SUB ShowTank (i)
DECLARE SUB TurnGun (i, angle, power)
DECLARE FUNCTION AngleTo (dx!, dy!)
DECLARE FUNCTION AskLeave ()
DECLARE FUNCTION Elapsed! (since!)
DECLARE FUNCTION ImageWords (w, h)
DECLARE FUNCTION LandingX! (i, angle, power)
DECLARE FUNCTION MouseStart ()
DECLARE FUNCTION PlayerAim (i)
DECLARE FUNCTION RestingY (x)
DECLARE FUNCTION Rgb& (r, g, b)
DECLARE FUNCTION ShellState (x!, y!)
DECLARE FUNCTION ShownAngle (i)
DECLARE FUNCTION TakeTurn (i)
DECLARE FUNCTION TitleScreen ()
DECLARE FUNCTION WaitInput$ ()
DECLARE FUNCTION WindText$ ()
DECLARE FUNCTION XY$ (x, y)

CONST TRUE = -1, FALSE = 0
CONST PI = 3.141593

' The screen: SCREEN 12 is 640 by 480 pixels in 16 colours, 80 columns by 30 rows of text. The first
' two rows of text (32 pixels) hold the scores; the field is below them.
CONST SCREENW = 640, SCREENH = 480, FIELDTOP = 32

' The flight of a shell is worked out in steps: each step it moves by its speed, gravity pulls its
' speed down and the wind pushes it sideways. STEPSPERSEC steps are shown each second.
CONST GRAVITY = .15, SPEED = .11, WINDFORCE = .002, STEPSPERSEC = 60

CONST CRATERSIZE = 22, BLASTSIZE = 30  ' the radius of a shell's crater, and of a tank's
CONST WINSCORE = 5                      ' rounds to win a match
CONST MAXTRAIL = 1500                   ' dots kept of each tank's last shot
CONST FLAGX = 320                       ' where the flag's pole stands

' The colours. PALETTE gives some of SCREEN 12's sixteen the shades the game wants (SetColours).
CONST SKY = 1, GRASS = 2, TRAIL2 = 3, TRAIL1 = 4, DIRT = 6, STEEL = 7, ROCK = 8
CONST RED = 12, GOLD = 14, WHITE = 15

' What happened to a shell (ShellState), and how a turn ended (TakeTurn).
CONST FLYING = 0, HITGROUND = 1, HITTANK = 2, GONE = 3
CONST MISSED = 0, ROUNDOVER = 1, LEFTMATCH = 2

' The sizes of the pictures that GET keeps: a tank, the box around a tank and its gun, a shell, and the
' box of a message.
CONST TANKW = 27, TANKH = 16, BOXW = 33, BOXH = 26

' A tank is a record: all that the game knows of it, kept together.
TYPE TankInfo
    X AS INTEGER            ' the middle of its tracks, in pixels from the left
    Y AS INTEGER            ' the bottom of its tracks, where the ground is
    Angle AS INTEGER        ' its gun, in degrees: 0 points right, 90 up, 180 left
    Power AS INTEGER        ' the strength of its shot, 1 to 100
    Colour AS INTEGER       ' its paint
    TrailColour AS INTEGER  ' the dots its shells leave in the sky
    Score AS INTEGER        ' rounds won in this match
    Computer AS INTEGER     ' TRUE when the computer plays it
    Alive AS INTEGER        ' FALSE once it is blown up
    Aim AS SINGLE           ' how far off the computer's aim may still be
    Title AS STRING * 8     ' its name on the screen
END TYPE

DIM SHARED Tank(1 TO 2) AS TankInfo
DIM SHARED Ground(0 TO SCREENW - 1) AS INTEGER  ' the y of the ground's top in each column
DIM SHARED HasGrass(0 TO SCREENW - 1) AS INTEGER   ' TRUE while a column keeps its grass
DIM SHARED TrailX(1 TO 2, 1 TO MAXTRAIL) AS INTEGER, TrailY(1 TO 2, 1 TO MAXTRAIL) AS INTEGER
DIM SHARED TrailLen(1 TO 2) AS INTEGER
DIM SHARED Wind AS INTEGER, RoundNo AS INTEGER
DIM SHARED ShellX AS INTEGER, ShellY AS INTEGER, ShellShown AS INTEGER
DIM SHARED MouseOn AS INTEGER, MouseShown AS INTEGER, MouseCode AS STRING
DIM SHARED ClickX AS INTEGER, ClickY AS INTEGER
DIM SHARED HardwareFailed AS INTEGER
DIM SHARED PicWords AS INTEGER, BoxWords AS INTEGER

RANDOMIZE TIMER
SCREEN 12
SetColours

' The arrays that hold pictures for GET and PUT. Their sizes are worked out from the pictures' sizes,
' so they are made here, as the program runs.
PicWords = ImageWords(TANKW, TANKH)
BoxWords = ImageWords(BOXW, BOXH)
DIM SHARED TankPic(0 TO 2 * PicWords - 1) AS INTEGER  ' the two tanks, one after the other
DIM SHARED TankMask(0 TO PicWords - 1) AS INTEGER     ' a tank's shape, for PUT's AND
DIM SHARED TankBack(0 TO 2 * BoxWords - 1) AS INTEGER ' what each tank covers
DIM SHARED ShellBack(0 TO ImageWords(3, 3) - 1) AS INTEGER
DIM SHARED BoxBack(0 TO ImageWords(321, 81) - 1) AS INTEGER

Tank(1).Colour = RED: Tank(1).TrailColour = TRAIL1
Tank(2).Colour = GOLD: Tank(2).TrailColour = TRAIL2
MakeTankPictures

' The mouse needs machine code, which some BASICs cannot run: any error on the way means no mouse, and
' the game is played with the keyboard.
ON ERROR GOTO NoMouse
MouseOn = MouseStart
ON ERROR GOTO 0

DO
    choice = TitleScreen
    IF choice = 3 THEN EXIT DO
    PlayMatch (choice = 2)
LOOP

MouseHide
SCREEN 0
WIDTH 80, 25
COLOR 7, 0
CLS
PRINT "Thank you for playing TANKS."
END

NoMouse:
    HardwareFailed = TRUE
    RESUME NEXT

' The mouse's machine code, in hexadecimal. Called with the addresses of four INTEGERs, it loads them
' into AX, BX, CX and DX, calls the mouse driver with INT 33h, and stores the registers back:
'   PUSH BP / MOV BP,SP / PUSH SI
'   MOV BX,[BP+12] / MOV AX,[BX]       the first argument, pushed first, lies deepest
'   MOV BX,[BP+8] / MOV CX,[BX]
'   MOV BX,[BP+6] / MOV DX,[BX]
'   MOV BX,[BP+10] / MOV BX,[BX]
'   INT 33h
'   MOV SI,[BP+12] / MOV [SI],AX, and the same for BX, CX and DX
'   POP SI / POP BP / RETF 8           a far return that removes the four addresses
MouseRoutine:
DATA 55,89,E5,56
DATA 8B,5E,0C,8B,07,8B,5E,08,8B,0F,8B,5E,06,8B,17,8B,5E,0A,8B,1F
DATA CD,33
DATA 8B,76,0C,89,04,8B,76,0A,89,1C,8B,76,08,89,0C,8B,76,06,89,14
DATA 5E,5D,CA,08,00
DATA END

' Adds the point where a shell is to tank i's trail, as a dot in the sky every other step.
SUB AddTrail (i, x!, y!)
    x = INT(x!): y = INT(y!)
    IF y <= FIELDTOP OR TrailLen(i) >= MAXTRAIL THEN EXIT SUB
    IF POINT(x, y) <> SKY THEN EXIT SUB
    IF TrailLen(i) MOD 2 = 0 THEN PSET (x, y), Tank(i).TrailColour
    TrailLen(i) = TrailLen(i) + 1
    TrailX(i, TrailLen(i)) = x
    TrailY(i, TrailLen(i)) = y
END SUB

' Sets tank i's gun and power, kept within their limits, and shows them.
SUB AimGun (i, angle, power)
    IF angle < 0 THEN angle = 0
    IF angle > 180 THEN angle = 180
    IF power < 1 THEN power = 1
    IF power > 100 THEN power = 100
    IF angle = Tank(i).Angle AND power = Tank(i).Power THEN EXIT SUB
    wasShown = MouseShown
    MouseHide
    HideTank i
    Tank(i).Angle = angle
    Tank(i).Power = power
    ShowTank i
    ShowStatus i
    IF wasShown THEN MouseShow
END SUB

' The angle, in degrees, of a line that goes dx to the right and dy up. ATN alone only knows half of the
' turn; the signs of dx and dy tell the rest.
FUNCTION AngleTo (dx!, dy!)
    IF dy! < 0 THEN dy! = 0
    IF dx! = 0 THEN
        AngleTo = 90
    ELSE
        a! = ATN(dy! / dx!) * 180 / PI
        IF dx! < 0 THEN a! = a! + 180
        AngleTo = a!
    END IF
END FUNCTION

' Asks whether to leave the match; TRUE for yes.
FUNCTION AskLeave
    OpenBox "Leave this match?", "", "Y: yes, leave    N: no, play on", WHITE
    DO
        k$ = UCASE$(WaitInput$)
    LOOP UNTIL k$ = "Y" OR k$ = "N" OR k$ = CHR$(27) OR k$ = "CLICK"
    CloseBox
    AskLeave = (k$ = "Y")
END FUNCTION

' A tank blown up: a great fireball, pieces flying, and a deep crater where it stood.
SUB BlowUp (i)
    x = Tank(i).X: y = Tank(i).Y - 7
    PLAY "MF"
    FOR r = 3 TO BLASTSIZE + 6 STEP 3
        colour = RED
        IF (r \ 3) MOD 3 = 1 THEN colour = GOLD
        IF (r \ 3) MOD 3 = 2 THEN colour = WHITE
        CIRCLE (x, y), r, colour
        PAINT (x, y), colour, colour
        SOUND 37 + RND * 60, .5
    NEXT
    ' Pieces of the tank thrown into the air.
    FOR n = 1 TO 16
        px = x + RND * 90 - 45: py = y - RND * 70
        IF py < FIELDTOP + 1 THEN py = FIELDTOP + 1
        LINE (x, y)-(px, py), STEEL
        PSET (px, py), Tank(i).Colour
        SOUND 50 + RND * 40, .3
    NEXT
    Pause .6
    Crater x, Tank(i).Y, BLASTSIZE
    RepaintAround x - 46, x + 46
END SUB

' Writes text in the middle of a row, in a colour.
SUB CenterText (row, text$, colour)
    COLOR colour
    LOCATE row, 41 - LEN(text$) \ 2
    PRINT text$;
END SUB

' Between turns the wind changes a little, and the flag shows it.
SUB ChangeWind
    Wind = Wind + INT(RND * 5) - 2
    IF Wind < -10 THEN Wind = -10
    IF Wind > 10 THEN Wind = 10
    DrawFlag
END SUB

' Takes a message away, putting back what it covered.
SUB CloseBox
    PUT (160, 128), BoxBack, PSET
END SUB

' The computer's turn. It tries shots in its head with LandingX!, the same flight as a real shell's
' without drawing it, and searches for the power that lands on its enemy: too short, more power; too
' long, less, halving the difference each time. If no power will do at one angle (a hill in the way,
' say), it tries a steeper one. Then it spoils its aim a little, less at each turn, so that it can
' be beaten.
SUB ComputerAim (i)
    enemy = 3 - i
    IF Tank(enemy).X > Tank(i).X THEN way = 1 ELSE way = -1
    target! = Tank(enemy).X
    bestMiss! = 10000: bestAngle = Tank(i).Angle: bestPower = Tank(i).Power
    elevation = 35 + INT(RND * 20)
    FOR try = 1 TO 5
        angle = elevation
        IF way < 0 THEN angle = 180 - elevation
        low = 5: high = 100
        FOR n = 1 TO 8
            power = (low + high) \ 2
            miss! = (LandingX!(i, angle, power) - target!) * way
            IF ABS(miss!) < ABS(bestMiss!) THEN
                bestMiss! = miss!: bestAngle = angle: bestPower = power
            END IF
            IF miss! < 0 THEN low = power ELSE high = power
        NEXT
        IF ABS(bestMiss!) < 8 THEN EXIT FOR
        elevation = elevation + 8
    NEXT
    power = bestPower + (RND * 2 - 1) * Tank(i).Aim
    Tank(i).Aim = Tank(i).Aim / 2
    TurnGun i, bestAngle, power
END SUB

' Digs a round crater: in each column the circle takes away the earth inside it, and the earth above
' falls in.
SUB Crater (x, y, radius)
    FOR cx = x - radius TO x + radius
        IF cx >= 0 AND cx < SCREENW THEN
            half = SQR(radius * radius - (cx - x) * (cx - x))
            upper = y - half: lower = y + half
            IF lower > SCREENH - 4 THEN lower = SCREENH - 4
            IF Ground(cx) < upper THEN cut = lower - upper ELSE cut = lower - Ground(cx)
            IF cut > 0 THEN
                Ground(cx) = Ground(cx) + cut
                HasGrass(cx) = FALSE
            END IF
        END IF
    NEXT
END SUB

' Draws the whole field: sky, hills.
SUB DrawField
    PaintColumns 0, SCREENW - 1
END SUB

' The flag on its pole shows the wind: the longer the flag, the stronger. In a calm it hangs down. DRAW
' draws it with M, a move to a point, from the corner at the top of the pole.
SUB DrawFlag
    top = FIELDTOP + 10
    LINE (FLAGX - 45, FIELDTOP + 4)-(FLAGX + 45, FIELDTOP + 64), SKY, BF
    IF Wind = 0 THEN
        DRAW "C15 BM" + XY$(FLAGX, top) + " M" + XY$(FLAGX + 5, top + 4)
        DRAW "M" + XY$(FLAGX, top + 18) + " U18"
        PAINT (FLAGX + 2, top + 5), WHITE, WHITE
    ELSE
        tip = FLAGX + SGN(Wind) * (8 + ABS(Wind) * 3)
        middle = (FLAGX + tip) \ 2
        DRAW "C15 BM" + XY$(FLAGX, top) + " M" + XY$(middle, top + 3) + " M" + XY$(tip, top + 7)
        DRAW "M" + XY$(middle, top + 13) + " M" + XY$(FLAGX, top + 14) + " U14"
        PAINT (FLAGX + SGN(Wind) * 3, top + 7), WHITE, WHITE
    END IF
    LINE (FLAGX, top)-(FLAGX, FIELDTOP + 62), STEEL
    LINE (FLAGX - 4, FIELDTOP + 62)-(FLAGX + 4, FIELDTOP + 62), STEEL
END SUB

' A tank drawn at (ox, oy), the top left corner of its picture: tracks with four wheels, a hull drawn by
' DRAW and filled by PAINT, and a round turret, half a CIRCLE, filled too. The gun is not part of it:
' it turns, so ShowTank draws it on its own.
SUB DrawTankShape (ox, oy, body, track, wheel)
    LINE (ox + 1, oy + 11)-(ox + 25, oy + 15), track, BF
    FOR w = 0 TO 3
        CIRCLE (ox + 4 + w * 6, oy + 13), 1, wheel
    NEXT
    DRAW "C" + LTRIM$(STR$(body)) + " BM" + XY$(ox + 1, oy + 10) + " R24 H4 L16 G4"
    PAINT (ox + 13, oy + 8), body, body
    CIRCLE (ox + 13, oy + 6), 5, body, 0, PI
    PAINT (ox + 13, oy + 4), body, body
END SUB

' The game's name in big letters. Each letter is a DRAW string on a grid four units wide and six high;
' S32 makes each unit 8 pixels. Drawing it 25 times, a pixel apart, makes thick strokes, and once
' before them lower right in dark grey, a shadow.
SUB DrawTitle
    DIM letter(1 TO 5) AS STRING
    letter(1) = "R4 BL2 D6"
    letter(2) = "BD6 U4 E2 F2 D4 BU2 L4"
    letter(3) = "BD6 U6 F4 D2 U6"
    letter(4) = "D6 BU3 E3 BG3 F3"
    letter(5) = "BR4 L4 D3 R4 D3 L4"
    FOR pass = 0 TO 25
        IF pass = 0 THEN colour = ROCK: dx = 7: dy = 7 ELSE colour = GOLD: dx = (pass - 1) MOD 5: dy = (pass - 1) \ 5
        FOR n = 1 TO 5
            DRAW "S32 C" + LTRIM$(STR$(colour)) + " BM" + XY$(216 + (n - 1) * 48 + dx, 44 + dy) + letter(n)
        NEXT
    NEXT
    DRAW "S4"
END SUB

' How many seconds have passed since a reading of TIMER. TIMER starts again from 0 at midnight.
FUNCTION Elapsed! (since!)
    e! = TIMER - since!
    IF e! < 0 THEN e! = e! + 86400
    Elapsed! = e!
END FUNCTION

' Wipes tank i's last trail from the sky, before it fires again. Only dots still in the trail's colour
' are wiped: craters and tanks may have been drawn over the others since.
SUB EraseTrail (i)
    FOR n = 1 TO TrailLen(i)
        IF POINT(TrailX(i, n), TrailY(i, n)) = Tank(i).TrailColour THEN PSET (TrailX(i, n), TrailY(i, n)), SKY
    NEXT
    TrailLen(i) = 0
END SUB

' A shell bursts: a ball of fire grows, each ring a filled CIRCLE with a crack of SOUND, then the ground
' is dug out and drawn again.
SUB Explode (x, y, radius)
    PLAY "MF"
    FOR r = 2 TO radius STEP 2
        colour = GOLD
        IF (r \ 2) MOD 3 = 1 THEN colour = RED
        IF (r \ 2) MOD 3 = 2 THEN colour = WHITE
        CIRCLE (x, y), r, colour
        PAINT (x, y), colour, colour
        SOUND 40 + RND * 80, .3
    NEXT
    Crater x, y, radius
    RepaintAround x - radius - 1, x + radius + 1
END SUB

' Fires tank i's gun and follows the shell. result tells where it ended (HITGROUND, HITTANK or GONE off
' the side of the screen), and hitX and hitY where.
'
' The flight follows the clock: each time round the loop, the shell takes the steps it should have taken
' by now, so it flies as fast on a slow computer as on a fast one. GET keeps the few pixels under the
' shell before it is drawn, and PUT puts them back when it moves on.
SUB FireShell (i, result, hitX, hitY)
    a! = Tank(i).Angle * PI / 180
    x! = Tank(i).X + COS(a!) * 13: y! = Tank(i).Y - 11 - SIN(a!) * 13
    vx! = COS(a!) * Tank(i).Power * SPEED: vy! = -SIN(a!) * Tank(i).Power * SPEED
    PLAY "MF"
    SOUND 110, 1: SOUND 70, 1
    steps = 0: result = FLYING
    start! = TIMER
    DO
        due& = Elapsed!(start!) * STEPSPERSEC
        IF steps < due& THEN
            HideShell
            DO WHILE steps < due& AND result = FLYING
                MoveShell x!, y!, vx!, vy!
                steps = steps + 1
                result = ShellState(x!, y!)
                IF result = FLYING THEN AddTrail i, x!, y!
            LOOP
            IF result = FLYING THEN ShowShell x!, y!
            IF steps > 3000 THEN result = GONE
        END IF
    LOOP WHILE result = FLYING
    HideShell
    hitX = INT(x!): hitY = INT(y!)
    IF hitY > SCREENH - 1 THEN hitY = SCREENH - 1
END SUB

' Puts back what the shell covered.
SUB HideShell
    IF ShellShown THEN PUT (ShellX - 1, ShellY - 1), ShellBack, PSET
    ShellShown = FALSE
END SUB

' Takes tank i off the screen: PUT with PSET puts back the scenery ShowTank kept.
SUB HideTank (i)
    PUT (Tank(i).X - 16, Tank(i).Y - 25), TankBack((i - 1) * BoxWords), PSET
END SUB

' How many INTEGERs GET needs for a picture w by h pixels in SCREEN 12: four bytes for its size, then
' for each line, each of the four colour planes in whole bytes.
FUNCTION ImageWords (w, h)
    ImageWords = (4 + ((w + 7) \ 8) * 4 * h + 1) \ 2
END FUNCTION

' Where a shell fired by tank i with this angle and power would come down: the same flight as FireShell,
' worked out without drawing it. The computer aims with it.
FUNCTION LandingX! (i, angle, power)
    a! = angle * PI / 180
    x! = Tank(i).X + COS(a!) * 13: y! = Tank(i).Y - 11 - SIN(a!) * 13
    vx! = COS(a!) * power * SPEED: vy! = -SIN(a!) * power * SPEED
    FOR n = 1 TO 3000
        MoveShell x!, y!, vx!, vy!
        IF ShellState(x!, y!) <> FLYING THEN EXIT FOR
    NEXT
    LandingX! = x!
END FUNCTION

' New hills for a round. Three waves of different lengths added together make a line of hills, and a
' bump in the middle often puts a hill, or a valley, between the tanks. Each tank gets a flat place,
' blended into the hills around it.
SUB MakeHills
    a1! = 25 + RND * 40: w1! = 2 * PI / (500 + RND * 500): p1! = RND * 2 * PI
    a2! = 12 + RND * 25: w2! = 2 * PI / (160 + RND * 160): p2! = RND * 2 * PI
    a3! = 3 + RND * 6: w3! = 2 * PI / (40 + RND * 40): p3! = RND * 2 * PI
    bump! = RND * 130 - 30
    level! = 330 + RND * 50
    FOR x = 0 TO SCREENW - 1
        h! = level! - a1! * SIN(x * w1! + p1!) - a2! * SIN(x * w2! + p2!) - a3! * SIN(x * w3! + p3!)
        h! = h! - bump! * EXP(-((x - 320) / 110!) ^ 2)
        IF h! < 190 THEN h! = 190
        IF h! > 440 THEN h! = 440
        Ground(x) = h!
        HasGrass(x) = TRUE
    NEXT
    Tank(1).X = 50 + INT(RND * 120)
    Tank(2).X = 470 + INT(RND * 120)
    FOR i = 1 TO 2
        g = Ground(Tank(i).X)
        FOR x = Tank(i).X - 14 TO Tank(i).X + 14
            Ground(x) = g
        NEXT
        FOR d = 1 TO 12
            Ground(Tank(i).X - 14 - d) = g + (Ground(Tank(i).X - 14 - d) - g) * d / 12
            Ground(Tank(i).X + 14 + d) = g + (Ground(Tank(i).X + 14 + d) - g) * d / 12
        NEXT
    NEXT
END SUB

' Draws each tank once on a bare part of the screen and keeps it with GET. The mask is the tank's shape in
' black on white: PUT with AND clears the tank's pixels in the scenery and keeps the rest, then PUT
' with OR paints the tank in, so the tank moves over the hills without a box around it.
SUB MakeTankPictures
    CLS
    FOR i = 1 TO 2
        LINE (100, 100)-(100 + TANKW - 1, 100 + TANKH - 1), 0, BF
        DrawTankShape 100, 100, Tank(i).Colour, ROCK, STEEL
        GET (100, 100)-(100 + TANKW - 1, 100 + TANKH - 1), TankPic((i - 1) * PicWords)
    NEXT
    LINE (100, 100)-(100 + TANKW - 1, 100 + TANKH - 1), WHITE, BF
    DrawTankShape 100, 100, 0, 0, 0
    GET (100, 100)-(100 + TANKW - 1, 100 + TANKH - 1), TankMask
    CLS
END SUB

' Calls the mouse driver: ax, bx, cx and dx go into the registers and come back changed. CALL ABSOLUTE
' runs the machine code at the address that DEF SEG and its last argument give; the string's own
' segment and offset are where its bytes lie.
SUB MouseCall (ax, bx, cx, dx)
    a = ax: b = bx: c = cx: d = dx
    DEF SEG = VARSEG(MouseCode)
    CALL ABSOLUTE(a, b, c, d, SADD(MouseCode))
    DEF SEG
    ax = a: bx = b: cx = c: dx = d
END SUB

' Hides the mouse's pointer, before drawing where it might be.
SUB MouseHide
    IF MouseOn AND MouseShown THEN
        a = 2
        MouseCall a, b, c, d
        MouseShown = FALSE
    END IF
END SUB

' Reads the mouse: its buttons (1 the left, 2 the right) and where it points, in pixels.
SUB MouseRead (buttons, x, y)
    a = 3
    MouseCall a, buttons, x, y
END SUB

' Shows the mouse's pointer.
SUB MouseShow
    IF MouseOn AND NOT MouseShown THEN
        a = 1
        MouseCall a, b, c, d
        MouseShown = TRUE
    END IF
END SUB

' Gets the mouse ready; TRUE when there is one. The machine code is read from the DATA into a string.
' A driver is there when INT 33h's vector, at 0000:00CC, points somewhere and function 0 answers -1.
' If the machine code cannot run, NoMouse sets HardwareFailed and the game does without.
FUNCTION MouseStart
    MouseCode = ""
    RESTORE MouseRoutine
    DO
        READ byte$
        IF byte$ = "END" THEN EXIT DO
        MouseCode = MouseCode + CHR$(VAL("&H" + byte$))
    LOOP
    HardwareFailed = FALSE
    DEF SEG = 0
    offset& = PEEK(&HCC) + 256& * PEEK(&HCD)
    segment& = PEEK(&HCE) + 256& * PEEK(&HCF)
    DEF SEG
    IF HardwareFailed OR (offset& = 0 AND segment& = 0) THEN EXIT FUNCTION
    a = 0
    MouseCall a, b, c, d
    IF HardwareFailed THEN EXIT FUNCTION
    MouseStart = (a = -1)
END FUNCTION

' One step of a shell's flight.
SUB MoveShell (x!, y!, vx!, vy!)
    x! = x! + vx!
    y! = y! + vy!
    vy! = vy! + GRAVITY
    vx! = vx! + Wind * WINDFORCE
END SUB

' A message in a box in the middle of the field: a title and two lines. GET keeps what the box covers,
' for CloseBox.
SUB OpenBox (title$, line1$, line2$, colour)
    MouseHide
    GET (160, 128)-(480, 208), BoxBack
    LINE (160, 128)-(480, 208), 0, BF
    LINE (162, 130)-(478, 206), colour, B
    LINE (165, 133)-(475, 203), colour, B
    CenterText 10, title$, colour
    CenterText 11, line1$, WHITE
    CenterText 12, line2$, STEEL
END SUB

' Draws columns x1 to x2 of the field: the sky down to the ground, a little grass, the earth, and rock
' at the bottom, whose top line wanders with two waves.
SUB PaintColumns (x1, x2)
    IF x1 < 0 THEN x1 = 0
    IF x2 > SCREENW - 1 THEN x2 = SCREENW - 1
    FOR x = x1 TO x2
        g = Ground(x)
        LINE (x, FIELDTOP)-(x, g - 1), SKY
        IF HasGrass(x) THEN
            LINE (x, g)-(x, g + 2), GRASS
            g = g + 3
        END IF
        rockTop = 440 + 8 * SIN(x / 17!) + 4 * SIN(x / 5!)
        IF g < rockTop THEN LINE (x, g)-(x, rockTop - 1), DIRT ELSE rockTop = g
        LINE (x, rockTop)-(x, SCREENH - 1), ROCK
    NEXT
END SUB

' Waits a moment.
SUB Pause (seconds!)
    start! = TIMER
    DO
    LOOP UNTIL Elapsed!(start!) >= seconds!
END SUB

' A player's turn: the keyboard and the mouse aim the gun until a shot is fired. FALSE if the player
' leaves the match instead.
FUNCTION PlayerAim (i)
    lastX = -1: lastY = -1
    WHILE INKEY$ <> "": WEND
    MouseShow
    DO
        k$ = INKEY$
        angle = Tank(i).Angle: power = Tank(i).Power
        SELECT CASE k$
            CASE CHR$(0) + "K": AimGun i, angle + 1, power
            CASE CHR$(0) + "M": AimGun i, angle - 1, power
            CASE CHR$(0) + "H": AimGun i, angle, power + 1
            CASE CHR$(0) + "P": AimGun i, angle, power - 1
            CASE CHR$(0) + "I": AimGun i, angle, power + 10
            CASE CHR$(0) + "Q": AimGun i, angle, power - 10
            CASE " ", CHR$(13): fire = TRUE
            CASE CHR$(27)
                IF AskLeave THEN
                    MouseHide
                    PlayerAim = FALSE
                    EXIT FUNCTION
                END IF
                MouseShow
        END SELECT
        IF MouseOn THEN
            MouseRead buttons, mx, my
            IF mx <> lastX OR my <> lastY THEN
                ' The first reading only notes where the pointer is: it aims once it moves.
                IF lastX >= 0 THEN
                    dx! = mx - Tank(i).X: dy! = Tank(i).Y - 11 - my
                    AimGun i, AngleTo(dx!, dy!), SQR(dx! * dx! + dy! * dy!) / 2.5
                END IF
                lastX = mx: lastY = my
            END IF
            IF buttons AND 1 THEN
                DO
                    MouseRead buttons, mx, my
                LOOP WHILE buttons AND 1
                fire = TRUE
            END IF
        END IF
    LOOP UNTIL fire
    MouseHide
    PlayerAim = TRUE
END FUNCTION

' A match: rounds until one player has won WINSCORE of them. The tanks take turns, and the one that
' starts changes each round.
SUB PlayMatch (vsComputer)
    Tank(1).Title = "Red": Tank(1).Computer = FALSE: Tank(1).Score = 0
    Tank(2).Title = "Gold": Tank(2).Computer = vsComputer: Tank(2).Score = 0
    IF vsComputer THEN Tank(2).Title = "Computer"
    RoundNo = 0
    DO
        RoundNo = RoundNo + 1
        CLS
        MakeHills
        Wind = INT(RND * 21) - 10
        FOR i = 1 TO 2
            Tank(i).Alive = TRUE
            Tank(i).Power = 50
            Tank(i).Aim = 8
            Tank(i).Y = FIELDTOP + 26
            TrailLen(i) = 0
        NEXT
        Tank(1).Angle = 45: Tank(2).Angle = 135
        DrawField
        DrawFlag
        ShowStatus 0
        ' The tanks come down from the sky onto their places.
        FOR i = 1 TO 2
            ShowTank i
        NEXT
        SettleTanks
        shooter = 2 - RoundNo MOD 2
        DO
            result = TakeTurn(shooter)
            IF result = LEFTMATCH THEN EXIT SUB
            IF result = ROUNDOVER THEN EXIT DO
            shooter = 3 - shooter
            ChangeWind
        LOOP
    LOOP UNTIL Tank(1).Score >= WINSCORE OR Tank(2).Score >= WINSCORE
    IF Tank(1).Score > Tank(2).Score THEN w = 1 ELSE w = 2
    s$ = "by" + STR$(Tank(w).Score) + " rounds to" + STR$(Tank(3 - w).Score)
    OpenBox RTRIM$(Tank(w).Title) + " wins the match!", s$, "Press a key", Tank(w).Colour
    PLAY "MB T140 O3 L8 G O4 C E G4 E8 G8 O5 C2 P8 O4 A8 G8 E8 O5 C2"
    k$ = WaitInput$
END SUB

' Draws again columns x1 to x2 after a blast, with the tanks in them.
SUB RepaintAround (x1, x2)
    PaintColumns x1, x2
    FOR i = 1 TO 2
        IF Tank(i).Alive AND Tank(i).X + 16 >= x1 AND Tank(i).X - 16 <= x2 THEN
            PaintColumns Tank(i).X - 16, Tank(i).X + 16
            ShowTank i
        END IF
    NEXT
    IF FLAGX + 45 >= x1 AND FLAGX - 45 <= x2 THEN DrawFlag
END SUB

' Where a tank at x comes to rest: on the highest ground under its tracks.
FUNCTION RestingY (x)
    y = SCREENH
    FOR cx = x - 12 TO x + 12
        IF Ground(cx) < y THEN y = Ground(cx)
    NEXT
    RestingY = y
END FUNCTION

' A colour for PALETTE in SCREEN 12: red, green and blue from 0 to 63, put together as one LONG.
FUNCTION Rgb& (r, g, b)
    Rgb& = b * 65536 + g * 256& + r
END FUNCTION

' Gives some colours the shades of the game.
SUB SetColours
    PALETTE SKY, Rgb&(14, 30, 52)
    PALETTE GRASS, Rgb&(12, 40, 8)
    PALETTE TRAIL2, Rgb&(44, 36, 8)
    PALETTE TRAIL1, Rgb&(44, 8, 8)
    PALETTE DIRT, Rgb&(34, 22, 10)
    PALETTE ROCK, Rgb&(22, 20, 18)
END SUB

' Lets the tanks fall until each rests on the ground: after a crater under one, or at the start of a
' round. HideTank and ShowTank move them down a few pixels at a time.
SUB SettleTanks
    DO
        moved = FALSE
        FOR i = 1 TO 2
            IF Tank(i).Alive THEN
                rest = RestingY(Tank(i).X)
                IF Tank(i).Y < rest THEN
                    HideTank i
                    Tank(i).Y = Tank(i).Y + 6
                    IF Tank(i).Y > rest THEN Tank(i).Y = rest
                    ShowTank i
                    moved = TRUE
                END IF
            END IF
        NEXT
        IF moved THEN Pause .03
    LOOP WHILE moved
END SUB

' Where a shell at (x!, y!) is: still FLYING, or it has hit the ground or a tank, or left the screen by
' a side. Above the top of the screen it flies on: it will come down.
FUNCTION ShellState (x!, y!)
    IF x! < 0 OR x! >= SCREENW THEN ShellState = GONE: EXIT FUNCTION
    IF y! >= SCREENH - 1 THEN ShellState = HITGROUND: EXIT FUNCTION
    FOR t = 1 TO 2
        IF Tank(t).Alive THEN
            IF ABS(x! - Tank(t).X) <= 12 AND y! >= Tank(t).Y - 15 AND y! <= Tank(t).Y THEN
                ShellState = HITTANK
                EXIT FUNCTION
            END IF
        END IF
    NEXT
    IF y! >= Ground(INT(x!)) THEN ShellState = HITGROUND ELSE ShellState = FLYING
END FUNCTION

' Draws the shell, a small white square, keeping what it covers with GET.
SUB ShowShell (x!, y!)
    x = INT(x!): y = INT(y!)
    IF x < 1 OR x > SCREENW - 2 OR y < FIELDTOP + 1 OR y > SCREENH - 2 THEN EXIT SUB
    GET (x - 1, y - 1)-(x + 1, y + 1), ShellBack
    LINE (x - 1, y - 1)-(x + 1, y + 1), WHITE, BF
    ShellX = x: ShellY = y: ShellShown = TRUE
END SUB

' The angle a player sees: how high the gun points above the ground in front of the tank.
FUNCTION ShownAngle (i)
    IF Tank(i).X < Tank(3 - i).X THEN ShownAngle = Tank(i).Angle ELSE ShownAngle = 180 - Tank(i).Angle
END FUNCTION

' The two lines at the top: the names and scores, the round, and whose turn it is with the gun's angle
' and power (turn 0 for nobody's), and the wind.
SUB ShowStatus (turn)
    wasShown = MouseShown
    MouseHide
    LOCATE 1, 1: PRINT SPACE$(80);
    LOCATE 2, 1: PRINT SPACE$(80);
    COLOR Tank(1).Colour
    LOCATE 1, 2: PRINT RTRIM$(Tank(1).Title); Tank(1).Score;
    CenterText 1, "Round" + STR$(RoundNo) + "   first to" + STR$(WINSCORE), WHITE
    s$ = RTRIM$(Tank(2).Title) + STR$(Tank(2).Score)
    COLOR Tank(2).Colour
    LOCATE 1, 80 - LEN(s$): PRINT s$;
    IF turn > 0 THEN
        COLOR Tank(turn).Colour
        LOCATE 2, 2
        PRINT RTRIM$(Tank(turn).Title); " to fire:  angle"; ShownAngle(turn); "  power"; Tank(turn).Power;
    END IF
    w$ = WindText$
    COLOR WHITE
    LOCATE 2, 80 - LEN(w$): PRINT w$;
    IF wasShown THEN MouseShow
END SUB

' Draws tank i where it is. GET first keeps the scenery of the box the tank and its gun will cover, for
' HideTank; then the mask and the picture are PUT, and the gun is drawn, two lines thick, at its angle.
SUB ShowTank (i)
    x = Tank(i).X: y = Tank(i).Y
    GET (x - 16, y - 25)-(x + 16, y), TankBack((i - 1) * BoxWords)
    PUT (x - 13, y - 15), TankMask, AND
    PUT (x - 13, y - 15), TankPic((i - 1) * PicWords), OR
    a! = Tank(i).Angle * PI / 180
    gx = x + COS(a!) * 13: gy = y - 11 - SIN(a!) * 13
    LINE (x, y - 11)-(gx, gy), STEEL
    LINE (x, y - 12)-(gx, gy - 1), STEEL
END SUB

' One turn of tank i: it aims, fires, and what the shell reaches is blown up. MISSED when both tanks
' still stand, ROUNDOVER when the round is over, LEFTMATCH when the player left the match.
FUNCTION TakeTurn (i)
    ShowStatus i
    SOUND 880, 1
    IF Tank(i).Computer THEN
        ComputerAim i
    ELSE
        IF NOT PlayerAim(i) THEN TakeTurn = LEFTMATCH: EXIT FUNCTION
    END IF
    EraseTrail i
    FireShell i, result, hx, hy
    TakeTurn = MISSED
    IF result = GONE THEN EXIT FUNCTION

    ' Which tanks are in the blast? Found before the crater moves the ground.
    DIM hit(1 TO 2)
    FOR t = 1 TO 2
        dx! = hx - Tank(t).X: dy! = hy - (Tank(t).Y - 7)
        hit(t) = (SQR(dx! * dx! + dy! * dy!) <= CRATERSIZE + 4)
    NEXT
    Explode hx, hy, CRATERSIZE
    FOR t = 1 TO 2
        IF hit(t) THEN
            Tank(t).Alive = FALSE
            BlowUp t
        END IF
    NEXT
    SettleTanks
    IF NOT hit(1) AND NOT hit(2) THEN EXIT FUNCTION

    ' The round is over: a point for the tank left standing, none if both went up.
    IF hit(1) AND hit(2) THEN
        title$ = "Both tanks are gone!": colour = WHITE
    ELSE
        IF hit(1) THEN w = 2 ELSE w = 1
        Tank(w).Score = Tank(w).Score + 1
        title$ = RTRIM$(Tank(w).Title) + " wins the round!": colour = Tank(w).Colour
    END IF
    ShowStatus 0
    s$ = RTRIM$(Tank(1).Title) + STR$(Tank(1).Score) + "  -  " + RTRIM$(Tank(2).Title) + STR$(Tank(2).Score)
    OpenBox title$, s$, "Press a key", colour
    PLAY "MB T160 O3 L16 C E G O4 C8 P16 O3 G O4 C4"
    k$ = WaitInput$
    CloseBox
    TakeTurn = ROUNDOVER
END FUNCTION

' The title screen with its menu: 1 for two players, 2 against the computer, 3 to quit; the arrows and
' Enter, or a click, choose too.
FUNCTION TitleScreen
    CLS
    RoundNo = 0: Wind = 0
    MakeHills
    DrawField
    FOR i = 1 TO 2
        Tank(i).Alive = TRUE
        Tank(i).Y = RestingY(Tank(i).X)
        Tank(i).Angle = 40 + (i - 1) * 100
        ShowTank i
    NEXT
    DrawTitle
    CenterText 8, "An artillery duel on the hills", WHITE
    LINE (152, 144)-(487, 335), 0, BF
    LINE (154, 146)-(485, 333), GOLD, B
    CenterText 16, "Left, Right    turn the gun", STEEL
    CenterText 17, "Up, Down, PgUp, PgDn   power", STEEL
    CenterText 18, "Space, Enter   fire       ", STEEL
    CenterText 19, "Esc   leave the match     ", STEEL
    IF MouseOn THEN CenterText 20, "Mouse: point to aim, click to fire", STEEL
    PLAY "MB T150 O3 L8 E G O4 C4 O3 B8 G8 E4 P8 L8 F A O4 D4 C8 O3 B8 G2"
    chosen = 1
    DO
        FOR n = 1 TO 3
            IF n = 1 THEN t$ = "1  Two players"
            IF n = 2 THEN t$ = "2  One player and the computer"
            IF n = 3 THEN t$ = "3  Quit"
            IF n = chosen THEN colour = GOLD: t$ = CHR$(16) + " " + t$ ELSE colour = WHITE: t$ = "  " + t$
            COLOR colour
            LOCATE 11 + n, 24: PRINT t$ + SPACE$(34 - LEN(t$));
        NEXT
        k$ = WaitInput$
        SELECT CASE k$
            CASE "1", "2", "3": chosen = VAL(k$): EXIT DO
            CASE CHR$(0) + "H": IF chosen > 1 THEN chosen = chosen - 1
            CASE CHR$(0) + "P": IF chosen < 3 THEN chosen = chosen + 1
            CASE CHR$(13), " ": EXIT DO
            CASE CHR$(27): chosen = 3: EXIT DO
            CASE "CLICK"
                row = ClickY \ 16 + 1
                IF row >= 12 AND row <= 14 AND ClickX >= 184 AND ClickX < 456 THEN chosen = row - 11: EXIT DO
        END SELECT
    LOOP
    PLAY "MB T255 O4 L32 C E G"
    TitleScreen = chosen
END FUNCTION

' The computer turns its gun to angle a few degrees at a time and sets its power, as a player would.
SUB TurnGun (i, angle, power)
    Pause .3
    DO WHILE Tank(i).Angle <> angle
        a = Tank(i).Angle
        IF a < angle THEN
            a = a + 3
            IF a > angle THEN a = angle
        ELSE
            a = a - 3
            IF a < angle THEN a = angle
        END IF
        AimGun i, a, Tank(i).Power
        Pause .03
    LOOP
    AimGun i, angle, power
    Pause .5
END SUB

' Waits for a key or a click of the left button. Gives the key as INKEY$ gives it, or "CLICK", with
' where the click was in ClickX and ClickY.
FUNCTION WaitInput$
    WHILE INKEY$ <> "": WEND
    MouseShow
    DO
        k$ = INKEY$
        IF k$ = "" AND MouseOn THEN
            MouseRead buttons, ClickX, ClickY
            IF buttons AND 1 THEN
                DO
                    MouseRead buttons, ClickX, ClickY
                LOOP WHILE buttons AND 1
                k$ = "CLICK"
            END IF
        END IF
    LOOP WHILE k$ = ""
    MouseHide
    WaitInput$ = k$
END FUNCTION

' The wind in words, with arrows the way it blows.
FUNCTION WindText$
    IF Wind = 0 THEN WindText$ = "no wind": EXIT FUNCTION
    arrows$ = STRING$(1 + ABS(Wind) \ 4, CHR$(26))
    IF Wind < 0 THEN arrows$ = STRING$(1 + ABS(Wind) \ 4, CHR$(27))
    WindText$ = "wind" + STR$(ABS(Wind)) + " " + arrows$
END FUNCTION

' A point for DRAW: "x,y".
FUNCTION XY$ (x, y)
    XY$ = LTRIM$(STR$(x)) + "," + LTRIM$(STR$(y))
END FUNCTION