// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file events.c
 * @brief The interpreter's runtime parts set up, its keyboard and clocks, and ON event's traps (D326).
 *
 * The machine owns the console, the files and the music, built on the host's callbacks. It reads the keyboard through
 * a layer of its own, which takes the keys ON KEY traps before the console sees them, and keeps the others in order.
 * At each statement mark of a program that traps events (or plays music), rbi_poll() advances the music clock from the
 * console's clock and looks for the events that came: TIMER's period gone by, a trapped key, PLAY's queue falling
 * below its count, bytes come to a serial port, a joystick's button or the light pen as the host reports them.
 */

#include "interp/internal.h"

#include "common/errors.h"

#include <stdlib.h>
#include <string.h>

/* ---- The keyboard ----------------------------------------------------------------------------------------------- */

/** The scan codes of the keys of an American keyboard that type characters, from 32 to 126, and whether with Shift. */
static const char *const scan_rows[] = {
    "\x1e"
    "a",
    "\x30"
    "b",
    "\x2e"
    "c",
    "\x20"
    "d",
    "\x12"
    "e",
    "\x21"
    "f",
    "\x22"
    "g",
    "\x23"
    "h",
    "\x17"
    "i",
    "\x24"
    "j",
    "\x25"
    "k",
    "\x26"
    "l",
    "\x32"
    "m",
    "\x31"
    "n",
    "\x18"
    "o",
    "\x19"
    "p",
    "\x10"
    "q",
    "\x13"
    "r",
    "\x1f"
    "s",
    "\x14"
    "t",
    "\x16"
    "u",
    "\x2f"
    "v",
    "\x11"
    "w",
    "\x2d"
    "x",
    "\x15"
    "y",
    "\x2c"
    "z",
    "\x02"
    "1!",
    "\x03"
    "2@",
    "\x04"
    "3#",
    "\x05"
    "4$",
    "\x06"
    "5%",
    "\x07"
    "6^",
    "\x08"
    "7&",
    "\x09"
    "8*",
    "\x0a"
    "9(",
    "\x0b"
    "0)",
    "\x0c"
    "-_",
    "\x0d"
    "=+",
    "\x1a"
    "[{",
    "\x1b"
    "]}",
    "\x27"
    ";:",
    "\x28"
    "'\"",
    "\x29"
    "`~",
    "\x2b"
    "\\|",
    "\x33"
    ",<",
    "\x34"
    ".>",
    "\x35"
    "/?",
    "\x39"
    " ",
};

/** A key's scan code and shift flags as KEY 15 to 25 name them: 1 Shift, 4 Ctrl, 8 Alt. */
static void key_code(int key, int *flags, int *scan)
{
    *flags = 0;
    *scan  = 0;
    if(key >= RBS_KEY_EXT)
    {
        *scan = key & 0xFF;
        // Alt with a letter or a digit comes as the key's own scan code, or 120 to 131 for the digits' row
        if((*scan >= 16 && *scan <= 25) || (*scan >= 30 && *scan <= 38) || (*scan >= 44 && *scan <= 50)) *flags = 8;
        if(*scan >= 120 && *scan <= 131)
        {
            *flags = 8;
            *scan -= 118;
        }
        return;
    }
    if(key >= 1 && key <= 26)
    {
        // Ctrl with a letter, but Backspace, Tab and Enter, which have keys of their own
        if(key == 8 || key == 9 || key == 13)
            *scan = key == 8 ? 14 : key == 9 ? 15 : 28;
        else
        {
            *flags = 4;
            key_code('a' + key - 1, flags, scan);
            *flags = 4;
        }
        return;
    }
    if(key == 27)
    {
        *scan = 1;
        return;
    }
    int lower = key >= 'A' && key <= 'Z' ? key - 'A' + 'a' : key;
    for(size_t i = 0; i < sizeof scan_rows / sizeof scan_rows[0]; i++)
    {
        const char *r = scan_rows[i];
        if(r[1] == lower || (r[2] && r[2] == key))
        {
            *scan  = (unsigned char)r[0];
            *flags = (key >= 'A' && key <= 'Z') || (r[2] && r[2] == key) ? 1 : 0;
            return;
        }
    }
}

