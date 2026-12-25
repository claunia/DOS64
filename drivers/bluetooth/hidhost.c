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
 * @file hidhost.c
 * @brief The Bluetooth layer's HID host (D376): keyboards, mice and gamepads over BR/EDR's HID profile and LE's HID
 * over GATT, their reports fed to the kernel's keyboard, mouse and joysticks through lib/usb's HID code, as USB's are.
 *
 * BR/EDR: once a connection is encrypted, the device's HID record is read over SDP (its report descriptor, PSMs and
 * subclass), with its Device ID record (vendor and product); the control and interrupt channels are opened, or taken
 * when the device opens them as it reconnects (hidsession.c decides which); then the input reports that come as HIDP
 * DATA on the interrupt channel are decoded. LE: HID over GATT's set-up (hogp.c) runs on the ATT channel once the
 * connection is encrypted with the bond's LTK, then the device's PnP ID, name and appearance are read, and the
 * reports come as notifications. Sony's pads are decoded by sonypad.c, which asks for their full report and lights
 * their LEDs. Keyboards go to the kernel's keyboard, their keys repeated by the kernel's tick as USB's are, their LEDs
 * sent as output reports; mice to the mouse; gamepads to the joystick interface (D349). A device that goes has its
 * keys and buttons released and its devices taken away. Battery levels, from HID over GATT's Battery Service (read even
 * on a device with no HID service), from reports with Battery Strength and from Sony's full reports, are kept with the
 * device's bond for DOS64_SYS_BLUETOOTH_DEVICES.
 *
 * Everything runs from deferred work but the keys' repetition, which runs in the tick's interrupt on keyboards of a
 * static table.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <usb/hid.h>
#include <usb/hidjoy.h>
#include <usb/hidkbd.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "console/keyboard.h"
#include "controller.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/joystick.h"
#include "dev/mouse.h"
#include "dev/timer.h"
#include "devices.h"
#include "hidhost.h"
#include "hidp.h"
#include "hidsession.h"
#include "hogp.h"
#include "l2cap.h"
#include "mm/kheap.h"
#include "sdp.h"
#include "security.h"
#include "sonypad.h"

#define SESSIONS       8
#define KEYBOARDS      4
#define TICK_MS        250
#define SDP_ROOM       4096    ///< A HID record, its report descriptor included.
#define PNP_ROOM       256     ///< A Device ID record's vendor and product.
#define SDP_MAX_BYTES  0x03F0  ///< Attribute bytes a response may carry: within the channel's MTU.
#define DESCRIPTOR_MAX 4096
#define MAP_ROOM       512  ///< A Report Map holds at most 512 bytes.
#define ATT_MTU        247
#define ATT_TIMEOUT    30000  ///< ATT's transaction timeout.
#define LOGGED_REPORTS 3      ///< The first reports of each device go to the log, raw.

#define PNP_VENDOR_ID  0x0201
#define PNP_PRODUCT_ID 0x0202

/// GATT's characteristics read after HID over GATT's set-up.
#define UUID_DEVICE_NAME 0x2A00
#define UUID_APPEARANCE  0x2A01
#define UUID_PNP_ID      0x2A50

/// The steps after HID over GATT's set-up.
enum
{
    EXTRA_NONE,
    EXTRA_PNP,
    EXTRA_NAME,
    EXTRA_APPEARANCE,
    EXTRA_DONE,
};

/// SDP's queries.
enum
{
    SDP_IDLE,
    SDP_HID,
    SDP_PNP,
    SDP_AUDIO,  ///< A device that is not HID: an A2DP sink's record, which tells it is headphones or a speaker.
    SDP_FINISHED,
};

/** A keyboard's state, read by the tick's interrupt for its keys' repetition. */
typedef struct
{
    volatile bool used;
    uint8_t       report[8];  ///< The last report, in the boot protocol's form.
    uint8_t       repeat_key;
    uint64_t      repeat_at;
} keyboard;

typedef struct
{
    uint32_t link;
    bool     le;
    int      controller;  ///< Its index.
    uint8_t  address[6];
    char     name[BT_NAME_MAX + 1];

    // BR/EDR.
    hid_session hs;
    uint16_t    sdp_cid, control_cid, interrupt_cid;
    uint8_t     sdp_phase;
    bool        hid_found;
    sdp_query   query;
    uint8_t    *sdp_buffer;
    uint16_t    control_psm, interrupt_psm;
    uint8_t     subclass;
    bool        boot_device;

    // LE.
    hogp    *gatt;
    uint8_t *map;
    bool     started, restart;
    uint64_t att_sent;  ///< When the request waiting for its answer went.
    uint8_t  extra;
    bool     extra_waiting;

    // Both.
    uint8_t         *descriptor;
    size_t           descriptor_length;
    uint16_t         vendor, product;
    bool             attached;
    bool             boot;      ///< The boot protocol, as a last resort.
    int              keyboard;  ///< Its slot, or -1.
    usb_hid_keyboard keys;
    int              mouse;  ///< The kernel's, or -1.
    usb_hid_pointer  pointer;
    int              joystick;  ///< The kernel's, or -1.
    usb_hid_joystick joy;
    usb_hid_battery  battery;      ///< Where the report descriptor tells the battery, when it does.
    int              battery_now;  ///< The level last kept, 0 to 100, or -1.
    uint8_t          sony;         ///< SONYPAD_*.
    bool             sony_full;
    uint8_t          sony_sequence;
    uint8_t          logged;
} session;

static session         *sessions[SESSIONS];
static keyboard         keyboards[KEYBOARDS];
static int              timer = -1;
static bool             tick_installed, leds_installed;
static volatile bool    leds_queued;
static volatile uint8_t leds_wanted;  ///< USB_HID_LED_*.

static void apply(session *s, uint32_t actions);
static void start_timer(void);

static void address_text(const uint8_t address[6], char out[18])
{
    base_snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[5], address[4], address[3], address[2], address[1],
                  address[0]);
}

static session *find(uint32_t link)
{
    for(int i = 0; i < SESSIONS; i++)
        if(sessions[i] && sessions[i]->link == link) return sessions[i];

    return NULL;
}

