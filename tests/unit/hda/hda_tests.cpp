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
 * @file hda_tests.cpp
 * @brief Unit tests of HDA.SYS's codecs, against codecs of real machines as Linux dumped them.
 *
 * A fake codec reads a dump of /proc/asound/card*\/codec#* and answers the parameters and verbs as the codec did,
 * keeping what the driver sets: selections, amplifiers, pin controls, EAPD, power states, converters, coefficients.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "codec.h"

namespace
{

struct Node
{
    uint32_t             caps = 0, pin_caps = 0, config = 0, amp_in = 0, amp_out = 0;
    bool                 has_amp_in = false, has_amp_out = false;
    std::vector<uint8_t> connections;
    std::vector<bool>    present, eld_valid;  ///< By device, for HDMI and DisplayPort pins.
};

/** A codec as Linux dumped it, and what the driver sets on it. */
struct FakeCodec
{
    uint32_t             vendor = 0, default_amp_in = 0, default_amp_out = 0;
    std::map<int, Node>  nodes;
    std::vector<uint8_t> eld;  ///< The ELD of every pin with a monitor.

    std::map<int, int>                              select, power, pin_control, eapd, stream, format;
    std::map<int, int>                              digital, channels, device;
    std::map<std::tuple<int, bool, int, bool>, int> amps;  ///< Node, output, index, right: mute << 7 | gain.
    std::map<int, int>                              coefficients;
    int                                             coefficient = 0;
    std::map<int, std::vector<uint8_t>>             dip;  ///< By pin: the InfoFrame's bytes.
    std::map<int, int>                              dip_index, dip_transmit;
    std::vector<std::pair<int, uint32_t>>           verbs;

    explicit FakeCodec(const std::string &file)
    {
        std::ifstream in(std::string(HDA_CODECS) + "/" + file);
        std::string   line;
        Node         *node             = nullptr;
        bool          next_connections = false;

        EXPECT_TRUE(in.good()) << file;

        while(std::getline(in, line))
        {
            unsigned a, b, c, d;
            char     type[64];

            if(next_connections)
            {
                std::istringstream list(line);
                std::string        nid;

                while(list >> nid) node->connections.push_back((uint8_t)std::stoul(nid, nullptr, 16));

                next_connections = false;
            }
            else if(std::sscanf(line.c_str(), "Vendor Id: 0x%x", &a) == 1 && !vendor)
                vendor = a;
            else if(std::sscanf(line.c_str(), "Default Amp-In caps: ofs=0x%x, nsteps=0x%x, stepsize=0x%x, mute=%u", &a,
                                &b, &c, &d) == 4)
                default_amp_in = d << 31 | c << 16 | b << 8 | a;
            else if(std::sscanf(line.c_str(), "Default Amp-Out caps: ofs=0x%x, nsteps=0x%x, stepsize=0x%x, mute=%u", &a,
                                &b, &c, &d) == 4)
                default_amp_out = d << 31 | c << 16 | b << 8 | a;
            else if(std::sscanf(line.c_str(), "Node 0x%x [%63[^]]] wcaps 0x%x", &a, type, &b) == 3)
            {
                node       = &nodes[(int)a];
                node->caps = b;
            }
            else if(!node)
                continue;
            else if(std::sscanf(line.c_str(), "  Pincap 0x%x", &a) == 1)
                node->pin_caps = a;
            else if(std::sscanf(line.c_str(), "  Pin Default 0x%x", &a) == 1)
                node->config = a;
            else if(std::sscanf(line.c_str(), "  Amp-In caps: ofs=0x%x, nsteps=0x%x, stepsize=0x%x, mute=%u", &a, &b,
                                &c, &d) == 4)
            {
                node->amp_in     = d << 31 | c << 16 | b << 8 | a;
                node->has_amp_in = true;
            }
            else if(std::sscanf(line.c_str(), "  Amp-Out caps: ofs=0x%x, nsteps=0x%x, stepsize=0x%x, mute=%u", &a, &b,
                                &c, &d) == 4)
            {
                node->amp_out     = d << 31 | c << 16 | b << 8 | a;
                node->has_amp_out = true;
            }
            else if(std::sscanf(line.c_str(), "  Connection: %u", &a) == 1)
                next_connections = true;
            else if(line.find("Dev ") != std::string::npos &&
                    std::sscanf(line.c_str() + line.find("Dev "), "Dev %u: PD = %u, ELDV = %u", &a, &b, &c) == 3)
            {
                node->present.resize(a + 1);
                node->eld_valid.resize(a + 1);
                node->present[a]   = b != 0;
                node->eld_valid[a] = c != 0;
            }
        }
    }

