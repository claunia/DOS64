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
 * @file security.c
 * @brief The Bluetooth layer's pairing and encryption (D358, D374): BR/EDR's Secure Simple Pairing through the
 * controller, LE's pairing through SMP, the paired devices' keys in \\DOS64\\BLUETOOTH.INI, connections encrypted with
 * them, and the system calls that pair, list, connect, disconnect and forget.
 *
 * BR/EDR's pairing is the controller's Link Manager's: the host asks for authentication and answers its events, the IO
 * capability, the user's answer to the number compared or the passkey, and keeps the link key it is given. LE's is the
 * host's: lepair.c's state machine on SMP's fixed channel, then LE Enable Encryption. While DOS64 is visible (D387), a
 * device may start the pairing: the controller's events answered as the responder's on BR/EDR, leresp.c's state
 * machine as the peripheral on LE, with the controller's LTK requests answered. One pairing goes on at a time.
 * Everything here runs from deferred work and system calls; the key file is read and written at safe points, the start
 * of a system call, when no file system operation is half done.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/random.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "hidhost.h"
#include "keys.h"
#include "l2cap.h"
#include "lepair.h"
#include "leresp.h"
#include "mm/kheap.h"
#include "security.h"
#include "visible.h"

#define TICK_MS          250
#define KEYS_FILE_MAX    65536  ///< BLUETOOTH.INI read at most: 64 devices take about 25 KiB.
#define PAIRING_PATIENCE 90000  ///< Milliseconds a BR/EDR pairing waits for its next event.
#define LET_GO_MS        2000   ///< A connection made to pair is let go this long after the pairing ended.
#define SECURE_LINKS     16

typedef struct
{
    uint32_t link;
    bool     encrypted;
} secure_link;

/** The pairing going on, or the last one, kept until the next starts. */
typedef struct
{
    uint8_t  state;  ///< DOS64_BLUETOOTH_PAIRING_*.
    uint8_t  failure, reason, keys, flags;
    uint32_t value;
    int      slot;
    uint32_t generation;  ///< Its controller's.
    uint8_t  address[6];  ///< As HCI sends it.
    uint8_t  type;        ///< BT_ADDRESS_*.
    bool     le, interactive, cancelled;
    bool     incoming;   ///< The device started it, DOS64 being visible (D387).
    bool     responder;  ///< LE: DOS64 is SMP's responder, resp's session, not smp's.
    uint32_t link;
    bool     made;     ///< The connection was made to pair: let go after.
    uint8_t  peer_io;  ///< BR/EDR: the IO Capability Response's.
    uint64_t deadline, let_go;
    char     name[BT_NAME_MAX + 1];
    uint8_t  kind;
    lepair   smp;
    leresp   resp;
} pairing_state;

static pairing_state pairing;

static bt_bond     bonds[BT_BONDS_MAX];
static int         bond_count;
static bool        keys_loaded, save_queued, load_queued;
static uint32_t    changes;  ///< Counts the changes of the bonds, for listen.c.
static secure_link secure[SECURE_LINKS];
static int         timer = -1;

static void start_timer(void);
static void request_save(void);

static void address_text(const uint8_t address[6], char out[18])
{
    base_snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[5], address[4], address[3], address[2], address[1],
                  address[0]);
}

static bool pairing_active(void)
{
    return pairing.state != DOS64_BLUETOOTH_PAIRING_NONE && pairing.state != DOS64_BLUETOOTH_PAIRING_DONE &&
           pairing.state != DOS64_BLUETOOTH_PAIRING_FAILED;
}

static controller *pairing_controller(void)
{
    controller *c = &bt_controllers[pairing.slot];

    return c->used && !c->gone && c->generation == pairing.generation ? c : NULL;
}

static secure_link *secure_of(uint32_t link, bool add)
{
    secure_link *free_one = NULL;

    for(int i = 0; i < SECURE_LINKS; i++)
    {
        if(secure[i].link == link) return &secure[i];

        if(!secure[i].link && !free_one) free_one = &secure[i];
    }

    if(!add || !free_one) return NULL;

    *free_one = (secure_link){.link = link};
    return free_one;
}

// ----- The keys kept

static void keys_path(char path[24])
{
    int boot = drives_boot();

    base_snprintf(path, 24, "%c:\\DOS64\\BLUETOOTH.INI", 'A' + (boot >= 0 ? boot : 2));
}

/** Reads BLUETOOTH.INI: false when the boot drive is not there yet, to try again later. */
static bool read_keys(void)
{
    char       path[24];
    fs_volume *volume;
    fs_entry   entry;

    if(drives_boot() < 0) return false;

    keys_path(path);

    if(vfs_lookup(path, &volume, &entry) != FS_OK) return true;

    if(entry.size > KEYS_FILE_MAX)
    {
        klog("bluetooth", "%s is too long: it is not read", path);
        return true;
    }

    char  *text = kmalloc((size_t)entry.size + 1);
    size_t length;

    if(!text) return false;

    bt_bond *read = kmalloc(sizeof(bt_bond) * BT_BONDS_MAX);

    if(!read)
    {
        kfree(text);
        return false;
    }

    length = 0;

    if(vfs_read_file(path, text, (size_t)entry.size, &length) == FS_OK)
    {
        int n = bt_keys_parse(text, length, read, BT_BONDS_MAX);

        // Devices paired before the file could be read keep their new keys.
        for(int i = 0; i < n && bond_count < BT_BONDS_MAX; i++)
            if(bt_keys_find(bonds, bond_count, read[i].controller, read[i].address) < 0) bonds[bond_count++] = read[i];

        changes++;

        klog("bluetooth", "%s: %d paired device%s", path, n, n == 1 ? "" : "s");
    }
    else
        klog("bluetooth", "cannot read %s", path);

    base_memset(text, 0, length);
    base_memset(read, 0, sizeof(bt_bond) * BT_BONDS_MAX);
    kfree(read);
    kfree(text);
    return true;
}

/** Writes BLUETOOTH.INI, or removes it when no device is paired. */
static fs_status write_keys(void)
{
    char       path[24], name[FS_NAME_MAX];
    int        drive;
    fs_volume *volume;
    fs_entry   directory, entry;

    if(drives_boot() < 0) return FS_NOT_READY;

    keys_path(path);

    fs_status status = vfs_parent(path, &drive, &volume, &directory, name, sizeof(name));

    if(status != FS_OK) return status;

    bool exists = fs_lookup(volume, &directory, name, &entry) == FS_OK;

    if(!bond_count) return exists && volume->driver->remove ? volume->driver->remove(volume, &entry) : FS_OK;

    if(!volume->driver->create || !volume->driver->file_write) return FS_READ_ONLY;

    size_t size = bt_keys_write(bonds, bond_count, NULL, 0);
    char  *text = kmalloc(size);

    if(!text) return FS_NO_MEMORY;

    bt_keys_write(bonds, bond_count, text, size);

    if(!exists) status = volume->driver->create(volume, &directory, name, 0, &entry);

    fs_file *file;
    size_t   done = 0;

    if(status == FS_OK && (status = volume->driver->file_open(volume, &entry, &file)) == FS_OK)
    {
        status = volume->driver->file_truncate(file, 0);

        if(status == FS_OK) status = volume->driver->file_write(file, 0, text, size, &done);

        volume->driver->file_close(file);
    }

    base_memset(text, 0, size);
    kfree(text);
    return status == FS_OK && done != size ? FS_NO_SPACE : status;
}

static void save_now(void)
{
    char path[24];

    // What the file holds is read first, not to be written over.
    bt_security_load();

    if(!keys_loaded)
    {
        klog("bluetooth", "BLUETOOTH.INI not written: the boot drive is not there");
        return;
    }

    fs_status status = write_keys();

    keys_path(path);

    if(status != FS_OK)
        klog("bluetooth", "cannot write %s: %s", path, fs_status_text(status));
    else
        klog("bluetooth", "%s written: %d paired device%s", path, bond_count, bond_count == 1 ? "" : "s");
}

static void save_work(void *unused)
{
    (void)unused;
    save_queued = false;
    save_now();
}

/** Has the keys written at the next safe point. */
static void request_save(void)
{
    changes++;

    if(!save_queued) save_queued = work_defer_safe(save_work, NULL);

    if(!save_queued) klog("bluetooth", "BLUETOOTH.INI not written: the queue is full");
}

