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
 * @file joystick.cpp
 * @brief The emulated PC's game port, fed from DOS64's joysticks and gamepads (D349).
 *
 * DOSBox emulates the game port, port 201h, and INT 15h AH=84h on it, with two joysticks of two axes and two buttons
 * each, which its SDL mapper would feed; DOS64's joysticks feed them instead, calibrated by DOS64. Joystick A is the
 * first device: its first two axes, or its first hat while that is pressed, and its first two buttons. Joystick B is
 * the second device, or, without one, the first device's third and fourth axes, a gamepad's right stick, and its third
 * and fourth buttons, as DOSBox's four-axis type does. VDM.INI's joysticktype chooses as in DOSBox: auto as said;
 * 2axis the first two devices, two axes each; 4axis the first device's four axes and buttons, 4axis_2 the second's,
 * and fcs and ch as 4axis, without their hats; disabled and hidden give the port nothing. A device plugged in or out
 * while the program runs comes or goes at the next poll.
 */

#include "joystick.h"

#include "hardware/input/joystick.h"

#include <dos64.h>

#include <cstdint>

namespace
{

bool started;

/** What the VDM knows of a device: its ID, axes and hats, asked for again when the ID changes. */
struct known_device
{
    uint32_t id;
    uint8_t  axes, hats;
};

known_device known[2];

/** The state of device @p index, false when there is none; @p device is kept up to date. */
bool read(unsigned index, dos64_joystick_state &state, known_device &device)
{
    state      = {};
    state.size = sizeof(state);

    if(dos64_joystick_get_state(index, &state) < 0) return false;

    if(state.id != device.id)
    {
        dos64_joystick_info info{};

        info.size = sizeof(info);

        if(dos64_joystick_get_info(index, &info) < 0) return false;

        device = {state.id, info.axis_count, info.hat_count};
    }

    return true;
}

/** A hat's direction as X and Y at their ends. */
void hat_position(uint8_t hat, int16_t &x, int16_t &y)
{
    static const int8_t dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

    x = static_cast<int16_t>(dx[hat] * DOS64_JOYSTICK_AXIS_MAX);
    y = static_cast<int16_t>(dy[hat] * DOS64_JOYSTICK_AXIS_MAX);
}

/** Feeds DOSBox's joystick @p which with two axes from @p first, or the hat, and two buttons from @p button. */
void feed(uint8_t which, const dos64_joystick_state &s, const known_device &d, unsigned first, unsigned button,
          bool use_hat)
{
    int16_t x = first < d.axes ? s.axes[first] : 0, y = first + 1 < d.axes ? s.axes[first + 1] : 0;

    if(use_hat && d.hats && s.hats[0] < 8) hat_position(s.hats[0], x, y);

    JOYSTICK_Enable(which, true);
    JOYSTICK_Move_X(which, x);
    JOYSTICK_Move_Y(which, y);
    JOYSTICK_Button(which, 0, (s.buttons >> button & 1) != 0);
    JOYSTICK_Button(which, 1, (s.buttons >> (button + 1) & 1) != 0);
}

}  // namespace

void VDM_JoystickStart()
{
    known[0] = known[1] = {};
    started             = joytype != JOY_DISABLED && joytype != JOY_ONLY_FOR_MAPPING && joytype != JOY_UNSET;
}

void VDM_JoystickPoll()
{
    if(!started) return;

    dos64_joystick_state first, second;
    bool                 have_first  = read(0, first, known[0]);
    bool                 have_second = have_first && read(1, second, known[1]);

    if(!have_first) known[0] = {};
    if(!have_second) known[1] = {};

    // 4axis_2 takes the second device as 4axis takes the first.
    const bool                  four_axes = joytype & (JOY_4AXIS | JOY_4AXIS_2 | JOY_FCS | JOY_CH);
    const bool                  use_first = !(joytype & JOY_4AXIS_2);
    const dos64_joystick_state &one       = use_first ? first : second;
    const known_device         &device    = use_first ? known[0] : known[1];
    const bool                  have_one  = use_first ? have_first : have_second;

    if(have_one)
        feed(0, one, device, 0, 0, true);
    else
        JOYSTICK_Enable(0, false);

    if(four_axes && have_one && device.axes >= 4)
        feed(1, one, device, 2, 2, false);
    else if(!four_axes && have_second)
        feed(1, second, known[1], 0, 0, true);
    else if((joytype & JOY_AUTO) && have_first && known[0].axes >= 4)
        feed(1, first, known[0], 2, 2, false);
    else
        JOYSTICK_Enable(1, false);
}

void VDM_JoystickStop()
{
    if(!started) return;

    started = false;
    JOYSTICK_Enable(0, false);
    JOYSTICK_Enable(1, false);
}