/** The ON KEY trap of a key, 1 to 31, or 0. */
static int key_trap(rbi_machine *m, int key)
{
    if(key >= RBS_KEY_F1 && key <= RBS_KEY_F10) return key - RBS_KEY_F1 + 1;
    if(key == RBS_KEY_F11 || key == RBS_KEY_F12) return 30 + key - RBS_KEY_F11;
    if(key == RBS_KEY_UP) return 11;
    if(key == RBS_KEY_LEFT) return 12;
    if(key == RBS_KEY_RIGHT) return 13;
    if(key == RBS_KEY_DOWN) return 14;
    int flags, scan;
    key_code(key, &flags, &scan);
    for(int n = 15; n <= 25; n++)
    {
        if(!m->con.key_trap_set[n - 15]) continue;
        // The lock keys' and the extended keys' flags are not known: Shift, Ctrl and Alt are compared
        int want = m->con.key_trap[n - 15][0];
        int wf   = ((want & 3) ? 1 : 0) | (want & 0x0C);
        if(m->con.key_trap[n - 15][1] == scan && wf == flags) return n;
    }
    return 0;
}

/** Whether a key is taken by ON KEY: its trap is ON or STOP. The event is noted when its handler is set. */
static bool trap_key(rbi_machine *m, int key)
{
    if(key == RBS_KEY_BREAK) return false;
    int n = key_trap(m, key);
    if(n == 0) return false;
    rbi_trap *t = &m->traps[RBI_TRAP_KEY + n];
    if(t->state == RBIR_EVENT_OFF) return false;
    if(t->handler != RBIR_NO_OP) t->pending = true;
    return true;
}

/**
 * Takes the keys typed from the host's keyboard: those ON KEY traps become events, the others wait in order. Ctrl+Break
 * does not wait: the program stops at its next statement.
 */
static void take_keys(rbi_machine *m)
{
    const rbs_keyboard *k = &m->host.screen.keyboard;
    if(!k->read) return;
    int key;
    while(m->nkeys < RBI_KEYS && k->read(k->ctx, &key))
        if(key != RBS_KEY_BREAK && !trap_key(m, key)) m->keys[m->nkeys++] = key;
}

static int pop_key(rbi_machine *m)
{
    int key = m->keys[0];
    memmove(m->keys, m->keys + 1, --m->nkeys * sizeof m->keys[0]);
    return key;
}

static bool kb_read(void *ctx, int *key)
{
    rbi_machine        *m = ctx;
    const rbs_keyboard *k = &m->host.screen.keyboard;
    if(m->nkeys)
    {
        *key = pop_key(m);
        return true;
    }
    if(!k->read) return false;
    while(k->read(k->ctx, key))
        if(!trap_key(m, *key)) return true;
    return false;
}

static int kb_wait(void *ctx)
{
    rbi_machine        *m = ctx;
    const rbs_keyboard *k = &m->host.screen.keyboard;
    if(m->nkeys) return pop_key(m);
    // While music plays, the keyboard is looked at between its ticks: INPUT and INPUT$ let it go on
    while(rbi_music_on(m) && k->read && k->sleep)
    {
        int key;
        if(k->read(k->ctx, &key))
        {
            if(!trap_key(m, key)) return key;
            continue;
        }
        rbi_music_sync(m);
        k->sleep(k->ctx, 10);
    }
    for(;;)
    {
        int key;
        if(k->wait)
            key = k->wait(k->ctx);
        else if(!k->read || !k->read(k->ctx, &key))
            return 13;  // no keyboard: Enter, which ends what waits
        if(!trap_key(m, key)) return key;
    }
}

static void kb_sleep(void *ctx, long ms)
{
    rbi_machine        *m = ctx;
    const rbs_keyboard *k = &m->host.screen.keyboard;
    if(k->sleep) k->sleep(k->ctx, ms);
}

/* ---- The hardware's callbacks: the host's, and the machine's keyboard -------------------------------------------- */

static bool hw_key_peek(void *ctx, int *key)
{
    rbi_machine *m = ctx;
    take_keys(m);
    if(!m->nkeys) return false;
    *key = m->keys[0];
    return true;
}

static void hw_flush_keys(void *ctx)
{
    rbi_machine *m = ctx;
    take_keys(m);
    m->nkeys = 0;
    if(m->host.hw.flush_keys) m->host.hw.flush_keys(m->host.hw.ctx);
}

