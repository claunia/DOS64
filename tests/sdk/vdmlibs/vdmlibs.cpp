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
 * resampler; and the C library's double hyperbolic functions, which DOSBox's core calls.
 *
 * Built with the SDK, as a user would build it. It reports on AUX: "VDMLIBS.EXE: all passed" or the mask of failed
 * checks, which is also its exit code.
 */

#include <dos64/dos64.h>
#include <Iir.h>
#include <speex/speex_resampler.h>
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

    dos64_write(AUX, line, static_cast<size_t>(n));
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

/** sinh, cosh and tanh give what their definitions do, and the hyperbolic identity holds. */
bool hyperbolic()
{
    const double values[] = {-30.0, -2.5, -0.75, -1e-9, 0.0, 1e-9, 0.4, 1.5, 10.0, 300.0};

    for(double x : values)
    {
        double s = std::sinh(x), c = std::cosh(x), t = std::tanh(x);

        if(std::fabs(x) < 20 && std::fabs(s - (std::exp(x) - std::exp(-x)) / 2) > 1e-12 * std::fmax(1.0, std::fabs(s)))
            return false;
        if(std::fabs(t - s / c) > 1e-15 * std::fmax(1.0, std::fabs(t))) return false;
        if(std::fabs(x) < 300 && std::fabs(c * c - s * s - 1) > 1e-9 * c * c) return false;
    }

    return std::isinf(std::sinh(800.0)) && std::tanh(-50.0) == -1.0 && std::isnan(std::cosh(NAN));
}

}  // namespace

int main()
{
    int failed = 0;

    if(!low_pass()) failed |= 1 << 0;
    if(!resample()) failed |= 1 << 1;
    if(!hyperbolic()) failed |= 1 << 2;

    report(failed);
    return failed;
}