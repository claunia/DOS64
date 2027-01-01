// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdckbd.c
 * @brief The keyboard, from DOS64's key events (D252), and the mouse.
 */

#include "pdcdos64.h"

/* The keys of the scan codes that give no character, as on DOS. */
static short key_table[] =
{
    -1,             ALT_ESC,        -1,             0,
    -1,             -1,             -1,             -1,
    -1,             -1,             -1,             -1,
    -1,             -1,             ALT_BKSP,       KEY_BTAB,
    ALT_Q,          ALT_W,          ALT_E,          ALT_R,
    ALT_T,          ALT_Y,          ALT_U,          ALT_I,
    ALT_O,          ALT_P,          ALT_LBRACKET,   ALT_RBRACKET,
    ALT_ENTER,      -1,             ALT_A,          ALT_S,
    ALT_D,          ALT_F,          ALT_G,          ALT_H,
    ALT_J,          ALT_K,          ALT_L,          ALT_SEMICOLON,
    ALT_FQUOTE,     ALT_BQUOTE,     -1,             ALT_BSLASH,
    ALT_Z,          ALT_X,          ALT_C,          ALT_V,
    ALT_B,          ALT_N,          ALT_M,          ALT_COMMA,
    ALT_STOP,       ALT_FSLASH,     -1,             ALT_PADSTAR,
    -1,             -1,             -1,             KEY_F(1),
    KEY_F(2),       KEY_F(3),       KEY_F(4),       KEY_F(5),
    KEY_F(6),       KEY_F(7),       KEY_F(8),       KEY_F(9),
    KEY_F(10),      -1,             -1,             KEY_HOME,
    KEY_UP,         KEY_PPAGE,      ALT_PADMINUS,   KEY_LEFT,
    KEY_B2,         KEY_RIGHT,      ALT_PADPLUS,    KEY_END,
    KEY_DOWN,       KEY_NPAGE,      KEY_IC,         KEY_DC,
    KEY_F(13),      KEY_F(14),      KEY_F(15),      KEY_F(16),
    KEY_F(17),      KEY_F(18),      KEY_F(19),      KEY_F(20),
    KEY_F(21),      KEY_F(22),      KEY_F(25),      KEY_F(26),
    KEY_F(27),      KEY_F(28),      KEY_F(29),      KEY_F(30),
    KEY_F(31),      KEY_F(32),      KEY_F(33),      KEY_F(34),
    KEY_F(37),      KEY_F(38),      KEY_F(39),      KEY_F(40),
    KEY_F(41),      KEY_F(42),      KEY_F(43),      KEY_F(44),
    KEY_F(45),      KEY_F(46),      -1,             CTL_LEFT,
    CTL_RIGHT,      CTL_END,        CTL_PGDN,       CTL_HOME,
    ALT_1,          ALT_2,          ALT_3,          ALT_4,
    ALT_5,          ALT_6,          ALT_7,          ALT_8,
    ALT_9,          ALT_0,          ALT_MINUS,      ALT_EQUAL,
    CTL_PGUP,       KEY_F(11),      KEY_F(12),      KEY_F(23),
    KEY_F(24),      KEY_F(35),      KEY_F(36),      KEY_F(47),
    KEY_F(48),      CTL_UP,         CTL_PADMINUS,   CTL_PADCENTER,
    CTL_PADPLUS,    CTL_DOWN,       CTL_INS,        CTL_DEL,
    CTL_TAB,        CTL_PADSLASH,   CTL_PADSTAR,    ALT_HOME,
    ALT_UP,         ALT_PGUP,       -1,             ALT_LEFT,
    -1,             ALT_RIGHT,      -1,             ALT_END,
    ALT_DOWN,       ALT_PGDN,       ALT_INS,        ALT_DEL,
    ALT_PADSLASH,   ALT_TAB,        ALT_PADENTER,   -1
};

static struct
{
    unsigned pressed, released;
} button[3];

static bool mouse_avail, mouse_vis, mouse_moved, mouse_button;
static int  mouse_scroll, mouse_x, mouse_y, last_x = -1, last_y = -1;
static unsigned mouse_down;

/* The key read and not yet taken, or -1, and the shift state with it. */
static int      pending = -1;
static unsigned shifts;
static uint8_t  modifier_alone;  ///< The modifier pressed with nothing after it yet, or 0.

void PDC_dos64_keyboard(bool events)
{ dos64_keyboard_raw(events ? DOS64_KEYBOARD_MODE_KEYS : DOS64_KEYBOARD_MODE_NORMAL); }

unsigned long PDC_get_input_fd(void)
{
    PDC_LOG(("PDC_get_input_fd() - called\n"));

    return 0;
}

void PDC_set_keyboard_binary(bool on)
{
    // Whether Ctrl-C is a character is SP->raw_inp, which take() looks at.
    PDC_LOG(("PDC_set_keyboard_binary() - called\n"));
    (void)on;
}

