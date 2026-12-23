// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file driver.h
 * @brief The interface between DOS64 and its loadable drivers: what the kernel exports, and what a driver provides.
 *
 * A driver is a PE32+ image (.SYS) that DEVICE= in CONFIG.SYS, or DEVLOAD, loads into the kernel. It starts at
 * DriverEntry, runs in ring 0 and imports these functions from DOS64.SYS through the SDK's dos64krnl.lib. Drivers must
 * not use the vector registers (compile with -mgeneral-regs-only), as the kernel keeps programs' in them, but between
 * dos64k_fpu_begin() and dos64k_fpu_end(), and must not call the C library's functions that make syscalls. It
 * includes <dos64/syscalls.h>, for the DOS64_E_* codes its functions return and the constants they take.
 */

#ifndef DOS64_DRIVER_H
#define DOS64_DRIVER_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/hwids.h>
#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef DOS64_KERNEL_BUILD
#define DOS64_KERNEL_API __declspec(dllexport)
#else
#define DOS64_KERNEL_API __declspec(dllimport)
#endif

/// The driver ABI version, which grows when this interface does.
/// 3: PCI, DMA, interrupts, deferred work and network interfaces (D128). 4: promiscuous network cards (D132).
/// 5: reading files, such as a card's firmware, ISA interrupts, and lines on the console (D134, D135).
/// 6: USB devices (D138).
/// 10: audio devices (D163). 11: local time in the zone, and back (D257). 12: network printers (D266).
/// 13: a block device the kernel refuses leaves nothing behind, and a removable one may take A: or B:.
/// 14: dos64k_vformat(), which formats from a va_list.
/// 15: Wi-Fi devices, which the kernel's 802.11 layer drives (D289, D290, D291); grown, through its size, for 802.11n
/// (D297).
/// 16: USB isochronous streams, and a USB device's speed (D347); grown, with new functions only, by Bluetooth's
/// clients and a device's own volume changes (D378), by Bluetooth controllers' vendor setups (D377), by the vector
/// registers' sections, LE Audio's isochronous channels and ATT for Bluetooth's clients (D386), and by RFCOMM, DOS64's
/// SDP records and SCO links (D383).
#define DOS64_DRIVER_ABI 16

    /** What DriverEntry is told. */
    typedef struct
    {
        uint32_t    size;       ///< Of this structure, which may grow.
        uint32_t    abi;        ///< DOS64_DRIVER_ABI of the kernel.
        const char *path;       ///< The driver's file.
        const char *arguments;  ///< What followed the path on the DEVICE= line, or "".
    } dos64_driver_info;

    /** A character device a driver adds. The kernel keeps the pointer: it must stay valid. */
    typedef struct
    {
        const char *name;     ///< Without a colon, at most 8 characters; the kernel keeps it in upper case.
        void       *context;  ///< Given back to each function.

        /** Reads up to @p length bytes: the bytes read, 0 at the end, or a negated DOS64_E_* code. */
        int64_t (*read)(void *context, void *buffer, size_t length);

        /** Writes bytes: the bytes written, or a negated DOS64_E_* code. */
        int64_t (*write)(void *context, const void *buffer, size_t length);

        /** Whether a read would return at once; NULL for always. */
        int (*input_ready)(void *context);
    } dos64_char_device;

    /** A block device a driver adds, which gets a drive letter. The kernel keeps the pointer. */
    typedef struct
    {
        const char *name;  ///< For messages and the drive list, such as "ram1": at most 15 characters, unique.
        void       *context;
        uint32_t    sector_size;
        uint64_t    sectors;
        uint8_t     removable;
        uint8_t     read_only;

        /**
         * Reads sectors: 0, or a negated DOS64_E_* code. DOS64_E_NOT_READY, DOS64_E_WRITE_PROTECT, DOS64_E_SEEK (no
         * such sector), DOS64_E_TIMED_OUT and DOS64_E_NOT_SUPPORTED keep their meaning; any other is a device error.
         */
        int (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);

        /** Writes sectors: 0, or a negated DOS64_E_* code, as read. */
        int (*write)(void *context, uint64_t sector, uint32_t count, const void *buffer);
    } dos64_block_device;

    /** Writes to the kernel log, as printf does. */
    DOS64_KERNEL_API void dos64k_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

    /**
     * Writes a line to the kernel log, as printf does, and to the console while drivers load or before the first
     * program starts (ABI 5): what a driver says as it loads, which drivers leave out when their command line has /Q
     * (D135). Said later, as of a device plugged in, it goes only to the log, as the screen is a program's (D362).
     */
    DOS64_KERNEL_API void dos64k_print(const char *format, ...) __attribute__((format(printf, 1, 2)));

    /** Formats text into @p buffer, as snprintf does: the length the whole text needs (ABI 5). */
    DOS64_KERNEL_API int dos64k_format(char *buffer, size_t size, const char *format, ...)
        __attribute__((format(printf, 3, 4)));

    /** Formats text into @p buffer as dos64k_format() does, from a va_list, as vsnprintf does (ABI 14). */
    DOS64_KERNEL_API int dos64k_vformat(char *buffer, size_t size, const char *format, va_list arguments)
        __attribute__((format(printf, 3, 0)));

    /** Zeroed kernel memory, or NULL. */
    DOS64_KERNEL_API void *dos64k_alloc(size_t bytes);
    DOS64_KERNEL_API void  dos64k_free(void *block);

    /** Milliseconds since start-up, and a wait. */
    DOS64_KERNEL_API uint64_t dos64k_ticks(void);
    DOS64_KERNEL_API void     dos64k_sleep(uint64_t milliseconds);

    /** Maps device memory, such as a PCI BAR, uncached; NULL when it cannot, and for 0 bytes. */
    DOS64_KERNEL_API void *dos64k_map_device(uint64_t physical, uint64_t bytes);

    /**
     * Reads a whole file of at most @p max bytes into memory dos64k_free() releases, its size in @p size (ABI 5). A
     * relative path is from \\DOS64 on the boot drive, where a card's firmware goes. NULL when it cannot, with a
     * negated DOS64_E_* code in @p error.
     */
    DOS64_KERNEL_API void *dos64k_read_file(const char *path, size_t max, size_t *size, int *error);

    /**
     * Adds a character device, found before the built-in one of its name, whose name is kept in upper case: 0, or a
     * negated DOS64_E_* code, DOS64_E_FILE_EXISTS when another driver's device has the name, in any case.
     */
    DOS64_KERNEL_API int dos64k_add_char_device(const dos64_char_device *device);

    /**
     * Adds a block device with the next free drive letter: A: or B: when one is free for a removable device, else from
     * C: to LASTDRIVE's. Returns the drive, 0 for A:, or a negated DOS64_E_* code: DOS64_E_INVALID_PARAMETER for a
     * name of more than 15 characters, DOS64_E_FILE_EXISTS when another disk has the name, DOS64_E_INVALID_DRIVE when
     * no letter is free. On an error nothing of the device is kept, and the driver may free it.
     */
    DOS64_KERNEL_API int dos64k_add_block_device(const dos64_block_device *device);

    /**
     * A filter of the console's output, as ANSI.SYS installs (D126): it gets each byte a program writes to CON, cooked
     * or raw, puts in @p shown the bytes the console shows for it, none to three, and returns how many. What else it
     * does to the screen it does with the dos64k_screen_* functions. Without one, the console drops ANSI escape
     * sequences.
     */
    typedef size_t (*dos64_console_filter)(uint8_t byte, uint8_t shown[3]);

    /** Installs @p filter, or with NULL takes the filter away. */
    DOS64_KERNEL_API void dos64k_set_console_filter(dos64_console_filter filter);

    /** The text screen's size in characters. */
    DOS64_KERNEL_API void dos64k_screen_size(uint32_t *columns, uint32_t *rows);

    /** Where the cursor is, and moves it, clipped to the screen. */
    DOS64_KERNEL_API void dos64k_screen_cursor(uint32_t *column, uint32_t *row);
    DOS64_KERNEL_API void dos64k_screen_set_cursor(uint32_t column, uint32_t row);

    /** The attribute the console writes text with, and sets it. */
    DOS64_KERNEL_API uint8_t dos64k_screen_attribute(void);
    DOS64_KERNEL_API void    dos64k_screen_set_attribute(uint8_t attribute);

    /**
     * Scrolls the window from (left, top) to (right, bottom), inclusive, by @p lines, up when positive; 0 blanks it.
     * Blank lines get @p attribute. Like INT 10h AH=06h.
     */
    DOS64_KERNEL_API void dos64k_screen_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines,
                                               uint8_t attribute);

    /** Puts a key, its scan code in the high byte and its character in the low, after those typed; false when full. */
    DOS64_KERNEL_API bool dos64k_keyboard_stuff(uint16_t word);

    /// Hardware: PCI devices, DMA memory, interrupts and deferred work (ABI 3, D128).

    /** A PCI function, as dos64k_pci_get() describes it; the kernel's index names it in the other calls. */
    typedef struct
    {
        uint16_t segment;
        uint8_t  bus;
        uint8_t  device;
        uint8_t  function;
        uint8_t  class_code;
        uint8_t  subclass;
        uint8_t  prog_if;
        uint16_t vendor_id;
        uint16_t device_id;
        uint16_t subsystem_vendor_id;
        uint16_t subsystem_id;
        uint8_t  revision;
        uint8_t  claimed;  ///< A driver has it already.
    } dos64_pci_info;

    /** Called with the context it was given; from an interrupt, or from deferred work. */
    typedef void (*dos64_callback)(void *context);

    /** Describes PCI function @p index, from 0: 0, or -DOS64_E_NO_MORE_FILES past the last. */
    DOS64_KERNEL_API int dos64k_pci_get(uint32_t index, dos64_pci_info *info);

    /**
     * Takes PCI function @p index for the calling driver: false when a driver has it already, or when the kernel's own
     * drivers use it, as AHCI and NVMe controllers, USB controllers and PCI serial ports.
     */
    DOS64_KERNEL_API bool dos64k_pci_claim(uint32_t index);

    /** Reads or writes @p bytes (1, 2 or 4) of configuration space at @p offset. */
    DOS64_KERNEL_API uint32_t dos64k_pci_read(uint32_t index, uint16_t offset, unsigned bytes);
    DOS64_KERNEL_API void     dos64k_pci_write(uint32_t index, uint16_t offset, unsigned bytes, uint32_t value);

    /**
     * Base address register @p bar (0-5): where, how big, as found when the bus was scanned, and whether it is I/O
     * ports; false when it is unused, or the upper half of a 64-bit BAR.
     */
    DOS64_KERNEL_API bool dos64k_pci_bar(uint32_t index, uint32_t bar, uint64_t *address, uint64_t *size, bool *io);

    /** Turns on the function's memory and I/O decoding and its bus mastering. */
    DOS64_KERNEL_API void dos64k_pci_enable(uint32_t index);

    /**
     * Calls @p handler on the function's interrupts, through MSI-X or MSI, else its INTx line where ACPI's _PRT routes
     * it (ABI 8), which other functions may share, so the handler must check whether its device asks for anything
     * and quiet it before returning, as the line is level triggered. Without any, it is called every millisecond from
     * deferred work. Returns 3 for INTx, 2 for MSI-X, 1 for MSI, 0 for polling, or a negated DOS64_E_* code:
     * DOS64_E_ACCESS_DENIED when the driver has not claimed the function, or the function has a handler already.
     */
    DOS64_KERNEL_API int dos64k_pci_interrupt(uint32_t index, dos64_callback handler, void *context);

    /** Takes the handler away, and turns the function's interrupts off: MSI and MSI-X disabled, INTx masked. */
    DOS64_KERNEL_API void dos64k_pci_interrupt_free(uint32_t index);

    /**
     * Calls @p handler, in the interrupt, on ISA IRQ @p irq (0-15), routed as ACPI's overrides say (ABI 5). 0, or a
     * negated DOS64_E_* code: DOS64_E_ACCESS_DENIED when the IRQ is the kernel's or another driver's.
     */
    DOS64_KERNEL_API int  dos64k_isa_interrupt(uint32_t irq, dos64_callback handler, void *context);
    DOS64_KERNEL_API void dos64k_isa_interrupt_free(uint32_t irq);

    /** A device the ACPI namespace describes, with the resources of its _CRS. */
    typedef struct
    {
        char     path[32];  ///< Its place in the namespace, as "\_SB_.VR05".
        uint8_t  memory_count;
        uint64_t memory[4];  ///< The memory ranges' first addresses.
        uint64_t memory_length[4];
        uint8_t  interrupt_count;
        uint32_t interrupts[4];       ///< Global system interrupts, with the MADT's overrides applied.
        uint8_t  interrupt_flags[4];  ///< DOS64_ACPI_EDGE and DOS64_ACPI_ACTIVE_LOW.
    } dos64_acpi_device;