static controller *controller_of(const session *s) { return bt_controller_at((uint64_t)s->controller); }

/** The session of a connection, made when it has none. */
static session *session_for(uint32_t link)
{
    session     *s = find(link);
    bt_link_info info;

    if(s) return s;

    if(!bt_link_info_get(link, &info)) return NULL;

    int slot = -1;

    for(int i = 0; i < SESSIONS && slot < 0; i++)
        if(!sessions[i]) slot = i;

    s = slot >= 0 ? kzalloc(sizeof(*s)) : NULL;

    if(!s)
    {
        klog("bluetooth", "link %u: no room for a HID session", link);
        return NULL;
    }

    s->link        = link;
    s->le          = info.le;
    s->controller  = info.controller;
    s->keyboard    = -1;
    s->mouse       = -1;
    s->joystick    = -1;
    s->battery_now = -1;
    base_memcpy(s->address, info.address, 6);
    hids_init(&s->hs, info.incoming);

    controller *c = bt_controller_at((uint64_t)info.controller);
    bt_bond     bond;

    if(c && bt_security_bond(c, info.address, &bond)) base_strlcpy(s->name, bond.name, sizeof(s->name));

    if(s->le)
    {
        s->gatt = kmalloc(sizeof(*s->gatt));
        s->map  = kmalloc(MAP_ROOM);

        if(!s->gatt || !s->map)
        {
            kfree(s->gatt);
            kfree(s->map);
            kfree(s);
            klog("bluetooth", "link %u: no memory for HID over GATT", link);
            return NULL;
        }
    }

    sessions[slot] = s;
    start_timer();
    return s;
}

static void free_session(session *s)
{
    for(int i = 0; i < SESSIONS; i++)
        if(sessions[i] == s) sessions[i] = NULL;

    kfree(s->sdp_buffer);
    kfree(s->descriptor);
    kfree(s->gatt);
    kfree(s->map);
    kfree(s);
}

static void log_report(session *s, const uint8_t *data, size_t length)
{
    if(s->logged >= LOGGED_REPORTS) return;

    char   text[3 * 16 + 1];
    size_t used = 0;

    for(size_t i = 0; i < length && i < 16; i++)
        used += (size_t)base_snprintf(text + used, sizeof(text) - used, " %02x", data[i]);

    text[used] = '\0';
    klog("bluetooth", "link %u: report of %u bytes:%s%s", s->link, (unsigned)length, text, length > 16 ? " ..." : "");
    s->logged++;
}

// ----- Keyboards

/** The PS/2 typematic settings, as milliseconds: the delay before the first repeat, and between repeats. */
static void typematic(uint64_t *delay, uint64_t *period)
{
    uint32_t rate, wait;

    keyboard_get_typematic(&rate, &wait);

    uint32_t code = 32 - rate;

    *delay  = wait * 250ULL;
    *period = (8 + (code & 7)) * (1ULL << (code >> 3 & 3)) * 417ULL / 100;
}

static void key(uint8_t code, bool released, void *context)
{
    keyboard *k = context;

    keyboard_key((kbd_event){.key = code, .released = released});

    bool modifier = code == KEY_LEFT_CTRL || code == KEY_RIGHT_CTRL || code == KEY_LEFT_SHIFT ||
                    code == KEY_RIGHT_SHIFT || code == KEY_LEFT_ALT || code == KEY_RIGHT_ALT ||
                    code == KEY_LEFT_WINDOWS || code == KEY_RIGHT_WINDOWS;

    if(released && code == k->repeat_key)
        k->repeat_key = 0;
    else if(!released && !modifier && code != KEY_PAUSE && code != KEY_BREAK)
    {
        uint64_t delay, period;

        typematic(&delay, &period);
        k->repeat_key = code;
        k->repeat_at  = timer_ticks() + delay;
    }
}

/** A boot report's keys, pressed and released; with interrupts off, as the tick repeats keys. */
static void keyboard_report(keyboard *k, const uint8_t now[8])
{
    uint64_t flags = cpu_save_flags_and_disable();

    usb_hid_keyboard_changes(k->report, now, key, k);

    if(now[2] != 0x01) base_memcpy(k->report, now, 8);

    cpu_restore_flags(flags);
}

static void tick_keys(uint64_t ticks)
{
    for(int i = 0; i < KEYBOARDS; i++)
    {
        keyboard *k = &keyboards[i];

        if(k->used && k->repeat_key && ticks >= k->repeat_at)
        {
            uint64_t delay, period;

            typematic(&delay, &period);
            keyboard_key((kbd_event){.key = k->repeat_key});
            k->repeat_at = ticks + (period ? period : 1);
        }
    }
}

static void send_leds(session *s, uint8_t leds)
{
    uint8_t report[64], pdu[ATT_MTU_MAX];
    size_t  length = s->boot ? 1 : usb_hid_keyboard_leds(&s->keys, leds, report, sizeof(report));

    if(s->boot) report[0] = leds;

    if(!length) return;

    if(!s->le)
    {
        uint8_t message[66];
        uint8_t boot[2] = {HIDP_BOOT_KEYBOARD_ID, leds};
        size_t  n = s->boot ? hidp_report(message, sizeof(message), HIDP_DATA, HIDP_REPORT_OUTPUT, boot, 2)
                            : hidp_report(message, sizeof(message), HIDP_DATA, HIDP_REPORT_OUTPUT, report, length);

        if(n && s->interrupt_cid) bt_l2cap_send(s->link, s->interrupt_cid, message, n);

        return;
    }

    // HID over GATT: the output report's characteristic, found by its ID; its value is the report without the ID.
    const uint8_t *value  = s->keys.report_ids ? report + 1 : report;
    size_t         size   = s->keys.report_ids ? length - 1 : length;
    hogp          *h      = s->gatt;
    hogp_report   *output = NULL;

    for(uint8_t i = 0; i < h->report_count && !output; i++)
        if(h->reports[i].type == HOGP_REPORT_OUTPUT &&
           (!s->keys.report_ids || h->reports[i].id == s->keys.led_report_id))
            output = &h->reports[i];

    if(!output) return;

    size_t n = 0;

    if(output->properties & GATT_PROP_WRITE_NO_RESPONSE)
        n = gatt_write_command(&h->gatt, output->handle, value, size, pdu);
    else if((output->properties & GATT_PROP_WRITE) && !gatt_busy(&h->gatt) && !s->extra_waiting)
    {
        n           = gatt_write(&h->gatt, output->handle, value, size, pdu);
        s->att_sent = timer_ticks();
    }

    if(n) bt_l2cap_send(s->link, L2CAP_CID_ATT, pdu, n);
}