void bt_security_load(void)
{
    if(!keys_loaded) keys_loaded = read_keys();
}

static void load_work(void *unused)
{
    (void)unused;
    load_queued = false;
    bt_security_load();
}

/** The bond of @p address with @p c: by its address or identity address, or by its IRK for a resolvable one. */
static int bond_of(const controller *c, const uint8_t address[6])
{
    int i = bt_keys_find(bonds, bond_count, c->address, address);

    return i >= 0 ? i : bt_keys_resolve(bonds, bond_count, c->address, address);
}

static void remove_bond(int i)
{
    changes++;

    for(int k = i + 1; k < bond_count; k++) bonds[k - 1] = bonds[k];

    bond_count--;
    base_memset(&bonds[bond_count], 0, sizeof(bonds[0]));
}

/** The bond to keep a device's new keys in: its own, or a new one, in place of the oldest when they are all taken. */
static bt_bond *bond_for(const controller *c, const uint8_t address[6], bool random)
{
    int i = bond_of(c, address);

    if(i < 0)
    {
        if(bond_count == BT_BONDS_MAX) remove_bond(0);

        i = bond_count++;
        base_memset(&bonds[i], 0, sizeof(bonds[i]));
        base_memcpy(bonds[i].address, address, 6);
        bonds[i].random = random;
        base_memcpy(bonds[i].controller, c->address, 6);
    }

    return &bonds[i];
}

// ----- The pairing's end

static void let_go_later(void)
{
    if(pairing.made && pairing.link) pairing.let_go = timer_ticks() + LET_GO_MS;
}

static void finish(uint8_t flags)
{
    char text[18];

    address_text(pairing.address, text);
    pairing.state = DOS64_BLUETOOTH_PAIRING_DONE;
    pairing.flags = flags;
    klog("bluetooth", "paired with %s (%s%s%s)", text, pairing.le ? "LE" : "BR/EDR",
         flags & DOS64_BLUETOOTH_PAIRED_SECURE ? ", Secure Connections" : "",
         flags & DOS64_BLUETOOTH_PAIRED_AUTHENTICATED ? ", authenticated" : ", Just Works");

    // A BR/EDR device paired without a scan before has no name: it is asked, while it is still connected.
    controller *c = pairing_controller();
    bt_bond     bond;

    if(!pairing.le && c && bt_security_bond(c, pairing.address, &bond) && !bond.name[0])
        bt_listen_ask_name(c, pairing.address);

    let_go_later();
}

static void failed(uint8_t failure, uint8_t reason)
{
    char text[18];

    if(!pairing_active()) return;

    address_text(pairing.address, text);
    pairing.state   = DOS64_BLUETOOTH_PAIRING_FAILED;
    pairing.failure = pairing.cancelled ? DOS64_BLUETOOTH_FAILURE_CANCELLED : failure;
    pairing.reason  = reason;
    klog("bluetooth", "pairing with %s failed: failure %u, reason %02x", text, pairing.failure, reason);
    let_go_later();
}

/** What an HCI error code that ended a BR/EDR pairing tells. */
static uint8_t hci_failure(uint8_t status)
{
    switch(status)
    {
        case HCI_ERROR_AUTHENTICATION_FAILURE:
        case HCI_ERROR_KEY_MISSING:
            return DOS64_BLUETOOTH_FAILURE_AUTHENTICATION;
        case HCI_ERROR_CONNECTION_TIMEOUT:
        case 0x22:  // LMP Response Timeout.
            return DOS64_BLUETOOTH_FAILURE_TIMEOUT;
        case HCI_ERROR_PAIRING_NOT_ALLOWED:
        case 0x29:  // Pairing with Unit Key Not Supported.
        case 0x37:  // Simple Pairing Not Supported by Host.
            return DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED;
        default:
            return DOS64_BLUETOOTH_FAILURE_REFUSED;
    }
}

/** What lepair.c's failure tells. */
static void smp_failed(uint32_t value)
{
    uint8_t code = (uint8_t)value;

    switch(value & 0xF00)
    {
        case LEPAIR_FAILED_TIMEOUT:
            failed(DOS64_BLUETOOTH_FAILURE_TIMEOUT, 0);
            return;
        case LEPAIR_FAILED_ENCRYPTION:
            failed(DOS64_BLUETOOTH_FAILURE_AUTHENTICATION, code);
            return;
        default:
            break;
    }

    switch(code)
    {
        case SMP_ERR_CONFIRM_VALUE_FAILED:
        case SMP_ERR_DHKEY_CHECK_FAILED:
            failed(DOS64_BLUETOOTH_FAILURE_AUTHENTICATION, code);
            break;
        case SMP_ERR_OOB_NOT_AVAILABLE:
        case SMP_ERR_AUTH_REQUIREMENTS:
        case SMP_ERR_PAIRING_NOT_SUPPORTED:
        case SMP_ERR_ENCRYPTION_KEY_SIZE:
        case SMP_ERR_COMMAND_NOT_SUPPORTED:
            failed(DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED, code);
            break;
        default:
            // The peer's reason, or DOS64's own when the peer broke the protocol: not a mismatch, which has its codes.
            failed(value & LEPAIR_FAILED_PEER ? DOS64_BLUETOOTH_FAILURE_REFUSED : DOS64_BLUETOOTH_FAILURE_PROTOCOL,
                   code);
            break;
    }
}

// ----- LE: SMP on the fixed channel, as the central (lepair.c) or the peripheral (leresp.c)

static bool le_active(void) { return pairing.responder ? leresp_active(&pairing.resp) : lepair_active(&pairing.smp); }

/** The session's end, as the connection or the channel went: nothing more is sent. */
static void le_stop(void)
{
    if(!le_active()) return;

    if(pairing.responder)
        pairing.resp.state = LERESP_FAILED;
    else
        pairing.smp.state = LEPAIR_FAILED;
}

static void le_confirm(uint64_t now, bool yes)
{
    if(pairing.responder)
        leresp_confirm(&pairing.resp, now, yes);
    else
        lepair_confirm(&pairing.smp, now, yes);
}

static void le_passkey(uint64_t now, uint32_t passkey)
{
    if(pairing.responder)
        leresp_passkey(&pairing.resp, now, passkey);
    else
        lepair_passkey(&pairing.smp, now, passkey);
}

static void le_cancel(uint8_t reason)
{
    if(pairing.responder)
        leresp_cancel(&pairing.resp, reason);
    else
        lepair_cancel(&pairing.smp, reason);
}

static void le_encrypted(uint64_t now, uint8_t status, bool on)
{
    if(pairing.responder)
        leresp_encrypted(&pairing.resp, now, status, on);
    else
        lepair_encrypted(&pairing.smp, now, status, on);
}

static const bt_bond *le_bond(void) { return pairing.responder ? &pairing.resp.bond : &pairing.smp.bond; }

static bool le_bonding(void) { return pairing.responder ? pairing.resp.pairing.bonding : pairing.smp.pairing.bonding; }

static void smp_send(void *context, const uint8_t *pdu, size_t length)
{
    (void)context;

    int status = bt_l2cap_send(pairing.link, L2CAP_CID_SMP, pdu, length);

    if(status) klog("bluetooth", "link %u: an SMP command could not be sent (%d)", pairing.link, status);
}

/** Encrypts an LE connection with a key: LE Enable Encryption. */
static bool le_encrypt(uint32_t link, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8])
{
    bt_link_info info;
    controller  *c;
    uint8_t      parameters[28];

    if(!bt_link_info_get(link, &info) || !(c = bt_controller_at((uint64_t)info.controller))) return false;

    hci_le_enable_encryption(parameters, info.handle, rand, ediv, ltk);

    bool queued = bt_queue_command(c, HCI_LE_ENABLE_ENCRYPTION, parameters, sizeof(parameters), 0);

    base_memset(parameters, 0, sizeof(parameters));
    return queued;
}

static void smp_encrypt(void *context, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8])
{
    (void)context;
    pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;

    if(!le_encrypt(pairing.link, ltk, ediv, rand)) lepair_encrypted(&pairing.smp, timer_ticks(), 0xFF, false);
}

