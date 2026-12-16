/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Test table for floppy controller detection: two controllers, the first with _FDE and a drive device with _FDI
 * for each of its two drives, the second absent.
 */
DefinitionBlock ("", "DSDT", 2, "DOS64", "FLOPPY", 1)
{
    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Device (ISA)
            {
                Name (_ADR, 0x001F0000)
                Device (FDC0)
                {
                    Name (_HID, EisaId ("PNP0700"))
                    Method (_STA, 0, NotSerialized) { Return (0x0F) }
                    Method (_CRS, 0, NotSerialized)
                    {
                        Name (BUF0, ResourceTemplate ()
                        {
                            IO (Decode16, 0x03F2, 0x03F2, 0x00, 0x04)
                            IO (Decode16, 0x03F7, 0x03F7, 0x00, 0x01)
                            IRQNoFlags () { 6 }
                            DMA (Compatibility, NotBusMaster, Transfer8, ) { 2 }
                        })
                        Return (BUF0)
                    }
                    Device (FLPA)
                    {
                        Name (_ADR, 0)
                        Name (_FDI, Package ()
                        {
                            0, 4, 79, 18, 1, 0xAF, 0x02, 0x25, 0x02, 0x12, 0x1B, 0xFF, 0x6C, 0xF6, 0x0F, 0x08
                        })
                    }
                    Device (FLPB)
                    {
                        Name (_ADR, 1)
                        Method (_FDI, 0, NotSerialized)
                        {
                            Return (Package ()
                            {
                                1, 2, 79, 15, 1, 0xDF, 0x02, 0x25, 0x02, 0x0F, 0x1B, 0xFF, 0x54, 0xF6, 0x0F, 0x08
                            })
                        }
                    }
                    Name (_FDE, Buffer () { 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0 })
                }
                Device (FDC1)
                {
                    Name (_HID, EisaId ("PNP0700"))
                    Name (_UID, 1)
                    Name (_STA, 0)
                }
            }
        }
    }
}