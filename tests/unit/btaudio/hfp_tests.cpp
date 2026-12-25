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
 * @file hfp_tests.cpp
 * @brief Unit tests for BTAUDIO.SYS's Hands-Free Profile Audio Gateway, from its own hfp.c, against scripted headsets
 * (D384).
 *
 * Each headset says what HFP 1.8's message sequence charts have a hands-free unit say: the Service Level Connection
 * of a headset without codec negotiation (as HFP 1.5's), of one with codec negotiation and HF indicators (HFP 1.7's),
 * and of one that announces three-way calling; codec connections from DOS64 and asked for by the headset, refused
 * and changed; volumes, buttons, indicators, and commands written as headsets write them.
 */

#include <gtest/gtest.h>

#include <string>

#include "hfp.h"

namespace
{

/** A headset talking to the gateway: what it sends, and the gateway's result codes. */
struct Headset
{
    hfp_ag ag;

    explicit Headset(uint32_t features = HFP_AG_FEATURES_DOS64, bool msbc = true) { hfp_ag_init(&ag, features, msbc); }

    /** Sends @p text as it is and returns all the gateway wrote. */
    std::string raw(const std::string &text)
    {
        hfp_ag_receive(&ag, reinterpret_cast<const uint8_t *>(text.data()), text.size());
        return output();
    }

    /** Sends one command, ended with a carriage return as HFP's are. */
    std::string send(const std::string &command) { return raw(command + "\r"); }

    std::string output()
    {
        std::string out;
        uint8_t     buffer[64];
        size_t      got;

        while((got = hfp_ag_output(&ag, buffer, sizeof(buffer))) > 0) out.append(buffer, buffer + got);

        return out;
    }
};

const std::string OK    = "\r\nOK\r\n";
const std::string ERROR = "\r\nERROR\r\n";

std::string code(const std::string &text) { return "\r\n" + text + "\r\n"; }

const std::string CIND_LIST = code("+CIND: (\"service\",(0,1)),(\"call\",(0,1)),(\"callsetup\",(0-3)),"
                                   "(\"callheld\",(0-2)),(\"signal\",(0-5)),(\"roam\",(0,1)),(\"battchg\",(0-5))");

/// An HFP 1.7 headset: EC/NR, CLI, voice recognition, remote volume, enhanced call status, codec negotiation, HF
/// indicators and eSCO S4.
const uint32_t MODERN = HFP_HF_EC_NR | HFP_HF_CLI | HFP_HF_VOICE_RECOGNITION | HFP_HF_REMOTE_VOLUME |
                        HFP_HF_ENHANCED_STATUS | HFP_HF_CODEC_NEGOTIATION | HFP_HF_HF_INDICATORS | HFP_HF_ESCO_S4;

/** Figure 4.3's Service Level Connection of the modern headset, with mSBC and CVSD and the battery indicator. */
void connect_modern(Headset &hs)
{
    EXPECT_EQ(hs.send("AT+BRSF=" + std::to_string(MODERN)), code("+BRSF: 3840") + OK);
    EXPECT_EQ(hs.send("AT+BAC=1,2"), OK);
    EXPECT_EQ(hs.send("AT+CIND=?"), CIND_LIST + OK);
    EXPECT_EQ(hs.send("AT+CIND?"), code("+CIND: 1,0,0,0,5,0,5") + OK);
    EXPECT_EQ(hs.send("AT+CMER=3,0,0,1"), OK);
    EXPECT_FALSE(hs.ag.connected);  // The HF indicators are still to come.
    EXPECT_EQ(hs.send("AT+BIND=1,2"), OK);
    EXPECT_EQ(hs.send("AT+BIND=?"), code("+BIND: (1,2)") + OK);
    EXPECT_EQ(hs.send("AT+BIND?"), code("+BIND: 1,0") + code("+BIND: 2,1") + OK);
    EXPECT_TRUE(hs.ag.connected);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_CONNECTED);
}