static void leds_work(void *unused)
{
    (void)unused;
    leds_queued = false;

    for(int i = 0; i < SESSIONS; i++)
        if(sessions[i] && sessions[i]->attached && sessions[i]->keyboard >= 0 &&
           (sessions[i]->boot || sessions[i]->keys.leds))
            send_leds(sessions[i], leds_wanted);
}

/** The kernel's lock LEDs changed: Scroll 1, Num 2, Caps 4. Perhaps from an interrupt. */
static void leds(uint8_t locks)
{
    leds_wanted = (uint8_t)((locks & 2 ? USB_HID_LED_NUM : 0) | (locks & 4 ? USB_HID_LED_CAPS : 0) |
                            (locks & 1 ? USB_HID_LED_SCROLL : 0));

    if(!leds_queued) leds_queued = work_defer(leds_work, NULL);
}

static int keyboard_slot(void)
{
    for(int i = 0; i < KEYBOARDS; i++)
        if(!keyboards[i].used)
        {
            base_memset(&keyboards[i], 0, sizeof(keyboards[i]));
            keyboards[i].used = true;

            if(!tick_installed) tick_installed = timer_on_tick(tick_keys);

            // The first keyboard has the LEDs sent; the kernel calls back with the locks as they are.
            if(!leds_installed) leds_installed = keyboard_add_leds(leds);

            return i;
        }

    return -1;
}

static void keyboard_free(int slot)
{
    static const uint8_t up[8] = {0};

    keyboard_report(&keyboards[slot], up);
    keyboards[slot].repeat_key = 0;
    keyboards[slot].used       = false;

    for(int i = 0; i < KEYBOARDS; i++)
        if(keyboards[i].used) return;

    if(leds_installed) keyboard_remove_leds(leds);

    leds_installed = false;
}

// ----- The kernel's devices

/** The kernel's kind of axis for a HID usage, as gamepad.c gives it. */
static uint8_t axis_kind(uint32_t usage)
{
    switch(usage)
    {
        case USB_HID_USAGE_RUDDER:
            return DOS64_JOYSTICK_AXIS_RUDDER;
        case USB_HID_USAGE_THROTTLE:
            return DOS64_JOYSTICK_AXIS_THROTTLE;
        case USB_HID_USAGE_ACCELERATOR:
            return DOS64_JOYSTICK_AXIS_ACCELERATOR;
        case USB_HID_USAGE_BRAKE:
            return DOS64_JOYSTICK_AXIS_BRAKE;
        case USB_HID_USAGE_STEERING:
            return DOS64_JOYSTICK_AXIS_STEERING;
        default:
            return (uint8_t)(DOS64_JOYSTICK_AXIS_X + (usage - USB_HID_USAGE_X));
    }
}

static void device_name(session *s, char *out, size_t size, const char *fallback)
{
    // A device paired on this connection had no bond when the session began: its name is the bond's now.
    if(!s->name[0])
    {
        controller *c = controller_of(s);
        bt_bond     bond;

        if(c && bt_security_bond(c, s->address, &bond)) base_strlcpy(s->name, bond.name, sizeof(s->name));
    }

    base_strlcpy(out, s->name[0] ? s->name : fallback, size);
}

static void register_joystick(session *s)
{
    joystick_description desc = {.kind = DOS64_JOYSTICK_HID, .vendor = s->vendor, .product = s->product};

    if(s->sony)
    {
        static const uint8_t axes[SONYPAD_AXES] = {DOS64_JOYSTICK_AXIS_X,  DOS64_JOYSTICK_AXIS_Y,
                                                   DOS64_JOYSTICK_AXIS_Z,  DOS64_JOYSTICK_AXIS_RZ,
                                                   DOS64_JOYSTICK_AXIS_RX, DOS64_JOYSTICK_AXIS_RY};

        // As USB's descriptors give them, so that a calibration of the pad serves both: 0 to 255, the middle at rest.
        desc.axis_count   = SONYPAD_AXES;
        desc.hat_count    = 1;
        desc.button_count = sonypad_buttons(s->sony);

        for(int i = 0; i < SONYPAD_AXES; i++)
        {
            desc.axes[i]        = axes[i];
            desc.calibration[i] = (dos64_joystick_axis_calibration){.minimum = 0, .center = 128, .maximum = 255};
        }

        device_name(s, desc.name, sizeof(desc.name),
                    s->sony == SONYPAD_DUALSENSE ? "DualSense Wireless Controller" : "Wireless Controller");
    }
    else
    {
        const usb_hid_joystick *h = &s->joy;

        desc.axis_count   = h->axis_count;
        desc.hat_count    = h->hat_count;
        desc.button_count = h->button_count;

        // Until JOYSTICK calibrates it, an axis's centre is the middle of its logical range.
        for(int i = 0; i < h->axis_count; i++)
        {
            int32_t minimum = h->axes[i].minimum, maximum = h->axes[i].maximum;

            desc.axes[i]        = axis_kind(h->axis_usages[i]);
            desc.calibration[i] = (dos64_joystick_axis_calibration){
                .minimum = minimum, .center = (int32_t)(((int64_t)minimum + maximum + 1) / 2), .maximum = maximum};
        }

        device_name(s, desc.name, sizeof(desc.name),
                    h->application == USB_HID_USAGE_JOYSTICK ? "Bluetooth joystick" : "Bluetooth gamepad");
    }

    s->joystick = joystick_register(&desc);

    if(s->joystick < 0)
        klog("bluetooth", "link %u: no room for another joystick", s->link);
    else
        klog("bluetooth", "link %u: %s (%04X:%04X): a joystick of %u axes, %u hats, %u buttons", s->link, desc.name,
             s->vendor, s->product, desc.axis_count, desc.hat_count, desc.button_count);
}