    /** The answer to @p verb at @p nid. */
    uint32_t answer(int nid, uint32_t verb)
    {
        unsigned verb12 = verb >> 8, payload = verb & 0xFF, payload16 = verb & 0xFFFF;
        Node    *n = nodes.count(nid) ? &nodes[nid] : nullptr;

        verbs.emplace_back(nid, verb);

        switch(verb >> 16)
        {
            case 0x2:
                format[nid] = (int)payload16;
                return 0;
            case 0x3:
                for(int right = 0; right < 2; right++)
                    if(payload16 & (right ? 0x1000 : 0x2000))
                        amps[{nid, (payload16 & 0x8000) != 0, (int)(payload16 >> 8) & 0xF, right != 0}] =
                            (int)(payload16 & 0xFF);
                return 0;
            case 0x5:
                coefficient = (int)payload16;
                return 0;
            case 0x4:
                coefficients[coefficient] = (int)payload16;
                return 0;
            case 0xC:
                return coefficients.count(coefficient) ? (uint32_t)coefficients[coefficient] : 0;
            case 0xB:
            {
                auto key =
                    std::make_tuple(nid, (payload16 & 0x8000) != 0, (int)payload16 & 0xF, (payload16 & 0x2000) == 0);
                return amps.count(key) ? (uint32_t)amps[key] : 0x80;
            }
        }

        switch(verb12)
        {
            case 0xF00:
                return parameter(nid, payload);
            case 0xF02:
            {
                uint32_t entries = 0;

                for(unsigned e = 0; e < 4 && n && payload + e < n->connections.size(); e++)
                    entries |= (uint32_t)n->connections[payload + e] << (8 * e);

                return entries;
            }
            case 0xF01:
                return select.count(nid) ? (uint32_t)select[nid] : 0;
            case 0xF05:
            {
                int state = power.count(nid) ? power[nid] : 3;
                return (uint32_t)(state << 4 | state);
            }
            case 0xF07:
                return pin_control.count(nid) ? (uint32_t)pin_control[nid] : 0;
            case 0xF09:
            {
                int d = device.count(nid) ? device[nid] : 0;

                if(!n || d >= (int)n->present.size()) return 0;

                return (n->present[d] ? 0x80000000u : 0) | (n->eld_valid[d] ? 0x40000000u : 0);
            }
            case 0xF1C:
                return n ? n->config : 0;
            case 0xF2F:
            {
                int d = device.count(nid) ? device[nid] : 0;

                if(!n || d >= (int)n->eld_valid.size() || !n->eld_valid[d] || payload >= eld.size()) return 0;

                return 0x80000000u | eld[payload];
            }
            case 0xF2E:
                return 0x1F;
            case 0xF32:
                return dip_transmit.count(nid) ? (uint32_t)dip_transmit[nid] : 0;
            case 0x701:
                select[nid] = (int)payload;
                return 0;
            case 0x705:
                power[nid] = (int)payload & 3;
                return 0;
            case 0x706:
                stream[nid] = (int)payload;
                return 0;
            case 0x707:
                pin_control[nid] = (int)payload;
                return 0;
            case 0x70C:
                eapd[nid] = (int)payload;
                return 0;
            case 0x70D:
                digital[nid] = (int)payload;
                return 0;
            case 0x72D:
                channels[nid] = (int)payload;
                return 0;
            case 0x735:
                device[nid] = (int)payload;
                return 0;
            case 0x730:
                dip_index[nid] = (int)payload;
                return 0;
            case 0x731:
            {
                auto &bytes = dip[nid];
                int   at    = dip_index[nid] & 0x1F;

                if((int)bytes.size() <= at) bytes.resize(at + 1);

                bytes[at]      = (uint8_t)payload;
                dip_index[nid] = (dip_index[nid] & ~0x1F) | ((at + 1) & 0x1F);
                return 0;
            }
            case 0x732:
                dip_transmit[nid] = (int)payload;
                return 0;
        }

        return 0;
    }

