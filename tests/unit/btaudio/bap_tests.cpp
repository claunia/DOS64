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
 * @file bap_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's LE Audio client, from its own bap.c: discovery of a headset's PACS, ASCS, VCS
 * and CSIS, the configuration chosen from its capabilities, the stream taken through the ASEs' states by the ASE
 * Control Point, against a headset written from ASCS's state machine, the volume both ways, and refusals (D386).
 */

#include <gtest/gtest.h>
#include <deque>
#include <vector>

#include "../bluetooth/gatt_server.h"
#include "bap.h"

using test::bytes;

namespace
{
/** A headset: a GATT server with LE Audio's services, whose ASE Control Point moves its ASEs as ASCS says. */
struct Headset
{
    test::GattServer      server;
    uint16_t              sink_pac = 0, source_pac = 0, sink_locations = 0, available = 0, control = 0;
    uint16_t              volume_state = 0, volume_control = 0;
    std::vector<uint16_t> ases;  ///< Their value handles; their IDs are 1, 2...
    std::vector<bool>     ase_sink;
    std::vector<uint8_t>  states;
    std::deque<bytes>     notifications;
    uint8_t               refuse = 0;  ///< A response code to give the next operation.
    uint8_t               volume = 100, counter = 0;
    std::vector<bytes>    operations;

    uint16_t ccc() { return server.add(GATT_UUID_CCC, {0, 0}); }

    static bytes lc3_caps(uint8_t rates_low, uint8_t counts, uint16_t lo, uint16_t hi, uint8_t frames)
    {
        bytes caps = {3,           0x01,
                      rates_low,   0x00,
                      2,           0x02,
                      0x03,        2,
                      0x03,        counts,
                      5,           0x04,
                      (uint8_t)lo, (uint8_t)(lo >> 8),
                      (uint8_t)hi, (uint8_t)(hi >> 8),
                      2,           0x05,
                      frames};
        bytes pac  = {1, 0x06, 0, 0, 0, 0, (uint8_t)caps.size()};

        pac.insert(pac.end(), caps.begin(), caps.end());
        pac.push_back(0);  // No metadata.
        return pac;
    }

    /** @p sinks ASEs to it, a microphone or not, its sink PAC's channel counts and frames. */
    Headset(int sinks, bool microphone, uint32_t locations = 3, uint8_t counts = 3, uint8_t frames = 2,
            bool volume_service = true, bool ascs = true)
    {
        server.service(0x1800);
        server.characteristic(0x2A00, GATT_PROP_READ, {'H', 'S'});

        server.service(BAP_UUID_PACS);
        // 16, 24, 32 and 48 kHz (bits 2, 4, 5, 7); a microphone of 16, 24 and 32 kHz.
        sink_pac = server.characteristic(BAP_UUID_SINK_PAC, GATT_PROP_READ, lc3_caps(0xB4, counts, 26, 155, frames));
        sink_locations = server.characteristic(BAP_UUID_SINK_LOCATIONS, GATT_PROP_READ,
                                               {(uint8_t)locations, (uint8_t)(locations >> 8), 0, 0});

        if(microphone)
        {
            source_pac = server.characteristic(BAP_UUID_SOURCE_PAC, GATT_PROP_READ, lc3_caps(0x34, 1, 26, 120, 1));
            server.characteristic(BAP_UUID_SOURCE_LOCATIONS, GATT_PROP_READ, {1, 0, 0, 0});
        }

        available = server.characteristic(BAP_UUID_AVAILABLE, GATT_PROP_READ | GATT_PROP_NOTIFY,
                                          {0x07, 0x00, microphone ? (uint8_t)0x03 : (uint8_t)0, 0x00});
        ccc();
        server.characteristic(BAP_UUID_SUPPORTED, GATT_PROP_READ, {0x0F, 0x00, 0x03, 0x00});

        if(ascs)
        {
            server.service(BAP_UUID_ASCS);

            for(int i = 0; i < sinks + (microphone ? 1 : 0); i++)
            {
                bool    sink = i < sinks;
                uint8_t id   = (uint8_t)(ases.size() + 1);

                ases.push_back(server.characteristic(sink ? BAP_UUID_SINK_ASE : BAP_UUID_SOURCE_ASE,
                                                     GATT_PROP_READ | GATT_PROP_NOTIFY, {id, BAP_ASE_IDLE}));
                ase_sink.push_back(sink);
                states.push_back(BAP_ASE_IDLE);
                ccc();
            }

            control = server.characteristic(BAP_UUID_ASE_CONTROL,
                                            GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RESPONSE | GATT_PROP_NOTIFY, {});
            ccc();
        }

        if(volume_service)
        {
            server.service(BAP_UUID_VCS);
            volume_state =
                server.characteristic(BAP_UUID_VOLUME_STATE, GATT_PROP_READ | GATT_PROP_NOTIFY, {volume, 0, counter});
            ccc();
            volume_control = server.characteristic(BAP_UUID_VOLUME_CONTROL, GATT_PROP_WRITE, {});
        }
    }