static void send_control(session *s, const uint8_t *message, size_t length)
{
    if(length && s->control_cid) bt_l2cap_send(s->link, s->control_cid, message, length);
}

/** Lights a Sony pad: the light bar blue, the first player's LED. */
static void sony_lights(session *s)
{
    uint8_t report[SONYPAD_FULL_LENGTH], message[SONYPAD_FULL_LENGTH + 1];
    size_t  length = sonypad_output(s->sony, s->sony_sequence++, 0x04, 0x00, 0x00, 0x40, report, sizeof(report));
    size_t  n      = length ? hidp_report(message, sizeof(message), HIDP_DATA, HIDP_REPORT_OUTPUT, report, length) : 0;

    if(n && s->interrupt_cid) bt_l2cap_send(s->link, s->interrupt_cid, message, n);
}

/** A battery level the device told, from its reports or HID over GATT's Battery Service: kept with its bond. */
static void battery_told(session *s, int level)
{
    controller *c = controller_of(s);

    if(level < 0 || level > 100 || level == s->battery_now || !c) return;

    s->battery_now = level;
    bt_security_set_battery(c, s->address, (uint8_t)level);
}

static void attach(session *s)
{
    const uint8_t *d = s->descriptor;
    size_t         n = s->descriptor_length;
    controller    *c = controller_of(s);
    char           text[18], name[48];

    if(s->attached || !d) return;

    s->attached = true;
    address_text(s->address, text);
    s->sony = s->le ? SONYPAD_NONE : sonypad_model(s->vendor, s->product);

    bool joystick = s->sony || usb_hid_parse_joystick(d, n, &s->joy);
    bool keys     = usb_hid_parse_keyboard(d, n, &s->keys);
    bool pointer  = !joystick && usb_hid_parse_pointer(d, n, &s->pointer);

    // A battery's level in the input reports, as many keyboards, mice and gamepads send; Sony's pads tell theirs in
    // their full report.
    if(!s->sony && usb_hid_parse_battery(d, n, &s->battery))
        klog("bluetooth", "link %u: its reports tell its battery", s->link);

    // A BR/EDR boot device whose descriptor DOS64 cannot read is put in the boot protocol, as USB's keyboards are.
    if(!joystick && !keys && !pointer && !s->le && s->boot_device)
    {
        uint8_t message[2];

        s->boot = true;
        keys    = (s->subclass & 0x40) != 0;
        pointer = (s->subclass & 0x80) != 0;
        send_control(s, message, hidp_set_protocol(message, HIDP_PROTOCOL_BOOT));
        klog("bluetooth", "link %u: report descriptor not understood: the boot protocol", s->link);
    }

    if(joystick) register_joystick(s);

    if(keys)
    {
        s->keyboard = keyboard_slot();

        if(s->keyboard < 0) klog("bluetooth", "link %u: no room for another keyboard", s->link);
    }

    if(pointer)
    {
        uint8_t buttons = s->boot ? 3 : s->pointer.button_count;
        bool    tablet  = !s->boot && !s->pointer.x.relative;

        device_name(s, name, sizeof(name), tablet ? "Bluetooth tablet" : "Bluetooth mouse");
        s->mouse =
            mouse_register(name, DOS64_MOUSE_USB, 0, buttons > 5 ? 5 : buttons, !s->boot && s->pointer.wheel.present);
    }

    klog("bluetooth", "%s: link %u: %s is %s%s%s%s", c ? c->name : "hci?", s->link, text,
         s->keyboard >= 0 ? "a keyboard " : "", s->mouse >= 0 ? "a mouse " : "", s->joystick >= 0 ? "a joystick " : "",
         s->keyboard < 0 && s->mouse < 0 && s->joystick < 0 ? "no device DOS64 uses" : "");

    if(s->sony)
    {
        uint8_t message[4];

        // The calibration turns the full report on; the lights show the pad is taken.
        send_control(s, message, hidp_get_report(message, HIDP_REPORT_FEATURE, sonypad_feature(s->sony), 0));
        sony_lights(s);
    }

    if(s->keyboard >= 0) send_leds(s, leds_wanted);
}

static void detach(session *s)
{
    if(!s->attached) return;

    s->attached = false;

    if(s->keyboard >= 0) keyboard_free(s->keyboard);

    if(s->mouse >= 0)
    {
        mouse_report(s->mouse, 0, 0, 0, 0);
        mouse_unregister(s->mouse);
    }

    if(s->joystick >= 0) joystick_unregister(s->joystick);

    s->keyboard = s->mouse = s->joystick = -1;
    klog("bluetooth", "link %u: its devices are gone", s->link);
}

/** An input report, its ID first when the descriptor has IDs. */
static void input(session *s, const uint8_t *report, size_t length)
{
    if(!s->attached || !length) return;

    log_report(s, report, length);

    if(s->boot)
    {
        hidp_message   m = {.type = HIDP_DATA, .report_type = HIDP_REPORT_INPUT, .data = report, .length = length};
        const uint8_t *data;
        size_t         size;
        uint8_t        id = hidp_boot_report(&m, &data, &size);

        if(id == HIDP_BOOT_KEYBOARD_ID && s->keyboard >= 0)
        {
            uint8_t now[8] = {0};

            base_memcpy(now, data, size < 8 ? size : 8);
            keyboard_report(&keyboards[s->keyboard], now);
        }
        else if(id == HIDP_BOOT_MOUSE_ID && s->mouse >= 0 && size >= 3)
            mouse_report(s->mouse, (int8_t)data[1], (int8_t)data[2], size > 3 ? -(int8_t)data[3] : 0, data[0] & 7);

        return;
    }

    if(s->battery.field.present) battery_told(s, usb_hid_decode_battery(&s->battery, report, length));

    if(s->joystick >= 0)
    {
        if(s->sony)
        {
            sonypad_state state;
            bool          full;

            if(sonypad_decode(s->sony, report, length, &state, &full))
            {
                joystick_report(s->joystick, state.axes, &state.hat, state.buttons);

                if(state.battery != SONYPAD_NO_BATTERY) battery_told(s, state.battery);

                if(full && !s->sony_full) klog("bluetooth", "link %u: the pad sends its full reports", s->link);

                s->sony_full |= full;
            }
        }
        else
        {
            usb_hid_joystick_report r;

            if(usb_hid_decode_joystick(&s->joy, report, length, &r))
                joystick_report(s->joystick, r.axes, r.hats, r.buttons);
        }
    }

    if(s->keyboard >= 0)
    {
        uint8_t now[8];

        if(usb_hid_keyboard_boot(&s->keys, report, length, now)) keyboard_report(&keyboards[s->keyboard], now);
    }

    if(s->mouse >= 0)
    {
        usb_hid_pointer_report r;

        if(!usb_hid_decode_pointer(&s->pointer, report, length, &r)) return;

        // HID's wheel turns away from the user; the kernel's steps count towards them.
        if(r.absolute)
            mouse_report_absolute(s->mouse, (uint32_t)r.x, (uint32_t)(s->pointer.x.maximum - s->pointer.x.minimum),
                                  (uint32_t)r.y, (uint32_t)(s->pointer.y.maximum - s->pointer.y.minimum), -r.wheel,
                                  r.buttons & 0x1F);
        else
            mouse_report(s->mouse, r.x, r.y, -r.wheel, r.buttons & 0x1F);
    }
}

