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
 * @file iphone.c
 * @brief IPHETH.SYS's side of an iPhone that is not tethering: its management interface (FF/FE/02), usbmux, lockdown
 * and pairing, and the IPHETH$ device a program pairs through.
 *
 * IPHETH.SYS takes the management interface of each iPhone, which the USB core offers before the Ethernet interface,
 * and speaks usbmux on its bulk endpoints (usbmux.c). Its bulk IN endpoint is listened to: each transfer is copied
 * into a ring in the interrupt, and given to usbmux in deferred work, where packets are sent and waited for. As the
 * kernel runs deferred work while a transfer waits, everything that reaches an iPhone's usbmux goes through enter()
 * and leave(): a drain that finds it busy leaves its transfers to the one that holds it.
 *
 * Once the handshake is done, a connection to lockdown asks the iPhone's type, UDID, name, version, public key and
 * Wi-Fi address, and the driver looks for its pairing record in \DOS64\LOCKDOWN. A program pairs it, or forgets it,
 * through the character device IPHETH$: it writes a command and reads the answer, as text. Pairing makes the keys,
 * sends Pair, and while the iPhone asks its user whether to trust the computer, or is locked, sends it again every two
 * seconds; the record it ends with is the program's to write.
 */

#include <stdarg.h>

#include "lockdown.h"
#include "pairing.h"
#include "tls.h"
#include "usbmux.h"
#include "usbnet.h"

#define IPHONES_MAX  4
#define RING_SLOTS   8
#define RETRY_MS     2000
#define KEY_MAX      2048
#define ESCROW_MAX   4096
#define RECORD_TEXT  32768
#define RESPONSE_MAX 32768
#define FILE_MAX     65536
#define LOCKDOWN_DIR "LOCKDOWN"
#define SYSTEM_FILE  LOCKDOWN_DIR "\\SYSTEM.PLIST"
#define PROTOCOL     "2"

/** What the driver asks lockdown, in turn, once connected. */
enum step
{
    STEP_TYPE,
    STEP_UDID,
    STEP_NAME,
    STEP_VERSION,
    STEP_KEY,
    STEP_WIFI,
    STEP_IDLE,  ///< Ready for the program's commands.
};

/** Where an iPhone's pairing stands, as LIST tells it. */
enum state
{
    STATE_STARTING,    ///< lockdown is being asked.
    STATE_UNPAIRED,    ///< No record in \DOS64\LOCKDOWN.
    STATE_PAIRED,      ///< A record there.
    STATE_PAIRING,     ///< Keys being made, Pair sent.
    STATE_TRUST,       ///< The iPhone asks its user whether to trust the computer.
    STATE_LOCKED,      ///< It is locked with a passcode: it asks once unlocked.
    STATE_DENIED,      ///< Its user did not trust the computer.
    STATE_SAVE,        ///< Paired: the record waits for the program, RECORD.
    STATE_UNPAIRING,   ///< Unpair sent.
    STATE_FAILED,      ///< lockdown failed; error says why.
    STATE_OPENING,     ///< StartSession sent, or its TLS shaking hands.
    STATE_SESSION,     ///< The session is open: the iPhone tethers.
    STATE_FORGOTTEN,   ///< The iPhone no longer knows the record's host: pair again.
    STATE_VALIDATING,  ///< StartSession sent to check: then back to the state before, or forgotten.
};

static const char *const state_names[] = {"starting", "unpaired", "paired",    "pairing",   "trust",
                                          "locked",   "denied",   "save",      "unpairing", "failed",
                                          "opening",  "session",  "forgotten", "validating"};

/** A command of the program's, waiting for deferred work. */
enum command
{
    COMMAND_NONE,
    COMMAND_PAIR,
    COMMAND_UNPAIR,
    COMMAND_VALIDATE,
    COMMAND_SESSION,  ///< Open the session of a record just written.
};

struct iphone
{
    dos64_usb_device  *usb;
    char               name[24];
    u8                 in, out;
    u16                out_max_packet;
    bool               gone;        ///< Unplugged: deferred work that is still queued does nothing.
    bool               queued;      ///< Its ring's work is queued.
    bool               busy;        ///< Its usbmux is in use: see enter().
    bool               again;       ///< A drain came while it was: leave() drains.
    int                timer;       ///< Pair's retry, or -1.
    u64                asked;       ///< When Pair was last sent, in dos64k_ticks().
    usbmux_connection *connection;  ///< To lockdown.
    enum step          step;
    enum state         state;
    enum state         validated_from;  ///< The state before VALIDATE, which it goes back to.
    int                reconnects;      ///< Times lockdown closed the connection since a session opened.
    usbmux_connection *check;           ///< VALIDATE's own connection to lockdown.
    lockdown          *check_lockdown;  ///< And its messages.
    enum command       command;
    char               error[64];
    char               udid[48], device_name[64], version[16], wifi[32];
    u8                 device_key[KEY_MAX];
    u32                device_key_length;
    pairing_record    *record;  ///< While pairing, and unpairing.
    u8                 escrow[ESCROW_MAX];
    u32                escrow_length;
    char              *record_text;  ///< The record, in STATE_SAVE.
    iphone_tls        *tls;          ///< The session's, once StartSession asks for it.
    char               session_id[64];
    u32                unsent_at, unsent_end;  ///< What the iPhone's window did not take yet, in unsent.
    u8                 unsent[LOCKDOWN_OUT_MAX];
    u32                ring_length[RING_SLOTS];
    volatile unsigned  ring_head, ring_tail;
    u8                 ring[RING_SLOTS][USBMUX_MTU];
    usbmux             mux;
    lockdown           lockdown;
};