#define DOS64_ACPI_EDGE       0x01  ///< Edge triggered; else level.
#define DOS64_ACPI_ACTIVE_LOW 0x02

    /**
     * Describes the @p index th present device whose _HID or _CID is @p id, such as "LNRO0005", in namespace order
     * (ABI 7): false when there are no more.
     */
    DOS64_KERNEL_API bool dos64k_acpi_device(const char *id, uint32_t index, dos64_acpi_device *device);

    /**
     * Calls @p handler, in the interrupt, on a vector of the driver's own, for a device it tells the vector itself,
     * such as Xen's event channel upcall (ABI 8): the vector, or a negated DOS64_E_* code.
     */
    DOS64_KERNEL_API int  dos64k_vector_interrupt(dos64_callback handler, void *context);
    DOS64_KERNEL_API void dos64k_vector_interrupt_free(int vector);

    /**
     * Calls @p handler, in the interrupt, on global system interrupt @p gsi, routed through the I/O APIC as level or
     * edge triggered and active low or high, as a device's _CRS says (ABI 8). 0, or a negated DOS64_E_* code:
     * DOS64_E_ACCESS_DENIED when the GSI is the kernel's or another driver's.
     */
    DOS64_KERNEL_API int  dos64k_gsi_interrupt(uint32_t gsi, bool level, bool active_low, dos64_callback handler,
                                               void *context);
    DOS64_KERNEL_API void dos64k_gsi_interrupt_free(uint32_t gsi);

    /**
     * Zeroed, physically contiguous memory for a device to read and write, from a page boundary and below 4 GiB, with
     * its physical address in @p physical; NULL when there is none.
     */
    DOS64_KERNEL_API void *dos64k_dma_alloc(size_t bytes, uint64_t *physical);
    DOS64_KERNEL_API void  dos64k_dma_free(void *block, size_t bytes);

    /** The physical address of kernel or driver memory, 0 when it is not mapped. */
    DOS64_KERNEL_API uint64_t dos64k_physical(const void *address);

    /**
     * Runs @p function soon, outside interrupts: when the kernel next waits or a system call returns. Safe from an
     * interrupt handler. False when the queue is full.
     */
    DOS64_KERNEL_API bool dos64k_defer(dos64_callback function, void *context);

    /**
     * Runs @p function every @p milliseconds, from deferred work: a timer number, or a negated DOS64_E_* code,
     * DOS64_E_NOT_READY when the kernel's tick cannot be started. It and dos64k_timer_remove() may be called from an
     * interrupt handler.
     */
    DOS64_KERNEL_API int  dos64k_timer_add(uint32_t milliseconds, dos64_callback function, void *context);
    DOS64_KERNEL_API void dos64k_timer_remove(int timer);

    /// Network interfaces (ABI 3, D128).

    /**
     * An Ethernet card a driver adds. The kernel keeps the pointer, gives it a name such as "eth0", and may set its
     * address and MTU from NET.CFG before it opens it.
     */
    typedef struct dos64_net_device
    {
        const char *driver;  ///< Its NET.CFG name, upper case: "VIRTIO", "E1000".
        void       *context;
        uint8_t     mac[6];
        uint16_t    mtu;  ///< Without the Ethernet header: 1500.

        /** Starts the card with mac and mtu: 0, or a negated DOS64_E_* code. */
        int (*open)(void *context);

        /** Stops it. */
        void (*stop)(void *context);

        /**
         * Sends one frame, from the destination address to the end of the payload, without the checksum: 0, or
         * -DOS64_E_NOT_READY while the card has no room, to be tried again after dos64k_net_transmit_ready().
         */
        int (*transmit)(void *context, const void *frame, size_t length);

        /**
         * Receives every frame, whatever its destination, or only those for mac, broadcasts and multicasts, as when
         * opened; NULL when the card always receives everything (ABI 4).
         */
        void (*set_promiscuous)(void *context, bool on);

        // The kernel's.
        char    name[8];
        int32_t index;
    } dos64_net_device;

    /** Adds a card, and opens it: its index, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_net_register(dos64_net_device *device);

    /** Closes a card and takes it away. */
    DOS64_KERNEL_API void dos64k_net_unregister(dos64_net_device *device);

    /** Hands the kernel a frame the card received, which it copies; not from an interrupt handler. */
    DOS64_KERNEL_API void dos64k_net_receive(dos64_net_device *device, const void *frame, size_t length);

    /** Tells whether the card's link is up. */
    DOS64_KERNEL_API void dos64k_net_carrier(dos64_net_device *device, bool up);

    /** Tells that the card has room to send again, after transmit gave -DOS64_E_NOT_READY. */
    DOS64_KERNEL_API void dos64k_net_transmit_ready(dos64_net_device *device);

    /// Wi-Fi devices (ABI 15, D289, D290, D291): the kernel's 802.11 layer scans and joins networks for every Wi-Fi
    /// driver; the driver gives it the device's channels, and sends and receives 802.11 frames for it.

    /**
     * A channel a Wi-Fi device can use. Its band is its frequency's, as numbers repeat from band to band: 2.4 GHz below
     * DOS64_WIFI_MHZ_5GHZ, 5 GHz below DOS64_WIFI_MHZ_6GHZ, and 6 GHz from it, where channel n is at 5950 + 5n MHz and
     * channel 2 at 5935 MHz.
     */
    typedef struct
    {
        uint16_t mhz;     ///< Its centre frequency: 2412 for channel 1, 5955 for 6 GHz's channel 1.
        uint8_t  number;  ///< Its number in its band: 1 to 14 at 2.4 GHz, 1 to 233 at 6 GHz.
        uint8_t  flags;   ///< DOS64_WIFI_CHANNEL_*.
    } dos64_wifi_channel;

#define DOS64_WIFI_MHZ_5GHZ          4900  ///< The lowest frequency of the 5 GHz band's channels.
#define DOS64_WIFI_MHZ_6GHZ          5925  ///< The lowest of the 6 GHz band's.
#define DOS64_WIFI_CHANNEL_PASSIVE   0x01  ///< Nothing is sent on it until a beacon is heard there.
#define DOS64_WIFI_CHANNEL_NO_40MHZ  0x02  ///< No 40 MHz channel that holds it may be used: 20 MHz alone,
#define DOS64_WIFI_CHANNEL_NO_80MHZ  0x04  ///< no 80 MHz channel,
#define DOS64_WIFI_CHANNEL_NO_160MHZ 0x08  ///< no 160 MHz channel.

#define DOS64_WIFI_FILTER_ALL 0  ///< The receive filter for scanning: every frame, of any network.

    /**
     * The receive filter of a network joined: the frames of the access point @p bssid, its beacons, the management and
     * data frames for the device or for a group. Frames of other networks may come too: the layer drops them. The
     * device's queues for data frames send.
     */
#define DOS64_WIFI_FILTER_BSSID 1

#define DOS64_WIFI_CIPHER_CCMP 4  ///< CCMP with AES-128, 00-0F-AC:4, a 16-byte key.

    /** A key the layer agreed with an access point, for a device that encrypts and decrypts itself. */
    typedef struct
    {
        uint8_t cipher;   ///< DOS64_WIFI_CIPHER_*.
        uint8_t index;    ///< Its key ID, 0 to 3: 0 for the pairwise key.
        uint8_t group;    ///< 1 for a group key, which decrypts frames to a group; 0 for the pairwise key.
        uint8_t length;   ///< Of key: 16.
        uint8_t peer[6];  ///< The access point's address; all 0xFF for a group key.
        uint8_t reserved[2];
        uint8_t key[32];
    } dos64_wifi_key;

    /**
     * 802.11n's HT capabilities (IEEE 802.11-2020 9.4.2.55), as the HT Capabilities element carries them: a device's,
     * which the layer advertises, or an access point's.
     */
    typedef struct
    {
        uint16_t capabilities;  ///< HT Capability Information: DOS64_WIFI_HT_*.
        uint8_t  ampdu;         ///< A-MPDU Parameters: the longest A-MPDU taken, 2^(13 + bits 0-1) - 1 bytes, and the
                                ///< least spacing of its MPDUs, in bits 2-4.
        uint8_t  reserved;
        uint8_t  mcs[16];  ///< The Supported MCS Set: bit n of the first 10 bytes for MCS n received, then the highest
                           ///< rate received in Mbit/s (10 bits), and byte 12's TX MCS Set Defined, 0x01.
    } dos64_wifi_ht;

