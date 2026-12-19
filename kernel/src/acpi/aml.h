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
 * @file aml.h
 * @brief ACPI Machine Language interpreter: namespace, objects and method evaluation.
 *
 * Written from the ACPI specification (6.5, chapters 5, 6, 19 and 20). The interpreter loads the DSDT and SSDTs into
 * a namespace of nodes, each holding an object, and evaluates control methods by walking their AML directly, without
 * building a parse tree. Everything outside the interpreter itself (memory, I/O ports, PCI configuration space, delays,
 * the clock and logging) goes through the callbacks of an aml_host, so the same code runs in the kernel and in the
 * host tests.
 *
 * An opcode the interpreter does not know, or an operation that fails, ends the method being evaluated with an error;
 * it never stops the caller. While a table loads, such an error abandons the rest of the enclosing Scope or Device
 * and loading goes on after it.
 */

#ifndef DOS64_ACPI_AML_H
#define DOS64_ACPI_AML_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Object types, numbered as ObjectType() returns them.
#define AML_UNINITIALIZED  0
#define AML_INTEGER        1
#define AML_STRING         2
#define AML_BUFFER         3
#define AML_PACKAGE        4
#define AML_FIELD_UNIT     5
#define AML_DEVICE         6
#define AML_EVENT          7
#define AML_METHOD         8
#define AML_MUTEX          9
#define AML_REGION         10
#define AML_POWER_RESOURCE 11
#define AML_PROCESSOR      12
#define AML_THERMAL_ZONE   13
#define AML_BUFFER_FIELD   14
#define AML_DDB_HANDLE     15
#define AML_DEBUG          16
#define AML_REFERENCE      20  ///< RefOf(), Index() and names inside packages; ObjectType() sees what it refers to.

/// Operation region address spaces.
#define AML_SPACE_MEMORY 0
#define AML_SPACE_IO     1
#define AML_SPACE_PCI    2
#define AML_SPACE_EC     3
#define AML_SPACE_SMBUS  4
#define AML_SPACE_CMOS   5

/// The address the host receives for PCI configuration space: segment, bus, device, function and register offset.
#define AML_PCI_ADDRESS(segment, bus, device, function, offset)                                                  \
    ((uint64_t)(segment) << 40 | (uint64_t)(bus) << 32 | (uint64_t)(device) << 24 | (uint64_t)(function) << 16 | \
     (uint64_t)(offset))