static struct iphone *iphones[IPHONES_MAX];

/// IPHETH$'s answer to the last command, read from response_at.
static char   response[RESPONSE_MAX];
static size_t response_length, response_at;

static struct iphone *find_iphone(dos64_usb_device *usb)
{
    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] && iphones[i]->usb == usb) return iphones[i];

    return NULL;
}

static bool same(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

static void set_text(char *to, size_t size, const char *from) { strscpy(to, from ? from : "", size); }

static void drain_ring(struct iphone *p);
static void do_command(struct iphone *p);

/** Takes an iPhone's usbmux: false when another holds it, which drains what comes meanwhile. */
static bool enter(struct iphone *p)
{
    if(p->busy || p->gone) return false;

    p->busy = true;
    return true;
}

/** Gives an iPhone's usbmux back, giving it first what came while it was held, and the program's command. */
static void leave(struct iphone *p)
{
    while(!p->gone && (p->again || p->command))
    {
        if(p->again)
        {
            p->again = false;
            drain_ring(p);
        }
        else
            do_command(p);
    }

    p->busy = false;
}

static bool mux_send(void *context, const uint8_t *packet, uint32_t length)
{
    struct iphone *p = context;

    if(p->gone || dos64k_usb_transfer(p->usb, p->out, (void *)packet, length, 2000) != (int)length) return false;

    // A packet that fills its last USB packet is ended by one of no bytes.
    if(p->out_max_packet && length % p->out_max_packet == 0)
        return dos64k_usb_transfer(p->usb, p->out, (void *)packet, 0, 2000) == 0;

    return true;
}

static void mux_message(void *context, int type, const char *text, uint32_t length)
{
    struct iphone *p = context;

    dos64k_log("%s: the iPhone says (%d): %.*s", p->name, type, (int)length, text);
}

/** Sends what the iPhone's window takes of what is left: false when the connection failed. */
static bool flush(struct iphone *p)
{
    if(!p->connection || p->unsent_at == p->unsent_end) return true;

    int32_t sent = usbmux_send(p->connection, p->unsent + p->unsent_at, p->unsent_end - p->unsent_at);

    if(sent < 0) return false;

    p->unsent_at += (u32)sent;

    if(p->unsent_at == p->unsent_end) p->unsent_at = p->unsent_end = 0;

    return true;
}

/** Bytes to the connection, as they are: those its window does not take wait for it to be writable. */
static bool raw_send(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    if(!p->connection || length > sizeof(p->unsent) - p->unsent_end) return false;

    memcpy(p->unsent + p->unsent_end, data, length);
    p->unsent_end += length;
    return flush(p);
}

/** lockdown's bytes: through the session's TLS once it is open, else as they are. */
static bool lockdown_send(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    if(p->tls) return iphone_tls_ready(p->tls) && iphone_tls_write(p->tls, data, length) == 0;

    return raw_send(p, data, length);
}

static void fail(struct iphone *p, const char *why)
{
    set_text(p->error, sizeof(p->error), why);
    p->state = STATE_FAILED;
    dos64k_log("%s: %s", p->name, why);
}

/** Asks lockdown the next thing, in turn: false when it could not be asked. */
static bool ask(struct iphone *p)
{
    switch(p->step)
    {
        case STEP_TYPE:
            return lockdown_query_type(&p->lockdown);
        case STEP_UDID:
            return lockdown_get_value(&p->lockdown, NULL, "UniqueDeviceID");
        case STEP_NAME:
            return lockdown_get_value(&p->lockdown, NULL, "DeviceName");
        case STEP_VERSION:
            return lockdown_get_value(&p->lockdown, NULL, "ProductVersion");
        case STEP_KEY:
            return lockdown_get_value(&p->lockdown, NULL, "DevicePublicKey");
        case STEP_WIFI:
            return lockdown_get_value(&p->lockdown, NULL, "WiFiAddress");
        case STEP_IDLE:
            break;
    }

    return true;
}

/** The record file's path, from \DOS64: LOCKDOWN\<UDID>.PLIST. */
static void record_path(const struct iphone *p, char *out, size_t size)
{ dos64k_format(out, size, "%s\\%s.PLIST", LOCKDOWN_DIR, p->udid); }

/** A file of \DOS64, read whole and parsed into @p arena: its root, or NULL. *text is the file's memory to free. */
static plist_node *read_plist(const char *path, plist_arena *arena, char **text)
{
    size_t size  = 0;
    int    error = 0;

    *text = dos64k_read_file(path, FILE_MAX, &size, &error);

    if(!*text) return NULL;

    arena->base = dos64k_alloc(2 * size + 4096);
    arena->size = arena->base ? 2 * size + 4096 : 0;
    arena->used = 0;
    return arena->base ? plist_parse(*text, size, arena) : NULL;
}

static void free_plist(plist_arena *arena, char *text)
{
    if(arena->base) dos64k_free(arena->base);

    if(text) dos64k_free(text);
}

static bool has_record(const struct iphone *p)
{
    char   path[96];
    size_t size  = 0;
    int    error = 0;

    record_path(p, path, sizeof(path));

    void *text = dos64k_read_file(path, FILE_MAX, &size, &error);

    if(text) dos64k_free(text);

    return text != NULL;
}

/** "YYYYMMDDhhmmss" of @p t, @p years later. */
static void certificate_date(char out[15], const dos64_date_time *t, int years)
{
    dos64k_format(out, 15, "%04u%02u%02u%02u%02u%02u", (unsigned)(t->year + years), t->month, t->day, t->hour,
                  t->minute, t->second);
}

/** The computer's SystemBUID, from \DOS64\LOCKDOWN\SYSTEM.PLIST, or a new one the program writes there. */
static int system_buid(char out[PAIRING_UUID_MAX])
{
    plist_arena arena = {0};
    char       *text  = NULL;
    plist_node *root  = read_plist(SYSTEM_FILE, &arena, &text);
    const char *buid  = plist_get_string(root, "SystemBUID");

    if(buid) set_text(out, PAIRING_UUID_MAX, buid);

    free_plist(&arena, text);
    return buid ? 0 : pairing_uuid(out, iphone_random, NULL);
}

/** Pair's PairRecord: the certificates, HostID and SystemBUID, without the private keys. */
static void write_pair_record(plist_writer *w, const pairing_record *r)
{
    plist_dict_begin(w);
    plist_key(w, "DeviceCertificate");
    plist_data(w, (const u8 *)r->device_certificate, strlen(r->device_certificate));
    plist_key(w, "HostCertificate");
    plist_data(w, (const u8 *)r->host_certificate, strlen(r->host_certificate));
    plist_key(w, "HostID");
    plist_string(w, r->host_id);
    plist_key(w, "RootCertificate");
    plist_data(w, (const u8 *)r->root_certificate, strlen(r->root_certificate));
    plist_key(w, "SystemBUID");
    plist_string(w, r->system_buid);
    plist_dict_end(w);
}

static void pair_fields(plist_writer *w, void *context)
{
    const pairing_record *r = context;

    plist_key(w, "PairRecord");
    write_pair_record(w, r);
    plist_key(w, "PairingOptions");
    plist_dict_begin(w);
    plist_key(w, "ExtendedPairingErrors");
    plist_boolean(w, true);
    plist_dict_end(w);
    plist_key(w, "ProtocolVersion");
    plist_string(w, PROTOCOL);
}

/** Makes the keys and certificates, and sends Pair. */
static void start_pairing(struct iphone *p)
{
    dos64_date_time now;
    char            not_before[15], not_after[15];

    if(!p->record) p->record = dos64k_alloc(sizeof(*p->record));

    if(!p->record)
    {
        fail(p, "no memory for the pairing record");
        return;
    }

    if(!dos64k_date_time(&now)) now = (dos64_date_time){2026, 1, 1, 0, 0, 0};

    // A day earlier, as the clock is local time and the iPhone's UTC.
    if(now.day > 1)
        now.day--;
    else
        now.month = now.month > 1 ? now.month - 1 : 12, now.day = 28, now.year -= now.month == 12;

    certificate_date(not_before, &now, 0);
    certificate_date(not_after, &now, 10);
    p->state = STATE_PAIRING;

    int r = pairing_make(p->record, p->device_key, p->device_key_length, not_before, not_after, iphone_random, NULL);

    if(!r) r = pairing_uuid(p->record->host_id, iphone_random, NULL);

    if(!r) r = system_buid(p->record->system_buid);

    if(r)
    {
        fail(p, "the pairing keys could not be made");
        return;
    }

    p->asked = dos64k_ticks();

    if(!lockdown_request(&p->lockdown, "Pair", pair_fields, p->record)) fail(p, "Pair could not be sent");
}

/** Sends Pair again, while the iPhone asks its user, or is locked; in deferred work. */
static void retry(void *context)
{
    struct iphone *p = context;

    if((p->state != STATE_TRUST && p->state != STATE_LOCKED) || !p->record || p->lockdown.pending[0]) return;

    if(dos64k_ticks() - p->asked < RETRY_MS || !enter(p)) return;

    p->asked = dos64k_ticks();

    if(!lockdown_request(&p->lockdown, "Pair", pair_fields, p->record)) fail(p, "Pair could not be sent");

    leave(p);
}

static void stop_retrying(struct iphone *p)
{
    if(p->timer >= 0) dos64k_timer_remove(p->timer);

    p->timer = -1;
}

/** The whole record, as the program writes it: with the keys, the EscrowBag and the Wi-Fi address. */
static bool make_record_text(struct iphone *p)
{
    const pairing_record *r = p->record;

    if(!p->record_text) p->record_text = dos64k_alloc(RECORD_TEXT);

    if(!p->record_text) return false;

    plist_writer w;

    plist_begin(&w, p->record_text, RECORD_TEXT);
    plist_dict_begin(&w);
    plist_key(&w, "DeviceCertificate");
    plist_data(&w, (const u8 *)r->device_certificate, strlen(r->device_certificate));

    if(p->escrow_length)
    {
        plist_key(&w, "EscrowBag");
        plist_data(&w, p->escrow, p->escrow_length);
    }

    plist_key(&w, "HostCertificate");
    plist_data(&w, (const u8 *)r->host_certificate, strlen(r->host_certificate));
    plist_key(&w, "HostID");
    plist_string(&w, r->host_id);
    plist_key(&w, "HostPrivateKey");
    plist_data(&w, (const u8 *)r->host_key, strlen(r->host_key));
    plist_key(&w, "RootCertificate");
    plist_data(&w, (const u8 *)r->root_certificate, strlen(r->root_certificate));
    plist_key(&w, "RootPrivateKey");
    plist_data(&w, (const u8 *)r->root_key, strlen(r->root_key));
    plist_key(&w, "SystemBUID");
    plist_string(&w, r->system_buid);
    plist_key(&w, "UDID");
    plist_string(&w, p->udid);
    plist_key(&w, "WiFiMACAddress");
    plist_string(&w, p->wifi);
    plist_dict_end(&w);
    return plist_end(&w) != 0;
}

static void pair_answered(struct iphone *p, const plist_node *reply, const char *error)
{
    if(!error)
    {
        size_t         n      = 0;
        const uint8_t *escrow = plist_get_data(reply, "EscrowBag", &n);

        p->escrow_length = escrow && n <= sizeof(p->escrow) ? (u32)n : 0;

        if(p->escrow_length) memcpy(p->escrow, escrow, n);

        stop_retrying(p);

        if(!make_record_text(p))
        {
            fail(p, "the pairing record could not be written");
            return;
        }

        p->state = STATE_SAVE;
        dos64k_log("%s: paired with the iPhone", p->name);
        return;
    }

    // The iPhone asks its user, or is locked: Pair is sent again until it answers.
    if(same(error, "PairingDialogResponsePending") || same(error, "PasswordProtected"))
    {
        enum state was = p->state;

        p->state = same(error, "PasswordProtected") ? STATE_LOCKED : STATE_TRUST;

        if(p->state != was) dos64k_log("%s: pairing waits: %s", p->name, error);

        if(p->timer < 0)
        {
            p->timer = dos64k_timer_add(RETRY_MS, retry, p);

            if(p->timer < 0) dos64k_log("%s: Pair's retry has no timer (%d): LIST sends it", p->name, p->timer);
        }

        return;
    }

    stop_retrying(p);

    if(same(error, "UserDeniedPairing"))
    {
        p->state = STATE_DENIED;
        dos64k_log("%s: the iPhone's user did not trust the computer", p->name);
        return;
    }

    char why[64];

    dos64k_format(why, sizeof(why), "Pair failed: %s", error);
    fail(p, why);
}

static void unpair_fields(plist_writer *w, void *context)
{
    plist_key(w, "PairRecord");
    write_pair_record(w, context);
    plist_key(w, "ProtocolVersion");
    plist_string(w, PROTOCOL);
}

/**
 * Reads the iPhone's record in \DOS64\LOCKDOWN into p->record: its three certificates, the host's key, HostID and
 * SystemBUID. False, the iPhone failed with the reason, when it cannot.
 */
static bool load_record(struct iphone *p)
{
    plist_arena arena = {0};
    char       *text  = NULL, path[96];

    record_path(p, path, sizeof(path));

    plist_node *root = read_plist(path, &arena, &text);

    if(!p->record) p->record = dos64k_alloc(sizeof(*p->record));

    static const char *const keys[] = {"DeviceCertificate", "HostCertificate", "RootCertificate", "HostPrivateKey"};
    size_t                   n[4]   = {0};
    const u8                *data[4];
    bool                     ok = p->record != NULL;

    for(int i = 0; i < 4; i++)
    {
        data[i] = plist_get_data(root, keys[i], &n[i]);
        ok      = ok && data[i] && n[i] < PAIRING_PEM_MAX;
    }

    const char *id   = plist_get_string(root, "HostID");
    const char *buid = plist_get_string(root, "SystemBUID");

    if(!ok || !id || !buid)
    {
        free_plist(&arena, text);
        fail(p, "the pairing record cannot be read");
        return false;
    }

    memset(p->record, 0, sizeof(*p->record));
    memcpy(p->record->device_certificate, data[0], n[0]);
    memcpy(p->record->host_certificate, data[1], n[1]);
    memcpy(p->record->root_certificate, data[2], n[2]);
    memcpy(p->record->host_key, data[3], n[3]);
    set_text(p->record->host_id, sizeof(p->record->host_id), id);
    set_text(p->record->system_buid, sizeof(p->record->system_buid), buid);
    free_plist(&arena, text);
    return true;
}

/** Sends Unpair with the record in \DOS64\LOCKDOWN. */
static void start_unpairing(struct iphone *p)
{
    if(!load_record(p)) return;

    p->state = STATE_UNPAIRING;

    if(!lockdown_request(&p->lockdown, "Unpair", unpair_fields, p->record)) fail(p, "Unpair could not be sent");
}

static void start_session_fields(plist_writer *w, void *context);

static void check_end(struct iphone *p)
{
    if(p->check) usbmux_close(p->check);

    p->check = NULL;
}

static bool check_send(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    return p->check && usbmux_send(p->check, data, length) == (int32_t)length;
}

/** StartSession's answer on VALIDATE's connection: whether the iPhone still knows the record's host. */
static void check_answered(void *context, const char *request, const plist_node *reply, const char *error)
{
    struct iphone *p = context;

    (void)request;
    (void)reply;
    check_end(p);

    if(!error)
        p->state = p->validated_from;
    else if(same(error, "InvalidHostID"))
    {
        p->state = STATE_FORGOTTEN;
        dos64k_log("%s: the iPhone no longer knows this computer: pair it again", p->name);
    }
    else
    {
        char why[64];

        dos64k_format(why, sizeof(why), "StartSession failed: %s", error);
        fail(p, why);
    }
}

static void check_connected(void *context, usbmux_connection *c, bool accepted)
{
    struct iphone *p = context;

    (void)c;

    if(!accepted)
    {
        p->check = NULL;
        fail(p, "lockdown refused the connection");
        return;
    }

    if(!lockdown_request(p->check_lockdown, "StartSession", start_session_fields, p->record))
    {
        check_end(p);
        fail(p, "StartSession could not be sent");
    }
}

static void check_received(void *context, usbmux_connection *c, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    (void)c;
    lockdown_input(p->check_lockdown, data, length);
}

static void check_closed(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;
    p->check = NULL;

    if(p->state == STATE_VALIDATING) fail(p, "lockdown closed the connection");
}

/**
 * Asks the iPhone whether it still trusts the record in \DOS64\LOCKDOWN: StartSession, as at each connection, on a
 * connection of its own, closed at the answer, so that the open session is left alone. iOS 26 ends the connection
 * that sends ValidatePair, and the session on it.
 */
static void start_validating(struct iphone *p)
{
    enum state was = p->state;

    if(!load_record(p)) return;

    if(!p->check_lockdown) p->check_lockdown = dos64k_alloc(sizeof(*p->check_lockdown));

    if(!p->check_lockdown)
    {
        fail(p, "no memory to validate");
        return;
    }

    lockdown_host host = {
        .context  = p,
        .send     = check_send,
        .answered = check_answered,
    };

    usbmux_handler handler = {
        .context   = p,
        .connected = check_connected,
        .received  = check_received,
        .closed    = check_closed,
    };

    lockdown_init(p->check_lockdown, &host, "DOS64");
    p->validated_from = was;
    p->state          = STATE_VALIDATING;
    p->check          = usbmux_connect(&p->mux, LOCKDOWN_PORT, &handler);

    if(!p->check) fail(p, "no connection to lockdown could be opened");
}

static void start_session_fields(plist_writer *w, void *context)
{
    const pairing_record *r = context;

    plist_key(w, "HostID");
    plist_string(w, r->host_id);
    plist_key(w, "SystemBUID");
    plist_string(w, r->system_buid);
}

/** Reads the iPhone's record, and sends StartSession with its HostID and SystemBUID. */
static void open_session(struct iphone *p)
{
    if(!load_record(p)) return;

    p->state = STATE_OPENING;

    if(!lockdown_request(&p->lockdown, "StartSession", start_session_fields, p->record))
        fail(p, "StartSession could not be sent");
}

static void session_answered(struct iphone *p, const plist_node *reply, const char *error)
{
    if(error)
    {
        // The iPhone forgot this computer: it trusts it again only once paired again.
        if(same(error, "InvalidHostID"))
        {
            p->state = STATE_FORGOTTEN;
            dos64k_log("%s: the iPhone no longer knows this computer: pair it again", p->name);
            return;
        }

        char why[64];

        dos64k_format(why, sizeof(why), "StartSession failed: %s", error);
        fail(p, why);
        return;
    }

    set_text(p->session_id, sizeof(p->session_id), plist_get_string(reply, "SessionID"));

    if(!plist_get_boolean(reply, "EnableSessionSSL", false))
    {
        p->state = STATE_SESSION;
        dos64k_log("%s: session %s open, without TLS", p->name, p->session_id);
        return;
    }

    int r = 0;

    p->tls = iphone_tls_start(p->record->host_certificate, strlen(p->record->host_certificate), p->record->host_key,
                              strlen(p->record->host_key), raw_send, p, iphone_random, NULL, &r);

    if(!p->tls)
    {
        char why[64];

        dos64k_format(why, sizeof(why), "the session's TLS could not start: -0x%04x", (unsigned)-r);
        fail(p, why);
    }
}

static void lockdown_answered(void *context, const char *request, const plist_node *reply, const char *error)
{
    struct iphone *p = context;

    if(same(request, "StartSession"))
    {
        session_answered(p, reply, error);
        return;
    }

    if(same(request, "Pair"))
    {
        pair_answered(p, reply, error);
        return;
    }

    if(same(request, "Unpair"))
    {
        // An iPhone that has forgotten the computer already is unpaired as well.
        if(!error || same(error, "InvalidHostID"))
            p->state = STATE_UNPAIRED;
        else
        {
            char why[64];

            dos64k_format(why, sizeof(why), "Unpair failed: %s", error);
            fail(p, why);
        }

        return;
    }

    if(p->step == STEP_IDLE) return;

    // GetValue of WiFiAddress may fail on an iPhone without Wi-Fi: it is left empty.
    if(error && p->step != STEP_WIFI)
    {
        char why[64];

        dos64k_format(why, sizeof(why), "lockdown's %s failed: %s", request, error);
        fail(p, why);
        return;
    }

    const char       *value = error ? NULL : plist_get_string(reply, p->step == STEP_TYPE ? "Type" : "Value");
    const plist_node *data  = plist_get(reply, "Value");

    switch(p->step)
    {
        case STEP_TYPE:
            if(!value || !same(value, "com.apple.mobile.lockdown"))
            {
                fail(p, "lockdown is not an iPhone's that runs");
                return;
            }

            break;
        case STEP_UDID:
            set_text(p->udid, sizeof(p->udid), value);
            break;
        case STEP_NAME:
            set_text(p->device_name, sizeof(p->device_name), value);
            break;
        case STEP_VERSION:
            set_text(p->version, sizeof(p->version), value);
            break;
        case STEP_KEY:
            if(!data || data->type != PLIST_DATA || data->length > sizeof(p->device_key))
            {
                fail(p, "the iPhone gives no DevicePublicKey");
                return;
            }

            memcpy(p->device_key, data->data, data->length);
            p->device_key_length = (u32)data->length;
            break;
        case STEP_WIFI:
            set_text(p->wifi, sizeof(p->wifi), value);
            p->state = has_record(p) ? STATE_PAIRED : STATE_UNPAIRED;
            dos64k_log("%s: iPhone \"%s\", iOS %s, UDID %s, %s", p->name, p->device_name, p->version, p->udid,
                       state_names[p->state]);
            break;
        case STEP_IDLE:
            return;
    }

    p->step++;

    if(!ask(p)) fail(p, "lockdown could not be asked");

    // A paired iPhone tethers once its session is open.
    if(p->step == STEP_IDLE && p->state == STATE_PAIRED) open_session(p);
}

static void connected(void *context, usbmux_connection *c, bool accepted)
{
    struct iphone *p = context;

    (void)c;

    if(!accepted)
    {
        p->connection = NULL;
        fail(p, "lockdown refused the connection");
        return;
    }

    p->step = STEP_TYPE;

    if(!ask(p)) fail(p, "lockdown could not be asked");
}

static void received(void *context, usbmux_connection *c, const uint8_t *data, uint32_t length)
{
    struct iphone *p = context;

    (void)c;

    if(!p->tls)
    {
        lockdown_input(&p->lockdown, data, length);
        return;
    }

    int r = iphone_tls_input(p->tls, data, length);

    if(r)
    {
        char why[64];

        dos64k_format(why, sizeof(why), "the session's TLS failed: -0x%04x", (unsigned)-r);
        fail(p, why);
        return;
    }

    if(iphone_tls_ready(p->tls) && p->state == STATE_OPENING)
    {
        p->state      = STATE_SESSION;
        p->reconnects = 0;
        dos64k_log("%s: session %s open", p->name, p->session_id);
    }

    // What lockdown said inside it.
    u8 plain[1024];

    for(int n; (n = iphone_tls_read(p->tls, plain, sizeof(plain))) > 0;) lockdown_input(&p->lockdown, plain, (u32)n);
}

static void writable(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;

    if(!flush(p)) fail(p, "lockdown's request could not be sent");
}

static usbmux_handler lockdown_handler(struct iphone *p);

static void closed(void *context, usbmux_connection *c)
{
    struct iphone *p = context;

    (void)c;
    p->connection = NULL;
    p->unsent_at = p->unsent_end = 0;
    lockdown_reset(&p->lockdown);
    stop_retrying(p);

    // The session's TLS went with the connection.
    iphone_tls_stop(p->tls);
    p->tls = NULL;

    if(p->gone) return;

    // A connection lockdown ended is opened again, and the session with it, as at each connection: three times at most
    // until a session opens.
    if(p->reconnects < 3)
    {
        usbmux_handler h = lockdown_handler(p);

        p->reconnects++;
        p->state      = STATE_STARTING;
        p->connection = usbmux_connect(&p->mux, LOCKDOWN_PORT, &h);
        dos64k_log("%s: lockdown closed the connection: connecting again", p->name);

        if(p->connection) return;
    }

    fail(p, "lockdown closed the connection");
}

static usbmux_handler lockdown_handler(struct iphone *p)
{
    usbmux_handler h = {
        .context   = p,
        .connected = connected,
        .received  = received,
        .writable  = writable,
        .closed    = closed,
    };

    return h;
}

static void mux_ready(void *context, int version)
{
    struct iphone *p = context;

    if(!version)
    {
        fail(p, "the iPhone speaks a version of usbmux other than 1 and 2");
        return;
    }

    usbmux_handler h = lockdown_handler(p);

    lockdown_host host = {
        .context  = p,
        .send     = lockdown_send,
        .answered = lockdown_answered,
    };

    lockdown_init(&p->lockdown, &host, "DOS64");
    p->connection = usbmux_connect(&p->mux, LOCKDOWN_PORT, &h);

    if(!p->connection) fail(p, "no connection to lockdown could be opened");
}

/** Gives usbmux the ring's transfers; its user holds it. */
static void drain_ring(struct iphone *p)
{
    while(!p->gone && p->ring_tail != p->ring_head)
    {
        unsigned slot = p->ring_tail;

        usbmux_input(&p->mux, p->ring[slot], p->ring_length[slot]);
        p->ring_tail = (slot + 1) % RING_SLOTS;
    }
}

/** The ring's transfers, in deferred work: left to the one that holds usbmux, when one does. */
static void drain(void *context)
{
    struct iphone *p = context;

    p->queued = false;

    if(!enter(p))
    {
        p->again = true;
        return;
    }

    drain_ring(p);
    leave(p);
}

/** Each bulk IN transfer, in the interrupt: copied into the ring. The context is the iPhone's slot. */
static void mux_received(void *context, const uint8_t *data, uint32_t length)
{
    struct iphone *p = *(struct iphone *volatile *)context;

    if(!p || p->gone || length == 0 || length > USBMUX_MTU) return;

    unsigned next = (p->ring_head + 1) % RING_SLOTS;

    if(next == p->ring_tail)
    {
        dos64k_log("%s: usbmux's ring is full, a transfer is dropped", p->name);
        return;
    }

    memcpy(p->ring[p->ring_head], data, length);
    p->ring_length[p->ring_head] = length;
    wmb();
    p->ring_head = next;

    if(!p->queued)
    {
        p->queued = true;

        if(!dos64k_defer(drain, p)) p->queued = false;
    }
}

/** Runs the program's command, with usbmux held. */
static void do_command(struct iphone *p)
{
    enum command c = p->command;

    p->command = COMMAND_NONE;

    if(c == COMMAND_PAIR)
        start_pairing(p);
    else if(c == COMMAND_UNPAIR)
        start_unpairing(p);
    else if(c == COMMAND_VALIDATE)
        start_validating(p);
    else if(c == COMMAND_SESSION && p->state == STATE_PAIRED)
        open_session(p);
}

/** The program's command, in deferred work: left to the one that holds usbmux, when one does. */
static void run_command(void *context)
{
    struct iphone *p = context;

    if(!enter(p)) return;

    leave(p);
}

// ----- IPHETH$: the program's commands

static void respond(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Adds to the answer, as dos64k_format() writes. */
static void respond(const char *format, ...)
{
    char    line[256];
    va_list args;

    va_start(args, format);

    int n = dos64k_vformat(line, sizeof(line), format, args);

    va_end(args);

    if(n < 0) return;

    if((size_t)n >= sizeof(line)) n = sizeof(line) - 1;

    if(response_length + (size_t)n >= sizeof(response)) return;

    memcpy(response + response_length, line, (size_t)n);
    response_length += (size_t)n;
}

static struct iphone *by_udid(const char *udid)
{
    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] && !iphones[i]->gone && same(iphones[i]->udid, udid)) return iphones[i];

    return NULL;
}