TEST(Hfp, ServiceLevelConnectionWithoutCodecNegotiation)
{
    // An HFP 1.5 headset: CLI, voice recognition and remote volume (1Ch); it sends neither AT+BAC nor AT+BIND.
    Headset hs;

    EXPECT_EQ(hs.send("AT+BRSF=28"), code("+BRSF: 3840") + OK);
    EXPECT_EQ(hs.ag.hf_features, 28u);
    EXPECT_EQ(hs.send("AT+CIND=?"), CIND_LIST + OK);
    EXPECT_EQ(hs.send("AT+CIND?"), code("+CIND: 1,0,0,0,5,0,5") + OK);
    EXPECT_FALSE(hs.ag.connected);
    EXPECT_EQ(hs.send("AT+CMER=3,0,0,1"), OK);
    EXPECT_TRUE(hs.ag.connected);
    EXPECT_TRUE(hs.ag.reporting);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_CONNECTED);

    // Its codec negotiation refused, it has CVSD at once, with no +BCS, RING or +CIEV.
    EXPECT_EQ(hs.send("AT+BAC=1,2"), ERROR);
    EXPECT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), "");
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO);
    EXPECT_EQ(hs.ag.codec, HFP_CODEC_CVSD);

    // Without S4 on its side, CVSD tries S3, S1 and SCO's D1.
    hfp_audio_setting settings[4];

    ASSERT_EQ(hfp_audio_settings(&hs.ag, HFP_CODEC_CVSD, settings), 3u);
    EXPECT_STREQ(settings[0].name, "S3");
    EXPECT_STREQ(settings[1].name, "S1");
    EXPECT_STREQ(settings[2].name, "D1");
    EXPECT_EQ(settings[0].voice_setting, 0x0060);
    EXPECT_EQ(settings[2].packet_types, 0x03C4);
}

TEST(Hfp, ServiceLevelConnectionWithCodecsAndIndicators)
{
    Headset hs;

    connect_modern(hs);
    EXPECT_EQ(hs.ag.hf_codecs, 1u << HFP_CODEC_CVSD | 1u << HFP_CODEC_MSBC);
    EXPECT_EQ(hs.ag.hf_indicators, 1u << HFP_HF_INDICATOR_SAFETY | 1u << HFP_HF_INDICATOR_BATTERY);

    // What it asks next, as a phone with no call answers it.
    EXPECT_EQ(hs.send("AT+CMEE=1"), OK);
    EXPECT_EQ(hs.send("AT+CLIP=1"), OK);
    EXPECT_EQ(hs.send("AT+CCWA=1"), OK);
    EXPECT_EQ(hs.send("AT+NREC=0"), code("+CME ERROR: 4"));  // DOS64 has no echo cancelling to switch off.
    EXPECT_EQ(hs.send("AT+COPS=3,0"), OK);
    EXPECT_EQ(hs.send("AT+COPS?"), code("+COPS: 0") + OK);
    EXPECT_EQ(hs.send("AT+CLCC"), OK);
    EXPECT_EQ(hs.send("AT+BTRH?"), OK);
    EXPECT_EQ(hs.send("AT+VGS=9"), OK);
    EXPECT_EQ(hs.send("AT+VGM=11"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_SPEAKER | HFP_EVENT_MICROPHONE);
    EXPECT_EQ(hs.ag.speaker_gain, 9);
    EXPECT_EQ(hs.ag.microphone_gain, 11);
    EXPECT_EQ(hs.send("AT+BIEV=2,80"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_BATTERY);
    EXPECT_EQ(hs.ag.battery, 80);
    EXPECT_EQ(hs.send("AT+BIEV=2,101"), code("+CME ERROR: 3"));
    EXPECT_EQ(hs.send("AT+BIEV=7,1"), code("+CME ERROR: 21"));
}

TEST(Hfp, AppleBatteryReports)
{
    Headset hs;

    connect_modern(hs);

    // The headset says it reports its battery, docking and Siri's state (0Eh): DOS64 takes the battery alone.
    EXPECT_EQ(hs.send("AT+XAPL=1532-0527-0100,14"), code("+XAPL=iPhone,2") + OK);
    EXPECT_EQ(hs.send("AT+XAPL=1532-0527-0100,1"), code("+XAPL=iPhone,0") + OK);

    // Its battery at 7, 80 %, and docked.
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=2,1,7,2,0"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_BATTERY);
    EXPECT_EQ(hs.ag.battery, 80);
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=1,1,0"), OK);
    EXPECT_EQ(hs.ag.battery, 10);
    EXPECT_EQ(hs.send("at+iphoneaccev = 1, 1, 9"), OK);
    EXPECT_EQ(hs.ag.battery, 100);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_BATTERY);

    // Docking alone tells no level; a level out of range is passed over.
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=1,2,1"), OK);
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=1,1,10"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), 0u);
    EXPECT_EQ(hs.ag.battery, 100);

    // A command that does not read keeps nothing: errors are +CME ERROR once asked for.
    EXPECT_EQ(hs.send("AT+CMEE=1"), OK);
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=2,1,3"), code("+CME ERROR: 4"));
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=1,1,3,"), code("+CME ERROR: 4"));
    EXPECT_EQ(hs.send("AT+IPHONEACCEV=0"), code("+CME ERROR: 4"));
    EXPECT_EQ(hs.send("AT+XAPL=1532-0527-0100"), code("+CME ERROR: 4"));
    EXPECT_EQ(hfp_ag_events(&hs.ag), 0u);
    EXPECT_EQ(hs.ag.battery, 100);
}

TEST(Hfp, AudioConnectionFromDos64WithMsbc)
{
    Headset hs;

    connect_modern(hs);
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), code("+BCS: 2"));
    EXPECT_EQ(hfp_ag_events(&hs.ag), 0u);
    EXPECT_EQ(hs.send("AT+BCS=2"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO);
    EXPECT_EQ(hs.ag.codec, HFP_CODEC_MSBC);

    hfp_audio_setting settings[4];

    ASSERT_EQ(hfp_audio_settings(&hs.ag, HFP_CODEC_MSBC, settings), 2u);
    EXPECT_STREQ(settings[0].name, "T2");
    EXPECT_EQ(settings[0].packet_types, 0x0388);
    EXPECT_EQ(settings[0].max_latency, 13);
    EXPECT_EQ(settings[0].retransmission, 2);
    EXPECT_EQ(settings[0].voice_setting, 0x0063);
    EXPECT_STREQ(settings[1].name, "T1");

    // Both have S4: CVSD would try it first.
    ASSERT_EQ(hfp_audio_settings(&hs.ag, HFP_CODEC_CVSD, settings), 4u);
    EXPECT_STREQ(settings[0].name, "S4");
    EXPECT_EQ(settings[0].max_latency, 12);
}