    void set_state(size_t i, uint8_t state, const bytes &extra = {})
    {
        bytes v = {(uint8_t)(i + 1), state};

        v.insert(v.end(), extra.begin(), extra.end());
        states[i]                   = state;
        server.find(ases[i])->value = v;
        notifications.push_back(server.notify(ATT_HANDLE_VALUE_NTF, ases[i], v));
    }

    /** The CISes are up: the sink ASEs, of which the headset is the receiver, stream. */
    void cis_up()
    {
        for(size_t i = 0; i < ases.size(); i++)
            if(ase_sink[i] && states[i] == BAP_ASE_ENABLING) set_state(i, BAP_ASE_STREAMING, {1, 0, 0});
    }

    void operation(const bytes &v)
    {
        operations.push_back(v);

        uint8_t                               op = v[0], n = v[1];
        bytes                                 response = {op, n};
        size_t                                at       = 2;
        std::vector<std::pair<size_t, bytes>> changes;

        for(unsigned k = 0; k < n; k++)
        {
            size_t i = (size_t)v[at] - 1;

            response.insert(response.end(), {v[at], refuse, 0});

            switch(op)
            {
                case BAP_OP_CONFIG_CODEC:
                {
                    size_t len = v[at + 8];

                    // Unframed taken, 2M preferred, 2 retransmissions, 20 ms; 10 to 40 ms of presentation delay.
                    bytes state = {0, 0x02, 2, 20, 0, 0x10, 0x27, 0, 0x40, 0x9C, 0, 0, 0, 0, 0, 0, 0};

                    state.insert(state.end(), v.begin() + (long)at + 3, v.begin() + (long)at + 9 + (long)len);
                    changes.push_back({i, state});
                    at += 9 + len;
                    break;
                }
                case BAP_OP_CONFIG_QOS:
                    changes.push_back({i, bytes(v.begin() + (long)at + 1, v.begin() + (long)at + 16)});
                    at += 16;
                    break;
                case BAP_OP_ENABLE:
                {
                    size_t len = v[at + 1];

                    changes.push_back({
                        i, {1, 0, (uint8_t)len}
                    });
                    at += 2 + len;
                    break;
                }
                default:
                    at += 1;
                    changes.push_back({i, {}});
            }
        }

        notifications.push_back(server.notify(ATT_HANDLE_VALUE_NTF, control, response));

        if(refuse) return;

        for(auto &[i, extra] : changes) switch(op)
            {
                case BAP_OP_CONFIG_CODEC:
                    set_state(i, BAP_ASE_CODEC, extra);
                    break;
                case BAP_OP_CONFIG_QOS:
                    set_state(i, BAP_ASE_QOS, extra);
                    break;
                case BAP_OP_ENABLE:
                    set_state(i, BAP_ASE_ENABLING, extra);
                    break;
                case BAP_OP_RECEIVER_START:
                    set_state(i, BAP_ASE_STREAMING, {1, 0, 0});
                    break;
                case BAP_OP_DISABLE:
                    set_state(i, ase_sink[i] ? BAP_ASE_QOS : BAP_ASE_DISABLING, {1, 0, 0});
                    break;
                case BAP_OP_RECEIVER_STOP:
                    set_state(i, BAP_ASE_QOS, {1, 0});
                    break;
                case BAP_OP_RELEASE:
                    set_state(i, BAP_ASE_RELEASING);
                    set_state(i, BAP_ASE_IDLE);
                    break;
                default:
                    break;
            }
    }