#define DOS64_WIFI_HT_LDPC        0x0001  ///< It receives LDPC-coded frames.
#define DOS64_WIFI_HT_40MHZ       0x0002  ///< It takes 40 MHz channels.
#define DOS64_WIFI_HT_SMPS_OFF    0x000C  ///< SM Power Save disabled: every chain listens.
#define DOS64_WIFI_HT_SHORT_GI_20 0x0020  ///< It receives the short guard interval at 20 MHz,
#define DOS64_WIFI_HT_SHORT_GI_40 0x0040  ///< and at 40 MHz.
#define DOS64_WIFI_HT_TX_STBC     0x0080  ///< It sends STBC.
#define DOS64_WIFI_HT_RX_STBC_1   0x0100  ///< It receives STBC of one stream.

    /**
     * 802.11ax's HE capabilities (IEEE 802.11ax-2021 9.4.2.248), as the HE Capabilities element carries them, and its
     * HE 6 GHz Band Capabilities (9.4.2.263): a device's, which the layer advertises, or an access point's. No PPE
     * thresholds: a device that needs packet extension says so with the PHY capabilities' nominal packet padding.
     */
    typedef struct
    {
        uint8_t  mac[6];   ///< HE MAC Capabilities Information.
        uint8_t  phy[11];  ///< HE PHY Capabilities Information: DOS64_WIFI_HE_PHY0_* in its first byte.
        uint8_t  reserved;
        uint16_t mcs[6];     ///< Supported HE-MCS And NSS Set: the RX and TX maps up to 80 MHz, at 160 MHz and at 80+80
                             ///< MHz, two bits for each number of streams, from one: DOS64_WIFI_HE_MCS_*.
        uint16_t band_6ghz;  ///< HE 6 GHz Band Capabilities Information: 0 for a device without 6 GHz.
        uint8_t  reserved2[2];
    } dos64_wifi_he;

#define DOS64_WIFI_HE_PHY0_40MHZ_24GHZ 0x02  ///< Channel Width Set: 40 MHz at 2.4 GHz,
#define DOS64_WIFI_HE_PHY0_80MHZ       0x04  ///< 40 and 80 MHz at 5 and 6 GHz,
#define DOS64_WIFI_HE_PHY0_160MHZ      0x08  ///< and 160 MHz at 5 and 6 GHz.
#define DOS64_WIFI_HE_MCS_0_7          0     ///< A number of streams' HE-MCS map: MCS 0 to 7,
#define DOS64_WIFI_HE_MCS_0_9          1     ///< 0 to 9,
#define DOS64_WIFI_HE_MCS_0_11         2     ///< 0 to 11,
#define DOS64_WIFI_HE_MCS_NONE         3     ///< or none.

#define DOS64_WIFI_AC_BE 0  ///< WMM's access categories, by their ACI: best effort,
#define DOS64_WIFI_AC_BK 1  ///< background,
#define DOS64_WIFI_AC_VI 2  ///< video,
#define DOS64_WIFI_AC_VO 3  ///< and voice.

    /** An access category's EDCA parameters, as WMM's Parameter element gives them. */
    typedef struct
    {
        uint8_t  aifsn;    ///< Slots waited after SIFS.
        uint8_t  ecw_min;  ///< CWmin is 2^ecw_min - 1 slots,
        uint8_t  ecw_max;  ///< CWmax 2^ecw_max - 1.
        uint8_t  acm;      ///< 1 when admission control is mandatory for it.
        uint16_t txop;     ///< The TXOP limit, in units of 32 microseconds; 0 for one frame at a time.
        uint8_t  reserved[2];
    } dos64_wifi_edca;

#define DOS64_WIFI_RATE_SHORT_GI 0x01  ///< A rate of the short guard interval.
#define DOS64_WIFI_RATE_40MHZ    0x02  ///< A rate of a 40 MHz channel.
#define DOS64_WIFI_RATE_80MHZ    0x04  ///< A rate of an 80 MHz channel.
#define DOS64_WIFI_RATE_VHT      0x08  ///< A rate of 802.11ac: mcs is a VHT-MCS, 0 to 9, of nss streams.
#define DOS64_WIFI_RATE_HE       0x10  ///< A rate of 802.11ax: mcs is an HE-MCS, 0 to 11, of nss streams, gi's.
#define DOS64_WIFI_RATE_160MHZ   0x20  ///< A rate of a 160 MHz channel.

#define DOS64_WIFI_HE_GI_0_8 0  ///< An HE rate's guard interval: 0.8 microseconds,
#define DOS64_WIFI_HE_GI_1_6 1  ///< 1.6,
#define DOS64_WIFI_HE_GI_3_2 2  ///< or 3.2.

    /** The rate a device sends data frames to the access point at, as get_rate tells it. */
    typedef struct
    {
        uint32_t kbps;   ///< In kbit/s: 72200 for MCS 7 with the short guard interval, 54000 for 802.11g's fastest.
        uint8_t  mcs;    ///< 802.11n's MCS, 0 to 31, or DOS64_WIFI_NO_MCS for a rate of 802.11a, b or g.
        uint8_t  flags;  ///< DOS64_WIFI_RATE_*.
        uint8_t  nss;    ///< With DOS64_WIFI_RATE_VHT or DOS64_WIFI_RATE_HE, its spatial streams; 0 otherwise.
        uint8_t  gi;     ///< With DOS64_WIFI_RATE_HE, its guard interval, DOS64_WIFI_HE_GI_*; 0 otherwise.
    } dos64_wifi_rate;

    /**
     * 802.11ac's VHT capabilities (IEEE 802.11-2020 9.4.2.157), as the VHT Capabilities element carries them: a
     * device's, which the layer advertises, or an access point's.
     */
    typedef struct
    {
        uint32_t capabilities;  ///< VHT Capabilities Information: DOS64_WIFI_VHT_*.
        uint16_t rx_mcs;        ///< The VHT-MCS received by number of streams, two bits each from one stream: 0 for
                                ///< MCS 0 to 7, 1 for 0 to 8, 2 for 0 to 9, 3 for none.
        uint16_t rx_highest;    ///< The highest rate received, in Mbit/s; 0 for what the MCS give.
        uint16_t tx_mcs;        ///< The VHT-MCS sent, likewise.
        uint16_t tx_highest;
    } dos64_wifi_vht;

#define DOS64_WIFI_VHT_MPDU_MASK   0x00000003u  ///< The longest MPDU: 0 for 3895 bytes, 1 for 7991, 2 for 11454.
#define DOS64_WIFI_VHT_RX_LDPC     0x00000010u  ///< It receives LDPC-coded frames.
#define DOS64_WIFI_VHT_SHORT_GI_80 0x00000020u  ///< It receives the short guard interval at 80 MHz.
#define DOS64_WIFI_VHT_TX_STBC     0x00000080u  ///< It sends STBC.
#define DOS64_WIFI_VHT_RX_STBC_1   0x00000100u  ///< It receives STBC of one stream.
#define DOS64_WIFI_VHT_AMPDU_MASK  0x03800000u  ///< The longest A-MPDU, 2^(13 + n) - 1 bytes, n in these bits.

/// The channels wider than 20 MHz a device tunes itself, as set_peer tells it of the network's: dos64_wifi_wide.
#define DOS64_WIFI_WIDTH_40  0x01  ///< 40 MHz channels, of 802.11n.
#define DOS64_WIFI_WIDTH_80  0x02  ///< 80 MHz channels, of 802.11ac.
#define DOS64_WIFI_WIDTH_160 0x04  ///< 160 MHz channels, of 802.11ax at 6 GHz (D306).

    /** What a device does of channels wider than 20 MHz and of 802.11ac (D304). */
    typedef struct
    {
        uint8_t        widths;  ///< DOS64_WIFI_WIDTH_*; 0 for a device on 20 MHz channels alone.
        uint8_t        reserved[3];
        dos64_wifi_vht vht;  ///< Its VHT capabilities, with HT ones and DOS64_WIFI_WIDTH_80; all 0 without 802.11ac.
    } dos64_wifi_wide;

#define DOS64_WIFI_WIDE_VHT 0x01  ///< dos64_wifi_peer_wide's flags: the station joined with 802.11ac's capabilities.

    /** The channel and 802.11ac of the network joined, as set_peer tells them (D304). */
    typedef struct
    {
        uint8_t flags;   ///< DOS64_WIFI_WIDE_*.
        uint8_t width;   ///< The channel's width the station uses, in MHz: 20, 40, 80, or 160 at 6 GHz.
        uint8_t center;  ///< The number of the channel at its centre, in the band of he.mhz when the kernel gives
                         ///< it: the primary channel's at 20 MHz.
        uint8_t reserved;
        dos64_wifi_vht vht;        ///< With DOS64_WIFI_WIDE_VHT: the access point's VHT capabilities, as it gave them.
        uint8_t vht_operation[5];  ///< And its VHT Operation element's body: the channel's width, the centres of its
                                   ///< two segments, its Basic VHT-MCS and NSS Set.
        uint8_t reserved2[3];
    } dos64_wifi_peer_wide;

    /**
     * The band of the network joined and its 802.11ax, as set_peer tells them (D306): the band is the primary
     * channel's frequency, which tells channel's and wide.center's, as 6 GHz's numbers are 2.4 GHz's too.
     */
    typedef struct
    {
        uint16_t      mhz;         ///< The primary channel's frequency.
        uint16_t      center_mhz;  ///< The frequency of the centre of the channel of wide.width.
        uint8_t       he_operation_length;
        uint8_t       reserved[3];
        dos64_wifi_he he;  ///< With DOS64_WIFI_PEER_HE: the access point's HE capabilities, as it gave them.
        uint8_t       he_operation[16];  ///< And its HE Operation element's body, after the Element ID Extension:
                                         ///< its parameters, BSS color, basic HE-MCS and NSS set and optional fields.
    } dos64_wifi_peer_he;

    /** The access point of the network joined, as set_peer tells it once associated. */
    typedef struct
    {
        uint32_t size;  ///< sizeof(dos64_wifi_peer) as the kernel was built: the structure may grow.
        uint8_t  bssid[6];
        uint16_t aid;           ///< The association ID, without its two top bits.
        uint16_t capabilities;  ///< Its Capability Information: short preamble 0x0020, short slot 0x0400.
        uint16_t interval;      ///< Its beacon interval, in TUs of 1024 microseconds.
        uint8_t  dtim_period;   ///< Beacon intervals between DTIMs; 0 when no beacon told it.
        uint8_t  channel;       ///< The channel's number.
        uint8_t  flags;         ///< DOS64_WIFI_PEER_*.
        uint8_t  rate_count;
        uint8_t  rates[16];  ///< The rates of 802.11a, b and g both have, in 500 kbit/s; 0x80 marks the basic ones.
        dos64_wifi_ht ht;    ///< With DOS64_WIFI_PEER_HT: the access point's HT capabilities, as it gave them.
        uint8_t       ht_operation[22];  ///< And its HT Operation element's body: its primary channel, the HT
                                         ///< Operation Information's 5 bytes, its Basic HT-MCS Set.
        uint8_t       reserved[2];
        dos64_wifi_edca
            edca[4];  ///< The network's EDCA parameters, by DOS64_WIFI_AC_*: WMM's, with DOS64_WIFI_PEER_QOS.

        // Grown for wider channels and 802.11ac (D304): the driver reads it when size takes it in.

        dos64_wifi_peer_wide wide;  ///< The channel the station uses, and the access point's 802.11ac.

        // Grown for 6 GHz and 802.11ax (D306): the driver reads it when size takes it in.

        dos64_wifi_peer_he he;  ///< The band of the channel, and the access point's 802.11ax.

        // Grown for protection (D310): the driver reads it when size takes it in.

        uint8_t erp;  ///< With DOS64_WIFI_PEER_ERP: the network's ERP element's byte, DOS64_WIFI_ERP_*, as it was
                      ///< when the station joined.
        uint8_t reserved3[3];
    } dos64_wifi_peer;

