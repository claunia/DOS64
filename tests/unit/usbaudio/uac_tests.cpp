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
 * @file uac_tests.cpp
 * @brief Unit tests for USBAUDIO.SYS's USB Audio Class descriptors, samples and volumes, from its own uac.c.
 */

#include <gtest/gtest.h>

#include <vector>

#include "uac.h"

namespace
{

/** A configuration descriptor: its header, then @p body, its total length filled in. */
std::vector<uint8_t> config(uint8_t interfaces, std::vector<uint8_t> body)
{
    std::vector<uint8_t> c = {0x09, 0x02, 0, 0, interfaces, 0x01, 0x00, 0xC0, 0x32};

    c.insert(c.end(), body.begin(), body.end());
    c[2] = (uint8_t)c.size();
    c[3] = (uint8_t)(c.size() >> 8);
    return c;
}

/** QEMU's usb-audio: UAC 1, a stereo speaker of 16 bits at 48 kHz, its feature unit's master mute and channels'
 * volumes. */
std::vector<uint8_t> qemu_audio()
{
    return config(2, {
                         // Audio control: header naming interface 1, input terminal (USB streaming), feature unit,
                         // output terminal (speaker).
                         0x09,
                         0x04,
                         0x00,
                         0x00,
                         0x00,
                         0x01,
                         0x01,
                         0x00,
                         0x00,  //
                         0x09,
                         0x24,
                         0x01,
                         0x00,
                         0x01,
                         0x2B,
                         0x00,
                         0x01,
                         0x01,  //
                         0x0C,
                         0x24,
                         0x02,
                         0x01,
                         0x01,
                         0x01,
                         0x00,
                         0x02,
                         0x03,
                         0x00,
                         0x00,
                         0x00,  //
                         0x0D,
                         0x24,
                         0x06,
                         0x02,
                         0x01,
                         0x02,
                         0x01,
                         0x00,
                         0x02,
                         0x00,
                         0x02,
                         0x00,
                         0x00,  //
                         0x09,
                         0x24,
                         0x03,
                         0x03,
                         0x01,
                         0x03,
                         0x00,
                         0x02,
                         0x00,  //
                                // Streaming: setting 0 without endpoints, setting 1 stereo.
                         0x09,
                         0x04,
                         0x01,
                         0x00,
                         0x00,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x09,
                         0x04,
                         0x01,
                         0x01,
                         0x01,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x07,
                         0x24,
                         0x01,
                         0x01,
                         0x00,
                         0x01,
                         0x00,  //
                         0x0B,
                         0x24,
                         0x02,
                         0x01,
                         0x02,
                         0x02,
                         0x10,
                         0x01,
                         0x80,
                         0xBB,
                         0x00,  //
                         0x09,
                         0x05,
                         0x01,
                         0x0D,
                         0xC0,
                         0x00,
                         0x01,
                         0x00,
                         0x00,  //
                         0x07,
                         0x25,
                         0x01,
                         0x00,
                         0x00,
                         0x00,
                         0x00,  //
                     });
}

/**
 * A UAC 1 headset: headphones at 44.1 or 48 kHz, adaptive; a mono microphone at @p mic_rate, its feature unit's master
 * mute and volume.
 */
std::vector<uint8_t> headset(uint32_t mic_rate)
{
    uint8_t r0 = (uint8_t)mic_rate, r1 = (uint8_t)(mic_rate >> 8), r2 = (uint8_t)(mic_rate >> 16);

    return config(3, {
                         0x09,
                         0x04,
                         0x00,
                         0x00,
                         0x00,
                         0x01,
                         0x01,
                         0x00,
                         0x00,  //
                         0x0A,
                         0x24,
                         0x01,
                         0x00,
                         0x01,
                         0x40,
                         0x00,
                         0x02,
                         0x01,
                         0x02,  //
                         0x0C,
                         0x24,
                         0x02,
                         0x01,
                         0x01,
                         0x01,
                         0x00,
                         0x02,
                         0x03,
                         0x00,
                         0x00,
                         0x00,  //
                         0x0A,
                         0x24,
                         0x06,
                         0x02,
                         0x01,
                         0x01,
                         0x01,
                         0x02,
                         0x02,
                         0x00,  //
                         0x09,
                         0x24,
                         0x03,
                         0x03,
                         0x02,
                         0x03,
                         0x00,
                         0x02,
                         0x00,  //
                         0x0C,
                         0x24,
                         0x02,
                         0x04,
                         0x01,
                         0x02,
                         0x00,
                         0x01,
                         0x00,
                         0x00,
                         0x00,
                         0x00,  //
                         0x09,
                         0x24,
                         0x06,
                         0x05,
                         0x04,
                         0x01,
                         0x03,
                         0x00,
                         0x00,  //
                         0x09,
                         0x24,
                         0x03,
                         0x06,
                         0x01,
                         0x01,
                         0x00,
                         0x05,
                         0x00,  //
                         // Headphones: 44.1 and 48 kHz, which the endpoint's rate control sets.
                         0x09,
                         0x04,
                         0x01,
                         0x00,
                         0x00,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x09,
                         0x04,
                         0x01,
                         0x01,
                         0x01,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x07,
                         0x24,
                         0x01,
                         0x01,
                         0x01,
                         0x01,
                         0x00,  //
                         0x0E,
                         0x24,
                         0x02,
                         0x01,
                         0x02,
                         0x02,
                         0x10,
                         0x02,
                         0x44,
                         0xAC,
                         0x00,
                         0x80,
                         0xBB,  //
                         0x00,  //
                         0x09,
                         0x05,
                         0x01,
                         0x09,
                         0xC8,
                         0x00,
                         0x01,
                         0x00,
                         0x00,  //
                         0x07,
                         0x25,
                         0x01,
                         0x01,
                         0x00,
                         0x00,
                         0x00,  //
                         // Microphone: mono.
                         0x09,
                         0x04,
                         0x02,
                         0x00,
                         0x00,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x09,
                         0x04,
                         0x02,
                         0x01,
                         0x01,
                         0x01,
                         0x02,
                         0x00,
                         0x00,  //
                         0x07,
                         0x24,
                         0x01,
                         0x06,
                         0x01,
                         0x01,
                         0x00,  //
                         0x0B,
                         0x24,
                         0x02,
                         0x01,
                         0x01,
                         0x02,
                         0x10,
                         0x01,
                         r0,
                         r1,
                         r2,  //
                         0x09,
                         0x05,
                         0x82,
                         0x0D,
                         0x64,
                         0x00,
                         0x01,
                         0x00,
                         0x00,  //
                         0x07,
                         0x25,
                         0x01,
                         0x00,
                         0x00,
                         0x00,
                         0x00,  //
                     });
}

/** A UAC 2 speaker at high speed: 24 bits in 3 bytes, asynchronous with feedback, its clock 29h. */
std::vector<uint8_t> uac2_speaker()
{
    return config(2, {
                         0x08, 0x0B, 0x00, 0x02, 0x01, 0x00, 0x20, 0x00,                                //
                         0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x20, 0x00,                          //
                         0x09, 0x24, 0x01, 0x00, 0x02, 0x08, 0x40, 0x00, 0x00,                          //
                         0x08, 0x24, 0x0A, 0x29, 0x03, 0x07, 0x00, 0x00,                                //
                         0x11, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x29, 0x02, 0x03, 0x00, 0x00, 0x00,  //
                         0x00, 0x00, 0x00, 0x00,                                                        //
                         0x12, 0x24, 0x06, 0x02, 0x01, 0x0F, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00,  //
                         0x0C, 0x00, 0x00, 0x00, 0x00,                                                  //
                         0x0C, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x02, 0x29, 0x00, 0x00, 0x00,        //
                         0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x20, 0x00,                          //
                         0x09, 0x04, 0x01, 0x01, 0x02, 0x01, 0x02, 0x20, 0x00,                          //
                         0x10, 0x24, 0x01, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x02, 0x03, 0x00,  //
                         0x00, 0x00, 0x00,                                                              //
                         0x06, 0x24, 0x02, 0x01, 0x03, 0x18,                                            //
                         0x07, 0x05, 0x01, 0x05, 0x40, 0x02, 0x01,                                      //
                         0x08, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,                                //
                         0x07, 0x05, 0x81, 0x11, 0x04, 0x00, 0x04,                                      //
                     });
}

/** uac2_speaker()'s device with its clock 29h behind clock selector 30h, which its terminals name. */
std::vector<uint8_t> uac2_speaker_selector()
{
    return config(2, {
                         0x08, 0x0B, 0x00, 0x02, 0x01, 0x00, 0x20, 0x00,                                //
                         0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x20, 0x00,                          //
                         0x09, 0x24, 0x01, 0x00, 0x02, 0x08, 0x48, 0x00, 0x00,                          //
                         0x08, 0x24, 0x0A, 0x29, 0x03, 0x07, 0x00, 0x00,                                //
                         0x08, 0x24, 0x0B, 0x30, 0x01, 0x29, 0x03, 0x00,                                //
                         0x11, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x30, 0x02, 0x03, 0x00, 0x00, 0x00,  //
                         0x00, 0x00, 0x00, 0x00,                                                        //
                         0x12, 0x24, 0x06, 0x02, 0x01, 0x0F, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00,  //
                         0x0C, 0x00, 0x00, 0x00, 0x00,                                                  //
                         0x0C, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x02, 0x30, 0x00, 0x00, 0x00,        //
                         0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x20, 0x00,                          //
                         0x09, 0x04, 0x01, 0x01, 0x02, 0x01, 0x02, 0x20, 0x00,                          //
                         0x10, 0x24, 0x01, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x02, 0x03, 0x00,  //
                         0x00, 0x00, 0x00,                                                              //
                         0x06, 0x24, 0x02, 0x01, 0x03, 0x18,                                            //
                         0x07, 0x05, 0x01, 0x05, 0x40, 0x02, 0x01,                                      //
                         0x08, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,                                //
                         0x07, 0x05, 0x81, 0x11, 0x04, 0x00, 0x04,                                      //
                     });
}

}  // namespace