    bytes respond(const bytes &pdu)
    {
        bytes response = server.receive(pdu.data(), pdu.size());

        if(pdu[0] == ATT_WRITE_REQ && pdu.size() >= 3 && response[0] == ATT_WRITE_RSP)
        {
            uint16_t handle = (uint16_t)(pdu[1] | pdu[2] << 8);
            bytes    value(pdu.begin() + 3, pdu.end());

            if(handle == control)
                operation(value);
            else if(handle == volume_control && value.size() >= 3)
            {
                if(value[1] != counter) return {ATT_ERROR_RSP, ATT_WRITE_REQ, pdu[1], pdu[2], 0x80};

                volume = value[2];
                counter++;
                server.find(volume_state)->value = {volume, 0, counter};
                notifications.push_back(server.notify(ATT_HANDLE_VALUE_NTF, volume_state, {volume, 0, counter}));
            }
        }

        return response;
    }
};

/** The client and its events, talking to a headset. */
struct Client
{
    bap              b;
    Headset         &h;
    std::vector<int> events;

    explicit Client(Headset &headset, uint16_t mtu = 64) : h(headset)
    {
        bap_init(&b, mtu, on_event, this);
        h.server.mtu = mtu;
    }

    static void on_event(void *context, bap *, int event) { static_cast<Client *>(context)->events.push_back(event); }

    bool has(int event) const
    {
        for(int e : events)
            if(e == event) return true;

        return false;
    }

    /** Runs requests and the headset's answers and notifications until nothing more is to be sent. */
    void run(size_t first)
    {
        std::deque<bytes> requests;
        uint8_t           out[ATT_MTU_MAX];

        if(first) requests.push_back(bytes(out_first, out_first + first));

        for(int guard = 0; guard < 1000; guard++)
        {
            if(requests.empty())
            {
                size_t n = bap_poll(&b, out);

                if(!n) break;

                requests.push_back(bytes(out, out + n));
            }

            bytes request = requests.front();

            requests.pop_front();

            std::deque<bytes> incoming;
            bytes             response = h.respond(request);

            if(!response.empty()) incoming.push_back(response);

            while(!h.notifications.empty())
            {
                incoming.push_back(h.notifications.front());
                h.notifications.pop_front();
            }

            for(const bytes &pdu : incoming)
            {
                size_t n = bap_receive(&b, pdu.data(), pdu.size(), out);

                if(n) requests.push_back(bytes(out, out + n));
            }
        }
    }

    void start() { run(bap_start(&b, out_first)); }

    void poll() { run(0); }

    uint8_t out_first[ATT_MTU_MAX];
};
}  // namespace

TEST(bap, BuildsLC3Configurations)
{
    uint8_t out[32];
    size_t  n = bap_lc3_config(out, 48000, 10000, 3, 120);

    const uint8_t expected[] = {2, 0x01, 0x08, 2, 0x02, 0x01, 5, 0x03, 3, 0, 0, 0, 3, 0x04, 120, 0, 2, 0x05, 1};

    ASSERT_EQ(n, sizeof(expected));
    EXPECT_EQ(memcmp(out, expected, n), 0);

    // Mono leaves out the allocation; 7.5 ms is duration 0.
    n = bap_lc3_config(out, 16000, 7500, 0, 30);

    const uint8_t mono[] = {2, 0x01, 0x03, 2, 0x02, 0x00, 3, 0x04, 30, 0, 2, 0x05, 1};

    ASSERT_EQ(n, sizeof(mono));
    EXPECT_EQ(memcmp(out, mono, n), 0);
}