#define DOS64_WIFI_PEER_HT    0x01  ///< The station joined with 802.11n's HT capabilities: the device's MCS apply.
#define DOS64_WIFI_PEER_QOS   0x02  ///< QoS: the data frames sent and received are QoS data, WMM's.
#define DOS64_WIFI_PEER_40MHZ 0x04  ///< The network allows 40 MHz; wide.width tells what the station uses.
#define DOS64_WIFI_PEER_HE    0x08  ///< The station joined with 802.11ax's HE capabilities: he.he applies (D306).
#define DOS64_WIFI_PEER_ERP   0x10  ///< The network has an ERP element, an 802.11g one's: erp holds it (D310).

#define DOS64_WIFI_ERP_NON_ERP        0x01  ///< dos64_wifi_peer's erp: stations of 802.11b are in the network;
#define DOS64_WIFI_ERP_USE_PROTECTION 0x02  ///< OFDM frames are to be protected, by RTS and CTS or CTS-to-self;
#define DOS64_WIFI_ERP_BARKER         0x04  ///< the short preamble is not to be used.

/// What a device does of 802.11n, 802.11ax, QoS and the regulatory rules: dos64_wifi_device's flags.
#define DOS64_WIFI_DEVICE_RATE_CONTROL 0x01  ///< It chooses the rate of the data frames to the access point itself.
#define DOS64_WIFI_DEVICE_QOS          0x02  ///< It sends QoS data frames, with the network's EDCA parameters.
#define DOS64_WIFI_DEVICE_REGULATORY \
    0x04                           ///< It keeps the country's rules itself: its channels are already those
                                   ///< the country allows, passive where it only lets the device listen.
#define DOS64_WIFI_DEVICE_HE 0x08  ///< It does 802.11ax: he has its HE capabilities.
#define DOS64_WIFI_DEVICE_AMPDU_RX \
    0x10  ///< It receives A-MPDUs and acknowledges them with Block Acks itself (D309): the layer accepts
          ///< the access point's Block Ack sessions, and puts their frames back in order: the device hands
          ///< on the access point's Block Ack Requests too, control frames of 20 bytes.
#define DOS64_WIFI_DEVICE_REORDER \
    0x20  ///< With DOS64_WIFI_DEVICE_AMPDU_RX: it hands the frames of a session on in the order of their
          ///< sequence numbers itself, without duplicates: the layer takes them as they come.
#define DOS64_WIFI_DEVICE_AMPDU_TX \
    0x40  ///< It sends A-MPDUs in the sessions block_ack starts (D309): the layer asks the access point for
          ///< one for each TID it sends data frames of.
#define DOS64_WIFI_DEVICE_MGMT_DECRYPT \
    0x80  ///< With a pairwise key set_key installed, it decrypts the protected management frames to the
          ///< station too, and hands them on as its data frames, CCMP header kept and MIC taken off (D342).

#define DOS64_WIFI_BA_RX_START 1  ///< dos64_wifi_block_ack's action: the access point asks to send A-MPDUs,
#define DOS64_WIFI_BA_RX_STOP  2  ///< and its session ended.
#define DOS64_WIFI_BA_TX_START 3  ///< The access point agreed to receive A-MPDUs,
#define DOS64_WIFI_BA_TX_STOP  4  ///< and that session ended.

    /**
     * A Block Ack session of one TID with the access point (IEEE 802.11-2020 10.25), as block_ack tells it (D309):
     * immediate Block Ack, the only policy the layer takes. The access point's capabilities, its A-MPDUs' longest
     * length and the spacing of their frames among them, are set_peer's.
     */
    typedef struct
    {
        uint32_t size;    ///< sizeof(dos64_wifi_block_ack) as the kernel was built: the structure may grow.
        uint8_t  action;  ///< DOS64_WIFI_BA_*.
        uint8_t  tid;     ///< 0 to 7.
        uint8_t  amsdu;   ///< 1 when the session's frames may be A-MSDUs.
        uint8_t  reserved;
        uint16_t buffer;   ///< The frames the receiver's window holds, 1 to 64: an A-MPDU has no more.
        uint16_t start;    ///< The sequence number of the session's first frame.
        uint16_t timeout;  ///< TUs without a frame after which the session ends; 0 for never.
        uint8_t  reserved2[2];
    } dos64_wifi_block_ack;

