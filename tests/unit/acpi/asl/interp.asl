/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Test table for the AML interpreter: each method exercises a group of opcodes and returns a value the unit tests
 * check.
 */
DefinitionBlock ("", "DSDT", 2, "DOS64", "INTERP", 1)
{
    Name (INT1, 0x1234)
    Name (INT2, 5)
    Name (INT3, 0)
    Name (STR1, "Hello")
    Name (BUF1, Buffer (4) { 1, 2, 3, 4 })
    Name (PKG1, Package () { 1, "two", Buffer () { 3 }, Package () { 4 } })
    Name (INIC, 0)
    Mutex (MTX1, 0)
    Event (EVT1)
    Alias (INT1, ALI1)

    Method (ARIT, 0) { Return ((((10 + 5) * 2 - 6) / 4) % 5) }
    Method (ADD2, 2) { Return (Arg0 + Arg1) }
    Method (CALL, 0) { Return (ADD2 (3, ADD2 (4, 5))) }
    Method (LOOP, 1)
    {
        Local0 = 0
        Local1 = 0
        While (Local0 < Arg0)
        {
            Local1 += Local0
            Local0++
        }
        Return (Local1)
    }
    Method (BRK1, 0)
    {
        Local0 = 0
        While (One)
        {
            Local0++
            If (Local0 == 5) { Break }
        }
        Return (Local0)
    }
    Method (CONT, 0)
    {
        Local0 = 0
        Local1 = 0
        While (Local0 < 10)
        {
            Local0++
            If (Local0 & 1) { Continue }
            Local1++
        }
        Return (Local1)
    }
    Method (IFEL, 1)
    {
        If (Arg0 == 1) { Return ("one") }
        ElseIf (Arg0 == 2) { Return ("two") }
        Else { Return ("many") }
    }
    Method (STRS, 0) { Return (Concatenate (STR1, " world")) }
    Method (CATI, 0) { Return (Concatenate ("x", 0x1F)) }
    Method (BUFS, 0)
    {
        BUF1 [1] = 0x20
        Return (BUF1)
    }
    Method (PKGI, 0) { Return (DerefOf (PKG1 [1])) }
    Method (SIZE, 0) { Return (SizeOf (PKG1) + SizeOf (STR1) + SizeOf (BUF1)) }
    Method (BFLD, 0)
    {
        Local0 = Buffer (8) { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 }
        CreateDWordField (Local0, 1, DW0)
        CreateBitField (Local0, 0, BT0)
        CreateField (Local0, 4, 8, FL0)
        DW0 = 0xAABBCCDD
        Return (Local0)
    }
    Method (BFRD, 0)
    {
        Name (BB, Buffer (4) { 0x34, 0x12, 0xF0, 0x0F })
        CreateWordField (BB, 0, W0)
        CreateField (BB, 20, 8, F8)
        Return (W0 * 0x100 + F8)
    }
    Method (TOHX, 0) { Return (ToHexString (Buffer () { 0x1F, 0x02 })) }
    Method (TODS, 0) { Return (ToDecimalString (123)) }
    Method (TOIN, 0) { Return (ToInteger ("0x1F") + ToInteger ("12")) }
    Method (TOBF, 0) { Return (ToBuffer ("ab")) }
    Method (TOST, 0) { Return (ToString (Buffer () { 0x41, 0x42, 0, 0x43 }, Ones)) }
    Method (MATC, 0) { Return (Match (Package () { 1, 5, 9 }, MGT, 4, MTR, 0, 0)) }
    Method (MATN, 0) { Return (Match (Package () { 1, 5, 9 }, MEQ, 7, MTR, 0, 0)) }
    Method (MID1, 0) { Return (Mid ("abcdef", 2, 3)) }
    Method (REFS, 0)
    {
        Local0 = RefOf (INT1)
        Return (DerefOf (Local0))
    }
    Method (ARGW, 1) { Arg0 = 0x55 }
    Method (REFW, 0)
    {
        ARGW (RefOf (INT2))
        Return (INT2)
    }
    Method (CREF, 0)
    {
        If (CondRefOf (\NOPE)) { Return (1) }
        If (CondRefOf (INT1, Local0)) { Return (DerefOf (Local0)) }
        Return (2)
    }
    Method (OSI1, 0) { Return (\_OSI ("Windows 2015")) }
    Method (OSI2, 0) { Return (\_OSI ("Linux")) }
    Method (SHFT, 0) { Return ((1 << 4) | (0x100 >> 2)) }
    Method (BITS, 0) { Return (FindSetLeftBit (0x10) * 10 + FindSetRightBit (0x30)) }
    Method (BCD1, 0) { Return (ToBCD (1234) + FromBCD (0x56)) }
    Method (RECU, 1)
    {
        If (Arg0 == 0) { Return (0) }
        Return (Arg0 + RECU (Arg0 - 1))
    }
    Method (DEEP, 1) { Return (DEEP (Arg0)) }
    Method (DIVI, 0)
    {
        Divide (17, 5, Local0, Local1)
        Return (Local0 * 10 + Local1)
    }
    Method (CPYO, 0)
    {
        CopyObject ("str", INT3)
        Return (ObjectType (INT3))
    }
    Method (STOR, 0)
    {
        Name (II, 0)
        II = "1F"
        Return (II)
    }
    Method (LCMP, 0) { Return ((("abc" == "abc") && ("abc" < "abd")) && (Buffer () { 1, 2 } == Buffer () { 1, 2 })) }
    Method (LNE1, 0) { Return ((1 != 2) && (2 >= 2) && (1 <= 2) && LNot (1 > 2)) }
    Method (CRES, 0)
    {
        Local0 = ConcatenateResTemplate (ResourceTemplate () { IO (Decode16, 0x60, 0x60, 1, 1) },
                                         ResourceTemplate () { IRQNoFlags () { 1 } })
        Return (Local0)
    }
    Method (PKGW, 0)
    {
        Local0 = Package (3) { }
        Local0 [2] = 7
        Return (DerefOf (Local0 [2]))
    }
    Method (VPKG, 1)
    {
        Local0 = Package (Arg0) { }
        Return (SizeOf (Local0))
    }
    Method (TEMP, 0)
    {
        Name (TMP1, 9)
        TMP1++
        Return (TMP1)
    }
    Method (SYNC, 0)
    {
        Acquire (MTX1, 0xFFFF)
        Release (MTX1)
        Signal (EVT1)
        Reset (EVT1)
        Local0 = Wait (EVT1, 10)
        Notify (DEV1, 0x80)
        Sleep (10)
        Stall (5)
        Return (Local0)
    }
    Method (TIME, 0) { Return (Timer) }
    Method (FATL, 0)
    {
        Fatal (1, 2, 3)
        Return (1)
    }
    Method (UNDF, 0)
    {
        Local0 = "NOPE"
        Return (DerefOf (Local0))
    }
    Method (DRFS, 0)
    {
        Local0 = "INT1"
        Return (DerefOf (Local0))
    }
    Method (ALIA, 0) { Return (ALI1) }
    Method (INCR, 0)
    {
        INT2 = 9
        INT2--
        INT2 += 2
        Return (INT2)
    }
    Method (DBUG, 0) { Debug = "debug text" }
    Method (NAN1, 0) { Return (NAnd (0xF0, 0x3C) & 0xFF) }
    Method (NOR1, 0) { Return (NOr (0xF0, 0x0C) & 0xFF) }
    Method (XOR1, 0) { Return (0xF0 ^ 0x3C) }
    Method (NOT1, 0) { Return (~0x0F & 0xFF) }
    Method (MOD0, 1) { Return (5 % Arg0) }

    Device (DEV1)
    {
        Name (_HID, EisaId ("PNP0A03"))
        Name (_UID, 1)
        Name (_STA, 0x0F)
        Method (_INI) { \INIC++ }
        Device (CHLD)
        {
            Name (_HID, "ACPI0003")
            Method (_INI) { \INIC++ }
        }
    }
    Device (DEV2)
    {
        Name (_HID, "TEST0001")
        Name (_CID, Package () { EisaId ("PNP0C02"), "TEST0002" })
        Method (_STA) { Return (0) }
        Method (_INI) { \INIC += 100 }
        Device (CHL2)
        {
            Name (_HID, "TEST0003")
            Method (_INI) { \INIC += 1000 }
        }
    }
    Device (DEV3)
    {
        Name (_HID, "TEST0004")
        Name (_CID, EisaId ("PNP0C02"))
        Name (_STA, 0x08)
        Device (CHL3)
        {
            Name (_ADR, 0)
            Method (_INI) { \INIC += 10 }
        }
    }
    Scope (\_SB)
    {
        Method (_INI) { \INIC += 10000 }
    }

    OperationRegion (MEM0, SystemMemory, 0x1000, 0x100)
    Field (MEM0, DWordAcc, NoLock, Preserve)
    {
        MD0, 32,
        MB0, 8,
            , 4,
        MN0, 4,
        Offset (0x10),
        MQ0, 64,
        Offset (0x18),
        MBG, 96
    }
    Field (MEM0, ByteAcc, NoLock, WriteAsOnes)
    {
        Offset (0x20),
        WB0, 4
    }
    Field (MEM0, AnyAcc, NoLock, WriteAsZeros)
    {
        Offset (0x22),
        WZ0, 4
    }
    OperationRegion (IO0, SystemIO, 0x80, 4)
    Field (IO0, ByteAcc, NoLock, Preserve)
    {
        P80, 8
    }
    OperationRegion (IDX0, SystemIO, 0x70, 2)
    Field (IDX0, ByteAcc, NoLock, Preserve)
    {
        INDX, 8,
        DATA, 8
    }
    IndexField (INDX, DATA, ByteAcc, NoLock, Preserve)
    {
        Offset (0x10),
        CM10, 8,
        CM11, 16
    }
    OperationRegion (BNK0, SystemIO, 0x90, 1)
    Field (BNK0, ByteAcc, NoLock, Preserve)
    {
        BSEL, 8
    }
    BankField (MEM0, BSEL, 2, ByteAcc, NoLock, Preserve)
    {
        Offset (0x30),
        BK2, 8
    }
    Method (RMEM, 0) { Return (MD0 + MB0 * 0x100000000 + MN0 * 0x10000000000) }
    Method (WMEM, 0)
    {
        MD0 = 0xDEADBEEF
        MN0 = 0x0A
        MQ0 = 0x0102030405060708
        WB0 = 5
        WZ0 = 3
        P80 = 0x42
    }
    Method (RBIG, 0) { Return (MBG) }
    Method (RIDX, 0)
    {
        CM11 = 0xBEEF
        Return (CM10)
    }
    Method (RBNK, 0)
    {
        BK2 = 0x77
        Return (BK2)
    }

    Device (PCI0)
    {
        Name (_HID, EisaId ("PNP0A08"))
        Name (_CID, EisaId ("PNP0A03"))
        Name (_BBN, 0)
        Device (BRG1)
        {
            Name (_ADR, 0x001C0000)
            Device (SLT3)
            {
                Name (_ADR, 0x00030001)
                OperationRegion (PCFG, PCI_Config, 0, 0x100)
                Field (PCFG, DWordAcc, NoLock, Preserve)
                {
                    VDID, 32
                }
            }
        }
        Device (SLT2)
        {
            Name (_ADR, 0x00020000)
            OperationRegion (PCFG, PCI_Config, 0x40, 0x10)
            Field (PCFG, ByteAcc, NoLock, Preserve)
            {
                REG0, 8
            }
        }
    }
    Method (OBJT, 0) { Return (ObjectType (STR1) * 100 + ObjectType (PKG1) * 10 + ObjectType (DEV1)) }
    Method (RPCI, 0) { Return (\PCI0.BRG1.SLT3.VDID) }
    Method (RPC2, 0) { Return (\PCI0.SLT2.REG0) }
}