/** Runs one command line of the program's, putting its answer in response. */
static void run_line(const char *line)
{
    char verb[16], udid[48];
    int  n = 0, m = 0;

    while(*line == ' ') line++;

    while(line[n] && line[n] != ' ' && n + 1 < (int)sizeof(verb))
    {
        char c  = line[n];
        verb[n] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
        n++;
    }

    verb[n] = 0;
    line += n;

    while(*line == ' ') line++;

    while(line[m] && line[m] != ' ' && line[m] != '\r' && line[m] != '\n' && m + 1 < (int)sizeof(udid))
    {
        udid[m] = line[m];
        m++;
    }

    udid[m] = 0;

    if(same(verb, "LIST"))
    {
        // UDID, state, version, name, and the error of a failed one: a line each, fields separated by tabs.
        for(int i = 0; i < IPHONES_MAX; i++)
        {
            struct iphone *p = iphones[i];

            // A program waiting for the iPhone's answer asks often: Pair goes again, when it is time.
            if(p && !p->gone && (p->state == STATE_TRUST || p->state == STATE_LOCKED) &&
               dos64k_ticks() - p->asked >= RETRY_MS)
                dos64k_defer(retry, p);

            if(p && !p->gone && p->udid[0])
                respond("%s\t%s\t%s\t%s\t%s\r\n", p->udid, state_names[p->state], p->version, p->device_name,
                        p->state == STATE_FAILED ? p->error : "");
        }

        return;
    }

    struct iphone *p = by_udid(udid);

    if(!p)
    {
        respond("ERROR No iPhone %s is connected\r\n", udid);
        return;
    }

    if(same(verb, "PAIR") || same(verb, "UNPAIR") || same(verb, "VALIDATE"))
    {
        bool pair = same(verb, "PAIR");

        if(p->step != STEP_IDLE || p->command != COMMAND_NONE || p->state == STATE_PAIRING || p->state == STATE_TRUST ||
           p->state == STATE_LOCKED || p->state == STATE_UNPAIRING || p->state == STATE_OPENING ||
           p->state == STATE_VALIDATING)
        {
            respond("ERROR The iPhone is busy\r\n");
            return;
        }

        if(!pair && p->state != STATE_PAIRED && p->state != STATE_SESSION && p->state != STATE_FORGOTTEN)
        {
            respond("ERROR The iPhone is not paired with this computer\r\n");
            return;
        }

        p->command = pair ? COMMAND_PAIR : same(verb, "UNPAIR") ? COMMAND_UNPAIR : COMMAND_VALIDATE;

        if(!dos64k_defer(run_command, p))
        {
            p->command = COMMAND_NONE;
            respond("ERROR The command could not be queued\r\n");
            return;
        }

        respond("OK\r\n");
        return;
    }

    if(same(verb, "RECORD"))
    {
        if(p->state != STATE_SAVE || !p->record_text)
        {
            respond("ERROR No pairing record waits\r\n");
            return;
        }

        size_t length = strlen(p->record_text);

        if(length >= sizeof(response))
        {
            respond("ERROR The pairing record is too long\r\n");
            return;
        }

        memcpy(response, p->record_text, length);
        response_length = length;
        p->state        = STATE_PAIRED;
        return;
    }

    if(same(verb, "PAIRED"))
    {
        // The program wrote the record, or deleted it. A session still open goes on; else a new record opens one, so
        // that a newly paired iPhone tethers at once.
        if(!has_record(p))
            p->state = STATE_UNPAIRED;
        else if(p->tls && iphone_tls_ready(p->tls))
            p->state = STATE_SESSION;
        else
        {
            p->state = STATE_PAIRED;

            if(p->step == STEP_IDLE && p->command == COMMAND_NONE)
            {
                p->command = COMMAND_SESSION;

                if(!dos64k_defer(run_command, p)) p->command = COMMAND_NONE;
            }
        }

        respond("OK\r\n");
        return;
    }

    respond("ERROR Unknown command %s\r\n", verb);
}