/// Status of aml_evaluate().
#define AML_OK        0
#define AML_NOT_FOUND 1  ///< The object does not exist.
#define AML_FAILED    2  ///< The method failed: unsupported opcode, bad operand, I/O error, or too deep.

    typedef struct aml_namespace aml_namespace;
    typedef struct aml_node      aml_node;
    typedef struct aml_object    aml_object;

    /** A built-in method, such as _OSI. */
    typedef bool (*aml_native)(aml_namespace *ns, aml_object **args, uint32_t count, aml_object **result);

    /** What the interpreter needs from the system it runs on. Any callback may be NULL. */
    typedef struct
    {
        void *context;  ///< Passed to every callback but allocate and free.

        void *(*allocate)(size_t size);
        void (*free)(void *pointer);

        /**
         * Reads or writes @p width bits (8, 16, 32 or 64) at @p address in address space @p space. PCI configuration
         * space addresses are made with AML_PCI_ADDRESS. Returns false when the space or the access is not supported.
         */
        bool (*read)(void *context, uint8_t space, uint64_t address, uint8_t width, uint64_t *value);
        bool (*write)(void *context, uint8_t space, uint64_t address, uint8_t width, uint64_t value);

        void (*sleep)(void *context, uint64_t milliseconds);
        void (*stall)(void *context, uint64_t microseconds);
        uint64_t (*timer)(void *context);  ///< A monotonic count of 100 ns units.

        void (*log)(void *context, const char *message);
    } aml_host;

    struct aml_object
    {
        uint32_t refs;
        uint8_t  type;

        union
        {
            uint64_t integer;

            struct
            {
                uint32_t length;  ///< Without the terminating zero, which is always there.
                char    *data;
            } string;

            struct
            {
                uint32_t length;
                uint8_t *data;
            } buffer;

            struct
            {
                uint32_t     count;
                aml_object **items;  ///< An element is NULL when it was never initialized.
            } package;

            struct
            {
                const uint8_t *code;
                uint32_t       length;
                uint8_t        flags;  ///< Bits 0-2 argument count, bit 3 serialized.
                aml_native     native;
            } method;

            struct
            {
                uint8_t  space;
                bool     located;  ///< PCI: the device's address below has been found.
                uint64_t offset;
                uint64_t length;
                uint64_t pci;  ///< AML_PCI_ADDRESS of the device, offset 0.
            } region;

            struct
            {
                aml_node *region;    ///< Plain and bank fields; for index fields, the data field.
                aml_node *selector;  ///< Bank fields: the bank register; index fields: the index register.
                uint64_t  bank;
                uint32_t  bit_offset;
                uint32_t  bit_length;
                uint8_t   flags;  ///< Field flags: bits 0-3 access type, bit 4 lock, bits 5-6 update rule.
                uint8_t   kind;   ///< 0 plain, 1 bank, 2 index.
            } field;

            struct
            {
                aml_object *buffer;
                uint32_t    bit_offset;
                uint32_t    bit_length;
            } buffer_field;

            struct
            {
                aml_node   *node;       ///< A reference to a named object, or NULL.
                aml_object *container;  ///< Index(): the package, buffer or string.
                uint32_t    index;
            } reference;

            struct
            {
                uint8_t  id;
                uint32_t block;
                uint8_t  block_length;
            } processor;
        };
    };

    struct aml_node
    {
        uint32_t    name;  ///< Four characters, the first in the low byte.
        aml_node   *parent;
        aml_node   *children;
        aml_node   *last_child;
        aml_node   *next;
        aml_node   *alias;   ///< Alias(): the node this one stands for.
        aml_object *object;  ///< NULL for scopes such as \_GPE.
    };

    /** Creates an empty namespace with the predefined scopes and objects (\_SB, \_GPE, \_OSI, \_OS, \_REV...). */
    aml_namespace *aml_create(const aml_host *host);

    /** Frees the namespace and every object in it. */
    void aml_destroy(aml_namespace *ns);

    /**
     * Loads a definition block (a DSDT or an SSDT, with its table header). The table's bytes must stay valid while
     * the namespace exists: methods run from them. The DSDT's revision sets the integer width (32 bits below 2).
     * Returns false if the table is not a definition block; errors inside it only skip what they affect.
     */
    bool aml_load_table(aml_namespace *ns, const void *table, size_t length);

    /** The root, \. */
    aml_node *aml_root(aml_namespace *ns);

    /** Looks up @p path (such as "\\_SB.PCI0" or "_STA") from @p scope (NULL for the root), without searching parents.
     */
    aml_node *aml_find(aml_namespace *ns, aml_node *scope, const char *path);

    /** Writes the absolute path of @p node, such as "\\_SB_.PCI0", into @p buffer. */
    void aml_path(const aml_node *node, char *buffer, size_t size);

    /**
     * Evaluates @p path from @p scope: runs a method with @p args, reads a field, or returns a named object.
     * On AML_OK, *result receives an object (NULL if a method returned nothing) the caller releases with aml_unref().
     */
    int aml_evaluate(aml_namespace *ns, aml_node *scope, const char *path, aml_object **args, uint32_t count,
                     aml_object **result);

    /**
     * Makes the method at @p path run @p native instead of its AML, for every later call, also from other methods.
     * Returns false when @p path is not a method.
     */
    bool aml_override_method(aml_namespace *ns, aml_node *scope, const char *path, aml_native native);

    /** Evaluates @p path and converts the result to an integer. */
    int aml_evaluate_integer(aml_namespace *ns, aml_node *scope, const char *path, uint64_t *value);

    /** The device's _STA, or 0x0F (present, enabled, shown and working) when it has none or it fails. */
    uint32_t aml_device_status(aml_namespace *ns, aml_node *device);

    /**
     * Runs \_SB._INI, then walks the devices: those whose _STA says present have their _INI run and their children
     * walked; those that are only functioning have their children walked; the others are skipped with their
     * children. Returns the number of _INI methods that ran.
     */
    uint32_t aml_initialize(aml_namespace *ns);

    /** True when the device's _HID or one of its _CIDs is @p id, such as "PNP0700" or "ACPI0003". */
    bool aml_device_matches(aml_namespace *ns, aml_node *device, const char *id);

    /** The next device after @p after (NULL to start) in namespace order whose _HID or _CID is @p id. */
    aml_node *aml_find_device(aml_namespace *ns, const char *id, aml_node *after);

    /** The object type of a node (AML_DEVICE, AML_METHOD and the others), AML_UNINITIALIZED for plain scopes. */
    uint8_t aml_node_type(aml_node *node);

    /** The node after @p node in a depth-first walk of the namespace, NULL at the end. */
    aml_node *aml_next_node(const aml_node *node);

    /** Writes the identifier @p value of a _HID, _CID or _UID (an integer EISA ID or a string) into @p buffer. */
    bool aml_id_string(const aml_object *value, char *buffer, size_t size);

    /** Converts a compressed EISA ID, such as EisaId("PNP0A03"), into its seven characters and a zero. */
    void aml_eisa_id(uint32_t id, char out[8]);

    /** New objects with one reference, or NULL when memory runs out. */
    aml_object *aml_integer(aml_namespace *ns, uint64_t value);
    aml_object *aml_string(aml_namespace *ns, const char *text);

    /** Adds and drops a reference. */
    aml_object *aml_ref(aml_object *object);
    void        aml_unref(aml_namespace *ns, aml_object *object);

    /** Converts an integer, a buffer of up to 8 bytes or a string of hex digits into an integer. */
    bool aml_to_integer(aml_namespace *ns, const aml_object *object, uint64_t *value);

    /** One resource of a _CRS or _PRS buffer. */
    typedef struct
    {
        uint8_t  type;  ///< AML_RESOURCE_*.
        /**
         * IRQ, extended interrupt and DMA: the bits of the flags byte; for IRQ and interrupts, AML_IRQ_*. Address
         * spaces: the resource type (0 memory, 1 I/O, 2 bus numbers). I/O ports: 1 when 16-bit decoding.
         */
        uint8_t  flags;
        uint8_t  count;  ///< Interrupts and DMA channels in numbers.
        uint32_t numbers[16];
        uint64_t minimum;  ///< I/O, memory and address ranges.
        uint64_t maximum;
        uint64_t alignment;
        uint64_t length;
        uint64_t translation;
    } aml_resource;