#define DOS64_WIFI_REPORTED_SHORT_SSID 0x01  ///< dos64_wifi_reported's flags: its short SSID is known.

    /**
     * A 6 GHz access point another access point named in its Reduced Neighbor Report, as the layer gives it to a device
     * that scans itself, to probe for on its channel (D345).
     */
    typedef struct
    {
        uint8_t  bssid[6];
        uint16_t mhz;         ///< Its channel's frequency.
        uint32_t short_ssid;  ///< With DOS64_WIFI_REPORTED_SHORT_SSID: the CRC-32 of its SSID, as the report gave it.
        uint8_t  flags;       ///< DOS64_WIFI_REPORTED_*.
        uint8_t  reserved[3];
    } dos64_wifi_reported;

    /** What a device that scans itself is asked to scan, by scan (D345). */
    typedef struct
    {
        uint32_t                   size;  ///< sizeof(dos64_wifi_scan) as the kernel was built: the structure may grow.
        uint16_t                   channel_count;
        uint8_t                    ssid_length;     ///< The network a join looks for, probed for by name; 0 for any.
        uint8_t                    reported_count;  ///< Of reported.
        const dos64_wifi_channel  *channels;        ///< Those to scan, of the device's: 6 GHz's, or the others.
        const dos64_wifi_reported *reported;        ///< With 6 GHz's channels, the access points reported there.
        uint8_t                    ssid[32];
    } dos64_wifi_scan;

    /** A Wi-Fi device a driver adds. The kernel keeps the pointer, and names it, as "wlan0". */
    typedef struct dos64_wifi_device
    {
        uint32_t                  size;  ///< sizeof(dos64_wifi_device) as the driver was built: the structure may grow.
        const char               *driver;  ///< Its driver's name, upper case: "RTL8XXXU".
        void                     *context;
        uint8_t                   mac[6];
        uint16_t                  channel_count;
        const dos64_wifi_channel *channels;  ///< Those it can use, which the layer scans in this order.
        const uint8_t            *rates;     ///< Its rates of 802.11b and g, in 500 kbit/s; NULL for all twelve. At 5
                                             ///< and 6 GHz the layer names those of OFDM alone, from 6 Mbit/s (D314).
        uint32_t                  rate_count;

        /** Starts the device, as it is added: 0, or a negated DOS64_E_* code. NULL for none. */
        int (*start)(void *context);

        /** Stops it, as it is taken away. NULL for none. */
        void (*stop)(void *context);

        /** Tunes the device to @p channel, one of its channels: 0, or a negated DOS64_E_* code. */
        int (*set_channel)(void *context, const dos64_wifi_channel *channel);

        /** Sets what it receives: DOS64_WIFI_FILTER_*, with a network's @p bssid for those that need one. */
        int (*set_filter)(void *context, unsigned filter, const uint8_t bssid[6]);

        /**
         * Sends an 802.11 frame, from its frame control field to the end of its body, without the FCS, at @p rate in
         * 500 kbit/s, or with 0 at the driver's choice: a basic rate of the band of the channel tuned, 1 Mbit/s at
         * 2.4 GHz and 6 Mbit/s at 5 and 6 GHz, which have no CCK (D314), as for management frames. A data frame to the
         * access point comes with the rate the layer chose among the network's, which a driver with rate adaptation
         * of its own may take as its highest, or with 0 for a device of DOS64_WIFI_DEVICE_RATE_CONTROL. 0, or a negated
         * DOS64_E_* code, DOS64_E_NOT_READY while the device has no room.
         */
        int (*transmit)(void *context, const void *frame, size_t length, unsigned rate);

        /**
         * Installs a key in the device, which from then on encrypts the protected data frames it sends, given with
         * their CCMP header and without their MIC, and decrypts the data frames it receives with that key, handing them
         * on with their Protected bit and CCMP header kept, and their MIC taken off once checked; it drops those whose
         * MIC is wrong, and those of the key it did not decrypt. Management frames stay the layer's to protect and
         * check: the device sends and hands on protected ones as they are, and drops one it decrypted all the same,
         * unless its flags have DOS64_WIFI_DEVICE_MGMT_DECRYPT, for a device that cannot leave them encrypted. 0,
         * or a negated DOS64_E_* code: the layer does that key's CCMP itself. NULL for a device without encryption: the
         * layer does CCMP for every key, and the device sends and receives protected frames as they are, without
         * changing or dropping them.
         */
        int (*set_key)(void *context, const dos64_wifi_key *key);

        /** Takes a key set_key installed out of the device. NULL with set_key. */
        void (*delete_key)(void *context, const dos64_wifi_key *key);

        // The kernel's.
        char    name[8];
        int32_t index;

        // Grown for 802.11n (D297): the kernel reads them when size takes them in, and takes them as 0 otherwise.

        uint32_t      flags;  ///< DOS64_WIFI_DEVICE_*.
        dos64_wifi_ht ht;     ///< Its HT capabilities, with DOS64_WIFI_DEVICE_QOS; all 0 for a device without 802.11n.

        /**
         * Tells the device of the access point once the station is associated, before the handshake's frames, and
         * again with NULL as the connection ends: 0, or a negated DOS64_E_* code, which the layer logs. NULL for none.
         */
        int (*set_peer)(void *context, const dos64_wifi_peer *peer);

        /**
         * Gives the rate the device last sent data to the access point at, as it last learnt it, without waiting: 0, or
         * a negated DOS64_E_* code when it does not know. NULL for none: the rate is the layer's.
         */
        int (*get_rate)(void *context, dos64_wifi_rate *rate);

        // Grown for wider channels and 802.11ac (D304), as for 802.11n: read when size takes it in, 0 otherwise.

        dos64_wifi_wide wide;  ///< The wider channels it tunes, and its VHT capabilities.

        // Grown for the regulatory country (D305), 6 GHz and 802.11ax (D306): read when size takes them in.

        /**
         * Tells the device the country whose rules apply, ISO 3166's two capital letters, "00" for the world's, once it
         * is started and again when CONFIG.SYS's COUNTRY changes. It may give itself new channels, changing channels
         * and channel_count before it returns, which the layer then reads again. 0, or a negated DOS64_E_* code, which
         * the layer logs. NULL for none.
         */
        int (*set_country)(void *context, const char country[2]);

        dos64_wifi_he he;  ///< Its HE capabilities, with DOS64_WIFI_DEVICE_HE.

        // Grown for Block Ack sessions (D309): read when size takes it in.

        /**
         * Tells the device of a Block Ack session, with DOS64_WIFI_DEVICE_AMPDU_RX or DOS64_WIFI_DEVICE_AMPDU_TX: 0,
         * or a negated DOS64_E_* code. DOS64_WIFI_BA_RX_START comes before the layer answers the access point's ADDBA
         * request, and its result is the answer: 0 accepts the session, whose frames the device acknowledges with
         * Block Acks and hands on as they come, or in order with DOS64_WIFI_DEVICE_REORDER; anything else declines
         * it. DOS64_WIFI_BA_TX_START comes once the access point agreed to the layer's ADDBA request: from then on the
         * device may send the QoS data frames of that TID, which the layer numbers, in A-MPDUs of up to buffer frames;
         * when it returns an error the layer ends the session. A start for a TID that has a session replaces it. The
         * stops tell that a session ended, by a DELBA or its timeout; every session ends with the connection, which
         * set_peer tells with NULL, without a stop. NULL for none: the device takes every session of its flags, and
         * needs not be told.
         */
        int (*block_ack)(void *context, const dos64_wifi_block_ack *session);

        // Grown for protection that follows the network (D317): read when size takes it in.

        /**
         * Tells the device that the network's protection changed in a later beacon: the access point as set_peer had
         * it, but with the ERP element (erp, DOS64_WIFI_PEER_ERP) and the HT Operation's (ht_operation) of that
         * beacon, as stations of 802.11b, or without HT, come and go. Nothing else changes: the rates, the keys and
         * the Block Ack sessions stay. 0, or a negated DOS64_E_* code, which the layer logs. NULL for none: the device
         * keeps what set_peer told it until the next connection.
         */
        int (*update_peer)(void *context, const dos64_wifi_peer *peer);

        // Grown for a device that scans itself (D345): read when size takes them in.

        /**
         * Starts the device's own scan of @p request's channels, once each, for a device whose firmware scans by
         * itself: 0, or a negated DOS64_E_* code, and the layer then scans channel by channel itself. The beacons and
         * probe responses heard come with dos64k_wifi_receive() as they are heard, with the frequency of each. The
         * layer neither tunes the device nor changes its filter until scan_status tells the scan ended; the device is
         * then on the channel it was on, with its filter, as before. The layer asks for 6 GHz's channels in a request
         * of their own, after the others', with the access points neighbours reported there. NULL for none.
         */
        int (*scan)(void *context, const dos64_wifi_scan *request);

        /**
         * Tells whether the scan scan started goes on, without waiting: 1 while it does, 0 once it ended, or a negated
         * DOS64_E_* code when it failed. A device that keeps the rules itself may change its channels before it says
         * the scan ended, as to a country its firmware heard of the access points: the layer takes them again then.
         * NULL with scan.
         */
        int (*scan_status)(void *context);
    } dos64_wifi_device;

    /**
     * Adds a Wi-Fi device, and starts it: its index, or a negated DOS64_E_* code. The layer calls its functions from
     * deferred work and from system calls, never from an interrupt, and they may wait for the device.
     */
    DOS64_KERNEL_API int dos64k_wifi_register(dos64_wifi_device *device);

    /** Takes a Wi-Fi device away: once it returns, the kernel calls none of its functions. */
    DOS64_KERNEL_API void dos64k_wifi_unregister(dos64_wifi_device *device);

    /**
     * Hands the layer an 802.11 frame the device received, from its frame control field, without its FCS: those whose
     * FCS is wrong are the driver's to drop. @p signal_dbm is DOS64_WIFI_NO_SIGNAL when the device does not tell; @p
     * mhz is the frequency it was heard on, 0 for the channel set. Not from an interrupt handler; the layer copies
     * what it keeps.
     */
    DOS64_KERNEL_API void dos64k_wifi_receive(dos64_wifi_device *device, const void *frame, size_t length,
                                              int signal_dbm, unsigned mhz);

    /// USB devices (ABI 6, D138): a driver registers, and is offered every interface the kernel's own drivers did not
    /// take, those there already and each one plugged in later; it may take several of one device.

    /** A USB device, the kernel's. */
    typedef struct dos64_usb_device dos64_usb_device;

    typedef struct
    {
        uint8_t  address;  ///< Its number, and 0x80 for IN.
        uint8_t  type;     ///< 0 control, 1 isochronous, 2 bulk, 3 interrupt.
        uint16_t max_packet;
        uint8_t  interval;
    } dos64_usb_endpoint;

    /** An interface offered to a driver, alternate setting 0. */
    typedef struct
    {
        const char        *name;  ///< The device's, as the log names it: "xhci0:3".
        uint16_t           vendor, product;
        uint8_t            number, interface_class, subclass, protocol;
        uint8_t            endpoint_count;
        dos64_usb_endpoint endpoints[8];
        const uint8_t     *config;  ///< The whole configuration descriptor, the one the device is set to.
        uint16_t           config_length;
    } dos64_usb_interface;

    typedef struct
    {
        const char *name;
        void       *context;

        /** Offered an interface no driver has: true takes it. Synchronous transfers may be made here. */
        bool (*probe)(void *context, dos64_usb_device *device, const dos64_usb_interface *interface);

        /** A device of which the driver took an interface went away; it is gone once this returns. */
        void (*disconnect)(void *context, dos64_usb_device *device);
    } dos64_usb_driver;

    /** What a listened endpoint gave, in the interrupt: the data is the kernel's until the callback returns. */
    typedef void (*dos64_usb_callback)(void *context, const uint8_t *data, uint32_t length);

    /** Registers a driver, which the kernel keeps a pointer to; 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int  dos64k_usb_register(const dos64_usb_driver *driver);
    DOS64_KERNEL_API void dos64k_usb_unregister(const dos64_usb_driver *driver);

    /** A control transfer on endpoint 0: the bytes moved, or a negative number. */
    DOS64_KERNEL_API int dos64k_usb_control(dos64_usb_device *device, uint8_t request_type, uint8_t request,
                                            uint16_t value, uint16_t index, void *data, uint16_t length);

    /** Sets an endpoint of an interface the driver took up for transfers. */
    DOS64_KERNEL_API bool dos64k_usb_configure_endpoint(dos64_usb_device *device, const dos64_usb_endpoint *endpoint);

    /** A bulk or interrupt transfer, waited for: the bytes moved, or a negative number. */
    DOS64_KERNEL_API int dos64k_usb_transfer(dos64_usb_device *device, uint8_t endpoint, void *data, uint32_t length,
                                             uint32_t timeout);

    /**
     * Keeps an IN endpoint transferring @p length bytes at a time, each one given to @p callback: at most 4096 on an
     * interrupt endpoint, and on a bulk one 65535 behind xHCI, 20480 behind EHCI and 4096 behind OHCI and UHCI.
     */
    DOS64_KERNEL_API bool dos64k_usb_listen(dos64_usb_device *device, uint8_t endpoint, uint16_t length,
                                            dos64_usb_callback callback, void *context);

    /** The device's speed (ABI 16): 1 low, 2 full, 3 high, 4 SuperSpeed or faster, as DOS64_SYS_USB_DEVICE tells. */
    DOS64_KERNEL_API uint8_t dos64k_usb_speed(dos64_usb_device *device);

    /// Isochronous streams (ABI 16, D347): an isochronous endpoint's packets queued ahead, one each service interval of
    /// the endpoint, each handed to the driver as it ends and queued again.

    /// What became of a packet.