/* The key of a modifier's key code, or 0. */
static int modifier_key(uint8_t key)
{
    switch(key)
    {
        case 0x2A:
            return KEY_SHIFT_L;
        case 0x36:
            return KEY_SHIFT_R;
        case 0x1D:
            return KEY_CONTROL_L;
        case 0x9D:
            return KEY_CONTROL_R;
        case 0x38:
            return KEY_ALT_L;
        case 0xB8:
            return KEY_ALT_R;
        default:
            return 0;
    }
}

/* Ctrl-C outside raw mode: DOS's break, which calls the program's handler or ends the program. */
static void interrupt_program(void)
{
    PDC_dos64_keyboard(FALSE);
    dos64_keyboard_stuff(0x2E03);
    dos64_console_status();
    dos64_console_flush();
    PDC_dos64_keyboard(TRUE);
}

/* The curses key of an event, or -1 for none. */
static int take(const dos64_key_event *event)
{
    const int modifier = modifier_key(event->key);

    shifts = event->shifts;

    if(event->flags & DOS64_KEY_EVENT_RELEASED)
    {
        const bool alone = modifier && modifier_alone == event->key;

        modifier_alone = 0;

        return alone && SP->return_key_modifiers ? modifier : -1;
    }

    if(modifier && !(event->flags & DOS64_KEY_EVENT_CHARACTER))
    {
        if(!(event->flags & DOS64_KEY_EVENT_REPEAT)) modifier_alone = event->key;

        return -1;
    }

    modifier_alone = 0;

    if(!event->word) return -1;

    int       key  = event->word & 0xFF;
    const int scan = event->word >> 8;

    if(scan == 0x1C && key == 0x0A) return CTL_ENTER;
    if(scan == 0xE0 && key == 0x0D) return PADENTER;
    if(scan == 0xE0 && key == 0x0A) return CTL_PADENTER;
    if(scan == 0x37 && key == 0x2A) return PADSTAR;
    if(scan == 0x4A && key == 0x2D) return PADMINUS;
    if(scan == 0x4E && key == 0x2B) return PADPLUS;
    if(scan == 0xE0 && key == 0x2F) return PADSLASH;

    if(key == 0 || (key == 0xE0 && scan > 53 && scan != 86))
    {
        if(scan >= (int)(sizeof(key_table) / sizeof(key_table[0]))) return -1;

        key = key_table[scan];

        if(shifts & (DOS64_KEY_LEFT_SHIFT | DOS64_KEY_RIGHT_SHIFT))
        {
            switch(key)
            {
                case KEY_HOME:
                    return KEY_SHOME;
                case KEY_UP:
                    return KEY_SUP;
                case KEY_PPAGE:
                    return KEY_SPREVIOUS;
                case KEY_LEFT:
                    return KEY_SLEFT;
                case KEY_RIGHT:
                    return KEY_SRIGHT;
                case KEY_END:
                    return KEY_SEND;
                case KEY_DOWN:
                    return KEY_SDOWN;
                case KEY_NPAGE:
                    return KEY_SNEXT;
                case KEY_IC:
                    return KEY_SIC;
                case KEY_DC:
                    return KEY_SDC;
                default:
                    break;
            }
        }

        return key;
    }

    if(key == 3 && !SP->raw_inp)
    {
        interrupt_program();
        return -1;
    }

    return (int)PDC_dos64_character((unsigned char)key);
}

/* Reads key events until one gives a key, or none is left. */
static void read_keys(void)
{
    dos64_key_event event;

    while(pending < 0 && dos64_keyboard_keys(&event, 1, 0) == 1) pending = take(&event);
}

void PDC_dos64_mouse_cell(int *width, int *height)
{
    dos64_mouse_info info;

    *width = *height = 8;

    if(dos64_mouse_get_info(&info) < 0) return;

    const int columns = PDC_get_columns(), rows = PDC_get_rows();

    if((int)info.width >= columns) *width = (int)info.width / columns;
    if((int)info.height >= rows) *height = (int)info.height / rows;
}

/* Looks at the mouse: true when it did something to report. */
static bool read_mouse(void)
{
    static const int   button_map[3] = {0, 2, 1};  // Curses' second button is the middle one.
    dos64_mouse_status status;

    if(dos64_mouse_get_status(&status) < 0) return FALSE;

    mouse_x      = status.x;
    mouse_y      = status.y;
    mouse_button = FALSE;

    for(int i = 0; i < 3; i++)
    {
        dos64_mouse_count count = {0};

        dos64_mouse_releases(button_map[i], &count);
        button[i].released = (unsigned)count.count;

        if(count.count > 0)
        {
            mouse_x      = count.x;
            mouse_y      = count.y;
            mouse_button = TRUE;
        }

        dos64_mouse_presses(button_map[i], &count);
        button[i].pressed = (unsigned)count.count;

        if(count.count > 0)
        {
            mouse_x      = count.x;
            mouse_y      = count.y;
            mouse_button = TRUE;
        }
    }

    mouse_down   = status.buttons;
    mouse_scroll = status.wheel;

    int width, height;

    PDC_dos64_mouse_cell(&width, &height);

    mouse_moved = !mouse_button && status.buttons && (status.x / width != last_x || status.y / height != last_y);

    return mouse_button || mouse_scroll || mouse_moved;
}