/** Keeps an LE pairing's keys. */
static void le_keep(void)
{
    controller *c = pairing_controller();

    if(!c) return;

    const bt_bond *keys = le_bond();

    // Known by its identity address, which a resolvable private address is not.
    bool           identity = (keys->keys & BT_BOND_IDENTITY) != 0;
    const uint8_t *address  = identity ? keys->identity : pairing.address;
    bool           random   = identity ? keys->identity_random : pairing.type == BT_ADDRESS_LE_RANDOM;

    // A bond kept by the address it had: the new one replaces it.
    int old = bond_of(c, pairing.address);

    if(old >= 0 && !base_memcmp(bonds[old].controller, c->address, 6)) remove_bond(old);

    bt_bond *b = bond_for(c, address, random);

    base_memcpy(b->address, address, 6);
    b->random = random;
    base_strlcpy(b->name, pairing.name, sizeof(b->name));
    b->kind = pairing.kind;
    b->keys = (uint8_t)((b->keys & BT_BOND_LINK_KEY) | keys->keys);

    if(keys->keys & BT_BOND_LTK)
    {
        base_memcpy(b->ltk, keys->ltk, 16);
        b->ediv = keys->ediv;
        base_memcpy(b->rand, keys->rand, 8);
        b->key_size  = keys->key_size;
        b->ltk_flags = keys->ltk_flags;
    }

    if(keys->keys & BT_BOND_IRK) base_memcpy(b->irk, keys->irk, 16);

    if(identity)
    {
        base_memcpy(b->identity, keys->identity, 6);
        b->identity_random = keys->identity_random;
    }

    request_save();
}

static void smp_event(void *context, int what, uint32_t value)
{
    (void)context;
    pairing.deadline = timer_ticks() + PAIRING_PATIENCE;

    switch(what)
    {
        case LEPAIR_EVENT_COMPARE:
            pairing.value = value;
            pairing.state = DOS64_BLUETOOTH_PAIRING_COMPARE;

            if(!pairing.interactive) le_confirm(timer_ticks(), true);

            break;
        case LEPAIR_EVENT_DISPLAY:
            pairing.value = value;
            pairing.keys  = 0;
            pairing.state = DOS64_BLUETOOTH_PAIRING_DISPLAY;
            break;
        case LEPAIR_EVENT_ENTER:
            pairing.state = DOS64_BLUETOOTH_PAIRING_ENTER;

            if(!pairing.interactive) le_cancel(SMP_ERR_PASSKEY_ENTRY_FAILED);

            break;
        case LEPAIR_EVENT_KEYPRESS:
            if(value == SMP_KEYPRESS_ENTERED && pairing.keys < 6)
                pairing.keys++;
            else if(value == SMP_KEYPRESS_ERASED && pairing.keys)
                pairing.keys--;
            else if(value == SMP_KEYPRESS_CLEARED)
                pairing.keys = 0;

            break;
        case LEPAIR_EVENT_DONE:
            if(le_bonding()) le_keep();

            finish((uint8_t)((le_bond()->ltk_flags & BT_LTK_AUTHENTICATED ? DOS64_BLUETOOTH_PAIRED_AUTHENTICATED : 0) |
                             (le_bond()->ltk_flags & BT_LTK_SECURE ? DOS64_BLUETOOTH_PAIRED_SECURE : 0)));
            break;
        case LEPAIR_EVENT_FAILED:
            smp_failed(value);
            break;
        default:
            break;
    }
}

static void kernel_random(void *context, uint8_t *out, size_t length)
{
    (void)context;
    random_bytes(out, length);
}

static const lepair_ops smp_ops = {
    .send = smp_send, .encrypt = smp_encrypt, .event = smp_event, .random = kernel_random};

/** Starts LE's pairing on the connection, as its central. */
static void le_start(void)
{
    bt_link_info info;
    controller  *c = pairing_controller();

    if(!c || !bt_link_info_get(pairing.link, &info))
    {
        failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
        return;
    }

    if(!info.central)
    {
        // DOS64 pairs as the central; a device that connected to DOS64 asks with a Security Request.
        failed(DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED, 0);
        return;
    }

    // DOS64 has a keyboard and a display when a user answers: Numeric Comparison with phones, the passkey shown to a
    // keyboard, typed from a device that shows one. Its address is its public one.
    smp_features request = {
        .io   = pairing.interactive ? SMP_IO_KEYBOARD_DISPLAY : SMP_IO_NO_INPUT_OUTPUT,
        .oob  = 0,
        .auth = (uint8_t)(SMP_AUTH_BONDING | SMP_AUTH_SC | SMP_AUTH_CT2 | (pairing.interactive ? SMP_AUTH_MITM : 0)),
        .key_size  = SMP_KEY_SIZE_MAX,
        .init_dist = 0,
        .resp_dist = SMP_DIST_ENC | SMP_DIST_ID,
    };

    pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;
    lepair_init(&pairing.smp, &smp_ops, NULL, c->address, false, info.address,
                info.address_type == BT_ADDRESS_LE_RANDOM);
    lepair_start(&pairing.smp, timer_ticks(), &request);
}

/** Starts pairing an LE connection DOS64 did not ask to pair, as its peripheral's Security Request asks. */
static void le_requested(uint32_t link, const bt_link_info *info)
{
    controller *c = bt_controller_at((uint64_t)info->controller);

    if(!c) return;

    pairing = (pairing_state){.state      = DOS64_BLUETOOTH_PAIRING_CONNECTING,
                              .slot       = (int)(c - bt_controllers),
                              .generation = c->generation,
                              .le         = true,
                              .link       = link,
                              .type       = info->address_type};
    base_memcpy(pairing.address, info->address, 6);

    int known = bt_table_find(&c->table, info->address, info->address_type == BT_ADDRESS_LE_RANDOM);

    if(known >= 0)
    {
        base_strlcpy(pairing.name, c->table.devices[known].name, sizeof(pairing.name));
        pairing.kind = c->table.devices[known].kind;
    }

    pairing.deadline = timer_ticks() + PAIRING_PATIENCE;
    start_timer();
    le_start();
}

/** Starts LE's pairing a central asked for with its Pairing Request, DOS64 its responder (leresp.c). */
static void le_responder(uint32_t link, const bt_link_info *info, const uint8_t *request, size_t length)
{
    controller *c = bt_controller_at((uint64_t)info->controller);
    char        text[18];

    if(!c) return;

    pairing = (pairing_state){.state       = DOS64_BLUETOOTH_PAIRING_WORKING,
                              .slot        = (int)(c - bt_controllers),
                              .generation  = c->generation,
                              .le          = true,
                              .incoming    = true,
                              .responder   = true,
                              .interactive = true,
                              .link        = link,
                              .type        = info->address_type};
    base_memcpy(pairing.address, info->address, 6);

    int known = bt_table_find(&c->table, info->address, info->address_type == BT_ADDRESS_LE_RANDOM);

    if(known >= 0)
    {
        base_strlcpy(pairing.name, c->table.devices[known].name, sizeof(pairing.name));
        pairing.kind = c->table.devices[known].kind;
    }

    address_text(info->address, text);
    klog("bluetooth", "%s: %s asks to pair (LE)", c->name, text);
    pairing.deadline = timer_ticks() + PAIRING_PATIENCE;
    start_timer();

    // As the central: a keyboard and a display, MITM protection, Secure Connections; the central's identity is asked
    // for, DOS64's LTK (legacy pairing) and identity given. Legacy pairing's LTK of the central is not asked for: one
    // LTK is kept, DOS64's, which the central encrypts with when DOS64 is its peripheral.
    smp_features own = {
        .io        = SMP_IO_KEYBOARD_DISPLAY,
        .oob       = 0,
        .auth      = SMP_AUTH_BONDING | SMP_AUTH_SC | SMP_AUTH_CT2 | SMP_AUTH_MITM,
        .key_size  = SMP_KEY_SIZE_MAX,
        .init_dist = SMP_DIST_ID,
        .resp_dist = SMP_DIST_ENC | SMP_DIST_ID,
    };

    leresp_init(&pairing.resp, &smp_ops, NULL, c->address, false, info->address,
                info->address_type == BT_ADDRESS_LE_RANDOM);
    leresp_start(&pairing.resp, timer_ticks(), &own, request, length);
}

static void smp_opened(void *context, uint32_t link, uint16_t cid)
{
    (void)context;
    (void)link;
    (void)cid;
}

static void smp_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)cid;
    (void)reason;

    if(!pairing.le || pairing.link != link) return;

    le_stop();
    failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
}