#define AML_RESOURCE_IRQ       1
#define AML_RESOURCE_DMA       2
#define AML_RESOURCE_IO        3
#define AML_RESOURCE_MEMORY    4  ///< Memory24, Memory32 and Memory32Fixed.
#define AML_RESOURCE_ADDRESS   5  ///< Word, DWord, QWord and Extended address spaces.
#define AML_RESOURCE_INTERRUPT 6  ///< Extended interrupts.

#define AML_IRQ_EDGE       0x01
#define AML_IRQ_ACTIVE_LOW 0x02
#define AML_IRQ_SHARED     0x04

    /** Receives each resource; returning false stops the decoding. */
    typedef bool (*aml_resource_callback)(void *context, const aml_resource *resource);

    /**
     * Decodes a resource template, such as the buffer a _CRS returns, up to its end tag. Descriptors it does not
     * know are skipped. Returns false when the template is malformed.
     */
    bool aml_decode_resources(const uint8_t *data, size_t length, aml_resource_callback callback, void *context);

    /** A floppy drive, as the controller's _FDE and the drive's _FDI describe it. */
    typedef struct
    {
        bool     present;       ///< _FDE says the drive exists, or it has an _FDI.
        bool     has_geometry;  ///< An _FDI gave the fields below.
        uint8_t  type;          ///< _FDI device type: 1 360 KiB, 2 1.2 MiB, 3 720 KiB, 4 1.44 MiB, 5 2.88 MiB.
        uint16_t max_cylinder;
        uint8_t  max_sector;
        uint8_t  max_head;
        uint8_t  parameters[11];  ///< The BIOS diskette parameter table: specify bytes, motor wait, sector size...
    } aml_floppy_drive;

    /** A floppy disk controller, a PNP0700 device. */
    typedef struct
    {
        aml_node        *node;
        uint16_t         ports[4];  ///< The I/O ranges of its _CRS.
        uint16_t         port_lengths[4];
        uint8_t          port_count;
        uint16_t         base;     ///< The controller's base port, 3F0h for the first controller.
        uint8_t          irq;      ///< 0xFF when the _CRS has no interrupt.
        uint8_t          dma;      ///< 0xFF when the _CRS has no DMA channel.
        bool             has_fde;  ///< _FDE was there: present below comes from it.
        bool             tape;     ///< _FDE says a tape drive is attached.
        aml_floppy_drive drives[4];
    } aml_floppy;

    /**
     * Describes the @p index th present floppy disk controller (PNP0700) in the namespace: its _CRS, its _FDE and the
     * _FDI of each drive (on the drive devices below it, or on the controller). Returns false when there is none.
     */
    bool aml_floppy_find(aml_namespace *ns, uint32_t index, aml_floppy *out);