#define DOS64_USB_ISO_OK    0
#define DOS64_USB_ISO_ERROR (-1)  ///< Lost: an error, an overrun or an underrun, or a (micro)frame missed.
#define DOS64_USB_ISO_FRESH 1     ///< Not moved yet: the stream starts, and the packet is to be filled.

    typedef struct
    {
        uint8_t *data;    ///< Its buffer, of the stream's packet size: the kernel's, until the callback returns.
        uint32_t length;  ///< IN: the bytes received. OUT: the bytes to send, set by the callback.
        int      status;  ///< DOS64_USB_ISO_*.
    } dos64_usb_iso_packet;

    /**
     * Called for each packet of a stream as it ends, in the order they were queued, in the interrupt (or on the timer
     * tick, with interrupts off), and for each one as the stream starts, DOS64_USB_ISO_FRESH: an IN packet holds what
     * came; an OUT packet is filled with what goes next, and its length set. The packet is then queued again.
     */
    typedef void (*dos64_usb_iso_callback)(void *context, dos64_usb_iso_packet *packet);

    /**
     * Starts an isochronous stream on an isochronous endpoint that dos64k_usb_configure_endpoint() set up, the device
     * in the alternate setting that has it: @p packets packets (at most 128) of up to @p packet_size bytes, queued from
     * a few (micro)frames on, or goes on with those still queued from before it stopped. Never waits, so a sound card's
     * start may call it with interrupts off. False when the controller or the endpoint cannot.
     */
    DOS64_KERNEL_API bool dos64k_usb_iso_start(dos64_usb_device *device, uint8_t endpoint, uint16_t packets,
                                               uint32_t packet_size, dos64_usb_iso_callback callback, void *context);

    /** Stops an endpoint's stream: its callback is not called again once this returns. Never waits. */
    DOS64_KERNEL_API void dos64k_usb_iso_stop(dos64_usb_device *device, uint8_t endpoint);

    /// Audio devices (ABI 10, D163): a sound card's output, and its input, in 16-bit stereo at the card's rate.

    typedef struct dos64_audio_device
    {
        const char *name;     ///< Its card, as DOS64_SYS_AUDIO_DEVICE_INFO tells it.
        uint32_t    rate;     ///< The rate it plays at, and records at.
        uint32_t    volumes;  ///< 1 << DOS64_AUDIO_VOLUME_* for each volume control it has.
        bool        input;    ///< It records.
        void       *context;  ///< The driver's.
        int         index;    ///< Set by the kernel.

        /** Starts playing: from now on, each period, the driver calls dos64k_audio_fill() for the next one. */
        bool (*start)(struct dos64_audio_device *device);
        /** Stops playing, when no stream plays any more. */
        void (*stop)(struct dos64_audio_device *device);
        /** Starts and stops recording: each period recorded goes to dos64k_audio_captured(). NULL without input. */
        bool (*start_input)(struct dos64_audio_device *device);
        void (*stop_input)(struct dos64_audio_device *device);
        /** Sets a volume control, left and right each 0 to 100. */
        void (*set_volume)(struct dos64_audio_device *device, unsigned control, unsigned left, unsigned right);
    } dos64_audio_device;

    /** Registers a device: its index, or a negated DOS64_E_* code. The device stays the driver's. */
    DOS64_KERNEL_API int  dos64k_audio_register(dos64_audio_device *device);
    DOS64_KERNEL_API void dos64k_audio_unregister(dos64_audio_device *device);

    /**
     * Writes the next @p frames 16-bit stereo frames to play to @p out: the streams' samples mixed, silence where
     * there are none. For the driver's interrupt, or deferred work, each period.
     */
    DOS64_KERNEL_API void dos64k_audio_fill(dos64_audio_device *device, int16_t *out, uint32_t frames);

    /** Hands @p frames 16-bit stereo frames recorded to the streams that record. */
    DOS64_KERNEL_API void dos64k_audio_captured(dos64_audio_device *device, const int16_t *in, uint32_t frames);

    /// A loadable network redirector (ABI 9): a driver, such as SMB.SYS, that gives servers' shares drive letters.

    /**
     * Handles NET's system call @p number (DOS64_SYS_NET_USE to DOS64_SYS_NET_PASSWORD) with the program's @p args,
     * which point into the program's memory: dos64k_user_read() and its kin reach it. Returns the call's result, or a
     * negated DOS64_E_* code.
     */
    typedef int64_t (*dos64_redirector)(void *context, uint32_t number, const uint64_t args[6]);

    /**
     * Makes @p handler the network redirector, which NET's system calls go to; without one they fail with
     * DOS64_E_NO_REDIRECTOR. 0, or DOS64_E_ACCESS_DENIED negated when another driver is the redirector. @p name,
     * such as "SMB", goes in the kernel's log. It is for good: drivers are never unloaded, so there is no call to undo
     * it, and a driver calls it last, when nothing else can make its DriverEntry() fail.
     */
    DOS64_KERNEL_API int dos64k_redirector_register(const char *name, dos64_redirector handler, void *context);

    /** Copies from and to the calling program's memory: 0, or DOS64_E_BAD_POINTER negated. */
    DOS64_KERNEL_API int64_t dos64k_user_read(void *to, const void *user, size_t bytes);
    DOS64_KERNEL_API int64_t dos64k_user_write(void *user, const void *from, size_t bytes);

    /** Copies a NUL-terminated string of the program's: its length, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int64_t dos64k_user_string(char *to, const char *user, size_t size);

    /**
     * Gives @p volume, lib/fs's fs_volume of a share named @p unc, which the kernel's file calls go through, drive @p
     * index (0 for A:), or the highest free letter when it is negative, as NET USE * does: the drive's index, or a
     * negated DOS64_E_* code: DOS64_E_INVALID_DRIVE for A:, B: or a letter past LASTDRIVE, DOS64_E_ALREADY_ASSIGNED
     * for a letter in use, DOS64_E_NO_MORE_FILES when no letter is free, DOS64_E_INVALID_PARAMETER for a @p unc of
     * 512 bytes or more. The volume's unmounting, when the drive goes and its last file is closed, is the
     * redirector's to clean up after.
     */
    DOS64_KERNEL_API int64_t dos64k_network_drive_add(int index, const char *unc, void *volume);

    /**
     * Takes network drive @p index away: 0, or DOS64_E_SHARING_VIOLATION negated while files are open on it, unless
     * @p force, which unmounts it when its last file closes; DOS64_E_INVALID_DRIVE when it is not a network drive.
     */
    DOS64_KERNEL_API int64_t dos64k_network_drive_remove(int index, bool force);

    /**
     * Whether drive @p index is a network drive: its share's name in @p unc, and in @p busy whether files are open
     * on it. Either may be NULL.
     */
    DOS64_KERNEL_API bool dos64k_network_drive(int index, char *unc, size_t size, bool *busy);

    /**
     * A network printer's print jobs (ABI 12, D266): the kernel gathers what LPTn prints, adds the setup string and
     * expands tabs, and decides when a job ends; the redirector's job is the server's. Each is called in the program
     * that prints, and may wait.
     */
    typedef struct
    {
        /** Begins a job named @p name, the program's, on the server: 0, or a negated DOS64_E_* code. */
        int64_t (*begin)(void *context, const char *name);
        /** Adds bytes to the job: how many it took, or a negated DOS64_E_* code. */
        int64_t (*write)(void *context, const void *data, size_t length);
        /** Ends the job, which the server then prints. */
        void (*end)(void *context);
    } dos64_network_printer;

    /**
     * Sends LPTn's output, @p index 0 for LPT1, to a printer share named @p unc through @p printer: 0, or
     * DOS64_E_ALREADY_ASSIGNED negated when it is a network printer already, DOS64_E_INVALID_PARAMETER negated for a
     * @p unc of 260 bytes or more. When @p printer's write fails, the job ends, and the next output begins another.
     */
    DOS64_KERNEL_API int64_t dos64k_network_printer_add(int index, const char *unc,
                                                        const dos64_network_printer *printer, void *context);

    /** Gives LPTn back to its port, the job begun printed first: 0, or DOS64_E_INVALID_DRIVE negated. */
    DOS64_KERNEL_API int64_t dos64k_network_printer_remove(int index);

    /** Whether LPTn, @p index 0 for LPT1, is a network printer: its share's name in @p unc, which may be NULL. */
    DOS64_KERNEL_API bool dos64k_network_printer(int index, char *unc, size_t size);

    /// The kernel's TCP, for drivers: calls wait, the program waiting with them, as the kernel's own do.

    /** Connects to @p host (a name or a dotted address) on @p port: a connection, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int64_t dos64k_tcp_connect(const char *host, uint16_t port, uint32_t milliseconds);

    /** Sends all of @p length bytes, failing after @p milliseconds without progress: true when it did. */
    DOS64_KERNEL_API bool dos64k_tcp_send(int64_t tcp, const void *data, size_t length, uint32_t milliseconds);

    /** Receives exactly @p length bytes, failing after @p milliseconds without progress, or at the end: true. */
    DOS64_KERNEL_API bool dos64k_tcp_receive(int64_t tcp, void *data, size_t length, uint32_t milliseconds);

    DOS64_KERNEL_API void dos64k_tcp_close(int64_t tcp);

    /** This machine's name: CONFIG.SYS's HOSTNAME, or DOS64. */
    DOS64_KERNEL_API const char *dos64k_host_name(void);

    /** Random bytes, from the kernel's generator; may be called from an interrupt handler. */
    DOS64_KERNEL_API void dos64k_random(void *buffer, size_t length);

    /** The date and time of the system's clock, local time. */
    typedef struct
    {
        uint16_t year;  ///< Full year, such as 2026.
        uint8_t  month, day, hour, minute, second;
    } dos64_date_time;

    /** The system's clock now, local time in the zone: false when it cannot be read. */
    DOS64_KERNEL_API bool dos64k_date_time(dos64_date_time *now);

    /**
     * Seconds since 1970: the local time of UTC @p utc in the zone CONFIG.SYS's TZ= names, counted as if it were UTC,
     * at the offset in force then; and the UTC of local time @p local, of an hour that repeats the first (ABI 11,
     * D257).
     */
    DOS64_KERNEL_API int64_t dos64k_local_time(int64_t utc);
    DOS64_KERNEL_API int64_t dos64k_utc_time(int64_t local);

    /// Bluetooth (D378): a loadable driver, such as BTAUDIO.SYS, reaches the devices paired with the kernel's
    /// Bluetooth layer (D358, D370) through connections and L2CAP channels. Addresses are written most significant
    /// byte first, as programs see them. Every callback comes from deferred work, one at a time, and must not wait; the
    /// functions never wait, so callbacks may call them, as system calls and deferred work may, but not an interrupt.

    /** What a driver that uses Bluetooth is told. The kernel keeps the pointer: it must stay valid. */
    typedef struct
    {
        uint32_t size;     ///< sizeof(dos64_bluetooth_client), which may grow.
        void    *context;  ///< Given back to each callback.

        /** dos64k_bluetooth_connect()'s answer: @p status 0 when connected, an HCI error code, or -1. */
        void (*connected)(void *context, uint32_t link, int status);

        /**
         * A connection was made (@p up), whoever made it: a driver, a program, a pairing, or the device calling; or it
         * went, for @p reason, an HCI error code. Told within a tenth of a second. NULL to hear none.
         */
        void (*link)(void *context, uint32_t link, bool up, uint8_t reason);

        /** A channel opened, by dos64k_bluetooth_open() or by the device to a PSM listened to; @p mtu is the longest
         * SDU the device takes. */
        void (*opened)(void *context, uint32_t link, uint16_t cid, uint16_t psm, uint16_t mtu);

        /** A channel closed or could not open: @p reason 0, an L2CAP connection result, or negative when it timed
         * out, its connection went or the device broke the protocol. */
        void (*closed)(void *context, uint32_t link, uint16_t cid, int reason);

        /** An SDU came, whole; @p data is valid only during the call. */
        void (*received)(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length);

        /** A send refused as busy may be tried again. NULL to try at the driver's own pace. */
        void (*sent)(void *context, uint32_t link, uint16_t cid);

        // Grown for LE's isochronous channels and ATT (D386): told only to a client whose size takes them.

        /**
         * dos64k_bluetooth_iso_command()'s result, with its @p tag: @p status the HCI status, or -1 when it could not
         * be sent, -2 when no answer came; the return parameters after the status, or nothing for a Command Status.
         */
        void (*command)(void *context, uint32_t tag, int status, const uint8_t *reply, size_t length);

        /**
         * An event of the isochronous channels, whole (its code, length and parameters): the LE Meta events of the
         * CISes the client set up (LE CIS Established) and of BIGs, and the Disconnection Complete of such a CIS.
         */
        void (*iso_event)(void *context, int controller, const uint8_t *event, size_t length);

        /**
         * An SDU came on a CIS the client set up: its sequence number, its status (0 valid, 1 possibly invalid, 2
         * lost, with no data), its bytes, valid only during the call.
         */
        void (*iso_received)(void *context, int controller, uint16_t handle, uint16_t sequence, uint8_t status,
                             const uint8_t *sdu, size_t length);

        /**
         * A PDU came on ATT's channel of an LE connection the client holds: a response, a notification or an
         * indication (which the kernel confirms). Valid only during the call.
         */
        void (*att)(void *context, uint32_t link, const uint8_t *pdu, size_t length);
    } dos64_bluetooth_client;

    /** A device paired, as dos64k_bluetooth_paired() lists it. */
    typedef struct
    {
        int32_t                controller;  ///< The controller it is paired with, as BLUETOOTH numbers them.
        dos64_bluetooth_device device;      ///< As DOS64_SYS_BLUETOOTH_DEVICES describes it.
    } dos64_bluetooth_paired;

    /** A connection, as dos64k_bluetooth_link_info() describes it. */
    typedef struct
    {
        int32_t controller;
        uint8_t address[6];  ///< The device's, its most significant byte first.
        uint8_t type;        ///< DOS64_BLUETOOTH_ADDRESS_BREDR, _LE_PUBLIC or _LE_RANDOM.
        bool    incoming;    ///< The device called DOS64.
    } dos64_bluetooth_link;

    /** Registers a client: 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_register(dos64_bluetooth_client *client);

    /** Takes a client back: its channels closed, its listening ended, its connections let go. */
    DOS64_KERNEL_API void dos64k_bluetooth_unregister(dos64_bluetooth_client *client);

    /**
     * The devices paired with the controllers there are, every controller's, at most @p max of them into @p out: their
     * count, or a negated DOS64_E_* code.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_paired(dos64_bluetooth_paired *out, int max);

    /**
     * Connects a device, or holds its connection when it is connected already: 0 with the connection's number in
     * @p link, then the client's connected tells how it went; or a negated DOS64_E_* code: DOS64_E_WOULD_BLOCK while
     * another connection is being made, to try again later; DOS64_E_NOT_READY while the controller is off.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_connect(dos64_bluetooth_client *client, int controller,
                                                  const dos64_bluetooth_address *address, uint32_t *link);

    /** Lets a connection go: the client's channels on it close, and it ends once nobody holds it, if it was a
     * driver's. */
    DOS64_KERNEL_API void dos64k_bluetooth_release(dos64_bluetooth_client *client, uint32_t link);

    /** Describes a connection made, a paired LE device by the address it was paired with: false when there is none. */
    DOS64_KERNEL_API bool dos64k_bluetooth_link_info(uint32_t link, dos64_bluetooth_link *info);

    /** Takes the channels devices open to @p psm over BR/EDR: 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_listen(dos64_bluetooth_client *client, uint16_t psm);

    /** Opens a channel to @p psm over a connection: 0 with its CID in @p cid, then the client's opened or closed. */
    DOS64_KERNEL_API int dos64k_bluetooth_open(dos64_bluetooth_client *client, uint32_t link, uint16_t psm,
                                               uint16_t *cid);

    /**
     * Sends an SDU on a channel open: 0, or a negated DOS64_E_* code: DOS64_E_WOULD_BLOCK when the controller's queue
     * is full (the client's sent tells when to try again), DOS64_E_INVALID_DATA when it is longer than the channel's
     * MTU, DOS64_E_NOT_CONNECTED when there is no such channel.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_send(uint32_t link, uint16_t cid, const void *data, size_t length);

    /** The SDUs of a connection still queued, not yet handed to the controller: its backlog, or a negated code. */
    DOS64_KERNEL_API int dos64k_bluetooth_queued(uint32_t link);

    /** Closes a channel: the client's closed tells when it is. */
    DOS64_KERNEL_API int dos64k_bluetooth_close(uint32_t link, uint16_t cid);

    /**
     * Tells the kernel that a device changed one of its volume controls itself, as headphones' buttons do (D378), so
     * that MIXER shows it: left and right each 0 to 100. The device's set_volume is not called. From deferred work.
     */
    DOS64_KERNEL_API void dos64k_audio_volume_changed(dos64_audio_device *device, unsigned control, unsigned left,
                                                      unsigned right);

    /**
     * The device chosen to play (or, with @p input, to record) with DOS64_SYS_AUDIO_SET_DEFAULT, as MIXER chooses it:
     * its index, or -1 when none was chosen (D383). A device that is a profile of a headset follows it, as BTAUDIO.SYS
     * moves the headset to the profile chosen.
     */
    DOS64_KERNEL_API int dos64k_audio_chosen(bool input);

    /// Bluetooth controllers' vendor setups (D377): a driver, such as BTINTEL.SYS, that loads the firmware a USB
    /// Bluetooth controller needs before it answers the standard commands, through the controller's HCI, before the
    /// kernel's Bluetooth layer resets and sets it up. A controller the kernel knows to need one is left alone until it
    /// has run.

    /** A Bluetooth controller in its vendor's setup, the kernel's. */
    typedef struct dos64_bluetooth_hci dos64_bluetooth_hci;

    /** A USB vendor and product ID, as a DOS64_HWIDS_USB_ID table's entries start. */
    typedef struct
    {
        uint16_t vendor, product;  ///< Product DOS64_BLUETOOTH_ANY_PRODUCT for any of the vendor's.
    } dos64_bluetooth_id;