static uint64_t hw_microseconds(void *ctx)
{
    rbi_machine *m = ctx;
    return m->host.hw.microseconds(m->host.hw.ctx);
}

static unsigned hw_shift_flags(void *ctx)
{
    rbi_machine *m = ctx;
    return m->host.hw.shift_flags ? m->host.hw.shift_flags(m->host.hw.ctx) : 0;
}

static void hw_set_shift_flags(void *ctx, unsigned flags)
{
    rbi_machine *m = ctx;
    if(m->host.hw.set_shift_flags) m->host.hw.set_shift_flags(m->host.hw.ctx, flags);
}

static uint8_t hw_scan_code(void *ctx)
{
    rbi_machine *m = ctx;
    return m->host.hw.scan_code ? m->host.hw.scan_code(m->host.hw.ctx) : 0;
}

static bool hw_interrupted(void *ctx)
{
    rbi_machine *m = ctx;
    return m->brk || (m->host.hw.interrupted && m->host.hw.interrupted(m->host.hw.ctx));
}

/** The model of the PC (hw/hw.h) over the console and the string space, with the host's devices. */
static int hw_init(rbi_machine *m)
{
    const rbhw_env *h   = &m->host.hw;
    rbhw_env        env = {
        .ctx             = m,
        .microseconds    = h->microseconds ? hw_microseconds : NULL,
        .key_peek        = hw_key_peek,
        .flush_keys      = hw_flush_keys,
        .shift_flags     = h->shift_flags ? hw_shift_flags : NULL,
        .set_shift_flags = hw_set_shift_flags,
        .scan_code       = h->scan_code ? hw_scan_code : NULL,
        .interrupted     = hw_interrupted,
        .joystick        = h->joystick,
        .mouse           = h->mouse,
        .speaker         = h->speaker ? h->speaker : m->host.sound,
    };
    m->hw       = rbhw_new(&m->con, &m->heap, &env);
    m->hw_polls = h->joystick.read || h->mouse.state;
    return m->hw ? RB_OK : RB_ERR_OUT_OF_MEMORY;
}

/* ---- Clocks and sound ------------------------------------------------------------------------------------------- */

double rbi_clock(rbi_machine *m) { return rbs_timer(&m->con); }

bool rbi_music_on(const rbi_machine *m) { return m->snd.playing || m->snd.count; }

/** Seconds from one time of the clock to another, across midnight. */
static double elapsed(double from, double to) { return to >= from ? to - from : to + 86400.0 - from; }

double rbi_music_now(rbi_machine *m)
{
    // TIMER moves 18.2 times a second: a look just after its tick would give the music a whole tick that has not
    // passed. The system's clock of microseconds, when it has one, gives the music the time that has.
    if(m->host.hw.microseconds) return (double)m->host.hw.microseconds(m->host.hw.ctx) / 1e6;
    return rbi_clock(m);
}

void rbi_music_start(rbi_machine *m)
{
    m->music_ticks = 0;
    if(!m->snd.playing && !m->snd.count)
    {
        m->music_last = -1;
        return;
    }
    // A system may do its own work as its clock is read, as DOS64 redraws its screen on the way back from the call:
    // the music's time starts from a second look, so that what the first one took is not given to the notes.
    if(m->host.hw.microseconds) rbi_music_now(m);
    m->music_last = rbi_music_now(m);
}

/** The music clock's whole ticks since it was last looked at, the fraction kept for the next look. */
static uint32_t music_elapsed(rbi_machine *m)
{
    double now = rbi_music_now(m);
    if(m->music_last < 0)
    {
        m->music_last  = now;
        m->music_ticks = 0;
        return 0;
    }
    double gone =
        m->host.hw.microseconds ? (now > m->music_last ? now - m->music_last : 0) : elapsed(m->music_last, now);
    m->music_last = now;
    m->music_ticks += gone * RBSND_CLOCK_HZ;
    uint32_t whole = (uint32_t)m->music_ticks;
    m->music_ticks -= whole;
    return whole;
}

void rbi_music_sync(rbi_machine *m)
{
    if(!m->snd.playing && !m->snd.count)
    {
        m->music_last = -1;
        return;
    }
    uint32_t whole = music_elapsed(m);
    if(whole) rbsnd_advance(&m->snd, whole);
}