TEST(UsbAudio, Uac2ClockSelector)
{
    std::vector<uint8_t> c = uac2_speaker_selector();
    uac_function         f;

    ASSERT_TRUE(uac_parse(c.data(), c.size(), 0, true, &f));
    ASSERT_TRUE(f.play.present);

    // The clock is the selector's first input, and the selector is to be told to take it.
    EXPECT_EQ(f.play.clock, 0x29);
    EXPECT_EQ(f.play.selector, 0x30);

    // Without a selector, none.
    std::vector<uint8_t> plain = uac2_speaker();

    ASSERT_TRUE(uac_parse(plain.data(), plain.size(), 0, true, &f));
    EXPECT_EQ(f.play.selector, 0);
}

TEST(UsbAudio, QemuDevice)
{
    std::vector<uint8_t> c = qemu_audio();
    uac_function         f;

    ASSERT_TRUE(uac_parse(c.data(), c.size(), 0, false, &f));
    EXPECT_EQ(f.version, 1);
    EXPECT_EQ(f.control, 0);
    ASSERT_TRUE(f.play.present);
    EXPECT_FALSE(f.record.present);

    const uac_setting &s = f.play.setting;

    EXPECT_EQ(s.interface, 1);
    EXPECT_EQ(s.alternate, 1);
    EXPECT_EQ(s.channels, 2);
    EXPECT_EQ(s.subframe, 2);
    EXPECT_EQ(s.bits, 16);
    EXPECT_EQ(s.endpoint, 0x01);
    EXPECT_EQ(s.max_packet, 192);
    EXPECT_EQ(s.interval, 1);
    EXPECT_EQ(s.sync, 3);
    EXPECT_EQ(s.feedback, 0);
    EXPECT_FALSE(s.rate_control);
    ASSERT_EQ(s.rate_count, 1);
    EXPECT_EQ(s.rates[0], 48000u);

    // The path from the speaker back to the streaming terminal goes through feature unit 2.
    EXPECT_EQ(f.play.terminal, 0x0301);
    EXPECT_EQ(f.play.feature.unit, 2);
    EXPECT_TRUE(f.play.feature.mute[0]);
    EXPECT_FALSE(f.play.feature.volume[0]);
    EXPECT_TRUE(f.play.feature.volume[1]);
    EXPECT_TRUE(f.play.feature.volume[2]);
    EXPECT_FALSE(f.play.feature.mute[1]);

    uint32_t record = 1;

    EXPECT_EQ(uac_choose_rate(&f, &record), 48000u);
    EXPECT_EQ(record, 0u);

    // 48 frames a millisecond, exactly the 192 bytes QEMU wants.
    EXPECT_EQ(uac_step(48000, 8) >> 16, 48u);
    EXPECT_EQ(uac_step(48000, 8) & 0xFFFF, 0u);
}