static void smp_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    (void)context;
    (void)cid;

    if(!length) return;

    // The commands that carry no key, logged whole, so that a device that will not pair says why: its features in a
    // Pairing Request or Response, its reason in a Pairing Failed, what it asks for in a Security Request.
    if(data[0] == SMP_PAIRING_REQUEST || data[0] == SMP_PAIRING_RESPONSE || data[0] == SMP_PAIRING_FAILED ||
       data[0] == SMP_SECURITY_REQUEST)
    {
        char text[3 * 8 + 1];

        for(size_t i = 0; i < length && i < 8; i++) base_snprintf(text + 3 * i, 4, "%02x ", data[i]);

        klog("bluetooth", "link %u: SMP %s", link, text);
    }

    if(pairing.le && pairing.link == link && le_active())
    {
        if(pairing.responder)
            leresp_receive(&pairing.resp, timer_ticks(), data, length);
        else
            lepair_receive(&pairing.smp, timer_ticks(), data, length);

        return;
    }

    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return;

    controller *c = bt_controller_at((uint64_t)info.controller);

    if(!c) return;

    if(data[0] == SMP_SECURITY_REQUEST && info.central)
    {
        // A paired device asks for encryption: its keys; another for pairing, which needs nobody to answer.
        int i = bond_of(c, info.address);

        if(i >= 0 && (bonds[i].keys & BT_BOND_LTK) && !(bonds[i].ltk_flags & BT_LTK_PERIPHERAL))
        {
            le_encrypt(link, bonds[i].ltk, bonds[i].ediv, bonds[i].rand);
            return;
        }

        if(!pairing_active())
        {
            le_requested(link, &info);
            return;
        }
    }

    // A central that connected to DOS64's advertising pairs, while DOS64 is visible and a user answers (D387).
    if(data[0] == SMP_PAIRING_REQUEST && !info.central && !pairing_active() && bt_visible_user(c))
    {
        le_responder(link, &info, data, length);
        return;
    }

    // Otherwise, as DOS64 does not pair with a device nobody asked it to, a Pairing Request is refused (3.5.5).
    if(data[0] == SMP_PAIRING_REQUEST || data[0] == SMP_SECURITY_REQUEST)
    {
        const uint8_t refused[] = {SMP_PAIRING_FAILED, SMP_ERR_PAIRING_NOT_SUPPORTED};

        bt_l2cap_send(link, L2CAP_CID_SMP, refused, sizeof(refused));
    }
}

static const bt_channel_ops smp_channel = {.opened = smp_opened, .closed = smp_closed, .received = smp_received};

// ----- BR/EDR: Secure Simple Pairing through the controller

static void bredr_start(controller *c)
{
    bt_link_info info;
    uint8_t      parameters[2];

    if(!bt_link_info_get(pairing.link, &info))
    {
        failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
        return;
    }

    pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;
    parameters[0] = (uint8_t)info.handle;
    parameters[1] = (uint8_t)(info.handle >> 8);

    if(!bt_queue_command(c, HCI_AUTHENTICATION_REQUESTED, parameters, 2, 0))
        failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, HCI_ERROR_LIMITED_RESOURCES);
}

/** Whether a BR/EDR event of @p address is the pairing's. */
static bool bredr_ours(const controller *c, const uint8_t address[6])
{ return pairing_active() && !pairing.le && pairing_controller() == c && !base_memcmp(pairing.address, address, 6); }

static void reply(controller *c, uint16_t opcode, const void *parameters, uint8_t length)
{
    if(!bt_queue_command(c, opcode, parameters, length, 0))
        klog("bluetooth", "%s: the answer %04x could not be queued", c->name, opcode);
}

/** A BR/EDR connection whose authentication worked: encrypted. */
static void bredr_encrypt(controller *c, uint16_t handle)
{
    uint8_t parameters[3];

    hci_handle_byte(parameters, handle, 1);
    reply(c, HCI_SET_CONNECTION_ENCRYPTION, parameters, sizeof(parameters));
}

static void link_key_notification(controller *c, const hci_pairing *e)
{
    bool ours = bredr_ours(c, e->address);
    int  i    = bond_of(c, e->address);

    // A device that is not being paired changes the key of its bond only.
    if(!ours && i < 0) return;

    bt_bond *b = bond_for(c, e->address, false);

    base_memcpy(b->link_key, e->key, 16);
    b->link_key_type = e->key_type;
    b->keys |= BT_BOND_LINK_KEY;

    if(ours)
    {
        base_strlcpy(b->name, pairing.name, sizeof(b->name));
        b->kind = pairing.kind;
        pairing.flags =
            (uint8_t)((e->key_type == HCI_LINK_KEY_AUTHENTICATED || e->key_type == HCI_LINK_KEY_AUTHENTICATED_SC
                           ? DOS64_BLUETOOTH_PAIRED_AUTHENTICATED
                           : 0) |
                      (e->key_type == HCI_LINK_KEY_UNAUTHENTICATED_SC || e->key_type == HCI_LINK_KEY_AUTHENTICATED_SC
                           ? DOS64_BLUETOOTH_PAIRED_SECURE
                           : 0));
    }

    request_save();

    // A device that started the pairing encrypts the link when it wishes: paired once the key is kept, and asked for
    // its name when it has none.
    if(ours && pairing.incoming)
    {
        finish(pairing.flags);
        bt_listen_link_up(pairing.link);
    }
}

static void encryption_changed(controller *c, const hci_pairing *e)
{
    uint32_t     link = bt_link_by_handle(c, e->handle);
    secure_link *s    = link ? secure_of(link, true) : NULL;
    bool         on   = !e->status && (e->code == HCI_EV_ENCRYPTION_KEY_REFRESH || e->encryption);

    if(!link) return;

    if(s && !e->status) s->encrypted = on;

    klog("bluetooth", "%s: link %u: %s (status %02x)", c->name, link, on ? "encrypted" : "not encrypted", e->status);

    // The profiles that wait for it: HID reads its record and its reports only then.
    if(on) bt_hid_secured(link);

    if(!pairing_active() || pairing.link != link)
    {
        if(e->status == HCI_ERROR_KEY_MISSING)
            klog("bluetooth", "%s: link %u: the device lost its keys: it must be paired again", c->name, link);

        return;
    }

    if(pairing.le)
    {
        le_encrypted(timer_ticks(), e->status, on);
        return;
    }

    if(on)
        finish(pairing.flags);
    else
        failed(hci_failure(e->status), e->status);
}

/**
 * A device that is not being paired starts Secure Simple Pairing with DOS64 (D387): taken as the pairing when DOS64 is
 * visible, a user answers and no other pairing goes on, then answered as one DOS64 started.
 */
static bool bredr_incoming(controller *c, const hci_pairing *e)
{
    switch(e->code)
    {
        case HCI_EV_IO_CAPABILITY_RESPONSE:
        case HCI_EV_IO_CAPABILITY_REQUEST:
        case HCI_EV_USER_CONFIRMATION_REQUEST:
        case HCI_EV_USER_PASSKEY_REQUEST:
        case HCI_EV_USER_PASSKEY_NOTIFICATION:
            break;
        default:
            return false;
    }

    uint32_t link = bt_link_by_address(c, e->address, false);

    if(pairing_active() || !link || !bt_visible_user(c)) return false;

    char text[18];

    pairing = (pairing_state){.state       = DOS64_BLUETOOTH_PAIRING_WORKING,
                              .slot        = (int)(c - bt_controllers),
                              .generation  = c->generation,
                              .type        = BT_ADDRESS_BREDR,
                              .incoming    = true,
                              .interactive = true,
                              .link        = link,
                              .deadline    = timer_ticks() + PAIRING_PATIENCE};
    base_memcpy(pairing.address, e->address, 6);

    uint64_t flags = cpu_save_flags_and_disable();
    int      known = bt_table_find(&c->table, e->address, false);

    if(known >= 0)
    {
        base_strlcpy(pairing.name, c->table.devices[known].name, sizeof(pairing.name));
        pairing.kind = c->table.devices[known].kind;
    }

    cpu_restore_flags(flags);

    if(pairing.kind == DOS64_BLUETOOTH_KIND_UNKNOWN) pairing.kind = bt_visible_kind(c, e->address);

    address_text(e->address, text);
    klog("bluetooth", "%s: %s asks to pair (BR/EDR)", c->name, text);
    start_timer();
    return true;
}