TEST(Hfp, AudioConnectionWithCvsdWhenTheControllerCannotCarryMsbc)
{
    Headset hs(HFP_AG_FEATURES_DOS64, false);

    connect_modern(hs);
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), code("+BCS: 1"));
    EXPECT_EQ(hs.send("AT+BCS=1"), OK);
    EXPECT_EQ(hs.ag.codec, HFP_CODEC_CVSD);
}

TEST(Hfp, AudioConnectionAskedForByTheHeadset)
{
    Headset hs;

    EXPECT_EQ(hs.send("AT+BCC"), ERROR);  // Not before the Service Level Connection.
    connect_modern(hs);
    EXPECT_EQ(hs.send("AT+BCC"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO_REQUEST);
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), code("+BCS: 2"));
    EXPECT_EQ(hs.send("AT+BCS=2"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO);
}

TEST(Hfp, CodecRefusedChangedAndUnanswered)
{
    Headset hs;

    connect_modern(hs);

    // The headset answers another codec: refused, and the audio connection fails.
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), code("+BCS: 2"));
    EXPECT_EQ(hs.send("AT+BCS=1"), ERROR);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO_FAILED);
    EXPECT_EQ(hs.send("AT+BCS=2"), ERROR);  // Nothing proposed any more.

    // It sends its codecs again without mSBC instead of answering: the proposal starts again from them.
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    EXPECT_EQ(hs.output(), code("+BCS: 2"));
    EXPECT_EQ(hs.send("AT+BAC=1"), OK + code("+BCS: 1"));
    EXPECT_EQ(hs.send("AT+BCS=1"), OK);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO);
    EXPECT_EQ(hs.ag.codec, HFP_CODEC_CVSD);

    // A list without CVSD, which every headset must have, is refused.
    EXPECT_EQ(hs.send("AT+BAC=2"), ERROR);

    // It does not answer.
    ASSERT_TRUE(hfp_ag_connect_audio(&hs.ag));
    hs.output();
    hfp_ag_codec_timeout(&hs.ag);
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_AUDIO_FAILED);
    EXPECT_EQ(hs.ag.proposed, 0);
}

