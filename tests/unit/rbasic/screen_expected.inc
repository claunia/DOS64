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
 * @file screen_expected.inc
 * @brief What QBasic 1.1 showed after each scene of qbasic/SCREEN1.BAS, SCREEN2.BAS and SCREEN4.BAS.
 *
 * Each scene is its name (the program's, its file's number before it), the cursor's row and column after it, and the
 * screen as Console::dump() writes it (screen_helpers.h). The file was made from the programs' output.
 */
    {"T1_EXACT80NL", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:B"},
    {"T1_EXACT80SEMI", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:B"},
    {"T1_STR79BC", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:BC"},
    {"T1_STR75LONG", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:BCDEFGHIJ"},
    {"T1_NUM75", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2: 12345678"},
    {"T1_NUM72", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2: 1234567"},
    {"T1_NUM71", 2, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA 1234567"},
    {"T1_NUM71SEMI", 2, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA 1234567"},
    {"T1_STR100", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:AAAAAAAAAAAAAAAAAAAA"},
    {"T1_STR5_160", 4, 1,
     "1:AAAAA\n"
     "2:BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB\n"
     "3:BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"},
    {"T1_ZONES", 3, 1,
     "1:A             B             C             D             E\n"
     "2:F             G             H"},
    {"T1_ZONEW", 4, 1,
     "1:xxxxxxxxxxxxx B\n"
     "2:xxxxxxxxxxxxxx              B\n"
     "3:xxxxxxxxxxxxxxx             B"},
    {"T1_ZONEEND", 6, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx B\n"
     "2:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "3:B\n"
     "4:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "5:B"},
    {"T1_ZONEEND2", 7, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:B\n"
     "3:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "4:B\n"
     "5:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "6:B"},
    {"T1_ZONEEND3", 5, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:B\n"
     "3:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "4:B"},
    {"T1_ZONESEMI", 2, 1,
     "1:A             B"},
    {"T1_TABBACK", 3, 1,
     "1:         A\n"
     "2:    B"},
    {"T1_TABSAME", 2, 1,
     "1:         ABC"},
    {"T1_TAB100", 2, 1,
     "1:x                  A"},
    {"T1_TAB80", 4, 1,
     "1:x                                                                              A\n"
     "2:y\n"
     "3:B"},
    {"T1_TAB0", 5, 1,
     "1:x\n"
     "2:A\n"
     "3:y\n"
     "4:B"},
    {"T1_TABBIG", 3, 1,
     "1:x             A\n"
     "2:y              B"},
    {"T1_TABHUGE", 2, 1,
     "1:y                                             B"},
    {"T1_TAB79", 3, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:  A"},
    {"T1_TAB80X", 3, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:  A"},
    {"T1_SPC", 2, 1,
     "1:x     AB"},
    {"T1_SPC78", 3, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:   A"},
    {"T1_SPCBIG", 4, 1,
     "1:x     A\n"
     "2:yB\n"
     "3:zC"},
    {"T1_SPCNEG", 3, 1,
     "1:xA\n"
     "2:y                                               B"},
    {"T1_SPCEND", 4, 1,
     "1:x     y\n"
     "2:    z\n"
     "3:    w"},
    {"T1_SCROLL30", 24, 1,
     "1:L 8\n"
     "2:L 9\n"
     "3:L 10\n"
     "4:L 11\n"
     "5:L 12\n"
     "6:L 13\n"
     "7:L 14\n"
     "8:L 15\n"
     "9:L 16\n"
     "10:L 17\n"
     "11:L 18\n"
     "12:L 19\n"
     "13:L 20\n"
     "14:L 21\n"
     "15:L 22\n"
     "16:L 23\n"
     "17:L 24\n"
     "18:L 25\n"
     "19:L 26\n"
     "20:L 27\n"
     "21:L 28\n"
     "22:L 29\n"
     "23:L 30"},
    {"T1_ROW24", 24, 1,
     "21:X\n"
     "22:Y\n"
     "23:Z"},
    {"T1_ROW25", 24, 1,
     "23:Y\n"
     "25:X"},
    {"T1_ROW25SEMI", 25, 3,
     "25:XY"},
    {"T1_R25C80", 24, 1,
     "25:                                                                               X"},
    {"T1_R24C80", 24, 1,
     "22:                                                                               X\n"
     "23:Y"},
    {"T1_R24FULL", 24, 1,
     "23:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"},
    {"T1_R24OVER", 24, 1,
     "22:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "23:x"},
    {"T1_R25OVER", 24, 1,
     "23:x\n"
     "25:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"},
    {"T1_CTL0", 1, 4,
     "1:A B"},
    {"T1_CTL1", 1, 4,
     "1:A{1}B"},
    {"T1_CTL2", 1, 4,
     "1:A{2}B"},
    {"T1_CTL3", 1, 4,
     "1:A{3}B"},
    {"T1_CTL4", 1, 4,
     "1:A{4}B"},
    {"T1_CTL5", 1, 4,
     "1:A{5}B"},
    {"T1_CTL6", 1, 4,
     "1:A{6}B"},
    {"T1_CTL7", 1, 3,
     "1:AB"},
    {"T1_CTL8", 1, 4,
     "1:A{8}B"},
    {"T1_CTL9", 1, 10,
     "1:A       B"},
    {"T1_CTL10", 2, 2,
     "1:A\n"
     "2:B"},
    {"T1_CTL11", 1, 2,
     "1:B"},
    {"T1_CTL12", 1, 2,
     "1:B"},
    {"T1_CTL13", 2, 2,
     "1:A\n"
     "2:B"},
    {"T1_CTL14", 1, 4,
     "1:A{14}B"},
    {"T1_CTL15", 1, 4,
     "1:A{15}B"},
    {"T1_CTL16", 1, 4,
     "1:A{16}B"},
    {"T1_CTL17", 1, 4,
     "1:A{17}B"},
    {"T1_CTL18", 1, 4,
     "1:A{18}B"},
    {"T1_CTL19", 1, 4,
     "1:A{19}B"},
    {"T1_CTL20", 1, 4,
     "1:A{20}B"},
    {"T1_CTL21", 1, 4,
     "1:A{21}B"},
    {"T1_CTL22", 1, 4,
     "1:A{22}B"},
    {"T1_CTL23", 1, 4,
     "1:A{23}B"},
    {"T1_CTL24", 1, 4,
     "1:A{24}B"},
    {"T1_CTL25", 1, 4,
     "1:A{25}B"},
    {"T1_CTL26", 1, 4,
     "1:A{26}B"},
    {"T1_CTL27", 1, 4,
     "1:A{27}B"},
    {"T1_CTL28", 1, 4,
     "1:A B"},
    {"T1_CTL29", 1, 2,
     "1:B"},
    {"T1_CTL30", 1, 3,
     "1:AB"},
    {"T1_CTL31", 2, 3,
     "1:A\n"
     "2: B"},
    {"T1_TABCHR", 2, 1,
     "1:ABCD    XJKLMNOPQRSTUVWXYZ"},
    {"T1_TABCHR78", 3, 1,
     "1:xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
     "2:X"},
    {"T1_CTL11B", 2, 1,
     "1:C\n"
     "5:    AB"},
    {"T1_CTL10B", 7, 1,
     "5:    AB\n"
     "6:C"},
    {"T1_CTL29B", 6, 1,
     "5:   CAB"},
    {"T1_CTL29L", 5, 1,
     "4:                                                                               C\n"
     "5:AB"},
    {"T1_CTL28B", 7, 1,
     "5:                                                                              AB\n"
     "6: C"},
    {"T1_CTL30B", 2, 1,
     "1:    ABC"},
    {"T1_CTL31B", 24, 1,
     "25:    ABC"},
    {"T1_CTL12B", 2, 1,
     "1:C"},
    {"T1_CLSCOLOR", 1, 2,
     "1:C\n"
     "A1:1Ex80\n"
     "A2:1Ex80\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "A24:1Ex80\n"
     "A25:1Ex80"},
    {"T1_SCROLLCOLOR", 24, 2,
     "A1:1Ex80\n"
     "A2:1Ex80\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "24:Y\n"
     "A24:1Ex80\n"
     "25:X\n"
     "A25:1Ex80"},
    {"T1_SCROLLCOLOR2", 24, 2,
     "A1:1Ex80\n"
     "A2:1Ex80\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "24:Y\n"
     "A24:42x80\n"
     "25:X\n"
     "A25:42x1 1Ex79"},
    {"T1_TABCOLOR", 2, 1,
     "1:    X   Y     Z\n"
     "A1:42x15 1Ex65\n"
     "A2:1Ex80\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "A24:1Ex80\n"
     "A25:1Ex80"},
    {"T1_VP", 6, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:V 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_VPSCROLL", 10, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:W 4\n"
     "6:W 5\n"
     "7:W 6\n"
     "8:W 7\n"
     "9:W 8\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_VPCLS", 5, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24"},
    {"T1_VPCLS0", 5, 1, ""},
    {"T1_VPCLS1", 5, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_VPCLS2", 5, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_CLS2", 1, 1, ""},
    {"T1_CLS1", 25, 6,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_VP37", 7, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 4\n"
     "4:R 5\n"
     "5:R 6\n"
     "6:a 7\n"
     "7:b\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T1_KEYON", 1, 1,
     "25:1       2       3       4       5       6       7       8       9       10"},
    {"T1_KEYLIST", 13, 1,
     "1:F1\n"
     "2:F2\n"
     "3:F3\n"
     "4:F4\n"
     "5:F5\n"
     "6:F6\n"
     "7:F7\n"
     "8:F8\n"
     "9:F9\n"
     "10:F10\n"
     "11:F11\n"
     "12:F12\n"
     "25:1       2       3       4       5       6       7       8       9       10"},
    {"T1_KEYSET", 1, 1,
     "25:1HELLO{27} 2       3ABCDEF 4{14}x{1}    5       6       7       8       9       10\n"
     "A25:07x1 70x6 07x10 70x6 07x2 70x6 07x49"},
    {"T1_KEYLIST2", 13, 1,
     "1:F1  HELLO\n"
     "2:F2\n"
     "3:F3  ABCDEFGHIJKLMNO\n"
     "4:F4  x{1}\n"
     "5:F5\n"
     "6:F6\n"
     "7:F7\n"
     "8:F8\n"
     "9:F9\n"
     "10:F10\n"
     "11:F11\n"
     "12:F12\n"
     "25:1HELLO{27} 2       3ABCDEF 4{14}x{1}    5       6       7       8       9       10\n"
     "A25:07x1 70x6 07x10 70x6 07x2 70x6 07x49"},
    {"T1_KEYSCROLL", 25, 2,
     "24:X\n"
     "25:YHELLO{27} 2       3ABCDEF 4{14}x{1}    5       6       7       8       9       10\n"
     "A25:07x1 70x6 07x10 70x6 07x2 70x6 07x49"},
    {"T1_KEYCOLOR", 25, 2,
     "24:X\n"
     "25:1HELLO{27} 2       3ABCDEF 4{14}x{1}    5       6       7       8       9       10\n"
     "A25:1Ex1 07x6 1Ex10 07x6 1Ex2 07x6 1Ex49"},
    {"T1_KEYOFF", 25, 2,
     "24:X"},
    {"T1_KEYVP", 3, 1,
     "24:X\n"
     "25:1HELLO{27} 2       3ABCDEF 4{14}x{1}    5       6       7       8       9       10\n"
     "A25:07x1 70x6 07x10 70x6 07x2 70x6 07x49"},
    {"T1_WIDTH40", 1, 6,
     "1:AFTER"},
    {"T1_W40EXACT", 4, 1,
     "1:AFTER\n"
     "2:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "3:B"},
    {"T1_W40KEY", 4, 1,
     "1:AFTER\n"
     "2:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "3:B\n"
     "25:1HELLO{27} 2       3ABCDEF 4{14}x{1}    5\n"
     "A25:07x1 70x6 07x10 70x6 07x2 70x6 07x9"},
    {"T1_W40ZONE", 3, 1,
     "1:x             y\n"
     "2:z             w"},
    {"T1_W4043", 1, 2,
     "1:x"},
    {"T1_W8050", 1, 2,
     "1:x"},
    {"T1_WSAME", 5, 11,
     "5:    BAFTER\n"
     "A5:07x4 1Ex6 07x70"},
    {"T1_WCHG", 1, 6,
     "1:AFTER\n"
     "A1:1Ex5 07x35\n"
     "A25:1Ex40"},
    {"T2_FLAGNL", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:B"},
    {"T2_FLAGNL2", 4, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "3:B"},
    {"T2_FLAGLOC", 4, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "3:B"},
    {"T2_FLAGSPC", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:   B"},
    {"T2_FLAGEMPTY", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:B"},
    {"T2_FLAGCR", 4, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "3:B"},
    {"T2_FLAGTABC", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:        B"},
    {"T2_FLAGTAB1", 3, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
     "2:B"},
    {"T2_FLAGLEFT", 2, 1,
     "1:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAB"},
    {"T2_TAB160", 5, 1,
     "1:x                                                                              A\n"
     "2:y\n"
     "3:B\n"
     "4:zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzC"},
    {"T2_TAB80F", 3, 1,
     "1:zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\n"
     "2:                                                                               C"},
    {"T2_SPC79", 5, 1,
     "1:zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\n"
     "2:C\n"
     "3:zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\n"
     "4: C"},
    {"T2_R25CR", 25, 1,
     "1:R 2\n"
     "2:R 3\n"
     "3:R 4\n"
     "4:R 5\n"
     "5:R 6\n"
     "6:R 7\n"
     "7:R 8\n"
     "8:R 9\n"
     "9:R 10\n"
     "10:R 11\n"
     "11:R 12\n"
     "12:R 13\n"
     "13:R 14\n"
     "14:R 15\n"
     "15:R 16\n"
     "16:R 17\n"
     "17:R 18\n"
     "18:R 19\n"
     "19:R 20\n"
     "20:R 21\n"
     "21:R 22\n"
     "22:R 23\n"
     "23:R 24\n"
     "24:X 25"},
    {"T2_R25WRAP", 25, 1,
     "1:R 3\n"
     "2:R 4\n"
     "3:R 5\n"
     "4:R 6\n"
     "5:R 7\n"
     "6:R 8\n"
     "7:R 9\n"
     "8:R 10\n"
     "9:R 11\n"
     "10:R 12\n"
     "11:R 13\n"
     "12:R 14\n"
     "13:R 15\n"
     "14:R 16\n"
     "15:R 17\n"
     "16:R 18\n"
     "17:R 19\n"
     "18:R 20\n"
     "19:R 21\n"
     "20:R 22\n"
     "21:R 23\n"
     "22:R 24\n"
     "23:R 25\n"
     "24:1234567890"},
    {"T2_R25DOWN", 25, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:X 25"},
    {"T2_R24DOWN", 25, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:X 25"},
    {"T2_R23DOWN3", 25, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:X 25"},
    {"T2_VPUPDOWN", 5, 4,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R Y\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R X0\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T2_VPLEFT", 5, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:Z Y\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R X0\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T2_VPRIGHT", 10, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:Z Y\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R X0                                                                           W\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T2_VPHOME", 5, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:H Y\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R X0                                                                           W\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T2_VPFF", 5, 2,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:F\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24"},
    {"T2_VPROW25", 10, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 6\n"
     "6:R 7\n"
     "7:R 8\n"
     "8:R 9\n"
     "9:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:Q 25"},
    {"T2_VP125", 25, 1,
     "1:L 7\n"
     "2:L 8\n"
     "3:L 9\n"
     "4:L 10\n"
     "5:L 11\n"
     "6:L 12\n"
     "7:L 13\n"
     "8:L 14\n"
     "9:L 15\n"
     "10:L 16\n"
     "11:L 17\n"
     "12:L 18\n"
     "13:L 19\n"
     "14:L 20\n"
     "15:L 21\n"
     "16:L 22\n"
     "17:L 23\n"
     "18:L 24\n"
     "19:L 25\n"
     "20:L 26\n"
     "21:L 27\n"
     "22:L 28\n"
     "23:L 29\n"
     "24:L 30"},
    {"T2_VPRESET", 25, 1,
     "1:M 7\n"
     "2:M 8\n"
     "3:M 9\n"
     "4:M 10\n"
     "5:M 11\n"
     "6:M 12\n"
     "7:M 13\n"
     "8:M 14\n"
     "9:M 15\n"
     "10:M 16\n"
     "11:M 17\n"
     "12:M 18\n"
     "13:M 19\n"
     "14:M 20\n"
     "15:M 21\n"
     "16:M 22\n"
     "17:M 23\n"
     "18:M 24\n"
     "19:M 25\n"
     "20:M 26\n"
     "21:M 27\n"
     "22:M 28\n"
     "23:M 29\n"
     "24:M 30"},
    {"T2_VP124CLS2", 1, 1,
     "25:R 25"},
    {"T2_VPNONECLS2", 1, 1, ""},
    {"T2_VP124CLS", 1, 1, ""},
    {"T2_VP125CLS2", 1, 1, ""},
    {"T2_CLSM1", 1, 1, ""},
    {"T2_CLS1", 25, 6,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "5:R 5\n"
     "6:R 6\n"
     "7:R 7\n"
     "8:R 8\n"
     "9:R 9\n"
     "10:R 10\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:R 25"},
    {"T2_KEYON30", 25, 1,
     "1:K 7\n"
     "2:K 8\n"
     "3:K 9\n"
     "4:K 10\n"
     "5:K 11\n"
     "6:K 12\n"
     "7:K 13\n"
     "8:K 14\n"
     "9:K 15\n"
     "10:K 16\n"
     "11:K 17\n"
     "12:K 18\n"
     "13:K 19\n"
     "14:K 20\n"
     "15:K 21\n"
     "16:K 22\n"
     "17:K 23\n"
     "18:K 24\n"
     "19:K 25    2       3       4       5       6       7       8       9       10\n"
     "20:K 26\n"
     "21:K 27\n"
     "22:K 28\n"
     "23:K 29\n"
     "24:K 30"},
    {"T2_KEYON23", 25, 1,
     "21:X\n"
     "22:Y\n"
     "23:Z       2       3       4       5       6       7       8       9       10\n"
     "24:W"},
    {"T2_KEYON25", 25, 1,
     "24:X       2       3       4       5       6       7       8       9       10"},
    {"T2_KEYCLS2", 1, 1, ""},
    {"T2_KEYCLS", 1, 1,
     "25:1       2       3       4       5       6       7       8       9       10"},
    {"T2_KEYVPCLS", 5, 1,
     "1:R 1\n"
     "2:R 2\n"
     "3:R 3\n"
     "4:R 4\n"
     "11:R 11\n"
     "12:R 12\n"
     "13:R 13\n"
     "14:R 14\n"
     "15:R 15\n"
     "16:R 16\n"
     "17:R 17\n"
     "18:R 18\n"
     "19:R 19\n"
     "20:R 20\n"
     "21:R 21\n"
     "22:R 22\n"
     "23:R 23\n"
     "24:R 24\n"
     "25:1       2       3       4       5       6       7       8       9       10"},
    {"T2_KEYLIST12", 13, 1,
     "1:F1\n"
     "2:F2\n"
     "3:F3\n"
     "4:F4\n"
     "5:F5\n"
     "6:F6\n"
     "7:F7\n"
     "8:F8\n"
     "9:F9\n"
     "10:F10\n"
     "11:F11 eleven\n"
     "12:F12 twelve"},
    {"T2_KEYON10", 1, 1,
     "25:1       2       3       4       5       6       7       8       9       1012345\n"
     "A25:07x74 70x5 07x1"},
    {"T2_KEY43", 1, 1,
     "43:1       2       3       4       5       6       7       8       9       1012345\n"
     "A43:07x74 70x5 07x1"},
    {"T2_SCR43", 42, 1,
     "1:Q 10\n"
     "2:Q 11\n"
     "3:Q 12\n"
     "4:Q 13\n"
     "5:Q 14\n"
     "6:Q 15\n"
     "7:Q 16\n"
     "8:Q 17\n"
     "9:Q 18\n"
     "10:Q 19\n"
     "11:Q 20\n"
     "12:Q 21\n"
     "13:Q 22\n"
     "14:Q 23\n"
     "15:Q 24\n"
     "16:Q 25\n"
     "17:Q 26\n"
     "18:Q 27\n"
     "19:Q 28\n"
     "20:Q 29\n"
     "21:Q 30\n"
     "22:Q 31\n"
     "23:Q 32\n"
     "24:Q 33\n"
     "25:Q 34\n"
     "26:Q 35\n"
     "27:Q 36\n"
     "28:Q 37\n"
     "29:Q 38\n"
     "30:Q 39\n"
     "31:Q 40\n"
     "32:Q 41\n"
     "33:Q 42\n"
     "34:Q 43\n"
     "35:Q 44\n"
     "36:Q 45\n"
     "37:Q 46\n"
     "38:Q 47\n"
     "39:Q 48\n"
     "40:Q 49\n"
     "41:Q 50\n"
     "43:1       2       3       4       5       6       7       8       9       1012345\n"
     "A43:07x74 70x5 07x1"},
    {"T2_SCR43OFF", 42, 1,
     "1:Q 10\n"
     "2:Q 11\n"
     "3:Q 12\n"
     "4:Q 13\n"
     "5:Q 14\n"
     "6:Q 15\n"
     "7:Q 16\n"
     "8:Q 17\n"
     "9:Q 18\n"
     "10:Q 19\n"
     "11:Q 20\n"
     "12:Q 21\n"
     "13:Q 22\n"
     "14:Q 23\n"
     "15:Q 24\n"
     "16:Q 25\n"
     "17:Q 26\n"
     "18:Q 27\n"
     "19:Q 28\n"
     "20:Q 29\n"
     "21:Q 30\n"
     "22:Q 31\n"
     "23:Q 32\n"
     "24:Q 33\n"
     "25:Q 34\n"
     "26:Q 35\n"
     "27:Q 36\n"
     "28:Q 37\n"
     "29:Q 38\n"
     "30:Q 39\n"
     "31:Q 40\n"
     "32:Q 41\n"
     "33:Q 42\n"
     "34:Q 43\n"
     "35:Q 44\n"
     "36:Q 45\n"
     "37:Q 46\n"
     "38:Q 47\n"
     "39:Q 48\n"
     "40:Q 49\n"
     "41:Q 50"},
    {"T2_WIDTHVP", 24, 1,
     "1:V 8\n"
     "2:V 9\n"
     "3:V 10\n"
     "4:V 11\n"
     "5:V 12\n"
     "6:V 13\n"
     "7:V 14\n"
     "8:V 15\n"
     "9:V 16\n"
     "10:V 17\n"
     "11:V 18\n"
     "12:V 19\n"
     "13:V 20\n"
     "14:V 21\n"
     "15:V 22\n"
     "16:V 23\n"
     "17:V 24\n"
     "18:V 25\n"
     "19:V 26\n"
     "20:V 27\n"
     "21:V 28\n"
     "22:V 29\n"
     "23:V 30"},
    {"T2_W40C", 1, 1,
     "A25:1Ex40"},
    {"T2_W8050B", 1, 2,
     "1:x"},
    {"T2_NUMS", 3, 1,
     "1: 1 -2  3.5 A 1E+20\n"
     "2: 1            -2            x"},
    {"T4_RIGHT80", 24, 1,
     "6:A\n"
     "24:                                                                               B"},
    {"T4_RIGHT2580", 25, 1,
     "6:A\n"
     "24:                                                                               B\n"
     "25:                                                                               C"},
    {"T4_LEFT11", 1, 2,
     "1:D"},
    {"T4_S0AGAIN", 3, 1,
     "A1:1Ex80\n"
     "A2:1Ex80\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "5:    X\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "A24:1Ex80\n"
     "25:1       2       3       4       5       6       7       8       9       10\n"
     "A25:1Ex80"},
    {"T4_S0AGAINY", 3, 2,
     "A1:1Ex80\n"
     "A2:1Ex80\n"
     "3:Y\n"
     "A3:1Ex80\n"
     "A4:1Ex80\n"
     "5:    X\n"
     "A5:1Ex80\n"
     "A6:1Ex80\n"
     "A7:1Ex80\n"
     "A8:1Ex80\n"
     "A9:1Ex80\n"
     "A10:1Ex80\n"
     "A11:1Ex80\n"
     "A12:1Ex80\n"
     "A13:1Ex80\n"
     "A14:1Ex80\n"
     "A15:1Ex80\n"
     "A16:1Ex80\n"
     "A17:1Ex80\n"
     "A18:1Ex80\n"
     "A19:1Ex80\n"
     "A20:1Ex80\n"
     "A21:1Ex80\n"
     "A22:1Ex80\n"
     "A23:1Ex80\n"
     "A24:1Ex80\n"
     "25:1       2       3       4       5       6       7       8       9       10\n"
     "A25:1Ex80"},
    {"T4_FROMGFX", 1, 2,
     "1:Y"},