TEST(bap, ParsesPacRecords)
{
    bytes    pac  = Headset::lc3_caps(0xB4, 3, 26, 155, 2);
    bap_caps caps = {};

    ASSERT_TRUE(bap_parse_pac(pac.data(), pac.size(), &caps));
    EXPECT_TRUE(caps.present);
    EXPECT_EQ(caps.rates, 0xB4);
    EXPECT_EQ(caps.durations, 0x03);
    EXPECT_EQ(caps.counts, 3);
    EXPECT_EQ(caps.octets_min, 26);
    EXPECT_EQ(caps.octets_max, 155);
    EXPECT_EQ(caps.frames, 2);

    // Every cut of it is refused or gives no more than it holds; another codec's record is passed over.
    for(size_t n = 0; n < pac.size(); n++)
    {
        bap_caps cut = {};

        EXPECT_FALSE(bap_parse_pac(pac.data(), n, &cut)) << n;
    }

    bytes    other = {1, 0x02, 0, 0, 0, 0, 0, 0};
    bap_caps none  = {};

    EXPECT_TRUE(bap_parse_pac(other.data(), other.size(), &none));
    EXPECT_FALSE(none.present);
}

TEST(bap, DiscoversAStereoHeadsetWithAMicrophone)
{
    Headset h(1, true);
    Client  c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY)) << (int)c.b.error;
    EXPECT_FALSE(c.b.failed);
    EXPECT_EQ(c.b.ase_count, 2);
    EXPECT_TRUE(c.b.has_volume);
    EXPECT_EQ(c.b.volume, 100);
    EXPECT_EQ(c.b.available_sink, 0x0007);

    // One ASE of both channels, at 48 kHz, 10 ms, 120 bytes a channel; the microphone at 32 kHz on the same CIS.
    const bap_config &k = c.b.config;

    EXPECT_EQ(k.rate, 48000u);
    EXPECT_EQ(k.duration, 10000u);
    EXPECT_EQ(k.octets, 120);
    EXPECT_EQ(k.channels, 2);
    EXPECT_EQ(k.cises, 1);
    EXPECT_EQ(k.sdu[0], 240);
    EXPECT_EQ(k.source_rate, 32000u);
    EXPECT_EQ(k.source_sdu, 80);
    EXPECT_EQ(c.b.ases[0].allocation, BAP_LOCATION_FRONT_LEFT | BAP_LOCATION_FRONT_RIGHT);

    // The notifications enabled: the control point's and both ASEs'.
    EXPECT_EQ(h.server.find(h.control + 1)->value, (bytes{1, 0}));
    EXPECT_EQ(h.server.find(h.ases[0] + 1)->value, (bytes{1, 0}));
    EXPECT_EQ(h.server.find(h.ases[1] + 1)->value, (bytes{1, 0}));
}

TEST(bap, TakesEarbudsOfTwoAses)
{
    Headset h(2, false);
    Client  c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY));
    EXPECT_EQ(c.b.config.cises, 2);
    EXPECT_EQ(c.b.config.sink_ases, 2);
    EXPECT_EQ(c.b.config.sdu[0], 120);
    EXPECT_EQ(c.b.config.sdu[1], 120);
    EXPECT_EQ(c.b.config.source_rate, 0u);
    EXPECT_EQ(c.b.ases[0].allocation, BAP_LOCATION_FRONT_LEFT);
    EXPECT_EQ(c.b.ases[1].allocation, BAP_LOCATION_FRONT_RIGHT);
    EXPECT_EQ(c.b.ases[1].cis, 1);
}

TEST(bap, SendsMonoToAHeadsetOfOneChannel)
{
    Headset h(1, false, 0, 1, 1);
    Client  c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY));
    EXPECT_EQ(c.b.config.channels, 1);
    EXPECT_EQ(c.b.config.sdu[0], 120);
    EXPECT_EQ(c.b.ases[0].allocation, 0u);
}