#define AML_BATTERY_UNKNOWN 0xFFFFFFFF  ///< A battery value its firmware does not know.

    /** A battery, a PNP0C0A device: what its _BIX or _BIF and its _BST say. */
    typedef struct
    {
        aml_node *node;
        bool      present;    ///< _STA says a battery is in the bay.
        bool      milliamps;  ///< Capacities in mAh and rates in mA; otherwise mWh and mW.
        bool      rechargeable;
        uint32_t  design_capacity, full_capacity;  ///< AML_BATTERY_UNKNOWN when not known.
        uint32_t  design_voltage;                  ///< mV.
        uint32_t  warning, low;                    ///< The capacities at which the firmware warns.
        uint32_t  cycles;                          ///< Charge cycles, from _BIX; AML_BATTERY_UNKNOWN without.
        char      model[32], serial[32], type[32], oem[32];
        uint32_t  state;      ///< _BST: AML_BATTERY_DISCHARGING and the others.
        uint32_t  rate;       ///< Of charge or discharge.
        uint32_t  remaining;  ///< Capacity left.
        uint32_t  voltage;    ///< mV now.
    } aml_battery;

#define AML_BATTERY_DISCHARGING 0x01
#define AML_BATTERY_CHARGING    0x02
#define AML_BATTERY_CRITICAL    0x04

    /** Describes the @p index th battery bay (PNP0C0A) in the namespace. Returns false when there is none. */
    bool aml_battery_find(aml_namespace *ns, uint32_t index, aml_battery *out);

    /** Whether the computer runs on mains power, from the first AC adapter's _PSR: 1 yes, 0 no, -1 no adapter. */
    int aml_ac_online(aml_namespace *ns);

    /** A serial port, a PNP0501 (16550) or PNP0500 (8250 or 16450) device. */
    typedef struct
    {
        aml_node *node;
        uint64_t  uid;        ///< Its _UID, which is COM1 to COM4's number as a rule; 0 without one.
        uint16_t  base;       ///< The first I/O range of eight ports or more in its _CRS; 0 when there is none.
        uint8_t   irq;        ///< 0xFF when the _CRS has no interrupt.
        uint8_t   irq_flags;  ///< AML_IRQ_*.
    } aml_serial;

    /** Describes the @p index th present serial port in the namespace from its _CRS. Returns false when there is none.
     */
    bool aml_serial_find(aml_namespace *ns, uint32_t index, aml_serial *out);

#ifdef __cplusplus
}
#endif

#endif