TEST(UsbAudio, NotAudio)
{
    std::vector<uint8_t> c = qemu_audio();
    uac_function         f;

    EXPECT_FALSE(uac_parse(c.data(), c.size(), 1, false, &f));  // The streaming interface is no control interface.
    EXPECT_FALSE(uac_parse(c.data(), 9, 0, false, &f));
}

TEST(UsbAudio, Headset)
{
    std::vector<uint8_t> c = headset(48000);
    uac_function         f;

    ASSERT_TRUE(uac_parse(c.data(), c.size(), 0, false, &f));
    ASSERT_TRUE(f.play.present);
    ASSERT_TRUE(f.record.present);

    EXPECT_EQ(f.play.terminal, 0x0302);
    EXPECT_EQ(f.play.setting.sync, 2);
    EXPECT_TRUE(f.play.setting.rate_control);
    EXPECT_EQ(f.play.setting.rate_count, 2);
    EXPECT_TRUE(uac_takes(&f.play.setting, 44100));
    EXPECT_FALSE(uac_takes(&f.play.setting, 96000));
    EXPECT_EQ(f.play.feature.unit, 2);
    EXPECT_TRUE(f.play.feature.volume[1] && f.play.feature.volume[2]);

    EXPECT_EQ(f.record.terminal, 0x0201);
    EXPECT_EQ(f.record.setting.interface, 2);
    EXPECT_EQ(f.record.setting.endpoint, 0x82);
    EXPECT_EQ(f.record.setting.channels, 1);
    EXPECT_EQ(f.record.feature.unit, 5);
    EXPECT_TRUE(f.record.feature.mute[0]);
    EXPECT_TRUE(f.record.feature.volume[0]);

    uint32_t record = 0;

    EXPECT_EQ(uac_choose_rate(&f, &record), 48000u);
    EXPECT_EQ(record, 48000u);

    // A microphone of 16 kHz only: it records at its own rate, the headphones at 48 kHz.
    c = headset(16000);
    ASSERT_TRUE(uac_parse(c.data(), c.size(), 0, false, &f));
    EXPECT_EQ(uac_choose_rate(&f, &record), 48000u);
    EXPECT_EQ(record, 16000u);
}

