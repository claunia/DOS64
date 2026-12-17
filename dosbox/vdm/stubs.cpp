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
 * @file stubs.cpp
 * @brief What DOSBox Staging's core calls of the modules the VDM is built without (D085): capture, networking and the
 * FluidSynth and Sound Canvas synthesizers. Their configuration sections are not registered, and nothing is captured.
 */

#include "capture/capture.h"
#include "config/config.h"
#include "hardware/network/ipx.h"
#include "midi/midi.h"
#include "network/ethernet.h"

// Capture (the backlog).

void CAPTURE_AddConfigSection(const ConfigPtr &conf) { (void)conf; }

void CAPTURE_Init() {}

void CAPTURE_Destroy() {}

FILE *CAPTURE_CreateFile(const CaptureType type, const std::optional<std_fs::path> &path)
{
    (void)type;
    (void)path;
    return nullptr;
}

void CAPTURE_AddAudioData(const uint32_t sample_rate, const uint32_t num_sample_frames, const int16_t *sample_frames)
{
    (void)sample_rate;
    (void)num_sample_frames;
    (void)sample_frames;
}

void CAPTURE_AddMidiData(const bool sysex, const size_t len, const uint8_t *data)
{
    (void)sysex;
    (void)len;
    (void)data;
}

void CAPTURE_StartVideoCapture() {}

void CAPTURE_StopVideoCapture() {}

bool CAPTURE_IsCapturingAudio() { return false; }

bool CAPTURE_IsCapturingImage() { return false; }

bool CAPTURE_IsCapturingPostRenderImage() { return false; }

bool CAPTURE_IsCapturingMidi() { return false; }

bool CAPTURE_IsCapturingVideo() { return false; }

// IPX and Ethernet (M15).

void IPX_AddConfigSection(const ConfigPtr &conf) { (void)conf; }

void IPX_Init() {}

void IPX_Destroy() {}

void ETHERNET_AddConfigSection(const ConfigPtr &conf) { (void)conf; }

void ETHERNET_Init() {}

void ETHERNET_Destroy() {}

// The FluidSynth and Sound Canvas synthesizers (M16).

void FSYNTH_AddConfigSection(const ConfigPtr &conf) { (void)conf; }

void SOUNDCANVAS_AddConfigSection(const ConfigPtr &conf) { (void)conf; }