#define DOS64_BLUETOOTH_ANY_PRODUCT 0xFFFF

    /** What a setup is told of the controller it sets up. */
    typedef struct
    {
        uint32_t    size;    ///< sizeof(dos64_bluetooth_hci_info) as the kernel was built: the structure may grow.
        const char *name;    ///< The layer's, as the log names it: "hci0".
        const char *device;  ///< The USB device's: "xhci0:3.2".
        uint16_t    vendor, product;
    } dos64_bluetooth_hci_info;

    typedef struct
    {
        uint32_t                  size;  ///< sizeof(dos64_bluetooth_setup) as the driver was built: it may grow.
        const char               *name;  ///< For the log, such as "BTINTEL".
        void                     *context;
        const dos64_bluetooth_id *ids;  ///< The controllers it sets up, by their USB IDs.
        uint32_t                  id_count;

        /**
         * Sets the controller up, through dos64k_bluetooth_hci_command() and dos64k_bluetooth_hci_event(), before the
         * layer starts it: 0 when it now answers the standard commands, DOS64_E_NOT_SUPPORTED negated when it is not
         * one this setup knows (the layer starts it as it is), another negated DOS64_E_* code when the setup failed
         * (the layer leaves it alone, until BLUETOOTH turns it on again). Called at a safe point of the kernel, where
         * it may read files with dos64k_read_file() and wait; never from an interrupt.
         */
        int (*setup)(void *context, dos64_bluetooth_hci *hci, const dos64_bluetooth_hci_info *info);
    } dos64_bluetooth_setup;

    /**
     * Registers a setup, which the kernel keeps a pointer to, and runs it, before returning, for the controllers of its
     * IDs: those that wait for one, and those started without, as they ran their firmware already, which are started
     * again after; those plugged in later are set up as they come. For DriverEntry: 0, or a negated DOS64_E_* code:
     * DOS64_E_INVALID_PARAMETER for a setup without IDs or function, DOS64_E_NO_MEMORY when the kernel's table is
     * full. It is for good, as drivers are never unloaded.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_setup_register(const dos64_bluetooth_setup *setup);

    /// dos64k_bluetooth_hci_command()'s flags.
#define DOS64_BLUETOOTH_HCI_BULK    0x01  ///< On the bulk OUT endpoint, as Intel's bootloader takes Secure Send.
#define DOS64_BLUETOOTH_HCI_NO_WAIT 0x02  ///< Not waited for: no Command Complete or Status comes, as for Intel Reset.

    /**
     * Sends an HCI command to a controller in its setup and waits up to @p milliseconds for its Command Complete or
     * Command Status: the length of its return parameters, the status first (a Command Status gives its status alone),
     * which go to @p reply, cut at @p size; 0 with DOS64_BLUETOOTH_HCI_NO_WAIT. A negated DOS64_E_* code when it fails:
     * DOS64_E_TIMED_OUT when no answer came, DOS64_E_NOT_READY when the controller went away or could not be sent to.
     * With DOS64_BLUETOOTH_HCI_BULK, what the controller sends on its bulk IN endpoint is taken as events until the
     * setup ends, as Intel's bootloader sends them.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_hci_command(dos64_bluetooth_hci *hci, uint32_t flags, uint16_t opcode,
                                                      const void *parameters, uint8_t length, void *reply, size_t size,
                                                      uint32_t milliseconds);

    /**
     * Waits up to @p milliseconds for the next event of code @p code (FFh for the vendor's events) from a controller in
     * its setup, dropping the events of other codes that came before it: the length of its parameters, which go to
     * @p parameters, cut at @p size; or a negated DOS64_E_* code: DOS64_E_TIMED_OUT, DOS64_E_NOT_READY.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_hci_event(dos64_bluetooth_hci *hci, uint8_t code, void *parameters,
                                                    size_t size, uint32_t milliseconds);

    /// LE's isochronous channels and ATT for Bluetooth's clients (D386), for LE Audio: a client sets up its CIG and
    /// CISes with the HCI commands of isochronous channels, which the kernel sends and watches; the kernel carries
    /// their ISO data, and lets the client use ATT on the LE connections it holds once the kernel's own HID host is
    /// done.

    /** A controller's LE side, as dos64k_bluetooth_le_info() describes it. */
    typedef struct
    {
        uint32_t size;         ///< Set by the caller to sizeof(dos64_bluetooth_le_info): the kernel fills what fits.
        uint8_t  features[8];  ///< LE Read Local Supported Features', least significant byte first.
        uint16_t iso_mtu;      ///< An ISO data packet's load at most (ISO_Data_Packet_Length), 0 without ISO buffers.
        uint16_t iso_packets;  ///< The controller's ISO buffers.
        bool     iso_host;     ///< The kernel took isochronous channels (LE Set Host Feature): CISes may be set up.
    } dos64_bluetooth_le_info;

    /// dos64_bluetooth_le_info.features' bits.