TEST(bap, StreamsAndStops)
{
    Headset h(1, true);
    Client  c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY));

    bap_want(&c.b, true);
    c.poll();

    // Config Codec of both ASEs, then the CIG asked for.
    ASSERT_GE(h.operations.size(), 1u);
    EXPECT_EQ(h.operations[0][0], BAP_OP_CONFIG_CODEC);
    EXPECT_EQ(h.operations[0][1], 2);
    EXPECT_EQ(h.states[0], BAP_ASE_CODEC);
    EXPECT_EQ(h.states[1], BAP_ASE_CODEC);
    ASSERT_TRUE(c.has(BAP_EVENT_CIG));

    bap_cig_params cig;

    bap_cig(&c.b, &cig);
    EXPECT_EQ(cig.interval, 10000u);
    EXPECT_EQ(cig.framing, 0);
    EXPECT_EQ(cig.phy, 2);
    EXPECT_EQ(cig.rtn, 2);
    EXPECT_EQ(cig.latency, 20);
    EXPECT_EQ(cig.count, 1);
    EXPECT_EQ(cig.sdu[0], 240);
    EXPECT_EQ(cig.source_sdu[0], 80);

    bap_cig_set(&c.b, 1);
    c.poll();

    // Config QoS: CIG 1, CIS 0, 10 ms, unframed, 2M, 240 bytes, 2 retransmissions, 20 ms, 40 ms of delay.
    ASSERT_GE(h.operations.size(), 3u);
    const bytes &qos = h.operations[1];

    ASSERT_EQ(qos[0], BAP_OP_CONFIG_QOS);
    const bytes first(qos.begin() + 2, qos.begin() + 18);

    EXPECT_EQ(first, (bytes{1, 1, 0, 0x10, 0x27, 0, 0, 0x02, 240, 0, 2, 20, 0, 0x40, 0x9C, 0}));
    EXPECT_EQ(h.operations[2][0], BAP_OP_ENABLE);
    EXPECT_EQ(h.states[0], BAP_ASE_ENABLING);
    ASSERT_TRUE(c.has(BAP_EVENT_CIS));
    EXPECT_FALSE(c.has(BAP_EVENT_STREAMING));

    // The sink ASE's context: media; the microphone's: conversational.
    EXPECT_EQ(bytes(h.operations[2].begin() + 2, h.operations[2].begin() + 8), (bytes{1, 4, 3, 0x02, 0x04, 0x00}));
    EXPECT_EQ(bytes(h.operations[2].begin() + 8, h.operations[2].begin() + 14), (bytes{2, 4, 3, 0x02, 0x02, 0x00}));

    // The CIS up: the headset streams to its sink ASE, DOS64 says it is ready for the microphone's.
    h.cis_up();
    bap_cis_up(&c.b, true);
    c.run(0);

    while(!h.notifications.empty())
    {
        uint8_t out[ATT_MTU_MAX];
        bytes   n = h.notifications.front();

        h.notifications.pop_front();
        bap_receive(&c.b, n.data(), n.size(), out);
    }

    c.poll();
    EXPECT_EQ(h.operations.back(), (bytes{BAP_OP_RECEIVER_START, 1, 2}));
    EXPECT_EQ(h.states[0], BAP_ASE_STREAMING);
    EXPECT_EQ(h.states[1], BAP_ASE_STREAMING);
    EXPECT_TRUE(c.has(BAP_EVENT_STREAMING));

    // Stopped: Disable, then Receiver Stop Ready for the microphone.
    bap_want(&c.b, false);
    c.poll();
    EXPECT_EQ(h.operations[h.operations.size() - 2], (bytes{BAP_OP_DISABLE, 2, 1, 2}));
    EXPECT_EQ(h.operations.back(), (bytes{BAP_OP_RECEIVER_STOP, 1, 2}));
    EXPECT_EQ(h.states[0], BAP_ASE_QOS);
    EXPECT_EQ(h.states[1], BAP_ASE_QOS);
    EXPECT_TRUE(c.has(BAP_EVENT_STOPPED));

    // Played again: enabled at once, with the CIG kept.
    size_t ops = h.operations.size();

    bap_cis_up(&c.b, false);
    c.events.clear();
    bap_want(&c.b, true);
    c.poll();
    EXPECT_EQ(h.operations[ops][0], BAP_OP_ENABLE);
    EXPECT_TRUE(c.has(BAP_EVENT_CIS));

    // Let go: disabled and released.
    bap_release(&c.b);
    c.poll();
    EXPECT_EQ(h.operations.back()[0], BAP_OP_RELEASE);
    EXPECT_EQ(h.states[0], BAP_ASE_IDLE);
    EXPECT_EQ(h.states[1], BAP_ASE_IDLE);
    EXPECT_TRUE(c.has(BAP_EVENT_RELEASED));
}