static void snd_tone(void *ctx, uint16_t divisor)
{
    rbi_machine *m = ctx;
    if(m->host.sound && m->host.sound->tone) m->host.sound->tone(m->host.sound->ctx, divisor);
}

static void snd_silence(void *ctx)
{
    rbi_machine *m = ctx;
    if(m->host.sound && m->host.sound->silence) m->host.sound->silence(m->host.sound->ctx);
}

/** Time passing while the music waits: the host's, or the console's clock's ticks. */
static uint32_t snd_wait(void *ctx)
{
    rbi_machine *m = ctx;
    if(m->host.hw.microseconds)
    {
        // The music's own clock, which its looks between statements follow too: the time a wait gives is not given
        // again by the next look, nor the time before the music started by the first wait
        if(m->music_last < 0) music_elapsed(m);
        for(;;)
        {
            uint32_t ticks = music_elapsed(m);
            if(ticks) return ticks;
            if(m->host.sound && m->host.sound->wait) m->host.sound->wait(m->host.sound->ctx);
        }
    }
    if(m->host.sound && m->host.sound->wait) return m->host.sound->wait(m->host.sound->ctx);
    if(!m->host.screen.clock.now) return 64;  // no clock: the music's time passes at once
    double start = rbi_clock(m), now;
    while((now = rbi_clock(m)) == start) {}
    uint32_t ticks = (uint32_t)(elapsed(start, now) * RBSND_CLOCK_HZ);
    return ticks ? ticks : 1;
}

/* ---- Setting up ------------------------------------------------------------------------------------------------- */

static const rbio_host no_files;

int rbi_parts_init(rbi_machine *m)
{
    rbs_env env        = m->host.screen;
    env.keyboard.ctx   = m;
    env.keyboard.read  = kb_read;
    env.keyboard.wait  = kb_wait;
    env.keyboard.sleep = kb_sleep;
    rbs_init(&m->con, &m->gfx, &env);
    rbio_init(&m->io, m->host.files ? m->host.files : &no_files, m->host.files_ctx, &m->heap);
    int err = RB_OK;
    if(m->host.environment) err = rbio_env_init(&m->io, m->host.environment);
    if(!err && m->host.command) err = rbio_set_command(&m->io, m->host.command);
    m->snd_out = (rbsnd_output){m, snd_tone, snd_silence, snd_wait};
    rbsnd_init(&m->snd, &m->snd_out);
    for(int i = 0; i < RBI_TRAPS; i++) m->traps[i].handler = RBIR_NO_OP;
    m->music_last = -1;
    m->lwidth     = 80;
    if(!err) err = hw_init(m);
    if(err) rbi_parts_free(m);
    return err;
}

void rbi_parts_end(rbi_machine *m)
{
    rbio_close_all(&m->io);
    rbsnd_stop(&m->snd);
    if(m->printer && m->io.host->printer_close) m->io.host->printer_close(m->io.ctx, m->printer);
    m->printer = NULL;
}

void rbi_parts_free(rbi_machine *m)
{
    rbhw_free(m->hw);
    m->hw = NULL;
    rbio_free(&m->io);
    rbs_free(&m->con);
    free(m->refs);
    m->refs = NULL;
}

void rbi_forget_fields(rbi_machine *m, const void *from, const void *to)
{
    const uint8_t *lo = from, *hi = to;
    if(!m->fields_used) return;  // no FIELD ran: a frame's return need not look at every file
    for(int n = 1; n <= RBIO_FILES_MAX; n++)
    {
        rbio_file *f = m->io.files[n];
        if(!f) continue;
        size_t k = 0;
        for(size_t i = 0; i < f->nfields; i++)
        {
            const uint8_t *p = (const uint8_t *)f->fields[i];
            if(p < lo || p >= hi) f->fields[k++] = f->fields[i];
        }
        f->nfields = k;
    }
}

/* ---- Events ----------------------------------------------------------------------------------------------------- */