/**
 * DOS64 as an LE peripheral: the key the controller's LTK request asks for, of a bond paired with Secure Connections
 * (its LTK serves both roles) or of one whose LTK DOS64 gave as the peripheral, its EDIV and Rand those asked for.
 */
static bool peripheral_key(controller *c, uint32_t link, uint16_t ediv, const uint8_t rand[8], uint8_t ltk[16])
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info) || !info.le || info.central) return false;

    int i = bond_of(c, info.address);

    if(i < 0 || !(bonds[i].keys & BT_BOND_LTK) || !(bonds[i].ltk_flags & (BT_LTK_SECURE | BT_LTK_PERIPHERAL)) ||
       bonds[i].ediv != ediv || base_memcmp(bonds[i].rand, rand, 8))
        return false;

    base_memcpy(ltk, bonds[i].ltk, 16);
    return true;
}

void bt_security_event(controller *c, const uint8_t *event, size_t length)
{
    hci_pairing e;
    uint8_t     p[32];

    if(!hci_pairing_event(event, length, &e)) return;

    bool ours = bredr_ours(c, e.address) || bredr_incoming(c, &e);

    if(ours) pairing.deadline = timer_ticks() + PAIRING_PATIENCE;

    switch(e.code)
    {
        case HCI_EV_LINK_KEY_REQUEST:
        {
            // A device being paired gets a new key; a paired one its own.
            int i = ours ? -1 : bond_of(c, e.address);

            if(i >= 0 && (bonds[i].keys & BT_BOND_LINK_KEY))
                reply(c, HCI_LINK_KEY_REQUEST_REPLY, p, (uint8_t)hci_link_key_reply(p, e.address, bonds[i].link_key));
            else
                reply(c, HCI_LINK_KEY_REQUEST_NEGATIVE_REPLY, e.address, 6);

            base_memset(p, 0, sizeof(p));
            break;
        }
        case HCI_EV_PIN_CODE_REQUEST:
            // Legacy pairing's PIN codes are refused: Secure Simple Pairing only.
            reply(c, HCI_PIN_CODE_REQUEST_NEGATIVE_REPLY, e.address, 6);

            if(ours) failed(DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED, HCI_ERROR_PAIRING_NOT_ALLOWED);

            break;
        case HCI_EV_IO_CAPABILITY_REQUEST:
            if(ours)
            {
                // DisplayYesNo when a user answers, asking for MITM protection and general bonding; Just Works is
                // still taken from a device that can do nothing else.
                uint8_t io   = pairing.interactive ? HCI_IO_DISPLAY_YES_NO : HCI_IO_NO_INPUT_OUTPUT;
                uint8_t auth = (uint8_t)(HCI_AUTH_GENERAL | (pairing.interactive ? HCI_AUTH_MITM : 0));

                reply(c, HCI_IO_CAPABILITY_REQUEST_REPLY, p, (uint8_t)hci_io_capability_reply(p, e.address, io, auth));
            }
            else
                reply(c, HCI_IO_CAPABILITY_NEGATIVE_REPLY, p,
                      (uint8_t)hci_address_reason(p, e.address, HCI_ERROR_PAIRING_NOT_ALLOWED));

            break;
        case HCI_EV_IO_CAPABILITY_RESPONSE:
            if(ours) pairing.peer_io = e.io;

            break;
        case HCI_EV_USER_CONFIRMATION_REQUEST:
            if(!ours)
                reply(c, HCI_USER_CONFIRMATION_NEGATIVE_REPLY, e.address, 6);
            else if(!pairing.interactive || pairing.peer_io == HCI_IO_NO_INPUT_OUTPUT)
            {
                // Just Works: nothing to compare.
                reply(c, HCI_USER_CONFIRMATION_REPLY, e.address, 6);
            }
            else
            {
                pairing.value = e.value % 1000000;
                pairing.state = DOS64_BLUETOOTH_PAIRING_COMPARE;
            }

            break;
        case HCI_EV_USER_PASSKEY_REQUEST:
            if(ours && pairing.interactive)
                pairing.state = DOS64_BLUETOOTH_PAIRING_ENTER;
            else
                reply(c, HCI_USER_PASSKEY_NEGATIVE_REPLY, e.address, 6);

            break;
        case HCI_EV_USER_PASSKEY_NOTIFICATION:
            if(ours)
            {
                pairing.value = e.value % 1000000;
                pairing.keys  = 0;
                pairing.state = DOS64_BLUETOOTH_PAIRING_DISPLAY;
            }

            break;
        case HCI_EV_KEYPRESS_NOTIFICATION:
            if(!ours) break;

            if(e.keypress == HCI_KEYPRESS_ENTERED && pairing.keys < 6)
                pairing.keys++;
            else if(e.keypress == HCI_KEYPRESS_ERASED && pairing.keys)
                pairing.keys--;
            else if(e.keypress == HCI_KEYPRESS_CLEARED)
                pairing.keys = 0;

            break;
        case HCI_EV_SIMPLE_PAIRING_COMPLETE:
            if(!ours) break;

            if(e.status)
                failed(hci_failure(e.status), e.status);
            else
                pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;

            break;
        case HCI_EV_LINK_KEY_NOTIFICATION:
            link_key_notification(c, &e);
            break;
        case HCI_EV_AUTHENTICATION_COMPLETE:
        {
            uint32_t link = bt_link_by_handle(c, e.handle);
            bool     mine = pairing_active() && !pairing.le && link && pairing.link == link;

            if(!e.status)
                bredr_encrypt(c, e.handle);
            else if(mine)
                failed(hci_failure(e.status), e.status);
            else if(e.status == HCI_ERROR_KEY_MISSING)
                klog("bluetooth", "%s: link %u: the device lost its keys: it must be paired again", c->name, link);

            break;
        }
        case HCI_EV_ENCRYPTION_CHANGE:
        case HCI_EV_ENCRYPTION_KEY_REFRESH:
            encryption_changed(c, &e);
            break;
        case HCI_LE_EV_LTK_REQUEST:
        {
            // DOS64 as the peripheral, which a central encrypts: the key of the pairing as its responder, or of the
            // bond; none otherwise.
            uint32_t link = bt_link_by_handle(c, e.handle);
            bool     have = false;

            p[0] = (uint8_t)e.handle;
            p[1] = (uint8_t)(e.handle >> 8);

            if(link && pairing_active() && pairing.responder && pairing.link == link)
                have = leresp_ltk(&pairing.resp, timer_ticks(), e.ediv, e.rand, p + 2);
            else if(link)
                have = peripheral_key(c, link, e.ediv, e.rand, p + 2);

            if(have)
                reply(c, HCI_LE_LTK_REQUEST_REPLY, p, 18);
            else
            {
                // A central that still keeps an old pairing with DOS64, which DOS64 has forgotten, gives up here.
                klog("bluetooth", "%s: link %u asks to encrypt with a key DOS64 does not keep: refused", c->name, link);
                reply(c, HCI_LE_LTK_REQUEST_NEGATIVE_REPLY, p, 2);
            }

            base_memset(p, 0, sizeof(p));
            break;
        }
        default:
            break;
    }
}

bool bt_security_wants(const uint8_t *p, size_t length)
{
    if(length < 3) return false;

    switch(p[0])
    {
        case HCI_EV_AUTHENTICATION_COMPLETE:
        case HCI_EV_ENCRYPTION_CHANGE:
        case HCI_EV_PIN_CODE_REQUEST:
        case HCI_EV_LINK_KEY_REQUEST:
        case HCI_EV_LINK_KEY_NOTIFICATION:
        case HCI_EV_ENCRYPTION_KEY_REFRESH:
        case HCI_EV_IO_CAPABILITY_REQUEST:
        case HCI_EV_IO_CAPABILITY_RESPONSE:
        case HCI_EV_USER_CONFIRMATION_REQUEST:
        case HCI_EV_USER_PASSKEY_REQUEST:
        case HCI_EV_SIMPLE_PAIRING_COMPLETE:
        case HCI_EV_USER_PASSKEY_NOTIFICATION:
        case HCI_EV_KEYPRESS_NOTIFICATION:
            return true;
        case HCI_EV_LE_META:
            return p[2] == HCI_LE_EV_LTK_REQUEST;
        default:
            return false;
    }
}

// ----- Connections