static int64_t device_write(void *context, const void *buffer, size_t length)
{
    char line[160];

    (void)context;

    if(length >= sizeof(line)) return -DOS64_E_INVALID_PARAMETER;

    memcpy(line, buffer, length);
    line[length]    = 0;
    response_length = 0;
    response_at     = 0;
    run_line(line);
    return (int64_t)length;
}

static int64_t device_read(void *context, void *buffer, size_t length)
{
    (void)context;

    size_t n = response_length - response_at;

    if(n > length) n = length;

    memcpy(buffer, response + response_at, n);
    response_at += n;
    return (int64_t)n;
}

static const dos64_char_device device = {
    .name  = "IPHETH$",
    .read  = device_read,
    .write = device_write,
};

bool iphone_add_device(void) { return dos64k_add_char_device(&device) == 0; }

// ----- The iPhone's interface

bool iphone_probe(dos64_usb_device *usb, const dos64_usb_interface *interface)
{
    const dos64_usb_endpoint *in = NULL, *out = NULL;

    for(int i = 0; i < interface->endpoint_count; i++)
    {
        const dos64_usb_endpoint *e = &interface->endpoints[i];

        if(e->type != 2) continue;

        if(e->address & 0x80)
            in = in ? in : e;
        else
            out = out ? out : e;
    }

    if(!in || !out)
    {
        dos64k_log("%s: the iPhone's management interface has no pair of bulk endpoints", interface->name);
        return false;
    }

    int slot = -1;

    for(int i = 0; i < IPHONES_MAX && slot < 0; i++)
        if(!iphones[i]) slot = i;

    if(slot < 0) return false;

    struct iphone *p = dos64k_alloc(sizeof(*p));

    if(!p) return false;

    p->usb            = usb;
    p->in             = in->address;
    p->out            = out->address;
    p->out_max_packet = out->max_packet;
    p->timer          = -1;
    strscpy(p->name, interface->name, sizeof(p->name));

    if(!dos64k_usb_configure_endpoint(usb, in) || !dos64k_usb_configure_endpoint(usb, out))
    {
        dos64k_log("%s: the iPhone's management endpoints cannot be set up", p->name);
        dos64k_free(p);
        return false;
    }

    iphones[slot] = p;

    if(!dos64k_usb_listen(usb, p->in, USBMUX_MTU, mux_received, &iphones[slot]))
    {
        dos64k_log("%s: the iPhone's management endpoint cannot be listened to", p->name);
        iphones[slot] = NULL;
        dos64k_free(p);
        return false;
    }

    usbmux_host host = {
        .context = p,
        .send    = mux_send,
        .ready   = mux_ready,
        .message = mux_message,
    };

    enter(p);

    if(!usbmux_start(&p->mux, &host)) fail(p, "usbmux's version could not be sent");

    leave(p);
    return true;
}

static void free_iphone(void *context)
{
    struct iphone *p = context;

    iphone_tls_stop(p->tls);

    if(p->check_lockdown) dos64k_free(p->check_lockdown);

    if(p->record) dos64k_free(p->record);

    if(p->record_text) dos64k_free(p->record_text);

    dos64k_free(p);
}

void iphone_disconnect(dos64_usb_device *usb)
{
    struct iphone *p = find_iphone(usb);
    unsigned long  flags;

    if(!p) return;

    local_irq_save(flags);

    for(int i = 0; i < IPHONES_MAX; i++)
        if(iphones[i] == p) iphones[i] = NULL;

    p->gone       = true;
    p->connection = NULL;
    local_irq_restore(flags);

    stop_retrying(p);
    usbmux_stop(&p->mux);

    // After any work of its ring that is queued already.
    if(!dos64k_defer(free_iphone, p))
        dos64k_log("%s: the iPhone's memory is left, as no work could be queued", p->name);
}