bool PDC_check_key(void)
{
    if(mouse_vis && (mouse_button || mouse_scroll || mouse_moved || read_mouse())) return TRUE;

    read_keys();

    return pending >= 0;
}

static int mouse_event(void)
{
    static const int button_map[3] = {0, 2, 1};
    short            shift_flags   = 0;
    int              width, height;

    memset(&SP->mouse_status, 0, sizeof(SP->mouse_status));

    SP->key_code = TRUE;

    if(shifts & (DOS64_KEY_LEFT_SHIFT | DOS64_KEY_RIGHT_SHIFT)) shift_flags |= BUTTON_SHIFT;
    if(shifts & DOS64_KEY_CTRL) shift_flags |= BUTTON_CONTROL;
    if(shifts & DOS64_KEY_ALT) shift_flags |= BUTTON_ALT;

    PDC_dos64_mouse_cell(&width, &height);

    if(mouse_scroll)
    {
        // The wheel's steps are negative away from the user.
        SP->mouse_status.changes = mouse_scroll < 0 ? PDC_MOUSE_WHEEL_UP : PDC_MOUSE_WHEEL_DOWN;
        SP->mouse_status.x       = -1;
        SP->mouse_status.y       = -1;
        mouse_scroll             = 0;

        return KEY_MOUSE;
    }

    if(mouse_moved)
    {
        SP->mouse_status.changes = PDC_MOUSE_MOVED;

        for(int i = 0; i < 3; i++)
            if(mouse_down & (1U << button_map[i]))
            {
                SP->mouse_status.button[i] = BUTTON_MOVED | shift_flags;
                SP->mouse_status.changes |= 1 << i;
            }
    }
    else
    {
        for(int i = 0; i < 3; i++)
        {
            if(button[i].pressed)
            {
                // A click is a press followed at once by a release.
                if(!button[i].released)
                {
                    dos64_mouse_count count = {0};

                    if(SP->mouse_wait)
                    {
                        napms(SP->mouse_wait);
                        dos64_mouse_releases(button_map[i], &count);
                    }

                    SP->mouse_status.button[i] = count.count ? BUTTON_CLICKED : BUTTON_PRESSED;
                }
                else
                    SP->mouse_status.button[i] = BUTTON_CLICKED;
            }

            if(button[i].pressed || button[i].released)
            {
                SP->mouse_status.button[i] |= shift_flags;
                SP->mouse_status.changes |= 1 << i;
            }
        }
    }

    SP->mouse_status.x = mouse_x / width;
    SP->mouse_status.y = mouse_y / height;

    last_x       = SP->mouse_status.x;
    last_y       = SP->mouse_status.y;
    mouse_button = FALSE;
    mouse_moved  = FALSE;

    return KEY_MOUSE;
}

int PDC_get_key(void)
{
    SP->key_modifiers = 0;

    if(mouse_vis && (mouse_button || mouse_scroll || mouse_moved)) return mouse_event();

    read_keys();

    const int key = pending;

    pending = -1;

    if(key < 0) return -1;

    if(shifts & (DOS64_KEY_LEFT_SHIFT | DOS64_KEY_RIGHT_SHIFT)) SP->key_modifiers |= PDC_KEY_MODIFIER_SHIFT;
    if(shifts & DOS64_KEY_CTRL) SP->key_modifiers |= PDC_KEY_MODIFIER_CONTROL;
    if(shifts & DOS64_KEY_ALT) SP->key_modifiers |= PDC_KEY_MODIFIER_ALT;
    if(shifts & DOS64_KEY_NUM_LOCK) SP->key_modifiers |= PDC_KEY_MODIFIER_NUMLOCK;

    // Curses' keys begin past the Latin-1 characters; characters past them, as in UTF-8, are not keys.
    SP->key_code = key >= KEY_MIN && key <= KEY_MAX;

    return key;
}

void PDC_flushinp(void)
{
    dos64_key_event event;

    PDC_LOG(("PDC_flushinp() - called\n"));

    pending = -1;

    while(dos64_keyboard_keys(&event, 1, 0) == 1) shifts = event.shifts;

    dos64_console_flush();
}

bool PDC_has_mouse(void)
{
    if(!mouse_avail) mouse_avail = dos64_mouse_reset() > 0;

    return mouse_avail;
}

int PDC_mouse_set(void)
{
    const unsigned long events = SP->_trap_mbe;

    if(events && !mouse_avail) mouse_avail = PDC_has_mouse();

    if(events && mouse_avail && !mouse_vis)
    {
        dos64_mouse_show();
        mouse_vis = TRUE;
    }
    else if(!events && mouse_avail && mouse_vis)
    {
        dos64_mouse_hide();
        mouse_vis = FALSE;
    }

    return mouse_avail || !events ? OK : ERR;
}

int PDC_modifiers_set(void)
{
    modifier_alone = 0;

    return OK;
}