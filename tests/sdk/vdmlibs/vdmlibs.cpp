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
 * @file vdmlibs.cpp
 * @brief Checks the third-party libraries the VDM links, built with the SDK (D085): iir1's filters and speexdsp's
 * resampler.
 *
 * Built with the SDK, as a user would build it. It reports on AUX: "VDMLIBS.EXE: all passed" or the mask of failed
 * checks, which is also its exit code.
 */

#include <Iir.h>
#include <speex/speex_resampler.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{

constexpr int    AUX = 3;
constexpr double pi  = 3.14159265358979323846;

void report(int failed)
{
    char line[64];
    int  n = failed ? std::snprintf(line, sizeof(line), "VDMLIBS.EXE: failed 0x%08x\r\n", failed)
                    : std::snprintf(line, sizeof(line), "VDMLIBS.EXE: all passed\r\n");

    write(AUX, line, static_cast<size_t>(n));
}

/** A 4th order Butterworth low pass at 1 kHz lets a constant through and all but stops a 10 kHz tone. */
bool low_pass()
{
    Iir::Butterworth::LowPass<4> dc, tone;

    dc.setup(48000, 1000);
    tone.setup(48000, 1000);

    double settled = 0, peak = 0;

    for(int i = 0; i < 4800; i++)
    {
        settled = dc.filter(1.0);

        double out = tone.filter(std::sin(2 * pi * 10000 * i / 48000));

        if(i >= 2400) peak = std::fmax(peak, std::fabs(out));
    }

    return std::fabs(settled - 1.0) < 1e-3 && peak < 0.01;
}

/** A 1 kHz tone at 48 kHz resampled to 44.1 kHz keeps its amplitude, in about as many samples as the rates say. */
bool resample()
{
    int                  error     = 0;
    SpeexResamplerState *resampler = speex_resampler_init(1, 48000, 44100, SPEEX_RESAMPLER_QUALITY_DEFAULT, &error);

    if(!resampler || error) return false;

    std::vector<float> in(4800), out(4800);

    for(size_t i = 0; i < in.size(); i++) in[i] = static_cast<float>(std::sin(2 * pi * 1000 * i / 48000));

    spx_uint32_t in_length = static_cast<spx_uint32_t>(in.size()), out_length = static_cast<spx_uint32_t>(out.size());

    speex_resampler_process_float(resampler, 0, in.data(), &in_length, out.data(), &out_length);
    speex_resampler_destroy(resampler);

    float peak = 0;

    for(spx_uint32_t i = out_length / 2; i < out_length; i++) peak = std::fmax(peak, std::fabs(out[i]));

    return in_length == in.size() && out_length > 4300 && out_length <= 4410 && std::fabs(peak - 1.0f) < 0.05f;
}

}  // namespace

int main()
{
    int failed = 0;

    if(!low_pass()) failed |= 1 << 0;
    if(!resample()) failed |= 1 << 1;

    report(failed);
    return failed;
}