TEST(bap, FollowsAndSetsTheVolume)
{
    Headset h(1, false);
    Client  c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY));

    // The headset's buttons.
    uint8_t out[ATT_MTU_MAX];
    bytes   n = h.server.notify(ATT_HANDLE_VALUE_NTF, h.volume_state, {40, 0, 5});

    h.counter                            = 5;
    h.server.find(h.volume_state)->value = {40, 0, 5};
    bap_receive(&c.b, n.data(), n.size(), out);
    EXPECT_TRUE(c.has(BAP_EVENT_VOLUME));
    EXPECT_EQ(c.b.volume, 40);

    // MIXER's: Set Absolute Volume with the change counter.
    bap_set_volume(&c.b, 200);
    c.poll();
    EXPECT_EQ(h.volume, 200);
    EXPECT_EQ(c.b.volume, 200);

    // A counter out of date: read again, and set again.
    h.counter                            = 9;
    h.server.find(h.volume_state)->value = {200, 0, 9};
    bap_set_volume(&c.b, 30);
    c.poll();
    EXPECT_EQ(h.volume, 30);
}

TEST(bap, RefusesADeviceWithoutLEAudio)
{
    Headset h(1, false, 3, 3, 2, true, false);
    Client  c(h);

    c.start();
    EXPECT_TRUE(c.has(BAP_EVENT_FAILED));
    EXPECT_EQ(c.b.error, BAP_ERROR_NOT_LE_AUDIO);
}

TEST(bap, FailsWhenTheLinkIsNotEncrypted)
{
    Headset h(1, false);

    // Its ASE's notifications need an encrypted link.
    h.server.find(h.ases[0] + 1)->authenticated = true;

    Client c(h);

    c.start();
    EXPECT_TRUE(c.has(BAP_EVENT_FAILED));
    EXPECT_EQ(c.b.error, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

    // Encrypted, it is set up again.
    h.server.encrypted = true;

    Client again(h);

    again.start();
    EXPECT_TRUE(again.has(BAP_EVENT_READY));
}

TEST(bap, StopsWhenTheHeadsetRefuses)
{
    Headset h(1, false);
    Client  c(h);

    c.start();
    h.refuse = 0x0A;  // Unsupported configuration parameter value.
    bap_want(&c.b, true);
    c.poll();
    EXPECT_TRUE(c.has(BAP_EVENT_REFUSED));
    EXPECT_EQ(c.b.error, 0x0A);
    EXPECT_FALSE(c.b.want);
    EXPECT_EQ(h.operations.size(), 1u);
}

TEST(bap, ReadsACoordinatedSet)
{
    Headset h(1, false);

    h.server.service(BAP_UUID_CSIS);
    h.server.characteristic(BAP_UUID_CSIS_SIZE, GATT_PROP_READ, {2});
    h.server.characteristic(BAP_UUID_CSIS_RANK, GATT_PROP_READ, {1});

    Client c(h);

    c.start();
    ASSERT_TRUE(c.has(BAP_EVENT_READY));
    EXPECT_EQ(c.b.size, 2);
    EXPECT_EQ(c.b.rank, 1);
}