    uint32_t parameter(int nid, unsigned which)
    {
        int first = nodes.begin()->first, last = nodes.rbegin()->first;

        if(nid == 0) return which == 0x00 ? vendor : which == 0x04 ? (1u << 16 | 1u) : 0;

        if(nid == 1) switch(which)
            {
                case 0x04:
                    return (uint32_t)first << 16 | (uint32_t)(last - first + 1);
                case 0x05:
                    return 0x101;
                case 0x0D:
                    return default_amp_in;
                case 0x12:
                    return default_amp_out;
                default:
                    return 0;
            }

        if(!nodes.count(nid)) return 0;

        Node &n = nodes[nid];

        switch(which)
        {
            case 0x09:
                return n.caps;
            case 0x0C:
                return n.pin_caps;
            case 0x0D:
                return n.has_amp_in ? n.amp_in : default_amp_in;
            case 0x0E:
                return (uint32_t)n.connections.size();
            case 0x12:
                return n.has_amp_out ? n.amp_out : default_amp_out;
            case 0x15:
                return n.present.empty() ? 0 : (uint32_t)n.present.size() - 1;
            default:
                return 0;
        }
    }

    /** An amplifier's value: mute << 7 | gain, -1 when the driver did not set it. */
    int amp(int nid, bool output, int index = 0, bool right = false)
    {
        auto key = std::make_tuple(nid, output, index, right);
        return amps.count(key) ? amps[key] : -1;
    }

    int get(std::map<int, int> &values, int nid) { return values.count(nid) ? values[nid] : -1; }
};

uint32_t fake_verb(void *context, uint8_t nid, uint32_t verb) { return ((FakeCodec *)context)->answer(nid, verb); }

/** Probes @p fake as HDA.SYS does. */
bool probe(FakeCodec &fake, hda_codec &c)
{
    std::memset(&c, 0, sizeof(c));
    c.verb    = fake_verb;
    c.context = &fake;
    return hda_codec_probe(&c);
}

}  // namespace

/// The Realtek ALCS1200A of an ASUS TUF Gaming B550M-Plus, beside a Ryzen 7 5700G.

TEST(HdaCodec, Alcs1200aPlaysFromTheFirstDacToTheLineOutsAndHeadphones)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.vendor, 0x10EC0B00u);
    EXPECT_EQ(c.afg, 1);
    EXPECT_EQ(fake.get(fake.power, 0x01), 0);
    EXPECT_EQ(c.dac, 0x02);

    // Line outs by their sequence in association 1 (front, centre and LFE, surround), then the front headphones; 0x17
    // is not connected, 0x11 and 0x1E are digital.
    ASSERT_EQ(c.pin_count, 4u);
    EXPECT_EQ(c.pins[0], 0x14);
    EXPECT_EQ(c.pins[1], 0x16);
    EXPECT_EQ(c.pins[2], 0x15);
    EXPECT_EQ(c.pins[3], 0x1B);

    // Front line out 0x14 <- mixer 0x0C <- DAC 0x02: the mixer's DAC input unmuted at 0 dB, the DAC at 0 dB (0x57).
    EXPECT_EQ(fake.amp(0x0C, false, 0), 0x00);
    EXPECT_EQ(fake.amp(0x0C, false, 0, true), 0x00);
    EXPECT_EQ(fake.amp(0x02, true), 0x57);
    EXPECT_EQ(fake.amp(0x14, true), 0x00);
    EXPECT_EQ(fake.get(fake.pin_control, 0x14), 0x40);  // A line out, without the headphone amplifier.
    EXPECT_EQ(fake.get(fake.eapd, 0x14), 0x02);
    EXPECT_EQ(fake.get(fake.power, 0x14), 0);
    EXPECT_EQ(fake.get(fake.power, 0x02), 0);

    // The headphones take mixer 0x0C, the first of their five connections, with their amplifier and EAPD on.
    EXPECT_EQ(fake.get(fake.select, 0x1B), 0);
    EXPECT_EQ(fake.amp(0x1B, true), 0x00);
    EXPECT_EQ(fake.get(fake.eapd, 0x1B), 0x02);
    EXPECT_EQ(fake.get(fake.pin_control, 0x1B), 0xC0);

    // The surround and centre outputs have mixers of other DACs only, and the analog loopback mixer
    // 0x0B, whose inputs are the jacks, is no way to DAC 0x02 through the microphone 0x18: they are left alone.
    EXPECT_EQ(fake.get(fake.pin_control, 0x15), -1);
    EXPECT_EQ(fake.get(fake.pin_control, 0x16), -1);
    EXPECT_EQ(fake.amp(0x0B, false, 0), -1);
    EXPECT_EQ(fake.amp(0x0D, false, 1), -1);
}