TEST(UsbAudio, Uac2Speaker)
{
    std::vector<uint8_t> c = uac2_speaker();
    uac_function         f;

    ASSERT_TRUE(uac_parse(c.data(), c.size(), 0, true, &f));
    EXPECT_EQ(f.version, 2);
    ASSERT_TRUE(f.play.present);
    EXPECT_FALSE(f.record.present);

    const uac_setting &s = f.play.setting;

    EXPECT_EQ(s.channels, 2);
    EXPECT_EQ(s.subframe, 3);
    EXPECT_EQ(s.bits, 24);
    EXPECT_EQ(s.sync, 1);
    EXPECT_EQ(s.feedback, 0x81);
    EXPECT_EQ(s.feedback_max_packet, 4);
    EXPECT_EQ(s.feedback_interval, 4);
    EXPECT_EQ(f.play.clock, 0x29);
    EXPECT_EQ(f.play.feature.unit, 2);
    EXPECT_TRUE(f.play.feature.mute[0]);
    EXPECT_TRUE(f.play.feature.volume[0]);
    EXPECT_TRUE(f.play.feature.volume[1]);
    EXPECT_FALSE(f.play.feature.mute[1]);

    // Until the clock says, any rate: then those of its answer, the preferred first.
    uint32_t record;

    EXPECT_EQ(uac_choose_rate(&f, &record), 48000u);

    const uint8_t range[] = {0x02, 0x00,                                      //
                             0x44, 0xAC, 0, 0, 0x44, 0xAC, 0, 0, 0, 0, 0, 0,  //
                             0x00, 0x77, 1, 0, 0x00, 0x77, 1, 0, 0, 0, 0, 0};

    uac_clock_rates(&f.play.setting, range, sizeof(range));
    EXPECT_FALSE(f.play.setting.continuous);
    ASSERT_EQ(f.play.setting.rate_count, 2);
    EXPECT_EQ(f.play.setting.rates[0], 44100u);
    EXPECT_EQ(f.play.setting.rates[1], 96000u);
    EXPECT_EQ(uac_choose_rate(&f, &record), 44100u);
}