static void pairing_connected(void *context, uint32_t link, int status)
{
    (void)context;

    if(!pairing_active() || pairing.link != link) return;

    if(status)
    {
        pairing.link = 0;
        failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, (uint8_t)(status > 0 ? status : 0));
        return;
    }

    controller *c = pairing_controller();

    if(!c)
        failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
    else if(pairing.le)
        le_start();
    else
        bredr_start(c);
}

static void pairing_disconnected(void *context, uint32_t link, uint8_t reason)
{
    (void)context;
    (void)link;
    (void)reason;
}

static void connect_done(void *context, uint32_t link, int status)
{
    (void)context;

    if(status) klog("bluetooth", "link %u: connecting the paired device failed: %d", link, status);
}

/** The owner of the connections pairing and DOS64_SYS_BLUETOOTH_CONNECT make: nothing uses them but the keys. */
static const bt_link_ops pairing_link = {.connected = pairing_connected, .disconnected = pairing_disconnected};
static const bt_link_ops connect_link = {.connected = connect_done, .disconnected = pairing_disconnected};

void bt_security_link_up(uint32_t link)
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return;

    secure_of(link, true);

    controller *c = bt_controller_at((uint64_t)info.controller);
    int         i = c ? bond_of(c, info.address) : -1;

    // A central that connected to DOS64's advertising and is not paired is asked to pair, when a user answers (D387).
    if(info.incoming && info.le && !info.central && c && i < 0 && !pairing_active() && bt_visible_user(c))
    {
        const uint8_t request[] = {SMP_SECURITY_REQUEST, SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC};

        klog("bluetooth", "%s: link %u: asking the central to pair", c->name, link);
        bt_l2cap_send(link, L2CAP_CID_SMP, request, sizeof(request));
    }

    // The pairing's own connection, and the devices that called DOS64, which ask for what they need.
    if((pairing_active() && pairing.link == link) || info.incoming) return;

    if(i < 0) return;

    char text[18];

    address_text(info.address, text);

    if(info.le && info.central && (bonds[i].keys & BT_BOND_LTK) && !(bonds[i].ltk_flags & BT_LTK_PERIPHERAL))
    {
        klog("bluetooth", "%s: link %u: %s is paired: encrypting with its LTK", c->name, link, text);
        le_encrypt(link, bonds[i].ltk, bonds[i].ediv, bonds[i].rand);
    }
    else if(!info.le && (bonds[i].keys & BT_BOND_LINK_KEY))
    {
        uint8_t parameters[2] = {(uint8_t)info.handle, (uint8_t)(info.handle >> 8)};

        klog("bluetooth", "%s: link %u: %s is paired: authenticating with its link key", c->name, link, text);
        reply(c, HCI_AUTHENTICATION_REQUESTED, parameters, 2);
    }
}

void bt_security_link_down(uint32_t link, uint8_t reason)
{
    secure_link *s = secure_of(link, false);

    if(s) *s = (secure_link){0};

    if(pairing.link != link) return;

    // Nothing more goes on SMP's channel, which went with the connection.
    pairing.link = 0;

    if(pairing.le) le_stop();

    failed(reason == HCI_ERROR_CONNECTION_TIMEOUT ? DOS64_BLUETOOTH_FAILURE_TIMEOUT
                                                  : DOS64_BLUETOOTH_FAILURE_CONNECTION,
           reason);
}