TEST(HdaCodec, TheFrontLineOutIsTheFirstOfItsAssociation)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    // A board whose front jack is pin 0x15: its DAC, 0x03, plays.
    fake.nodes[0x14].config = 0x01011012;
    fake.nodes[0x15].config = 0x01014010;
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.pins[0], 0x15);
    EXPECT_EQ(c.pins[2], 0x14);
    EXPECT_EQ(c.dac, 0x03);
}

TEST(HdaCodec, Alcs1200aHasItsCoefficientSet)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    fake.coefficients[0x07] = 0x2032;
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(fake.coefficients[0x07], 0x2030);
}

TEST(HdaCodec, OtherCodecsHaveNoCoefficientSet)
{
    FakeCodec fake("nvidia-gb205-hdmi.txt");
    hda_codec c;

    probe(fake, c);
    EXPECT_TRUE(fake.coefficients.empty());
}

TEST(HdaCodec, Alcs1200aRecordsFromTheRearMicrophone)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    ASSERT_TRUE(probe(fake, c));

    // ADC 0x08 <- mixer 0x23 <- rear microphone 0x18, the first microphone.
    EXPECT_EQ(c.adc, 0x08);
    EXPECT_EQ(c.input_pin, 0x18);
    EXPECT_EQ(c.input, (unsigned)HDA_INPUT_MIC);
    EXPECT_EQ(fake.amp(0x23, false, 0), 0x00);
    EXPECT_EQ(fake.amp(0x08, false, 0), 0x17);
    EXPECT_EQ(fake.get(fake.pin_control, 0x18), 0x24);  // Input, its bias at 80% of the reference.
}

TEST(HdaCodec, Alcs1200aVolumesScaleTheAmplifiersSteps)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    ASSERT_TRUE(probe(fake, c));

    hda_codec_set_output_volume(&c, 100, 50);
    EXPECT_EQ(fake.amp(0x02, true, 0, false), 0x57);
    EXPECT_EQ(fake.amp(0x02, true, 0, true), 0x57 / 2);

    hda_codec_set_output_volume(&c, 0, 80);
    EXPECT_EQ(fake.amp(0x02, true, 0, false), 0x80);
    EXPECT_EQ(fake.amp(0x02, true, 0, true), 0x57 * 80 / 100);

    hda_codec_set_input_volume(&c, 100, 100);
    EXPECT_EQ(fake.amp(0x08, false, 0, false), 0x3F);
}

TEST(HdaCodec, StreamsGoToTheConverters)
{
    FakeCodec fake("asus-b550m-alcs1200a.txt");
    hda_codec c;

    ASSERT_TRUE(probe(fake, c));

    hda_codec_set_streams(&c, 1, 2, 0x0011);
    EXPECT_EQ(fake.get(fake.stream, 0x02), 0x10);
    EXPECT_EQ(fake.get(fake.format, 0x02), 0x0011);
    EXPECT_EQ(fake.get(fake.stream, 0x08), 0x20);
    EXPECT_EQ(fake.get(fake.format, 0x08), 0x0011);
}

/// The HDMI codecs of an RTX 5070 (a monitor on its first output) and of a Ryzen 7 5700G (no monitor).

namespace
{

/** An ELD: a display of @p name, connected by HDMI (0) or DisplayPort (1). */
std::vector<uint8_t> eld(const std::string &name, int connection)
{
    std::vector<uint8_t> e(20 + name.size() + 4, 0);

    e[0] = 0x10;  // Version 2.
    e[2] = (uint8_t)((e.size() - 4 + 3) / 4);
    e[4] = (uint8_t)(0x20 | name.size());
    e[5] = (uint8_t)(1 << 4 | connection << 2);  // One short audio descriptor.
    std::memcpy(&e[20], name.data(), name.size());
    e[20 + name.size()] = 0x09;  // LPCM, 2 channels, 32 to 48 kHz, 16 to 24 bits.
    e[21 + name.size()] = 0x07;
    e[22 + name.size()] = 0x07;
    return e;
}

}  // namespace