TEST(UsbAudio, Samples)
{
    uac_setting   s       = {};
    const int16_t in[4]   = {0x1234, -2, 100, 300};
    uint8_t       out[64] = {};

    // 16-bit stereo: as it is.
    s.channels = 2;
    s.subframe = 2;
    uac_to_device(&s, in, out, 2);
    EXPECT_EQ(out[0], 0x34);
    EXPECT_EQ(out[1], 0x12);
    EXPECT_EQ(out[2], 0xFE);
    EXPECT_EQ(out[3], 0xFF);

    // 24 bits in 3 bytes: the low byte 0.
    s.subframe = 3;
    uac_to_device(&s, in, out, 1);
    EXPECT_EQ(out[0], 0x00);
    EXPECT_EQ(out[1], 0x34);
    EXPECT_EQ(out[2], 0x12);
    EXPECT_EQ(out[3], 0x00);
    EXPECT_EQ(out[4], 0xFE);
    EXPECT_EQ(out[5], 0xFF);

    // Mono: the mean; six channels: the rest silent.
    s.channels = 1;
    s.subframe = 2;
    uac_to_device(&s, in + 2, out, 1);
    EXPECT_EQ(out[0] | out[1] << 8, 200);

    s.channels = 6;
    memset(out, 0xAA, sizeof(out));
    uac_to_device(&s, in, out, 1);
    EXPECT_EQ(out[0] | out[1] << 8, 0x1234);
    for(int i = 4; i < 12; i++) EXPECT_EQ(out[i], 0);

    // Recording: a mono microphone to both sides; 32-bit samples' top 16 bits.
    int16_t       back[4];
    const uint8_t mono[] = {0x10, 0x00, 0xF0, 0xFF};

    s.channels = 1;
    s.subframe = 2;
    uac_from_device(&s, mono, back, 2);
    EXPECT_EQ(back[0], 16);
    EXPECT_EQ(back[1], 16);
    EXPECT_EQ(back[2], -16);
    EXPECT_EQ(back[3], -16);

    const uint8_t wide[] = {0x11, 0x22, 0x34, 0x12, 0x00, 0x00, 0xFF, 0x7F};

    s.channels = 2;
    s.subframe = 4;
    uac_from_device(&s, wide, back, 1);
    EXPECT_EQ(back[0], 0x1234);
    EXPECT_EQ(back[1], 0x7FFF);
}