// ----- BR/EDR: SDP

static const bt_channel_ops sdp_ops, control_ops, interrupt_ops;

/** What a HID record's subclass, a class of device's minor class, makes the device. */
static uint8_t kind_of_subclass(uint8_t subclass) { return bt_kind(0x000500u | subclass, true, 0, false); }

static void sdp_send_next(session *s)
{
    uint8_t pdu[64];
    size_t  n = sdp_query_request(&s->query, pdu, sizeof(pdu));

    if(!n || bt_l2cap_send(s->link, s->sdp_cid, pdu, n)) bt_l2cap_close(s->link, s->sdp_cid);
}

static bool sdp_start(session *s, uint8_t phase)
{
    static const uint16_t hid[] = {SDP_UUID_HID}, pnp[] = {SDP_UUID_PNP_INFORMATION}, sink[] = {SDP_UUID_AUDIO_SINK};
    static const uint32_t all[] = {0x0000FFFFu}, ids[] = {(uint32_t)PNP_VENDOR_ID << 16 | PNP_PRODUCT_ID};

    s->sdp_phase = phase;

    bool started = phase == SDP_HID ? sdp_query_init(&s->query, s->sdp_buffer, SDP_ROOM, hid, 1, all, 1, SDP_MAX_BYTES)
                   : phase == SDP_PNP
                       ? sdp_query_init(&s->query, s->sdp_buffer, PNP_ROOM, pnp, 1, ids, 1, SDP_MAX_BYTES)
                       : sdp_query_init(&s->query, s->sdp_buffer, SDP_ROOM, sink, 1, all, 1, SDP_MAX_BYTES);

    if(started) sdp_send_next(s);

    return started;
}

static void hid_record(session *s)
{
    sdp_element  lists;
    sdp_hid_info info;

    if(!sdp_query_result(&s->query, &lists) || !sdp_hid_record(&lists, &info))
    {
        klog("bluetooth", "link %u: no HID record", s->link);
        return;
    }

    if(info.descriptor_length > DESCRIPTOR_MAX)
    {
        klog("bluetooth", "link %u: a report descriptor of %u bytes is too long", s->link,
             (unsigned)info.descriptor_length);
        return;
    }

    s->descriptor = kmalloc(info.descriptor_length);

    if(!s->descriptor) return;

    base_memcpy(s->descriptor, info.descriptor, info.descriptor_length);
    s->descriptor_length = info.descriptor_length;
    s->control_psm       = info.control_psm;
    s->interrupt_psm     = info.interrupt_psm;
    s->subclass          = info.subclass;
    s->boot_device       = info.boot_device;
    s->hid_found         = true;
    klog("bluetooth",
         "link %u: HID record: subclass %02x, report descriptor of %u bytes, PSMs %04x and %04x%s%s, parser %04x",
         s->link, info.subclass, (unsigned)info.descriptor_length, info.control_psm, info.interrupt_psm,
         info.boot_device ? ", boot device" : "", info.reconnect_initiate ? ", reconnects" : "", info.parser_version);

    controller *c = controller_of(s);

    if(c) bt_security_describe(c, s->address, NULL, kind_of_subclass(info.subclass));
}

/** A device with no HID record: what an A2DP sink's record says it is, a speaker or headphones. */
static void audio_record(session *s)
{
    sdp_element   lists;
    sdp_a2dp_info sink;

    if(!sdp_query_result(&s->query, &lists) || !sdp_a2dp_sink_record(&lists, &sink)) return;

    // SupportedFeatures: 1 headphone, 2 speaker; a sink that says neither is taken for headphones.
    uint8_t kind =
        (sink.features & 2) && !(sink.features & 1) ? DOS64_BLUETOOTH_KIND_SPEAKER : DOS64_BLUETOOTH_KIND_HEADSET;

    klog("bluetooth", "link %u: an A2DP sink, features %04x", s->link, sink.features);

    controller *c = controller_of(s);

    if(c) bt_security_describe(c, s->address, NULL, kind);
}

static void pnp_record(session *s)
{
    sdp_element lists, record, value;
    size_t      cursor = 0;
    uint64_t    vendor, product;

    if(!sdp_query_result(&s->query, &lists)) return;

    while(sdp_next(&lists, &cursor, &record))
        if(sdp_attribute(&record, PNP_VENDOR_ID, &value) && sdp_uint(&value, &vendor) &&
           sdp_attribute(&record, PNP_PRODUCT_ID, &value) && sdp_uint(&value, &product))
        {
            s->vendor  = (uint16_t)vendor;
            s->product = (uint16_t)product;
            klog("bluetooth", "link %u: device %04X:%04X", s->link, s->vendor, s->product);
            return;
        }
}