static void tick(void *unused)
{
    (void)unused;

    uint64_t now = timer_ticks();

    if(pairing_active())
    {
        if(!pairing_controller())
            failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
        else if(pairing.le && le_active())
        {
            if(pairing.responder)
                leresp_tick(&pairing.resp, now);
            else
                lepair_tick(&pairing.smp, now);
        }
        else if(now >= pairing.deadline && pairing.state != DOS64_BLUETOOTH_PAIRING_CONNECTING)
            failed(DOS64_BLUETOOTH_FAILURE_TIMEOUT, 0);
    }

    if(pairing.let_go && now >= pairing.let_go)
    {
        // A HID device paired is kept: its profile took the connection.
        if(pairing.link && bt_hid_holds(pairing.link))
            pairing.let_go = now + LET_GO_MS;
        else
        {
            pairing.let_go = 0;

            if(pairing.link) bt_disconnect(pairing.link, HCI_ERROR_REMOTE_USER);
        }
    }

    if(!pairing_active() && !pairing.let_go && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

static void start_timer(void)
{
    if(timer >= 0) return;

    timer = dos64k_timer_add(TICK_MS, tick, NULL);

    if(timer < 0)
    {
        klog("bluetooth", "no timer for pairing (error %d)", -timer);
        timer = -1;
    }
}

void bt_security_start(controller *c)
{
    const uint8_t on = 1;

    // Secure Simple Pairing, and Secure Connections where the controller has them: the controller pairs with P-256.
    if(c->bredr && HCI_FEATURE_SSP(c->features))
    {
        bt_command_ok(c, "turning Secure Simple Pairing on", HCI_WRITE_SIMPLE_PAIRING_MODE, &on, 1, NULL, 0);

        if(HCI_COMMANDS_WRITE_SECURE_CONNECTIONS_HOST(c->commands))
            bt_command_ok(c, "turning Secure Connections on", HCI_WRITE_SECURE_CONNECTIONS_HOST, &on, 1, NULL, 0);
    }

    // The keys are read at the next safe point: this is deferred work, which may run in a file system's wait.
    if(!keys_loaded && !load_queued) load_queued = work_defer_safe(load_work, NULL);

    // A pairing of the controller ends as it starts again.
    if(pairing_active() && pairing.slot == (int)(c - bt_controllers)) failed(DOS64_BLUETOOTH_FAILURE_CONNECTION, 0);
}

// ----- The devices' list

static bool connected_to(int index, const uint8_t address[6], bool le, const bt_bond *bond, bool *encrypted)
{
    uint32_t ids[SECURE_LINKS];
    int      n = bt_links(index, ids, SECURE_LINKS);

    for(int i = 0; i < n; i++)
    {
        bt_link_info info;

        if(!bt_link_info_get(ids[i], &info) || info.le != le) continue;

        bool same = !base_memcmp(info.address, address, 6);

        // An LE device that changes its address is the bond its IRK resolves.
        if(!same && bond && le && (bond->keys & BT_BOND_IRK) && bt_address_resolvable(info.address))
            same = bt_keys_resolve(bond, 1, NULL, info.address) == 0;

        if(same)
        {
            secure_link *s = secure_of(ids[i], false);

            *encrypted = s && s->encrypted;
            return true;
        }
    }

    return false;
}

uint16_t bt_security_flags(controller *c, const bt_device *d)
{
    int            index     = bt_controller_index(c);
    int            i         = bond_of(c, d->address);
    const bt_bond *b         = i >= 0 ? &bonds[i] : NULL;
    bool           encrypted = false, connected = false;
    uint16_t       flags = DOS64_BLUETOOTH_DEVICE_HEARD;

    if(b) flags |= DOS64_BLUETOOTH_DEVICE_PAIRED;

    if(d->flags & DOS64_BLUETOOTH_DEVICE_BREDR) connected = connected_to(index, d->address, false, b, &encrypted);

    if(!connected && (d->flags & DOS64_BLUETOOTH_DEVICE_LE))
        connected = connected_to(index, d->address, true, b, &encrypted);

    if(connected) flags |= DOS64_BLUETOOTH_DEVICE_CONNECTED;
    if(encrypted) flags |= DOS64_BLUETOOTH_DEVICE_ENCRYPTED;

    return flags;
}

bool bt_security_identity(controller *c, const bt_device *d, uint8_t address[6], bool *random)
{
    int i = bond_of(c, d->address);

    if(i < 0 || !(bonds[i].keys & BT_BOND_IDENTITY)) return false;

    base_memcpy(address, bonds[i].identity, 6);
    *random = bonds[i].identity_random;
    return true;
}

int bt_security_unheard(controller *c, const bt_table *heard, dos64_bluetooth_device *out, int max)
{
    int index = bt_controller_index(c), n = 0;

    for(int i = 0; i < bond_count && n < max; i++)
    {
        const bt_bond *b = &bonds[i];

        if(base_memcmp(b->controller, c->address, 6)) continue;

        // Heard under its own address, or under an address its IRK resolves.
        bool found = bt_table_find(heard, b->address, b->random) >= 0;

        for(int k = 0; k < heard->count && !found; k++)
            if(heard->devices[k].random && (b->keys & BT_BOND_IRK) && bt_address_resolvable(heard->devices[k].address))
                found = bt_keys_resolve(b, 1, NULL, heard->devices[k].address) == 0;

        if(found) continue;

        bool     le        = (b->keys & (BT_BOND_LTK | BT_BOND_IRK)) != 0;
        bool     bredr     = (b->keys & BT_BOND_LINK_KEY) != 0;
        bool     encrypted = false;
        uint16_t flags =
            (uint16_t)(DOS64_BLUETOOTH_DEVICE_PAIRED | (bredr ? DOS64_BLUETOOTH_DEVICE_BREDR : 0) |
                       (le ? DOS64_BLUETOOTH_DEVICE_LE : 0) | (b->random ? DOS64_BLUETOOTH_DEVICE_RANDOM : 0) |
                       (b->name[0] ? DOS64_BLUETOOTH_DEVICE_NAME | DOS64_BLUETOOTH_DEVICE_FULL_NAME : 0));

        if((bredr && connected_to(index, b->address, false, b, &encrypted)) ||
           (le && connected_to(index, b->address, true, b, &encrypted)))
            flags |= (uint16_t)(DOS64_BLUETOOTH_DEVICE_CONNECTED | (encrypted ? DOS64_BLUETOOTH_DEVICE_ENCRYPTED : 0));

        out[n] = (dos64_bluetooth_device){.kind = b->kind, .signal = DOS64_BLUETOOTH_NO_SIGNAL, .flags = flags};

        for(int k = 0; k < 6; k++) out[n].address[k] = b->address[5 - k];

        base_strlcpy(out[n].name, b->name, sizeof(out[n].name));
        n++;
    }

    return n;
}

// ----- What the other files ask of the bonds

const bt_bond *bt_security_bonds(int *count, uint32_t *changed)
{
    *count = bond_count;

    if(changed) *changed = changes;

    return bonds;
}

bool bt_security_bond(const controller *c, const uint8_t address[6], bt_bond *out)
{
    int i = bond_of(c, address);

    if(i < 0) return false;

    if(out) *out = bonds[i];

    return true;
}

bool bt_security_pairing_on(uint32_t link) { return link && pairing_active() && pairing.link == link; }

bool bt_security_encrypted(uint32_t link)
{
    secure_link *s = secure_of(link, false);

    return s && s->encrypted;
}

void bt_security_describe(const controller *c, const uint8_t address[6], const char *name, uint8_t kind)
{
    int i = bond_of(c, address);

    if(i < 0) return;

    bool changed = false;
    char text[18];

    address_text(bonds[i].address, text);

    if(name && name[0] && !bonds[i].name[0])
    {
        base_strlcpy(bonds[i].name, name, sizeof(bonds[i].name));
        klog("bluetooth", "%s: %s is %s", c->name, text, bonds[i].name);
        changed = true;
    }

    if(kind != DOS64_BLUETOOTH_KIND_UNKNOWN && bonds[i].kind == DOS64_BLUETOOTH_KIND_UNKNOWN)
    {
        bonds[i].kind = kind;
        klog("bluetooth", "%s: %s is a device of kind %s", c->name, text, bt_kind_name(kind));
        changed = true;
    }

    if(changed) request_save();
}

// ----- System calls

/** Reads a program's address: in HCI's order in @p address, with its BT_ADDRESS_* or DOS64_BLUETOOTH_ADDRESS_ANY. */
static int64_t read_address(uint64_t pointer, uint8_t address[6], uint8_t *type)
{
    dos64_bluetooth_address a;
    int64_t                 status = user_read(&a, (const void *)pointer, sizeof(a));

    if(status < 0) return status;

    for(int i = 0; i < 6; i++) address[i] = a.address[5 - i];

    switch(a.type)
    {
        case DOS64_BLUETOOTH_ADDRESS_ANY:
            *type = 0xFF;
            break;
        case DOS64_BLUETOOTH_ADDRESS_BREDR:
            *type = BT_ADDRESS_BREDR;
            break;
        case DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC:
            *type = BT_ADDRESS_LE_PUBLIC;
            break;
        case DOS64_BLUETOOTH_ADDRESS_LE_RANDOM:
            *type = BT_ADDRESS_LE_RANDOM;
            break;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }

    return 0;
}

/** The controller a program names, on: NULL with @p error set otherwise. */
static controller *controller_on(uint64_t index, int64_t *error)
{
    controller *c = bt_controller_at(index);

    *error = !c                               ? SYSCALL_ERROR(DOS64_E_NO_MORE_FILES)
             : c->state != DOS64_BLUETOOTH_ON ? SYSCALL_ERROR(DOS64_E_NOT_READY)
                                              : 0;
    return *error ? NULL : c;
}

/** How to reach a device a program named with DOS64_BLUETOOTH_ADDRESS_ANY: as it was heard, or as it was paired. */
static uint8_t type_of(controller *c, const uint8_t address[6])
{
    uint64_t flags = cpu_save_flags_and_disable();
    int      plain = bt_table_find(&c->table, address, false);
    int      rnd   = bt_table_find(&c->table, address, true);
    uint8_t  type  = 0xFF;

    if(plain >= 0)
        type = c->table.devices[plain].flags & DOS64_BLUETOOTH_DEVICE_BREDR ? BT_ADDRESS_BREDR : BT_ADDRESS_LE_PUBLIC;
    else if(rnd >= 0)
        type = BT_ADDRESS_LE_RANDOM;

    cpu_restore_flags(flags);

    if(type != 0xFF) return type;

    int i = bond_of(c, address);

    if(i >= 0 && !(bonds[i].keys & BT_BOND_LINK_KEY))
        return bonds[i].random ? BT_ADDRESS_LE_RANDOM : BT_ADDRESS_LE_PUBLIC;

    return c->bredr ? BT_ADDRESS_BREDR : BT_ADDRESS_LE_PUBLIC;
}

static int64_t sys_pair(syscall_frame *frame)
{
    int64_t     error;
    uint8_t     address[6], type;
    controller *c = controller_on(SYSCALL_ARG0(frame), &error);

    bt_security_load();

    if(!c) return error;
    if((error = read_address(SYSCALL_ARG1(frame), address, &type)) < 0) return error;
    if(pairing_active()) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(type == 0xFF) type = type_of(c, address);

    if(type == BT_ADDRESS_BREDR ? !c->bredr : !c->le) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    pairing = (pairing_state){.state       = DOS64_BLUETOOTH_PAIRING_CONNECTING,
                              .slot        = (int)(c - bt_controllers),
                              .generation  = c->generation,
                              .type        = type,
                              .le          = type != BT_ADDRESS_BREDR,
                              .interactive = (SYSCALL_ARG2(frame) & DOS64_BLUETOOTH_PAIR_INTERACTIVE) != 0,
                              .deadline    = timer_ticks() + PAIRING_PATIENCE};
    base_memcpy(pairing.address, address, 6);

    uint64_t flags = cpu_save_flags_and_disable();
    int      known = bt_table_find(&c->table, address, type == BT_ADDRESS_LE_RANDOM);

    if(known >= 0)
    {
        base_strlcpy(pairing.name, c->table.devices[known].name, sizeof(pairing.name));
        pairing.kind = c->table.devices[known].kind;
    }

    cpu_restore_flags(flags);

    char text[18];

    address_text(address, text);
    klog("bluetooth", "%s: pairing with %s (%s, %s)", c->name, text, pairing.le ? "LE" : "BR/EDR",
         pairing.interactive ? "a user answers" : "nobody answers");
    start_timer();

    // Connected already: paired on that connection.
    uint32_t     link = bt_link_by_address(c, address, pairing.le);
    bt_link_info info;

    if(link && bt_link_info_get(link, &info))
    {
        pairing.link = link;

        if(pairing.le)
            le_start();
        else
            bredr_start(c);

        return 0;
    }

    // Being connected, or let go.
    if(link)
    {
        pairing.state = DOS64_BLUETOOTH_PAIRING_NONE;
        return SYSCALL_ERROR(DOS64_E_WOULD_BLOCK);
    }

    int status = bt_connect(bt_controller_index(c), address, type, &pairing_link, NULL, &pairing.link);

    if(status)
    {
        pairing.state = DOS64_BLUETOOTH_PAIRING_NONE;
        return SYSCALL_ERROR(-status);
    }

    pairing.made = true;
    return 0;
}

static int64_t sys_pairing(syscall_frame *frame)
{
    controller *c = bt_controller_at(SYSCALL_ARG0(frame));
    uint32_t    size;
    void       *to     = (void *)SYSCALL_ARG1(frame);
    int64_t     status = user_read(&size, to, sizeof(size));

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if(status < 0) return status;
    if(size < sizeof(dos64_bluetooth_pairing)) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    bool     mine    = pairing.state != DOS64_BLUETOOTH_PAIRING_NONE && pairing_controller() == c;
    uint64_t answer  = SYSCALL_ARG2(frame);
    uint32_t passkey = (uint32_t)SYSCALL_ARG3(frame);
    uint64_t now     = timer_ticks();
    uint8_t  p[10];

    if(mine && pairing_active() && answer != DOS64_BLUETOOTH_ANSWER_NONE)
    {
        pairing.deadline = now + PAIRING_PATIENCE;

        if(answer == DOS64_BLUETOOTH_ANSWER_YES && pairing.state == DOS64_BLUETOOTH_PAIRING_COMPARE)
        {
            pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;

            if(pairing.le)
                le_confirm(now, true);
            else
                reply(c, HCI_USER_CONFIRMATION_REPLY, pairing.address, 6);
        }
        else if(answer == DOS64_BLUETOOTH_ANSWER_PASSKEY && pairing.state == DOS64_BLUETOOTH_PAIRING_ENTER &&
                passkey <= 999999)
        {
            pairing.state = DOS64_BLUETOOTH_PAIRING_WORKING;

            if(pairing.le)
                le_passkey(now, passkey);
            else
                reply(c, HCI_USER_PASSKEY_REPLY, p, (uint8_t)hci_passkey_reply(p, pairing.address, passkey));
        }
        else if(answer == DOS64_BLUETOOTH_ANSWER_NO)
        {
            pairing.cancelled = true;

            if(pairing.le)
                le_cancel(pairing.state == DOS64_BLUETOOTH_PAIRING_COMPARE ? SMP_ERR_NUMERIC_COMPARISON_FAILED
                          : pairing.state == DOS64_BLUETOOTH_PAIRING_ENTER ? SMP_ERR_PASSKEY_ENTRY_FAILED
                                                                           : SMP_ERR_UNSPECIFIED);
            else if(pairing.state == DOS64_BLUETOOTH_PAIRING_COMPARE)
                reply(c, HCI_USER_CONFIRMATION_NEGATIVE_REPLY, pairing.address, 6);
            else if(pairing.state == DOS64_BLUETOOTH_PAIRING_ENTER)
                reply(c, HCI_USER_PASSKEY_NEGATIVE_REPLY, pairing.address, 6);
            else if(pairing.made && pairing.link)
                bt_disconnect(pairing.link, HCI_ERROR_REMOTE_USER);

            failed(DOS64_BLUETOOTH_FAILURE_CANCELLED, 0);
        }
        else
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }

    dos64_bluetooth_pairing out = {.size = sizeof(out)};

    if(mine)
    {
        out.state   = pairing.state;
        out.failure = pairing.failure;
        out.reason  = pairing.reason;
        out.keys    = pairing.keys;
        out.flags   = (uint8_t)(pairing.flags | (pairing.incoming ? DOS64_BLUETOOTH_PAIRED_INCOMING : 0));
        out.value   = pairing.value;
        out.type    = pairing.type == BT_ADDRESS_BREDR       ? DOS64_BLUETOOTH_ADDRESS_BREDR
                      : pairing.type == BT_ADDRESS_LE_RANDOM ? DOS64_BLUETOOTH_ADDRESS_LE_RANDOM
                                                             : DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC;

        for(int i = 0; i < 6; i++) out.address[i] = pairing.address[5 - i];

        base_strlcpy(out.name, pairing.name, sizeof(out.name));
    }

    return user_write(to, &out, sizeof(out));
}

/** Disconnects every connection of controller @p c to the device @p address, or of @p bond: how many there were. */
static int disconnect_device(controller *c, const uint8_t address[6], const bt_bond *bond)
{
    uint32_t ids[SECURE_LINKS];
    int      n = bt_links(bt_controller_index(c), ids, SECURE_LINKS), done = 0;

    for(int i = 0; i < n; i++)
    {
        bt_link_info info;

        if(!bt_link_info_get(ids[i], &info)) continue;

        bool same = !base_memcmp(info.address, address, 6);

        if(!same && bond)
            same = bt_keys_find(bond, 1, NULL, info.address) == 0 || bt_keys_resolve(bond, 1, NULL, info.address) == 0;

        if(same && !bt_disconnect(ids[i], HCI_ERROR_REMOTE_USER)) done++;
    }

    return done;
}

static int64_t sys_forget(syscall_frame *frame)
{
    controller *c = bt_controller_at(SYSCALL_ARG0(frame));
    uint8_t     address[6], type;
    int64_t     error;

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if((error = read_address(SYSCALL_ARG1(frame), address, &type)) < 0) return error;

    bt_security_load();

    int i = bond_of(c, address);

    if(i < 0) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    bt_bond bond = bonds[i];
    char    text[18];

    if(c->state == DOS64_BLUETOOTH_ON) disconnect_device(c, address, &bond);

    remove_bond(i);
    base_memset(&bond, 0, sizeof(bond));
    address_text(address, text);
    klog("bluetooth", "%s: %s forgotten", c->name, text);
    save_now();
    return 0;
}

static int64_t sys_connect(syscall_frame *frame)
{
    int64_t     error;
    uint8_t     address[6], type;
    controller *c = controller_on(SYSCALL_ARG0(frame), &error);

    if(!c) return error;
    if((error = read_address(SYSCALL_ARG1(frame), address, &type)) < 0) return error;

    bt_security_load();

    int i = bond_of(c, address);

    if(i < 0) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    const bt_bond *b = &bonds[i];
    bool           encrypted;
    bool           le = type == 0xFF ? !(b->keys & BT_BOND_LINK_KEY) : type != BT_ADDRESS_BREDR;

    if(connected_to(bt_controller_index(c), b->address, le, b, &encrypted))
        return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    uint8_t to[6], to_type = BT_ADDRESS_BREDR;

    base_memcpy(to, b->address, 6);

    if(le)
    {
        to_type = b->random ? BT_ADDRESS_LE_RANDOM : BT_ADDRESS_LE_PUBLIC;

        // A device that changes its address: where it was last heard advertising.
        if(b->keys & BT_BOND_IRK)
        {
            bool     found = false;
            uint64_t flags = cpu_save_flags_and_disable();

            for(int k = 0; k < c->table.count && !found; k++)
            {
                const bt_device *d = &c->table.devices[k];

                if(d->random && bt_address_resolvable(d->address) && bt_keys_resolve(b, 1, NULL, d->address) == 0)
                {
                    base_memcpy(to, d->address, 6);
                    to_type = BT_ADDRESS_LE_RANDOM;
                    found   = true;
                }
            }

            cpu_restore_flags(flags);

            if(!found && bt_table_find(&c->table, b->address, b->random) < 0)
                return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);
        }
    }

    uint32_t link;
    int      status = bt_connect(bt_controller_index(c), to, to_type, &connect_link, NULL, &link);

    return status ? SYSCALL_ERROR(-status) : 0;
}

static int64_t sys_disconnect(syscall_frame *frame)
{
    controller *c = bt_controller_at(SYSCALL_ARG0(frame));
    uint8_t     address[6], type;
    int64_t     error;

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if((error = read_address(SYSCALL_ARG1(frame), address, &type)) < 0) return error;

    bt_security_load();

    int i = bond_of(c, address);

    return disconnect_device(c, address, i >= 0 ? &bonds[i] : NULL) ? 0 : SYSCALL_ERROR(DOS64_E_NOT_CONNECTED);
}

void bt_security_init(void)
{
    bt_l2cap_fixed(L2CAP_CID_SMP, &smp_channel, NULL);
    syscall_register(DOS64_SYS_BLUETOOTH_PAIR, sys_pair);
    syscall_register(DOS64_SYS_BLUETOOTH_PAIRING, sys_pairing);
    syscall_register(DOS64_SYS_BLUETOOTH_FORGET, sys_forget);
    syscall_register(DOS64_SYS_BLUETOOTH_CONNECT, sys_connect);
    syscall_register(DOS64_SYS_BLUETOOTH_DISCONNECT, sys_disconnect);
}