TEST(UsbAudio, Feedback)
{
    uint32_t nominal = uac_step(48000, 8);

    // Full speed: 10.14 frames a frame, in 3 bytes.
    const uint8_t full[] = {0x00, 0x10, 0x0C};  // 48.25 frames.

    EXPECT_EQ(uac_feedback_step(full, 3, false, 8, nominal), (48u << 16) + 0x4000u);

    // High speed: 16.16 frames a microframe.
    const uint8_t high[] = {0x00, 0x80, 0x06, 0x00};  // 6.5 frames.

    EXPECT_EQ(uac_feedback_step(high, 4, true, 1, uac_step(48000, 1)), (6u << 16) + 0x8000u);

    // A full speed device that sends high speed's 16.16 frames a frame.
    const uint8_t odd[] = {0x00, 0x00, 0x30, 0x00};

    EXPECT_EQ(uac_feedback_step(odd, 4, false, 8, nominal), 48u << 16);

    // A high speed device that sends 16.16 frames a packet, a packet every 4 microframes: 24 frames, not 96.
    const uint8_t per_packet[] = {0x00, 0x00, 0x18, 0x00};

    EXPECT_EQ(uac_feedback_step(per_packet, 4, true, 4, uac_step(48000, 4)), 24u << 16);

    // Nonsense is left out.
    const uint8_t wrong[] = {0x00, 0x00, 0x01};

    EXPECT_EQ(uac_feedback_step(wrong, 3, false, 8, nominal), 0u);
}

TEST(UsbAudio, GeneralplusHeadset)
{
    // The configuration descriptor of a Generalplus 1B3F:2008 "USB Audio Device" headset, as it sent it.
    static const uint8_t c[] = {
        0x09, 0x02, 0xFD, 0x00, 0x04, 0x01, 0x00, 0x80, 0x32, 0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00,
        0x00, 0x0A, 0x24, 0x01, 0x00, 0x01, 0x64, 0x00, 0x02, 0x01, 0x02, 0x0C, 0x24, 0x02, 0x01, 0x01, 0x01,
        0x00, 0x02, 0x03, 0x00, 0x00, 0x00, 0x0C, 0x24, 0x02, 0x04, 0x01, 0x02, 0x00, 0x01, 0x01, 0x00, 0x00,
        0x00, 0x09, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x06, 0x00, 0x09, 0x24, 0x03, 0x02, 0x01, 0x01, 0x00,
        0x09, 0x00, 0x07, 0x24, 0x05, 0x09, 0x01, 0x05, 0x00, 0x0A, 0x24, 0x06, 0x06, 0x08, 0x01, 0x01, 0x02,
        0x02, 0x00, 0x09, 0x24, 0x06, 0x05, 0x04, 0x01, 0x43, 0x00, 0x00, 0x09, 0x24, 0x06, 0x07, 0x04, 0x01,
        0x03, 0x00, 0x00, 0x0D, 0x24, 0x04, 0x08, 0x02, 0x01, 0x07, 0x02, 0x03, 0x00, 0x00, 0x00, 0x00, 0x09,
        0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x09, 0x04, 0x01, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,
        0x07, 0x24, 0x01, 0x01, 0x01, 0x01, 0x00, 0x0E, 0x24, 0x02, 0x01, 0x02, 0x02, 0x10, 0x02, 0x44, 0xAC,
        0x00, 0x80, 0xBB, 0x00, 0x09, 0x05, 0x05, 0x01, 0xC0, 0x00, 0x01, 0x00, 0x00, 0x07, 0x25, 0x01, 0x01,
        0x00, 0x00, 0x00, 0x09, 0x04, 0x02, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x09, 0x04, 0x02, 0x01, 0x01,
        0x01, 0x02, 0x00, 0x00, 0x07, 0x24, 0x01, 0x02, 0x01, 0x01, 0x00, 0x0E, 0x24, 0x02, 0x01, 0x01, 0x02,
        0x10, 0x02, 0x44, 0xAC, 0x00, 0x80, 0xBB, 0x00, 0x09, 0x05, 0x86, 0x01, 0x64, 0x00, 0x01, 0x00, 0x00,
        0x07, 0x25, 0x01, 0x01, 0x00, 0x00, 0x00, 0x09, 0x04, 0x03, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x09,
        0x21, 0x01, 0x02, 0x00, 0x01, 0x22, 0x29, 0x00, 0x07, 0x05, 0x83, 0x03, 0x08, 0x00, 0x20};
    uac_function f;

    ASSERT_TRUE(uac_parse(c, sizeof(c), 0, false, &f));
    ASSERT_TRUE(f.play.present);
    ASSERT_TRUE(f.record.present);

    EXPECT_EQ(f.play.setting.endpoint, 0x05);
    EXPECT_EQ(f.play.setting.channels, 2);
    EXPECT_EQ(f.play.feature.unit, 6);
    EXPECT_TRUE(f.play.feature.mute[0]);
    EXPECT_TRUE(f.play.feature.volume[1] && f.play.feature.volume[2]);

    // The microphone, through a selector: its feature unit has a master mute, volume and automatic gain.
    EXPECT_EQ(f.record.terminal, 0x0201);
    EXPECT_EQ(f.record.setting.endpoint, 0x86);
    EXPECT_EQ(f.record.setting.channels, 1);
    EXPECT_EQ(f.record.feature.unit, 5);
    EXPECT_TRUE(f.record.feature.mute[0] && f.record.feature.volume[0] && f.record.feature.agc[0]);
    EXPECT_FALSE(f.play.feature.agc[0]);

    uint32_t record = 0;

    EXPECT_EQ(uac_choose_rate(&f, &record), 48000u);
    EXPECT_EQ(record, 48000u);
}