TEST(Hfp, ThreeWayCallingAnnounced)
{
    // When both announce three-way calling, AT+CHLD=? ends the Service Level Connection.
    Headset hs(HFP_AG_FEATURES_DOS64 | HFP_AG_THREE_WAY);

    EXPECT_EQ(hs.send("AT+BRSF=" + std::to_string(HFP_HF_THREE_WAY | HFP_HF_REMOTE_VOLUME)), code("+BRSF: 3841") + OK);
    EXPECT_EQ(hs.send("AT+CIND=?"), CIND_LIST + OK);
    EXPECT_EQ(hs.send("AT+CIND?"), code("+CIND: 1,0,0,0,5,0,5") + OK);
    EXPECT_EQ(hs.send("AT+CMER=3,0,0,1"), OK);
    EXPECT_FALSE(hs.ag.connected);
    EXPECT_EQ(hs.send("AT+CHLD=?"), code("+CHLD: (0,1,2)") + OK);
    EXPECT_TRUE(hs.ag.connected);

    // With no call there is nothing to hold or release.
    EXPECT_EQ(hs.send("AT+CHLD=1"), ERROR);

    // DOS64 does not announce it by default: the question is then refused.
    Headset plain;

    EXPECT_EQ(plain.send("AT+CHLD=?"), ERROR);
}

TEST(Hfp, ButtonsAreKeys)
{
    Headset hs;

    connect_modern(hs);
    EXPECT_EQ(hs.send("ATA"), ERROR);  // No call to answer.
    EXPECT_EQ(hs.send("AT+CHUP"), ERROR);
    EXPECT_EQ(hs.send("AT+CMEE=1"), OK);
    EXPECT_EQ(hs.send("AT+BLDN"), code("+CME ERROR: 3"));
    EXPECT_EQ(hs.send("AT+BVRA=1"), code("+CME ERROR: 4"));  // No voice recognition announced.
    EXPECT_EQ(hs.send("AT+CKPD=200"), OK);
    EXPECT_EQ(hs.send("ATD1234;"), code("+CME ERROR: 3"));
    EXPECT_EQ(hfp_ag_events(&hs.ag), HFP_EVENT_BUTTON);

    for(unsigned button : {HFP_BUTTON_ANSWER, HFP_BUTTON_HANG_UP, HFP_BUTTON_REDIAL, HFP_BUTTON_VOICE_ON,
                           HFP_BUTTON_HEADSET, HFP_BUTTON_DIAL})
        EXPECT_EQ(hfp_ag_button(&hs.ag), button);

    EXPECT_EQ(hfp_ag_button(&hs.ag), 0u);

    // With voice recognition announced, AT+BVRA is accepted.
    Headset vr(HFP_AG_FEATURES_DOS64 | HFP_AG_VOICE_RECOGNITION);

    EXPECT_EQ(vr.send("AT+BVRA=0"), OK);
    EXPECT_EQ(hfp_ag_button(&vr.ag), HFP_BUTTON_VOICE_OFF);
}

TEST(Hfp, VolumesBothWays)
{
    Headset hs;

    // Not before the Service Level Connection.
    EXPECT_FALSE(hfp_ag_set_speaker_gain(&hs.ag, 10));
    connect_modern(hs);
    EXPECT_TRUE(hfp_ag_set_speaker_gain(&hs.ag, 12));
    EXPECT_TRUE(hfp_ag_set_microphone_gain(&hs.ag, 99));  // At most 15.
    EXPECT_EQ(hs.output(), code("+VGS: 12") + code("+VGM: 15"));
    EXPECT_EQ(hs.send("AT+VGS=16"), ERROR);

    // A headset without remote volume control is not sent them.
    Headset old;

    old.send("AT+BRSF=0");
    old.send("AT+CMER=3,0,0,1");
    ASSERT_TRUE(old.ag.connected);
    EXPECT_FALSE(hfp_ag_set_speaker_gain(&old.ag, 3));
    EXPECT_EQ(old.output(), "");

    // MIXER's 0 to 100 and HFP's 0 to 15.
    EXPECT_EQ(hfp_gain_from_volume(0), 0u);
    EXPECT_EQ(hfp_gain_from_volume(50), 8u);
    EXPECT_EQ(hfp_gain_from_volume(100), 15u);
    EXPECT_EQ(hfp_volume_from_gain(0), 0u);
    EXPECT_EQ(hfp_volume_from_gain(8), 53u);
    EXPECT_EQ(hfp_volume_from_gain(15), 100u);

    for(unsigned gain = 0; gain <= 15; gain++) EXPECT_EQ(hfp_gain_from_volume(hfp_volume_from_gain(gain)), gain);
}

