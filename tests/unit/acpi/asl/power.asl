/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Test table for batteries and AC adapters: an AC adapter off line, a battery with _BIX that discharges, one with
 * _BIF alone that charges, and an empty bay.
 */
DefinitionBlock ("", "DSDT", 2, "DOS64", "POWER", 1)
{
    Scope (\_SB)
    {
        Device (AC)
        {
            Name (_HID, "ACPI0003")
            Method (_PSR, 0, NotSerialized) { Return (0) }
        }

        Device (BAT0)
        {
            Name (_HID, EisaId ("PNP0C0A"))
            Name (_UID, 0)
            Method (_STA, 0, NotSerialized) { Return (0x1F) }
            Method (_BIX, 0, NotSerialized)
            {
                Return (Package ()
                {
                    1, 0, 50000, 45000, 1, 11400, 4500, 1500, 312, 95000, 0, 0, 0, 0, 100, 100,
                    "DELL 5XJ28", "1234", "LION", "SMP", 0
                })
            }
            Method (_BST, 0, NotSerialized) { Return (Package () { 1, 9000, 30000, 11800 }) }
        }

        Device (BAT1)
        {
            Name (_HID, EisaId ("PNP0C0A"))
            Name (_UID, 1)
            Method (_STA, 0, NotSerialized) { Return (0x1F) }
            Method (_BIF, 0, NotSerialized)
            {
                Return (Package () { 1, 4000, 3800, 1, 7400, 400, 100, 10, 10, "Second", "77", "NiMH", "ACME" })
            }
            Method (_BST, 0, NotSerialized) { Return (Package () { 2, 500, 1900, 7600 }) }
        }

        Device (BAT2)
        {
            Name (_HID, EisaId ("PNP0C0A"))
            Name (_UID, 2)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }
    }
}