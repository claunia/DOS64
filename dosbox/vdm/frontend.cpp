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
 * @file frontend.cpp
 * @brief DOS64's frontend for DOSBox Staging's core, in place of its SDL GUI, mapper and renderers (D087).
 *
 * A text-mode program shares the console's screen (text.cpp, D086); graphics modes, the keyboard, the mouse and
 * timing come with M12's other backends. DOSBox's log goes to DOS64's kernel log.
 */

#include "config/config.h"
#include "dpmi.h"
#include "drive.h"
#include "gui/clipboard.h"
#include "gui/common.h"
#include "gui/mapper.h"
#include "gui/render/render.h"
#include "gui/titlebar.h"
#include "input.h"
#include "joystick.h"
#include "launch.h"
#include "libs/loguru/loguru.hpp"
#include "nls.h"
#include "text.h"

#include <dos64.h>
#include <SDL.h>

#include <thread>

// The log: DOS64's kernel log, which KLOG$ reads, never the screen, which is the DOS program's (DOS64's patch 0009).

static void log_line(void *user_data, const loguru::Message &message)
{
    (void)user_data;
    dos64_log("vdm", message.message);
}

void VDM_InitLog() { loguru::add_callback("dos64", log_line, nullptr, loguru::Verbosity_INFO); }

// The window and the presentation of frames.

void GFX_AddConfigSection()
{
    // DOSBox's main binds the mapper's keys to this section.
    control->AddSection("sdl");
}

void GFX_InitSdl() {}

void GFX_InitAndStartGui()
{
    VDM_MountDrives();
    VDM_KeybStart();
    VDM_DpmiStart();
    VDM_TextStart();
    VDM_InputStart();
    VDM_JoystickStart();
}

// Called once DOSBox has shut down, when the program ended normally.
void GFX_Destroy()
{
    VDM_TextStop();
    VDM_InputStop();
    VDM_JoystickStop();
    VDM_End();
}

void GFX_Quit() {}

bool GFX_HaveDesktopEnvironment() { return false; }

DosBox::Rect GFX_GetViewportSizeInPixels() { return {0, 0, 640, 400}; }

double GFX_GetHostRefreshRate() { return 60.0; }

PresentationMode GFX_GetPresentationMode() { return PresentationMode::DosRate; }

void GFX_MaybePresentFrame() {}

/**
 * Returns false only when the emulation is to end. DOSBox polls once each emulated millisecond, and while a sound card
 * plays the emulation yields here to the mixer's thread and the sound's (D171, D364): they are cooperative fibers
 * (D084), which otherwise run only while the emulation sleeps, ahead of real time, and a machine too slow to keep up
 * never sleeps. Without a sound card nothing is heard, and the mixer keeps to those sleeps.
 */
bool GFX_PollAndHandleEvents()
{
    VDM_InputPoll();
    VDM_JoystickPoll();
    VDM_TextSync(false);

    if(SDL_GetCurrentAudioDriver()) std::this_thread::yield();

    return true;
}

// The mouse: the console's, read in input.cpp; DOSBox's own driver draws the pointer.

void GFX_CenterMouse() {}

void GFX_SetMouseHint(const MouseHint requested_hint_id) { (void)requested_hint_id; }

void GFX_SetMouseCapture(const bool requested_capture) { (void)requested_capture; }

void GFX_SetMouseVisibility(const bool requested_visible) { (void)requested_visible; }

void GFX_SetMouseRawInput(const bool requested_raw_input) { (void)requested_raw_input; }

// The renderer: video.cpp draws the frames; DOSBox's scalers, shaders and settings are not used.

void RENDER_AddConfigSection(const ConfigPtr &conf) { conf->AddSection("render"); }

void RENDER_AddMessages() {}

AspectRatioCorrectionMode RENDER_GetAspectRatioCorrectionMode() { return AspectRatioCorrectionMode::Auto; }

std::string RENDER_GetCgaColorsSetting() { return "default"; }

void RENDER_SyncMonochromePaletteSetting(const enum MonochromePalette palette) { (void)palette; }

bool RENDER_NotifyVideoModeChanged(const VideoMode &video_mode)
{
    (void)video_mode;
    return false;
}

void RENDER_NotifyEgaModeWithVgaPalette() {}

// The mapper: keys come straight from DOS64's keyboard (M12), so nothing is bound.

bool autofire = false;

void MAPPER_AddHandler(MAPPER_Handler *handler, SDL_Scancode key, uint32_t mods, const char *event_name,
                       const char *button_name)
{
    (void)handler;
    (void)key;
    (void)mods;
    (void)event_name;
    (void)button_name;
}

void MAPPER_BindKeys(Section *sec) { (void)sec; }

void MAPPER_Run(bool pressed) { (void)pressed; }

void MAPPER_DisplayUI() {}

std::vector<std::string> MAPPER_GetEventNames(const std::string &prefix)
{
    (void)prefix;
    return {};
}

void MAPPER_AutoType(std::vector<std::string> &sequence, const uint32_t wait_ms, const uint32_t pacing_ms)
{
    (void)sequence;
    (void)wait_ms;
    (void)pacing_ms;
}

// The title bar: there is none.

void TITLEBAR_RefreshTitle() {}

void TITLEBAR_NotifyBooting() {}

void TITLEBAR_NotifyAudioCaptureStatus(const bool is_capturing) { (void)is_capturing; }

void TITLEBAR_NotifyVideoCaptureStatus(const bool is_capturing) { (void)is_capturing; }

void TITLEBAR_NotifyAudioMutedStatus(const bool is_muted) { (void)is_muted; }

void TITLEBAR_NotifyCyclesChanged() {}

// A program started or ended: the console shows what it left at once, as the next sync may not come.
void TITLEBAR_NotifyProgramName(const std::string &segment_name, const std::string &canonical_name)
{
    (void)segment_name;
    (void)canonical_name;
    VDM_TextSync(true);
}

// The clipboard: DOS64 has none yet.

bool CLIPBOARD_HasText() { return false; }

void CLIPBOARD_CopyText(const std::string &content) { (void)content; }

std::string CLIPBOARD_PasteText() { return {}; }