/** The queries are over: the channel closed, and the session told. */
static void sdp_finish(session *s)
{
    if(s->sdp_phase == SDP_FINISHED) return;

    s->sdp_phase = SDP_FINISHED;
    kfree(s->sdp_buffer);
    s->sdp_buffer = NULL;

    if(s->sdp_cid) bt_l2cap_close(s->link, s->sdp_cid);

    apply(s, hids_queried(&s->hs, s->hid_found, timer_ticks()));
}

static void sdp_opened(void *context, uint32_t link, uint16_t cid)
{
    session *s = find(link);

    (void)context;

    if(!s || cid != s->sdp_cid) return;

    s->sdp_buffer = kmalloc(SDP_ROOM);

    if(!s->sdp_buffer || !sdp_start(s, SDP_HID)) sdp_finish(s);
}

static void sdp_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    session *s = find(link);

    (void)context;

    if(!s || cid != s->sdp_cid || !s->sdp_buffer) return;

    int result = sdp_query_response(&s->query, data, length);

    if(result == SDP_QUERY_MORE)
    {
        sdp_send_next(s);
        return;
    }

    if(result != SDP_QUERY_DONE)
        klog("bluetooth", "link %u: SDP's %s query failed: %d (error %04x)", link,
             s->sdp_phase == SDP_HID   ? "HID"
             : s->sdp_phase == SDP_PNP ? "Device ID"
                                       : "audio",
             result, s->query.error);
    else if(s->sdp_phase == SDP_HID)
        hid_record(s);
    else if(s->sdp_phase == SDP_PNP)
        pnp_record(s);
    else
        audio_record(s);

    if(s->sdp_phase == SDP_HID && s->hid_found && sdp_start(s, SDP_PNP)) return;

    // Not HID: perhaps headphones or a speaker, which BTAUDIO.SYS takes by their kind.
    if(s->sdp_phase == SDP_HID && !s->hid_found && sdp_start(s, SDP_AUDIO)) return;

    sdp_finish(s);
}

static void sdp_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    session *s = find(link);

    (void)context;

    if(!s || cid != s->sdp_cid) return;

    s->sdp_cid = 0;

    if(s->sdp_phase != SDP_FINISHED)
    {
        klog("bluetooth", "link %u: SDP's channel closed (%d)", link, reason);
        sdp_finish(s);
    }
}

static const bt_channel_ops sdp_ops = {.opened = sdp_opened, .closed = sdp_closed, .received = sdp_received};

// ----- BR/EDR: the HID channels

static void close_channels(session *s)
{
    if(s->interrupt_cid) bt_l2cap_close(s->link, s->interrupt_cid);
    if(s->control_cid) bt_l2cap_close(s->link, s->control_cid);
}

static void open_channel(session *s, bool interrupt)
{
    uint16_t cid    = 0;
    int      status = bt_l2cap_open(s->link, interrupt ? s->interrupt_psm : s->control_psm,
                                    interrupt ? &interrupt_ops : &control_ops, NULL, &cid);

    if(status)
    {
        klog("bluetooth", "link %u: the HID %s channel could not be opened (%d)", s->link,
             interrupt ? "interrupt" : "control", status);
        apply(s, hids_closed(&s->hs, interrupt));
        return;
    }

    if(interrupt)
        s->interrupt_cid = cid;
    else
        s->control_cid = cid;
}

static void apply(session *s, uint32_t actions)
{
    if(actions & HIDS_DO_QUERY)
    {
        if(bt_l2cap_open(s->link, SDP_PSM, &sdp_ops, NULL, &s->sdp_cid))
        {
            s->sdp_cid = 0;
            sdp_finish(s);
        }
        else
            s->sdp_phase = SDP_HID;
    }

    if(actions & HIDS_DO_DETACH) detach(s);
    if(actions & HIDS_DO_CLOSE) close_channels(s);
    if(actions & HIDS_DO_OPEN_CONTROL) open_channel(s, false);
    if(actions & HIDS_DO_OPEN_INTERRUPT) open_channel(s, true);
    if(actions & HIDS_DO_ATTACH) attach(s);

    if(actions & HIDS_DO_DISCONNECT)
    {
        klog("bluetooth", "link %u: the HID device is let go", s->link);
        bt_disconnect(s->link, HCI_ERROR_REMOTE_USER);
    }
}

static void channel_opened(uint32_t link, uint16_t cid, bool interrupt)
{
    session *s = session_for(link);

    if(!s || s->le)
    {
        bt_l2cap_close(link, cid);
        return;
    }

    uint16_t *mine = interrupt ? &s->interrupt_cid : &s->control_cid;

    // A second one, as both sides opened it at once: the first stays.
    if(*mine && *mine != cid && s->hs.state != HIDS_WAITING && s->hs.state != HIDS_QUERYING &&
       (interrupt ? s->hs.interrupt : s->hs.control) == HIDS_OPENED)
    {
        bt_l2cap_close(link, cid);
        return;
    }

    *mine = cid;

    uint64_t now = timer_ticks();

    // A device that called opens its channels once encrypted; the record is read from then.
    if(bt_security_encrypted(link)) apply(s, hids_encrypted(&s->hs, now));

    apply(s, hids_opened(&s->hs, interrupt, now));
}

static void channel_closed(uint32_t link, uint16_t cid, bool interrupt)
{
    session *s = find(link);

    if(!s || s->le) return;

    uint16_t *mine = interrupt ? &s->interrupt_cid : &s->control_cid;

    if(*mine != cid) return;

    *mine = 0;
    apply(s, hids_closed(&s->hs, interrupt));
}

static void control_opened(void *context, uint32_t link, uint16_t cid)
{
    (void)context;
    channel_opened(link, cid, false);
}

static void control_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)reason;
    channel_closed(link, cid, false);
}

