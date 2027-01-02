// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_dos64joystick.c
 * @brief SDL's joysticks and game controllers on DOS64: its USB joysticks, gamepads and Xbox controllers.
 */
#include "SDL_internal.h"

#ifdef SDL_JOYSTICK_DOS64

#include <dos64.h>

#include "joystick/SDL_joystick_c.h"
#include "joystick/SDL_sysjoystick.h"

#define JOYSTICKS 16

// The joysticks plugged in, in DOS64's order.
static struct
{
    dos64_joystick_info info;
    SDL_JoystickID      instance;
} sticks[JOYSTICKS];

static int stick_count = 0;

/* DOS64's number of the joystick @p id, -1 once it is unplugged: the others' numbers change then. */
static int index_of(Uint32 id)
{
    dos64_joystick_info info;
    unsigned            i;

    SDL_zero(info);
    info.size = sizeof(info);

    for (i = 0; i < JOYSTICKS && dos64_joystick_get_info(i, &info) >= 0; i++) {
        if (info.id == id) {
            return (int)i;
        }
    }

    return -1;
}

static void DOS64_JoystickDetect(void)
{
    dos64_joystick_info found[JOYSTICKS];
    int                 count, i, j;

    for (count = 0; count < JOYSTICKS; count++) {
        SDL_zero(found[count]);
        found[count].size = sizeof(found[count]);

        if (dos64_joystick_get_info((unsigned)count, &found[count]) < 0) {
            break;
        }
    }

    // Those that went away.
    for (i = 0; i < stick_count;) {
        for (j = 0; j < count && found[j].id != sticks[i].info.id; j++) {
        }

        if (j < count) {
            i++;
        } else {
            const SDL_JoystickID instance = sticks[i].instance;

            stick_count--;
            SDL_memmove(&sticks[i], &sticks[i + 1], (size_t)(stick_count - i) * sizeof(sticks[0]));
            SDL_PrivateJoystickRemoved(instance);
        }
    }

    // Those that are new.
    for (j = 0; j < count && stick_count < JOYSTICKS; j++) {
        for (i = 0; i < stick_count && sticks[i].info.id != found[j].id; i++) {
        }

        if (i == stick_count) {
            sticks[stick_count].info     = found[j];
            sticks[stick_count].instance = SDL_GetNextObjectID();
            stick_count++;
            SDL_PrivateJoystickAdded(sticks[stick_count - 1].instance);
        }
    }
}

static bool DOS64_JoystickInit(void)
{
    stick_count = 0;
    DOS64_JoystickDetect();
    return true;
}

static int DOS64_JoystickGetCount(void)
{
    return stick_count;
}

static bool DOS64_JoystickIsDevicePresent(Uint16 vendor, Uint16 product, Uint16 version, const char *name)
{
    int i;

    // For SDL's other drivers, which DOS64's build has none of.
    (void)version;
    (void)name;

    for (i = 0; i < stick_count; i++) {
        if (sticks[i].info.vendor == vendor && sticks[i].info.product == product) {
            return true;
        }
    }

    return false;
}

static const char *DOS64_JoystickGetDeviceName(int device_index)
{
    return sticks[device_index].info.name;
}

static const char *DOS64_JoystickGetDevicePath(int device_index)
{
    return NULL;
}

static int DOS64_JoystickGetDeviceSteamVirtualGamepadSlot(int device_index)
{
    return -1;
}

static int DOS64_JoystickGetDevicePlayerIndex(int device_index)
{
    return -1;
}

static void DOS64_JoystickSetDevicePlayerIndex(int device_index, int player_index)
{
}

static SDL_GUID DOS64_JoystickGetDeviceGUID(int device_index)
{
    const dos64_joystick_info *info = &sticks[device_index].info;

    return SDL_CreateJoystickGUID(SDL_HARDWARE_BUS_USB, info->vendor, info->product, 0, NULL, info->name, 0, 0);
}

static SDL_JoystickID DOS64_JoystickGetDeviceInstanceID(int device_index)
{
    return sticks[device_index].instance;
}

static bool DOS64_JoystickOpen(SDL_Joystick *joystick, int device_index)
{
    const dos64_joystick_info *info = &sticks[device_index].info;

    joystick->instance_id = sticks[device_index].instance;
    joystick->hwdata      = (struct joystick_hwdata *)SDL_malloc(sizeof(uint32_t));

    if (!joystick->hwdata) {
        return false;
    }

    *(uint32_t *)joystick->hwdata = info->id;
    joystick->naxes               = info->axis_count;
    joystick->nhats               = info->hat_count;
    joystick->nbuttons            = info->button_count;
    return true;
}

static bool DOS64_JoystickRumble(SDL_Joystick *joystick, Uint16 low_frequency_rumble, Uint16 high_frequency_rumble)
{
    return SDL_Unsupported();
}

static bool DOS64_JoystickRumbleTriggers(SDL_Joystick *joystick, Uint16 left_rumble, Uint16 right_rumble)
{
    return SDL_Unsupported();
}