/** The traps an event's statement names: [first, last). */
static int trap_range(rbi_machine *m, const rbir_insn *in, bool on, int *first, int *last)
{
    long n = in->b == RBIR_NO_OP ? -1 : (long)rbrt_value(rbi_num(m, in->b, (rbir_type)in->t));
    switch(in->x)
    {
        case RBIR_EV_TIMER:
            *first = RBI_TRAP_TIMER;
            break;
        case RBIR_EV_PLAY:
            *first = RBI_TRAP_PLAY;
            break;
        case RBIR_EV_PEN:
            *first = RBI_TRAP_PEN;
            break;
        case RBIR_EV_KEY:
            if(n == 0 && !on)
            {
                *first = RBI_TRAP_KEY + 1;
                *last  = RBI_TRAP_KEY + 32;
                return RB_OK;
            }
            if(n < 1 || (n > 25 && n != 30 && n != 31)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            *first = RBI_TRAP_KEY + (int)n;
            break;
        case RBIR_EV_COM:
            if(n < 1 || n > 2) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            *first = RBI_TRAP_COM + (int)n;
            break;
        case RBIR_EV_STRIG:
            if(n == -1 && in->b == RBIR_NO_OP && !on)
            {
                *first = RBI_TRAP_STRIG;
                *last  = RBI_TRAP_STRIG + 8;
                return RB_OK;
            }
            if(n < 0 || n > 6 || (n & 1)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            *first = RBI_TRAP_STRIG + (int)n;
            break;
        default:
            return RB_ERR_INTERNAL;
    }
    *last = *first + 1;
    return RB_OK;
}

static void update_trapping(rbi_machine *m)
{
    m->trapping = false;
    for(int i = 0; i < RBI_TRAPS; i++)
        if(m->traps[i].state != RBIR_EVENT_OFF) m->trapping = true;
}

/** Bytes waiting at a serial port's open file, 0 when none is open. */
static size_t com_waiting(rbi_machine *m, int port)
{
    for(int n = 1; n <= RBIO_FILES_MAX; n++)
    {
        rbio_file *f = m->io.files[n];
        if(!f || f->device != RBIO_DEV_COM || f->port != port || !m->io.host->com_status) continue;
        size_t waiting = 0, room = 0;
        if(m->io.host->com_status(m->io.ctx, f->handle, &waiting, &room)) return 0;
        return waiting;
    }
    return 0;
}

int rbi_on_event(rbi_machine *m, const rbir_insn *in)
{
    int first, last;
    if(in->x == RBIR_EV_TIMER)
    {
        int32_t n = (int32_t)rbrt_value(rbi_num(m, in->b, (rbir_type)in->t));
        if(n < 1 || n > 86400) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        m->timer_period = n;
        m->timer_start  = rbi_clock(m);
    }
    if(in->x == RBIR_EV_PLAY)
    {
        int n   = (int)rbrt_value(rbi_num(m, in->b, (rbir_type)in->t));
        int err = rbsnd_on_play(&m->snd, n);
        if(err) return err;
    }
    int err = trap_range(m, in, true, &first, &last);
    if(err) return err;
    for(int i = first; i < last; i++) m->traps[i].handler = in->a;
    return RB_OK;
}

int rbi_event(rbi_machine *m, const rbir_insn *in)
{
    int first, last;
    int err = trap_range(m, in, false, &first, &last);
    if(err) return err;
    for(int i = first; i < last; i++)
    {
        rbi_trap *t = &m->traps[i];
        if(in->c == RBIR_EVENT_ON && t->state == RBIR_EVENT_OFF)
        {
            // Trapping starts afresh: what came while it was off is lost
            if(i == RBI_TRAP_TIMER) m->timer_start = rbi_clock(m);
            if(i == RBI_TRAP_PLAY) rbsnd_take_event(&m->snd);
            if(i >= RBI_TRAP_COM + 1 && i <= RBI_TRAP_COM + 2)
                m->com_seen[i - RBI_TRAP_COM - 1] = com_waiting(m, i - RBI_TRAP_COM);
        }
        t->state = (uint8_t)in->c;
        if(in->c == RBIR_EVENT_OFF) t->pending = false;
    }
    update_trapping(m);
    return RB_OK;
}

/** Notes an event of a trap that is ON or STOP and has a handler. */
static void note(rbi_machine *m, int trap)
{
    rbi_trap *t = &m->traps[trap];
    if(t->state != RBIR_EVENT_OFF && t->handler != RBIR_NO_OP) t->pending = true;
}

int rbi_poll(rbi_machine *m)
{
    rbi_music_sync(m);
    if(!m->trapping) return -1;
    rbi_trap *t = &m->traps[RBI_TRAP_TIMER];
    if(t->state != RBIR_EVENT_OFF && m->timer_period)
    {
        double now = rbi_clock(m);
        if(elapsed(m->timer_start, now) >= m->timer_period)
        {
            m->timer_start = now;
            note(m, RBI_TRAP_TIMER);
        }
    }
    for(int n = 1; n <= 31; n++)
        if(m->traps[RBI_TRAP_KEY + n].state != RBIR_EVENT_OFF)
        {
            take_keys(m);
            break;
        }
    if(m->traps[RBI_TRAP_PLAY].state != RBIR_EVENT_OFF && rbsnd_take_event(&m->snd)) note(m, RBI_TRAP_PLAY);
    for(int p = 1; p <= 2; p++)
    {
        if(m->traps[RBI_TRAP_COM + p].state == RBIR_EVENT_OFF) continue;
        size_t w = com_waiting(m, p);
        if(w > m->com_seen[p - 1]) note(m, RBI_TRAP_COM + p);
        m->com_seen[p - 1] = w;
    }
    bool polled = false;
    for(int b = 0; b < 8; b++)
    {
        if(m->traps[RBI_TRAP_STRIG + b].state == RBIR_EVENT_OFF) continue;
        if(!polled) rbhw_poll(m->hw);
        polled = true;
        if(rbhw_strig_event(m->hw, b) ||
           (m->host.device_event && m->host.device_event(m->host.device_ctx, RBI_DEVICE_STRIG, b)))
            note(m, RBI_TRAP_STRIG + b);
    }
    if(m->host.device_event)
    {
        if(m->traps[RBI_TRAP_PEN].state != RBIR_EVENT_OFF &&
           m->host.device_event(m->host.device_ctx, RBI_DEVICE_PEN, 0))
            note(m, RBI_TRAP_PEN);
    }
    for(int i = 0; i < RBI_TRAPS; i++)
    {
        rbi_trap *e = &m->traps[i];
        if(e->pending && e->state == RBIR_EVENT_ON && !e->held && e->handler != RBIR_NO_OP) return i;
    }
    return -1;
}

/* ---- SLEEP ------------------------------------------------------------------------------------------------------ */

int rbi_sleep(rbi_machine *m, bool has_seconds, long seconds)
{
    if(!m->trapping && (!rbi_music_on(m) || !m->host.screen.keyboard.sleep))
    {
        // Nothing to wake it but a key: the keys the machine keeps were typed before, and do not end it
        rbs_sleep(&m->con, has_seconds, seconds);
        m->music_last = -1;
        return RB_OK;
    }
    // Events and the music go on while it sleeps, as QBasic's timer interrupt plays the music in the background
    const rbs_keyboard *k     = &m->host.screen.keyboard;
    double              start = rbi_clock(m);
    size_t              keys  = m->nkeys;
    for(;;)
    {
        take_keys(m);
        if(m->nkeys > keys || rbi_poll(m) >= 0) return RB_OK;
        double done = elapsed(start, rbi_clock(m));
        if(has_seconds && seconds > 0 && done >= (double)seconds) return RB_OK;
        if(!m->trapping && !rbi_music_on(m))
        {
            // The music has ended: the rest of the wait at once
            if(k->sleep) k->sleep(k->ctx, has_seconds && seconds > 0 ? (long)(((double)seconds - done) * 1000) : -1);
            m->music_last = -1;
            return RB_OK;
        }
        if(k->sleep) k->sleep(k->ctx, 50);
    }
}

void rbi_music_play_out(rbi_machine *m)
{
    if(!m->snd.background && rbi_music_on(m)) rbi_music_finish(m);
}

void rbi_music_finish(rbi_machine *m)
{
    const rbs_keyboard *k = &m->host.screen.keyboard;
    if(!k->sleep || !m->host.screen.clock.now)
    {
        // No clock to follow: the sound's own waits
        while(rbi_music_on(m)) rbsnd_advance(&m->snd, snd_wait(m));
        return;
    }
    for(rbi_music_sync(m); rbi_music_on(m); rbi_music_sync(m)) k->sleep(k->ctx, 10);
}