static void control_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    session     *s = find(link);
    hidp_message m;

    (void)context;

    if(!s || cid != s->control_cid || !hidp_parse(data, length, false, &m)) return;

    switch(m.type)
    {
        case HIDP_HANDSHAKE:
            if(m.parameter != HIDP_SUCCESSFUL) klog("bluetooth", "link %u: HID handshake %x", link, m.parameter);
            break;
        case HIDP_HID_CONTROL:
            if(m.parameter == HIDP_CONTROL_VIRTUAL_CABLE_UNPLUG)
            {
                klog("bluetooth", "link %u: the device unplugged its virtual cable", link);
                bt_disconnect(link, HCI_ERROR_REMOTE_USER);
            }
            break;
        case HIDP_DATA:
            // A GET_REPORT's answer, such as a Sony pad's calibration, which turned its full report on.
            if(m.report_type == HIDP_REPORT_FEATURE && m.length)
                klog("bluetooth", "link %u: feature report %02x, %u bytes", link, m.data[0], (unsigned)m.length);
            break;
        default:
            break;
    }
}

static void interrupt_opened(void *context, uint32_t link, uint16_t cid)
{
    (void)context;
    channel_opened(link, cid, true);
}

static void interrupt_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)reason;
    channel_closed(link, cid, true);
}

static void interrupt_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    session       *s = find(link);
    hidp_message   m;
    const uint8_t *report;
    size_t         size;

    (void)context;

    if(!s || cid != s->interrupt_cid || !hids_ready(&s->hs) || !hidp_parse(data, length, false, &m)) return;

    if(hidp_input_report(&m, &report, &size)) input(s, report, size);
}

static const bt_channel_ops control_ops = {
    .opened = control_opened, .closed = control_closed, .received = control_received};
static const bt_channel_ops interrupt_ops = {
    .opened = interrupt_opened, .closed = interrupt_closed, .received = interrupt_received};

// ----- LE: HID over GATT

static void att_send(session *s, const uint8_t *pdu, size_t length)
{
    if(!length) return;

    int status = bt_l2cap_send(s->link, L2CAP_CID_ATT, pdu, length);

    if(status) klog("bluetooth", "link %u: an ATT PDU could not be sent (%d)", s->link, status);

    s->att_sent = timer_ticks();
}

static void le_report(void *context, uint8_t kind, uint8_t id, const uint8_t *data, size_t length)
{
    session *s = context;
    uint8_t  report[ATT_MTU_MAX + 1];

    // The Battery Service's level, read once and then notified.
    if(kind == HOGP_BATTERY)
    {
        battery_told(s, data[0]);
        return;
    }

    if(kind != HOGP_INPUT) return;

    size_t n = hogp_usb_report(id, data, length, report, sizeof(report));

    if(n) input(s, report, n);
}

/** Reads a GATT characteristic of the device's by its type: its first value comes to extra_done(). */
static void extra_read(session *s, uint16_t uuid16)
{
    uint8_t  pdu[32];
    att_uuid uuid = att_uuid16(uuid16);
    size_t   n    = att_read_by_type_req(pdu, ATT_READ_BY_TYPE_REQ, 0x0001, 0xFFFF, &uuid);

    s->extra_waiting = true;
    att_send(s, pdu, n);
}

/** The next characteristic to read after the set-up: the PnP ID, then, once attached, the name and appearance. */
static void extra_next(session *s)
{
    controller *c = controller_of(s);
    bt_bond     bond;
    bool        known = c && bt_security_bond(c, s->address, &bond);

    for(;;)
    {
        s->extra++;

        switch(s->extra)
        {
            case EXTRA_PNP:
                extra_read(s, UUID_PNP_ID);
                return;
            case EXTRA_NAME:
                attach(s);

                if(known && !bond.name[0])
                {
                    extra_read(s, UUID_DEVICE_NAME);
                    return;
                }
                break;
            case EXTRA_APPEARANCE:
                if(known && bond.kind == DOS64_BLUETOOTH_KIND_UNKNOWN)
                {
                    extra_read(s, UUID_APPEARANCE);
                    return;
                }
                break;
            default:
                s->extra = EXTRA_DONE;
                return;
        }
    }
}

static void extra_done(session *s, const uint8_t *pdu, size_t length)
{
    att_pdu     p;
    att_entry   e;
    size_t      cursor = 0;
    controller *c      = controller_of(s);

    s->extra_waiting = false;

    if(att_parse(pdu, length, &p) && p.opcode == ATT_READ_BY_TYPE_RSP && att_next(&p, &cursor, &e)) switch(s->extra)
        {
            case EXTRA_PNP:
                if(e.value_length >= 5)
                {
                    s->vendor  = (uint16_t)(e.value[1] | e.value[2] << 8);
                    s->product = (uint16_t)(e.value[3] | e.value[4] << 8);
                    klog("bluetooth", "link %u: device %04X:%04X", s->link, s->vendor, s->product);
                }
                break;
            case EXTRA_NAME:
            {
                char   name[BT_NAME_MAX + 1];
                size_t n = e.value_length < BT_NAME_MAX ? e.value_length : BT_NAME_MAX;

                base_memcpy(name, e.value, n);
                name[n] = '\0';

                if(c) bt_security_describe(c, s->address, name, DOS64_BLUETOOTH_KIND_UNKNOWN);
                if(!s->name[0]) base_strlcpy(s->name, name, sizeof(s->name));
                break;
            }
            case EXTRA_APPEARANCE:
                if(e.value_length >= 2 && c)
                    bt_security_describe(c, s->address, NULL,
                                         bt_kind(0, false, (uint16_t)(e.value[0] | e.value[1] << 8), true));
                break;
            default:
                break;
        }

    extra_next(s);
}

static void le_start(session *s)
{
    uint8_t pdu[ATT_MTU_MAX];

    hogp_init(s->gatt, s->map, MAP_ROOM, ATT_MTU, le_report, s);
    s->started = true;
    s->restart = false;
    s->extra   = EXTRA_NONE;
    att_send(s, pdu, hogp_start(s->gatt, pdu));
}