#define DOS64_BLUETOOTH_LE_CIS_CENTRAL    28
#define DOS64_BLUETOOTH_LE_CIS_PERIPHERAL 29
#define DOS64_BLUETOOTH_LE_ISO_HOST       32

    /** Describes controller @p controller's LE side: 0, or a negated DOS64_E_* code, DOS64_E_NO_MORE_FILES past the
     * last. */
    DOS64_KERNEL_API int dos64k_bluetooth_le_info(int controller, dos64_bluetooth_le_info *info);

    /**
     * Queues an HCI command of the isochronous channels (LE Set CIG Parameters, LE Create CIS, LE Remove CIG, LE Setup
     * ISO Data Path, LE Remove ISO Data Path, LE Read ISO TX Sync, the ISO tests and LE Read ISO Link Quality), or a
     * Disconnect of a CIS, to controller @p controller: 0, and its result comes to the client's command with @p tag;
     * or a negated DOS64_E_* code: DOS64_E_INVALID_PARAMETER for another command or a controller without isochronous
     * channels, DOS64_E_WOULD_BLOCK when the controller's queue is full. The handles LE Set CIG Parameters returns are
     * the client's CISes until LE Remove CIG.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_iso_command(dos64_bluetooth_client *client, int controller, uint16_t opcode,
                                                      const void *parameters, uint8_t length, uint32_t tag);

    /** The HCI connection handle of a connection, as LE Create CIS names its ACL: or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_link_handle(uint32_t link);

    /**
     * Sends an SDU on a CIS whose input data path goes over HCI, with its packet sequence number: 0, or a negated
     * DOS64_E_* code: DOS64_E_WOULD_BLOCK when the queue of ISO data is full, DOS64_E_NOT_CONNECTED for no CIS of the
     * client's, DOS64_E_INVALID_DATA for one longer than 512 bytes. Never waits.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_iso_send(int controller, uint16_t handle, uint16_t sequence, const void *sdu,
                                                   size_t length);

    /**
     * The ATT_MTU the client may use on an LE connection it holds, positive; 0 while the kernel still uses ATT there
     * (until the link is encrypted and its HID over GATT set up or found absent), to be asked again later; or a
     * negated DOS64_E_* code, DOS64_E_NOT_CONNECTED for no LE connection. Requests go one at a time, as ATT wants.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_att_mtu(uint32_t link);

    /** Sends a PDU on ATT's channel of an LE connection: 0, or a negated DOS64_E_* code, as dos64k_bluetooth_send(). */
    DOS64_KERNEL_API int dos64k_bluetooth_att_send(uint32_t link, const void *pdu, size_t length);

    /// The vector registers for drivers (D386): code that needs floating point, such as a codec, compiled with SSE
    /// (but not AVX), runs between these two, the program's registers saved and given back.

    /**
     * Saves the program's vector registers and loads their initial state (every exception masked, default rounding),
     * for the caller's code that uses them, until dos64k_fpu_end(): true; false when another driver's section is under
     * way or there is no memory for the state, and the caller must do without. From deferred work or a system call,
     * never an interrupt; nothing in between may wait.
     */
    DOS64_KERNEL_API bool dos64k_fpu_begin(void);

    /** Ends dos64k_fpu_begin()'s section, giving the program its vector registers back. */
    DOS64_KERNEL_API void dos64k_fpu_end(void);

    /// RFCOMM and DOS64's SDP records (D383): a driver opens RFCOMM's data link connections (DLCs) to a device's server
    /// channel, as the device's SDP record names it, over a BR/EDR connection it holds (dos64k_bluetooth_connect()),
    /// and takes the DLCs devices open to the server channels it listens on, whose service it adds to DOS64's SDP
    /// records for devices to find. Every callback comes from deferred work, one at a time, and must not wait.

    /** What a driver that uses RFCOMM is told. The kernel keeps the pointer: it must stay valid. */
    typedef struct
    {
        uint32_t size;     ///< sizeof(dos64_bluetooth_rfcomm_client), which may grow.
        void    *context;  ///< Given back to each callback.

        /** A DLC opened, to or from server channel @p channel; @p mtu is the most bytes a send takes. */
        void (*opened)(void *context, uint32_t dlc, uint32_t link, uint8_t channel, uint16_t mtu);

        /** A DLC closed or could not open: @p reason 0, or a DOS64_BLUETOOTH_RFCOMM_* below. */
        void (*closed)(void *context, uint32_t dlc, int reason);

        /** Data came on a DLC; @p data is valid only during the call. */
        void (*received)(void *context, uint32_t dlc, const uint8_t *data, size_t length);

        /** The device's modem status on a DLC changed: DOS64_BLUETOOTH_MODEM_* signals. NULL to hear none. */
        void (*modem)(void *context, uint32_t dlc, uint8_t signals);

        /** A send refused as busy may be tried again. NULL to try at the driver's own pace. */
        void (*sent)(void *context, uint32_t dlc);
    } dos64_bluetooth_rfcomm_client;

    /// Why a DLC closed, in dos64_bluetooth_rfcomm_client.closed's reason, besides 0.
#define DOS64_BLUETOOTH_RFCOMM_REFUSED (-1)  ///< Nobody listens on the device's channel, or it refused.
#define DOS64_BLUETOOTH_RFCOMM_TIMEOUT (-2)  ///< The device did not answer.
#define DOS64_BLUETOOTH_RFCOMM_LOST    (-3)  ///< RFCOMM's session, its channel or the connection went.

    /// The V.24 signals of RFCOMM's modem status, as dos64k_bluetooth_rfcomm_modem() takes them.
#define DOS64_BLUETOOTH_MODEM_FC  0x02  ///< Flow control: the sender takes no data now.
#define DOS64_BLUETOOTH_MODEM_RTC 0x04  ///< Ready to communicate (DTR, DSR).
#define DOS64_BLUETOOTH_MODEM_RTR 0x08  ///< Ready to receive (RTS, CTS).
#define DOS64_BLUETOOTH_MODEM_IC  0x40  ///< Incoming call (RI).
#define DOS64_BLUETOOTH_MODEM_DV  0x80  ///< Data valid (DCD).

    /**
     * Opens a DLC to the device's RFCOMM server channel @p channel (1 to 30) over the connection @p link: 0 with the
     * DLC's number, never used again, in @p dlc, then the client's opened or closed; or a negated DOS64_E_* code:
     * DOS64_E_NOT_CONNECTED when there is no such BR/EDR connection, DOS64_E_NO_MEMORY when the kernel's tables are
     * full.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_open(dos64_bluetooth_rfcomm_client *client, uint32_t link,
                                                      uint8_t channel, uint32_t *dlc);

    /**
     * Takes the DLCs devices open to DOS64's server channel @p channel, or to the first free one when it is 0: the
     * channel taken (1 to 30), for the service's SDP record, or a negated DOS64_E_* code: DOS64_E_ALREADY_ASSIGNED when
     * another takes it.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_listen(dos64_bluetooth_rfcomm_client *client, uint8_t channel);

    /** Stops taking DLCs on a server channel the client listens on; those open stay. */
    DOS64_KERNEL_API void dos64k_bluetooth_rfcomm_unlisten(dos64_bluetooth_rfcomm_client *client, uint8_t channel);

    /**
     * Sends data on an open DLC, at most its MTU: 0, or a negated DOS64_E_* code: DOS64_E_WOULD_BLOCK while the device
     * gives no credits or the controller's queue is full (the client's sent tells when to try again),
     * DOS64_E_INVALID_DATA past the MTU, DOS64_E_NOT_CONNECTED when the DLC is not open.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_send(uint32_t dlc, const void *data, size_t length);

    /** Sets DOS64's modem status on a DLC, DOS64_BLUETOOTH_MODEM_* signals: 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_modem(uint32_t dlc, uint8_t signals);

    /** Closes a DLC: the client's closed tells when it is. 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_rfcomm_close(uint32_t dlc);

    /**
     * Adds a service record to DOS64's SDP records, which devices read to find its services: a data element sequence
     * of attributes in ascending order whose first is the record's handle (attribute 0000h, a 32-bit unsigned integer,
     * its value written by the kernel). The record is copied. 0 with its handle in @p handle, or a negated DOS64_E_*
     * code: DOS64_E_INVALID_DATA for a record malformed or longer than 512 bytes, DOS64_E_NO_MEMORY when 16 are there.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_sdp_add(const void *record, size_t length, uint32_t *handle);

    /** Takes back a record added: 0, or a negated DOS64_E_INVALID_HANDLE. */
    DOS64_KERNEL_API int dos64k_bluetooth_sdp_remove(uint32_t handle);

    /// SCO and eSCO links (D383): a driver sets up a synchronous link for a headset's voice on a BR/EDR connection it
    /// holds, or takes the one the device sets up, and its samples go both ways at the link's pace: the kernel asks
    /// for each packet's bytes as the controller's isochronous stream sends it, and hands each packet received, both
    /// from the stream's interrupt. One link a controller at a time.

    /** What a driver that uses a synchronous link is told. The kernel keeps the pointer: it must stay valid. */
    typedef struct
    {
        uint32_t size;     ///< sizeof(dos64_bluetooth_sco_client), which may grow.
        void    *context;  ///< Given back to each callback.

        /** The link is up, @p status 0, or could not be made: an HCI error code, or -1. From deferred work. */
        void (*connected)(void *context, uint32_t sco, int status);

        /** The link went, for @p reason, an HCI error code. From deferred work. */
        void (*disconnected)(void *context, uint32_t sco, uint8_t reason);

        /**
         * The next @p length bytes to send: 16-bit samples at 8 kHz, mono, least significant byte first, on a CVSD
         * link; the bytes of the transparent stream (mSBC's frames) on a transparent one. From the stream's interrupt,
         * with interrupts off: quick, and never waiting. What it leaves goes as zeros.
         */
        void (*fill)(void *context, uint32_t sco, uint8_t *data, size_t length);

        /** Bytes received, as fill() gives them, zeros where nothing was received. From the stream's interrupt. */
        void (*received)(void *context, uint32_t sco, const uint8_t *data, size_t length);
    } dos64_bluetooth_sco_client;

    /// dos64k_bluetooth_sco_open()'s and dos64k_bluetooth_sco_accept()'s flags.
#define DOS64_BLUETOOTH_SCO_CVSD        0x00  ///< CVSD in the air, from the host's 16-bit samples.
#define DOS64_BLUETOOTH_SCO_TRANSPARENT 0x01  ///< The host's bytes as they are, as HFP's mSBC needs.

    /// Air modes, as dos64k_bluetooth_sco_info() tells them.
#define DOS64_BLUETOOTH_AIR_CVSD        0x02
#define DOS64_BLUETOOTH_AIR_TRANSPARENT 0x03

    /**
     * Sets a synchronous link up on the connection @p link: eSCO with the Hands-Free profile's settings tried best
     * first, then SCO's for CVSD. 0 with the link's number in @p sco, then the client's connected; or a negated
     * DOS64_E_* code: DOS64_E_NOT_CONNECTED, DOS64_E_ALREADY_ASSIGNED when the controller has a synchronous link,
     * DOS64_E_NOT_SUPPORTED when the controller cannot carry one.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_sco_open(dos64_bluetooth_sco_client *client, uint32_t link, uint32_t flags,
                                                   uint32_t *sco);

    /**
     * Takes the synchronous link the device of connection @p link sets up itself, for @p client (NULL stops taking it),
     * its coding as @p flags say: the client's connected tells of it. 0, or a negated DOS64_E_* code.
     */
    DOS64_KERNEL_API int dos64k_bluetooth_sco_accept(dos64_bluetooth_sco_client *client, uint32_t link, uint32_t flags);

    /** Ends a synchronous link: the client's disconnected tells when it is gone. 0, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_bluetooth_sco_close(uint32_t sco);

    /**
     * A synchronous link up: its connection, whether it is eSCO, its air mode (DOS64_BLUETOOTH_AIR_*). False when there
     * is none.
     */
    DOS64_KERNEL_API bool dos64k_bluetooth_sco_info(uint32_t sco, uint32_t *link, bool *esco, uint8_t *air_mode);

    /**
     * The driver's entry point: 0 to stay loaded, or a negated DOS64_E_* code to be unloaded, which the kernel logs
     * and the program that loaded the driver sees as DOS64_E_DLL_INIT_FAILED. Before failing, the driver takes back
     * what it registered (handlers, timers, devices of other kinds) and adds no character or block device, which
     * cannot be taken back: a driver that fails with something of it still registered is not unloaded, but stays in
     * memory, as one that loaded does.
     */
    int DriverEntry(const dos64_driver_info *info);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVER_H