TEST(HdaCodec, NvidiaHdmiPlaysOnTheMonitorsPin)
{
    FakeCodec fake("nvidia-gb205-hdmi.txt");
    hda_codec c;

    fake.eld = eld("U27G4R", 0);
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.vendor, 0x10DE00AFu);
    EXPECT_EQ(c.display, (unsigned)HDA_DISPLAY_HDMI);
    EXPECT_STREQ(c.monitor, "U27G4R");
    ASSERT_EQ(c.pin_count, 1u);
    EXPECT_EQ(c.pins[0], 0x04);
    EXPECT_EQ(c.device, 0);
    EXPECT_EQ(c.dac, 0x08);
    EXPECT_EQ(c.adc, 0);
    EXPECT_FALSE(hda_codec_output_volume(&c));

    // The pin takes its first converter and plays; the converter is on, as PCM, in two channels.
    EXPECT_EQ(fake.get(fake.select, 0x04), 0);
    EXPECT_EQ(fake.get(fake.pin_control, 0x04), 0x40);
    EXPECT_EQ(fake.get(fake.digital, 0x08), 0x01);
    EXPECT_EQ(fake.get(fake.channels, 0x08), 1);

    // HDMI's audio InfoFrame, its checksum making its bytes add up to 0, sent in every frame.
    const std::vector<uint8_t> &frame = fake.dip[0x04];

    ASSERT_EQ(frame.size(), 9u);
    EXPECT_EQ(frame[0], 0x84);
    EXPECT_EQ(frame[1], 0x01);
    EXPECT_EQ(frame[2], 0x0A);
    EXPECT_EQ(frame[4], 0x01);  // Two channels.
    EXPECT_EQ(frame[7], 0x00);  // Front left and right.

    uint8_t sum = 0;

    for(uint8_t b : frame) sum = (uint8_t)(sum + b);

    EXPECT_EQ(sum, 0);
    EXPECT_EQ(fake.get(fake.dip_transmit, 0x04), 0xC0);

    hda_codec_set_streams(&c, 1, 2, 0x0011);
    EXPECT_EQ(fake.get(fake.stream, 0x08), 0x10);
    EXPECT_EQ(fake.get(fake.format, 0x08), 0x0011);
}

TEST(HdaCodec, NvidiaDisplayPortTakesHdmisLayout)
{
    FakeCodec fake("nvidia-gb205-hdmi.txt");
    hda_codec c;

    fake.eld = eld("U27G4R", 1);
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.display, (unsigned)HDA_DISPLAY_DP);

    const std::vector<uint8_t> &frame = fake.dip[0x04];

    ASSERT_EQ(frame.size(), 9u);
    EXPECT_EQ(frame[1], 0x1B);
    EXPECT_EQ(frame[2], 0x44);
}

TEST(HdaCodec, NvidiaFindsTheMonitorOnAnotherDevice)
{
    FakeCodec fake("nvidia-gb205-hdmi.txt");
    hda_codec c;

    // A DisplayPort monitor on device 2 of the second pin, a multi-stream one, and none on the first.
    fake.eld                    = eld("DP MON", 1);
    fake.nodes[0x04].present[0] = fake.nodes[0x04].eld_valid[0] = false;
    fake.nodes[0x05].present[2] = fake.nodes[0x05].eld_valid[2] = true;
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.pins[0], 0x05);
    EXPECT_EQ(c.device, 2);
    EXPECT_EQ(fake.get(fake.device, 0x05), 2);
    EXPECT_STREQ(c.monitor, "DP MON");
}

TEST(HdaCodec, AmdHdmiWithoutAMonitorDoesNotPlay)
{
    FakeCodec fake("amd-cezanne-hdmi.txt");
    hda_codec c;

    EXPECT_FALSE(probe(fake, c));
    EXPECT_EQ(c.vendor, 0x1002AA01u);
    EXPECT_TRUE(fake.dip.empty());
}

TEST(HdaCodec, AmdHdmiPlaysOnAMonitorWithoutAnEld)
{
    FakeCodec fake("amd-cezanne-hdmi.txt");
    hda_codec c;

    // A monitor on the second output, pin 0x05, whose ELD the codec does not have.
    fake.nodes[0x05].present   = {true};
    fake.nodes[0x05].eld_valid = {false};
    ASSERT_TRUE(probe(fake, c));
    EXPECT_EQ(c.pins[0], 0x05);
    EXPECT_EQ(c.dac, 0x04);
    EXPECT_EQ(c.display, (unsigned)HDA_DISPLAY_HDMI);
    EXPECT_STREQ(c.monitor, "");
    EXPECT_EQ(fake.get(fake.select, 0x05), -1);  // Its only converter.
    EXPECT_EQ(fake.dip[0x05].size(), 9u);
}