/** After each PDU HID over GATT took: what it sends next, and its end. */
static void le_progress(session *s, bool was_ready, bool was_failed)
{
    uint8_t pdu[ATT_MTU_MAX];

    while(hogp_more(s->gatt)) att_send(s, pdu, hogp_poll(s->gatt, pdu));

    if(!was_ready && hogp_ready(s->gatt))
    {
        hogp *h = s->gatt;

        klog("bluetooth", "link %u: HID over GATT: report map of %u bytes, %u reports%s", s->link,
             (unsigned)h->map_length, h->report_count, h->has_battery ? "" : ", no battery");
        s->descriptor        = kmalloc(h->map_length);
        s->descriptor_length = s->descriptor ? h->map_length : 0;

        if(s->descriptor) base_memcpy(s->descriptor, h->map, h->map_length);

        extra_next(s);
    }
    else if(!was_failed && hogp_failed(s->gatt))
    {
        uint8_t error = hogp_error(s->gatt);
        bool security = error == ATT_ERROR_INSUFFICIENT_AUTHENTICATION || error == ATT_ERROR_INSUFFICIENT_ENCRYPTION ||
                        error == ATT_ERROR_ENCRYPTION_KEY_SIZE || error == ATT_ERROR_INSUFFICIENT_AUTHORIZATION;

        if(error == HOGP_ERROR_NO_HID)
            klog("bluetooth", "link %u: no HID service", s->link);
        else if(security && !bt_security_encrypted(s->link))
        {
            // Started again once the link is encrypted.
            s->restart = true;
            klog("bluetooth", "link %u: HID over GATT needs encryption (error %02x)", s->link, error);
        }
        else
            klog("bluetooth", "link %u: HID over GATT failed: error %02x%s", s->link, error,
                 security ? ": the device wants another pairing, with BLUETOOTH PAIR" : "");
    }
}

static void att_opened(void *context, uint32_t link, uint16_t cid)
{
    (void)context;
    (void)cid;

    // Every LE connection has one, so that the device's own requests are answered from the start.
    session *s = session_for(link);

    if(s && s->le) hogp_init(s->gatt, s->map, MAP_ROOM, ATT_MTU, le_report, s);
}

static void att_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)link;
    (void)cid;
    (void)reason;
}

static void (*att_tap)(uint32_t link, const uint8_t *pdu, size_t length);

/** Whether HID over GATT is done with ATT on a connection, so that another client may use it. */
static bool att_idle(const session *s)
{
    if(!s->started || s->restart || s->extra_waiting || gatt_busy(&s->gatt->gatt)) return false;

    return hogp_failed(s->gatt) || (hogp_ready(s->gatt) && s->extra == EXTRA_DONE);
}

void bt_hid_att_tap(void (*tap)(uint32_t link, const uint8_t *pdu, size_t length)) { att_tap = tap; }

int bt_hid_att_mtu(uint32_t link)
{
    session *s = find(link);

    if(!s) return ATT_MTU_DEFAULT;

    return s->le && att_idle(s) ? s->gatt->gatt.mtu : 0;
}

static void att_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    session *s = find(link);
    uint8_t  pdu[ATT_MTU_MAX];

    (void)context;
    (void)cid;

    if(!length) return;

    // Another client's: the responses HID over GATT does not wait for, and every notification and indication.
    bool response = data[0] == ATT_ERROR_RSP || data[0] == 0x21 ||  // 0x21: Read Multiple Variable Response.
                    ((data[0] & 1) && data[0] <= ATT_EXECUTE_WRITE_RSP);
    bool notified = data[0] == ATT_HANDLE_VALUE_NTF || data[0] == ATT_HANDLE_VALUE_IND;

    if(att_tap && (notified || (response && (!s || !s->le || att_idle(s))))) att_tap(link, data, length);

    if(!s || !s->le || (response && att_tap && att_idle(s))) return;

    if(s->extra_waiting && (data[0] == ATT_READ_BY_TYPE_RSP ||
                            (data[0] == ATT_ERROR_RSP && length >= 2 && data[1] == ATT_READ_BY_TYPE_REQ)))
    {
        extra_done(s, data, length);
        return;
    }

    bool was_ready = hogp_ready(s->gatt), was_failed = hogp_failed(s->gatt);

    att_send(s, pdu, hogp_receive(s->gatt, data, length, pdu));
    le_progress(s, was_ready, was_failed);
}

static const bt_channel_ops att_ops = {.opened = att_opened, .closed = att_closed, .received = att_received};

// ----- The connections

void bt_hid_secured(uint32_t link)
{
    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return;

    session *s = session_for(link);

    if(!s) return;

    if(s->le)
    {
        if(!s->started || s->restart) le_start(s);

        return;
    }

    apply(s, hids_encrypted(&s->hs, timer_ticks()));
}

void bt_hid_link_down(uint32_t link)
{
    session *s = find(link);

    if(!s) return;

    detach(s);
    free_session(s);
}

bool bt_hid_holds(uint32_t link)
{
    session *s = find(link);

    if(!s) return false;

    if(s->le) return s->started && !hogp_failed(s->gatt);

    return s->hs.state != HIDS_WAITING && hids_holds(&s->hs);
}

static void tick(void *unused)
{
    (void)unused;

    uint64_t now  = timer_ticks();
    bool     some = false;

    for(int i = 0; i < SESSIONS; i++)
    {
        session *s = sessions[i];

        if(!s) continue;

        some = true;

        if(!s->le)
        {
            apply(s, hids_tick(&s->hs, now));
            continue;
        }

        // ATT's transaction timeout.
        if(now < s->att_sent + ATT_TIMEOUT) continue;

        if(s->extra_waiting)
        {
            s->extra_waiting = false;
            extra_next(s);
        }
        else if(s->started && s->gatt->waiting)
        {
            bool was_ready = hogp_ready(s->gatt), was_failed = hogp_failed(s->gatt);

            klog("bluetooth", "link %u: the device did not answer ATT in time", s->link);
            hogp_abort(s->gatt);
            le_progress(s, was_ready, was_failed);
        }
    }

    if(!some && timer >= 0)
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
        klog("bluetooth", "no timer for HID (error %d)", -timer);
        timer = -1;
    }
}

void bt_hid_init(void)
{
    if(bt_l2cap_listen(HIDP_CONTROL_PSM, false, &control_ops, NULL) ||
       bt_l2cap_listen(HIDP_INTERRUPT_PSM, false, &interrupt_ops, NULL) ||
       bt_l2cap_fixed(L2CAP_CID_ATT, &att_ops, NULL))
        klog("bluetooth", "HID's channels could not be taken");
}