TEST(UsbAudio, Volume)
{
    // QEMU's range, -128 dB to +8 dB: 100 is 0 dB, the rest over the 48 dB below it.
    EXPECT_EQ(uac_volume(100, (int16_t)0x8001, 0x0800, 1, false), 0);
    EXPECT_EQ(uac_volume(0, (int16_t)0x8001, 0x0800, 1, false), -48 * 256);
    EXPECT_EQ(uac_volume(50, (int16_t)0x8001, 0x0800, 1, false), -24 * 256);
    EXPECT_EQ(uac_volume(80, (int16_t)0x8001, 0x0800, 1, false), (int16_t)(-48 * 256 + 48 * 256 * 80 / 100));

    // A narrower range is used whole; one below 0 dB tops at its maximum.
    EXPECT_EQ(uac_volume(0, -10 * 256, 0, 1, false), -10 * 256);
    EXPECT_EQ(uac_volume(100, -60 * 256, -6 * 256, 1, false), -6 * 256);
    EXPECT_EQ(uac_volume(0, -60 * 256, -6 * 256, 1, false), -54 * 256);

    // An output that is all gain goes over it.
    EXPECT_EQ(uac_volume(100, 0, 12 * 256, 1, false), 12 * 256);
    EXPECT_EQ(uac_volume(0, 0, 12 * 256, 1, false), 0);

    // The Generalplus headset's microphone, -12 dB to +33 dB in steps of 1.5 dB: an input goes up to its maximum,
    // over its whole range, in its steps.
    EXPECT_EQ(uac_volume(100, -12 * 256, 33 * 256, 384, true), 33 * 256);
    EXPECT_EQ(uac_volume(80, -12 * 256, 33 * 256, 384, true), 24 * 256);
    EXPECT_EQ(uac_volume(0, -12 * 256, 33 * 256, 384, true), -12 * 256);

    for(unsigned v = 0; v <= 100; v++)
    {
        int16_t db = uac_volume(v, -12 * 256, 33 * 256, 384, true);

        EXPECT_EQ((db + 12 * 256) % 384, 0) << v;
        EXPECT_LE(db, 33 * 256) << v;
        EXPECT_GE(db, v ? uac_volume(v - 1, -12 * 256, 33 * 256, 384, true) : -12 * 256) << v;
    }

    // Its headphones, -45 dB to 0 dB in steps of 1.5 dB: 80 is -9 dB.
    EXPECT_EQ(uac_volume(80, -45 * 256, 0, 384, false), -9 * 256);

    // A step that would pass the maximum stays below it.
    EXPECT_EQ(uac_volume(100, 0, 1000, 384, true), 768);

    const uint8_t range[] = {0x01, 0x00, 0x00, 0xC4, 0x00, 0x00, 0x00, 0x01};
    int16_t       min = 0, max = 1, res = 0;

    ASSERT_TRUE(uac_range16(range, sizeof(range), &min, &max, &res));
    EXPECT_EQ(min, -60 * 256);
    EXPECT_EQ(max, 0);
    EXPECT_EQ(res, 256);
    EXPECT_FALSE(uac_range16(range, 4, &min, &max, &res));
}