TEST(Hfp, IndicatorsReportedAsAsked)
{
    Headset hs;

    // Before AT+CMER nothing is reported, but the value is kept for AT+CIND?.
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_BATTCHG, 4);
    EXPECT_EQ(hs.ag.indicators[HFP_INDICATOR_BATTCHG], 4);
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_BATTCHG, 5);
    EXPECT_EQ(hs.output(), "");
    connect_modern(hs);
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_BATTCHG, 3);
    EXPECT_EQ(hs.output(), code("+CIEV: 7,3"));
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_BATTCHG, 3);  // No change, no report.
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_SIGNAL, 6);   // Out of range.
    EXPECT_EQ(hs.output(), "");

    // AT+BIA switches the signal's reports off; empty places keep the others.
    EXPECT_EQ(hs.send("AT+BIA=,,,,0"), OK);
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_SIGNAL, 2);
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_SERVICE, 0);
    EXPECT_EQ(hs.output(), code("+CIEV: 1,0"));
    EXPECT_EQ(hs.send("AT+CIND?"), code("+CIND: 0,0,0,0,2,0,3") + OK);

    // AT+CMER with its last field 0 stops them all.
    EXPECT_EQ(hs.send("AT+CMER=3,0,0,0"), OK);
    hfp_ag_set_indicator(&hs.ag, HFP_INDICATOR_SERVICE, 1);
    EXPECT_EQ(hs.output(), "");
}

TEST(Hfp, CommandsAsHeadsetsWriteThem)
{
    Headset hs;

    // Lower case, a line feed after the carriage return, spaces, and a command cut into pieces.
    EXPECT_EQ(hs.raw("at+brsf=" + std::to_string(MODERN) + "\r\n"), code("+BRSF: 3840") + OK);
    EXPECT_EQ(hs.raw("AT + BAC = 1 , 2\n"), OK);
    EXPECT_EQ(hs.raw("AT+CI"), "");
    EXPECT_EQ(hs.raw("ND="), "");
    EXPECT_EQ(hs.raw("?\r"), CIND_LIST + OK);

    // Two commands in one packet, then empty lines.
    EXPECT_EQ(hs.raw("AT+CIND?\rAT+CMER=3,0,0,1\r\r\n\n"), code("+CIND: 1,0,0,0,5,0,5") + OK + OK);
    EXPECT_EQ(hs.raw("AT+BIND=1,2\rAT+BIND=?\rAT+BIND?\r"),
              OK + code("+BIND: (1,2)") + OK + code("+BIND: 1,0") + code("+BIND: 2,1") + OK);
    EXPECT_TRUE(hs.ag.connected);

    // Byte by byte.
    std::string out;

    for(char c : std::string("AT+VGS=3\r")) out += hs.raw(std::string(1, c));

    EXPECT_EQ(out, OK);
    EXPECT_EQ(hs.ag.speaker_gain, 3);

    // What DOS64 does not know, and what is not a command, are errors; so is a line too long.
    EXPECT_EQ(hs.send("AT+CSRSF=0,0,0,1,0,0,0"), ERROR);
    EXPECT_EQ(hs.send("AT+CSCS=\"UTF-8\""), ERROR);
    EXPECT_EQ(hs.send("HELLO"), ERROR);
    EXPECT_EQ(hs.send("AT+VGS=abc"), ERROR);
    EXPECT_EQ(hs.send("AT+BRSF=1234567890"), ERROR);
    EXPECT_EQ(hs.send("AT+CMER=3,0,0,1,7"), ERROR);
    EXPECT_EQ(hs.send("AT+" + std::string(300, 'X')), ERROR);
    EXPECT_EQ(hs.send("AT"), OK);  // And it goes on afterwards.
}

TEST(Hfp, SdpFeatures)
{
    // DOS64's record: none of the call features, wide band speech when the controller carries mSBC.
    EXPECT_EQ(hfp_ag_sdp_features(HFP_AG_FEATURES_DOS64, true), 0x0020);
    EXPECT_EQ(hfp_ag_sdp_features(HFP_AG_FEATURES_DOS64, false), 0x0000);
    EXPECT_EQ(hfp_ag_sdp_features(HFP_AG_THREE_WAY | HFP_AG_VOICE_RECOGNITION | HFP_AG_VR_TEXT, false), 0x0085);
    EXPECT_TRUE(hfp_hf_sdp_wide_band(0x003F));
    EXPECT_FALSE(hfp_hf_sdp_wide_band(0x001F));
}

TEST(Hfp, OutputTakenInPieces)
{
    Headset     hs;
    uint8_t     piece[5];
    std::string out;

    hfp_ag_receive(&hs.ag, reinterpret_cast<const uint8_t *>("AT+CIND?\r"), 9);

    for(size_t got; (got = hfp_ag_output(&hs.ag, piece, sizeof(piece))) > 0;) out.append(piece, piece + got);

    EXPECT_EQ(out, code("+CIND: 1,0,0,0,5,0,5") + OK);
}

}  // namespace