static bool DOS64_JoystickSetLED(SDL_Joystick *joystick, Uint8 red, Uint8 green, Uint8 blue)
{
    return SDL_Unsupported();
}

static bool DOS64_JoystickSendEffect(SDL_Joystick *joystick, const void *data, int size)
{
    return SDL_Unsupported();
}

static bool DOS64_JoystickSetSensorsEnabled(SDL_Joystick *joystick, bool enabled)
{
    return SDL_Unsupported();
}

static void DOS64_JoystickUpdate(SDL_Joystick *joystick)
{
    // The hats' directions, clockwise from up, as DOS64 numbers them.
    static const Uint8 hats[] = { SDL_HAT_UP,   SDL_HAT_RIGHTUP,  SDL_HAT_RIGHT, SDL_HAT_RIGHTDOWN,
                                  SDL_HAT_DOWN, SDL_HAT_LEFTDOWN, SDL_HAT_LEFT,  SDL_HAT_LEFTUP };
    dos64_joystick_state state;
    const int            index = index_of(*(const uint32_t *)joystick->hwdata);
    int                  i;

    SDL_zero(state);
    state.size = sizeof(state);

    if (index < 0 || dos64_joystick_get_state((unsigned)index, &state) < 0) {
        return;
    }

    for (i = 0; i < joystick->naxes && i < DOS64_JOYSTICK_AXES; i++) {
        SDL_SendJoystickAxis(0, joystick, (Uint8)i, state.axes[i]);
    }

    for (i = 0; i < joystick->nhats && i < DOS64_JOYSTICK_HATS; i++) {
        SDL_SendJoystickHat(0, joystick, (Uint8)i, state.hats[i] < 8 ? hats[state.hats[i]] : SDL_HAT_CENTERED);
    }

    for (i = 0; i < joystick->nbuttons && i < DOS64_JOYSTICK_BUTTONS; i++) {
        SDL_SendJoystickButton(0, joystick, (Uint8)i, (state.buttons >> i) & 1);
    }
}

static void DOS64_JoystickClose(SDL_Joystick *joystick)
{
    SDL_free(joystick->hwdata);
    joystick->hwdata = NULL;
}

static void DOS64_JoystickQuit(void)
{
    stick_count = 0;
}

static void button(SDL_InputMapping *input, Uint8 number)
{
    input->kind   = EMappingKind_Button;
    input->target = number;
}

static void axis(SDL_InputMapping *input, Uint8 number)
{
    input->kind   = EMappingKind_Axis;
    input->target = number;
}

static void direction(SDL_InputMapping *input, Uint8 mask)
{
    input->kind   = EMappingKind_Hat;
    input->target = mask;  // Of the first hat.
}

/* An Xbox controller's buttons and axes come in DOS64's own order; SDL's list of mappings has the others'. */
static bool DOS64_JoystickGetGamepadMapping(int device_index, SDL_GamepadMapping *out)
{
    const dos64_joystick_info *info = &sticks[device_index].info;

    if (info->kind != DOS64_JOYSTICK_XBOX360 && info->kind != DOS64_JOYSTICK_XBOXONE) {
        return false;
    }

    button(&out->a, 0);
    button(&out->b, 1);
    button(&out->x, 2);
    button(&out->y, 3);
    button(&out->leftshoulder, 4);
    button(&out->rightshoulder, 5);
    button(&out->back, 6);
    button(&out->start, 7);
    button(&out->leftstick, 8);
    button(&out->rightstick, 9);
    button(&out->guide, 10);
    axis(&out->leftx, 0);
    axis(&out->lefty, 1);
    axis(&out->rightx, 2);
    axis(&out->righty, 3);
    axis(&out->lefttrigger, 4);
    axis(&out->righttrigger, 5);
    direction(&out->dpup, SDL_HAT_UP);
    direction(&out->dpdown, SDL_HAT_DOWN);
    direction(&out->dpleft, SDL_HAT_LEFT);
    direction(&out->dpright, SDL_HAT_RIGHT);
    return true;
}

SDL_JoystickDriver SDL_DOS64_JoystickDriver = {
    DOS64_JoystickInit,
    DOS64_JoystickGetCount,
    DOS64_JoystickDetect,
    DOS64_JoystickIsDevicePresent,
    DOS64_JoystickGetDeviceName,
    DOS64_JoystickGetDevicePath,
    DOS64_JoystickGetDeviceSteamVirtualGamepadSlot,
    DOS64_JoystickGetDevicePlayerIndex,
    DOS64_JoystickSetDevicePlayerIndex,
    DOS64_JoystickGetDeviceGUID,
    DOS64_JoystickGetDeviceInstanceID,
    DOS64_JoystickOpen,
    DOS64_JoystickRumble,
    DOS64_JoystickRumbleTriggers,
    DOS64_JoystickSetLED,
    DOS64_JoystickSendEffect,
    DOS64_JoystickSetSensorsEnabled,
    DOS64_JoystickUpdate,
    DOS64_JoystickClose,
    DOS64_JoystickQuit,
    DOS64_JoystickGetGamepadMapping
};

#endif