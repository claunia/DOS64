/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Test table for serial port detection: COM1 at its standard place, a port at another address and IRQ given by a
 * method, an absent port, and an 8250 with an extended interrupt and no _UID.
 */
DefinitionBlock ("", "DSDT", 2, "DOS64", "SERIAL", 1)
{
    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Device (ISA)
            {
                Name (_ADR, 0x001F0000)
                Device (COM1)
                {
                    Name (_HID, EisaId ("PNP0501"))
                    Name (_UID, 1)
                    Name (_STA, 0x0F)
                    Name (_CRS, ResourceTemplate ()
                    {
                        IO (Decode16, 0x03F8, 0x03F8, 0x00, 0x08)
                        IRQ (Level, ActiveLow, Shared, ) { 4 }
                    })
                }
                Device (COM3)
                {
                    Name (_HID, EisaId ("PNP0501"))
                    Name (_UID, 3)
                    Method (_STA, 0, NotSerialized) { Return (0x0F) }
                    Method (_CRS, 0, NotSerialized)
                    {
                        Name (BUF0, ResourceTemplate ()
                        {
                            IO (Decode16, 0x03E0, 0x03E0, 0x00, 0x08)
                            IRQNoFlags () { 5 }
                        })
                        Return (BUF0)
                    }
                }
                Device (COM2)
                {
                    Name (_HID, EisaId ("PNP0501"))
                    Name (_UID, 2)
                    Name (_STA, 0)
                    Name (_CRS, ResourceTemplate ()
                    {
                        IO (Decode16, 0x02F8, 0x02F8, 0x00, 0x08)
                        IRQNoFlags () { 3 }
                    })
                }
                Device (UAR8)
                {
                    Name (_HID, EisaId ("PNP0500"))
                    Name (_CRS, ResourceTemplate ()
                    {
                        IO (Decode16, 0x0100, 0x0100, 0x00, 0x02)
                        IO (Decode16, 0x0280, 0x0280, 0x00, 0x08)
                        Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, ,, ) { 11 }
                    })
                }
            }
        }
    }
}