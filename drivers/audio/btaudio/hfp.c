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
 * @file hfp.c
 * @brief The Hands-Free Profile's Audio Gateway for BTAUDIO.SYS: the AT commands' state machine (D384).
 *
 * Written from HFP 1.8: section 4.2's Service Level Connection, 4.11's codec connection, 4.28 and 4.29's volume,
 * 4.34's commands and result codes, 4.36 and 4.37's HF indicators; and Apple's AT+XAPL and AT+IPHONEACCEV, from
 * Apple's Accessory Design Guidelines, through which many headsets tell their battery. Commands end with a carriage
 * return, a line feed or both; they are read without regard to case or to spaces outside quotes, as V.250 lets a
 * terminal send them. Each result code is framed with a carriage return and a line feed before and after (4.34.1).
 */

#include "hfp.h"

/// The Service Level Connection's steps (4.2.1).
#define STEP_FEATURES   0x01u
#define STEP_CODECS     0x02u
#define STEP_LIST       0x04u
#define STEP_VALUES     0x08u
#define STEP_REPORTING  0x10u
#define STEP_HOLD       0x20u
#define STEP_HF_LIST    0x40u
#define STEP_HF_ENABLED 0x80u

static void put_text(hfp_ag *ag, const char *text)
{
    for(; *text; text++)
        if(ag->out_length < HFP_OUT_MAX) ag->out[ag->out_length++] = (uint8_t)*text;
}

static void put_number(hfp_ag *ag, unsigned value)
{
    char digits[12];
    int  count = 0;

    do
    {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while(value > 0);

    while(count > 0)
    {
        char one[2] = {digits[--count], 0};

        put_text(ag, one);
    }
}

static void begin(hfp_ag *ag) { put_text(ag, "\r\n"); }

static void end(hfp_ag *ag) { put_text(ag, "\r\n"); }

/** A result code of text alone. */
static void result(hfp_ag *ag, const char *text)
{
    begin(ag);
    put_text(ag, text);
    end(ag);
}

/** A result code of text and a number, such as "+VGS: 7". */
static void result_number(hfp_ag *ag, const char *text, unsigned value)
{
    begin(ag);
    put_text(ag, text);
    put_number(ag, value);
    end(ag);
}

static void ok(hfp_ag *ag) { result(ag, "OK"); }

/** ERROR, or +CME ERROR with its code once the headset asked for them (4.34.2) and DOS64 offers them. */
static void error(hfp_ag *ag, unsigned code)
{
    if(ag->cme)
        result_number(ag, "+CME ERROR: ", code);
    else
        result(ag, "ERROR");
}

static void press(hfp_ag *ag, unsigned button)
{
    if(ag->button_count < sizeof(ag->buttons)) ag->buttons[ag->button_count++] = (uint8_t)button;

    ag->events |= HFP_EVENT_BUTTON;
}

/** Whether @p text begins with @p prefix; @p rest is then what follows. */
static bool starts(const char *text, const char *prefix, const char **rest)
{
    while(*prefix)
        if(*text++ != *prefix++) return false;

    *rest = text;
    return true;
}

/** Whether @p text is exactly @p word. */
static bool is(const char *text, const char *word)
{
    const char *rest;

    return starts(text, word, &rest) && *rest == 0;
}

/** Reads a decimal number of at most 9 digits; false if there is none. */
static bool number(const char **text, unsigned *value)
{
    unsigned digits = 0;

    *value = 0;

    while(**text >= '0' && **text <= '9' && digits < 9)
    {
        *value = *value * 10 + (unsigned)(*(*text)++ - '0');
        digits++;
    }

    return digits > 0 && !(**text >= '0' && **text <= '9');
}

/** Reads a whole command's single number: false if anything else is there. */
static bool only_number(const char *text, unsigned *value) { return number(&text, value) && *text == 0; }

static bool both(const hfp_ag *ag, uint32_t gateway, uint32_t headset)
{ return (ag->features & gateway) && (ag->hf_features & headset); }

/** The Service Level Connection is up once +CMER is answered, and AT+CHLD=? and AT+BIND? when both have three-way
 * calling and HF indicators (4.2.1.3, 4.2.1.4). */
static void check_connected(hfp_ag *ag)
{
    if(ag->connected || !(ag->steps & STEP_REPORTING)) return;

    if(both(ag, HFP_AG_THREE_WAY, HFP_HF_THREE_WAY) && !(ag->steps & STEP_HOLD)) return;

    if(both(ag, HFP_AG_HF_INDICATORS, HFP_HF_HF_INDICATORS) && !(ag->steps & STEP_HF_ENABLED)) return;

    ag->connected = true;
    ag->events |= HFP_EVENT_CONNECTED;
}

/** Proposes the codec of the audio connection: mSBC when both have it and the controller carries it, else CVSD. */
static void propose(hfp_ag *ag)
{
    ag->proposed = ag->msbc_allowed && (ag->hf_codecs & 1u << HFP_CODEC_MSBC) ? HFP_CODEC_MSBC : HFP_CODEC_CVSD;
    result_number(ag, "+BCS: ", ag->proposed);
}

/** Reads a list of numbers from 1 to 7 into bits: AT+BAC's codecs, AT+BIND's indicators. False if it is not one. */
static bool number_list(const char *text, uint8_t *bits)
{
    *bits = 0;

    for(;;)
    {
        unsigned value;

        if(!number(&text, &value)) return false;

        if(value >= 1 && value <= 7) *bits |= (uint8_t)(1u << value);

        if(*text == 0) return true;

        if(*text++ != ',') return false;
    }
}

static void slc_command(hfp_ag *ag, const char *command)
{
    const char *rest;
    unsigned    value;

    if(starts(command, "+BRSF=", &rest))
    {
        if(!only_number(rest, &value))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ag->hf_features = value;
        ag->steps |= STEP_FEATURES;
        result_number(ag, "+BRSF: ", ag->features);
        ok(ag);
        return;
    }

    if(starts(command, "+BAC=", &rest))
    {
        uint8_t codecs;

        if(!both(ag, HFP_AG_CODEC_NEGOTIATION, HFP_HF_CODEC_NEGOTIATION) || !number_list(rest, &codecs) ||
           !(codecs & 1u << HFP_CODEC_CVSD))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ag->hf_codecs = codecs;
        ag->steps |= STEP_CODECS;
        ok(ag);

        // A new list while +BCS waits: the proposal starts again from it (4.11.3).
        if(ag->proposed) propose(ag);

        return;
    }

    if(is(command, "+CIND=?"))
    {
        begin(ag);
        put_text(ag, "+CIND: (\"service\",(0,1)),(\"call\",(0,1)),(\"callsetup\",(0-3)),(\"callheld\",(0-2)),"
                     "(\"signal\",(0-5)),(\"roam\",(0,1)),(\"battchg\",(0-5))");
        end(ag);
        ag->steps |= STEP_LIST;
        ok(ag);
        return;
    }

    if(is(command, "+CIND?"))
    {
        begin(ag);
        put_text(ag, "+CIND: ");

        for(unsigned i = 1; i <= HFP_INDICATORS; i++)
        {
            if(i > 1) put_text(ag, ",");

            put_number(ag, ag->indicators[i]);
        }

        end(ag);
        ag->steps |= STEP_VALUES;
        ok(ag);
        return;
    }

    if(starts(command, "+CMER=", &rest))
    {
        // +CMER=<mode>,<keyp>,<disp>,<ind>: mode 3 with ind 1 reports the indicators, ind 0 stops them.
        unsigned field[4] = {0, 0, 0, 0}, count = 0;

        while(count < 4)
        {
            if(*rest != ',' && *rest != 0 && !number(&rest, &field[count]))
            {
                error(ag, HFP_CME_NOT_SUPPORTED);
                return;
            }

            count++;

            if(*rest == 0) break;

            if(*rest++ != ',')
            {
                error(ag, HFP_CME_NOT_SUPPORTED);
                return;
            }
        }

        if(*rest != 0 || field[0] != 3)
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ag->reporting = count == 4 && field[3] == 1;
        ag->steps |= STEP_REPORTING;
        ok(ag);
        check_connected(ag);
        return;
    }

    if(is(command, "+CHLD=?"))
    {
        if(!(ag->features & HFP_AG_THREE_WAY))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        result(ag, "+CHLD: (0,1,2)");
        ag->steps |= STEP_HOLD;
        ok(ag);
        check_connected(ag);
        return;
    }

    if(is(command, "+BIND=?"))
    {
        if(!(ag->features & HFP_AG_HF_INDICATORS))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        result(ag, "+BIND: (1,2)");
        ok(ag);
        return;
    }

    if(is(command, "+BIND?"))
    {
        if(!(ag->features & HFP_AG_HF_INDICATORS))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        // Enhanced safety is of no use to DOS64; the battery level is wanted whenever the headset has it.
        begin(ag);
        put_text(ag, "+BIND: 1,0");
        end(ag);
        begin(ag);
        put_text(ag, ag->hf_indicators & 1u << HFP_HF_INDICATOR_BATTERY ? "+BIND: 2,1" : "+BIND: 2,0");
        end(ag);
        ag->steps |= STEP_HF_ENABLED;
        ok(ag);
        check_connected(ag);
        return;
    }

    if(starts(command, "+BIND=", &rest))
    {
        uint8_t list;

        if(!(ag->features & HFP_AG_HF_INDICATORS) || !number_list(rest, &list))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ag->hf_indicators = list;
        ag->steps |= STEP_HF_LIST;
        ok(ag);
        return;
    }

    error(ag, HFP_CME_NOT_SUPPORTED);
}

/** AT+BIA=<ind1>,<ind2>,...: 1 reports an indicator, 0 does not, an empty place keeps it as it was (4.35). */
static void indicators_activation(hfp_ag *ag, const char *text)
{
    uint8_t inactive = ag->inactive;

    for(unsigned i = 1; i <= HFP_INDICATORS + 8; i++)
    {
        unsigned value;

        if(*text != ',' && *text != 0)
        {
            if(!number(&text, &value) || value > 1)
            {
                error(ag, HFP_CME_NOT_SUPPORTED);
                return;
            }

            // Call, callsetup and callheld are always reported (4.35).
            if(i <= HFP_INDICATORS && i != HFP_INDICATOR_CALL && i != HFP_INDICATOR_CALLSETUP &&
               i != HFP_INDICATOR_CALLHELD)
            {
                if(value)
                    inactive &= (uint8_t)~(1u << i);
                else
                    inactive |= (uint8_t)(1u << i);
            }
        }

        if(*text == 0) break;

        if(*text++ != ',')
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }
    }

    ag->inactive = inactive;
    ok(ag);
}

/**
 * AT+IPHONEACCEV's pairs of a key and its value: key 1 is the battery's level, 0 to 9 for 10 to 100 %; key 2 whether
 * the headset is docked, and others, are passed over. Nothing is kept unless the whole command reads.
 */
static void accessory_values(hfp_ag *ag, const char *text)
{
    unsigned count, key, value;
    int      battery = -1;

    if(!number(&text, &count) || !count || count > 8)
    {
        error(ag, HFP_CME_NOT_SUPPORTED);
        return;
    }

    for(unsigned i = 0; i < count; i++)
    {
        if(*text++ != ',' || !number(&text, &key) || *text++ != ',' || !number(&text, &value))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        if(key == HFP_ACCESSORY_BATTERY && value <= 9) battery = (int)(value + 1) * 10;
    }

    if(*text)
    {
        error(ag, HFP_CME_NOT_SUPPORTED);
        return;
    }

    if(battery >= 0)
    {
        ag->battery = (uint8_t)battery;
        ag->events |= HFP_EVENT_BATTERY;
    }

    ok(ag);
}

static void command(hfp_ag *ag, const char *line)
{
    const char *rest;
    unsigned    value;

    if(!starts(line, "AT", &rest))
    {
        error(ag, HFP_CME_NOT_SUPPORTED);
        return;
    }

    if(*rest == 0)
    {
        ok(ag);
        return;
    }

    // The buttons: DOS64 has no call to answer, end or dial, so those say so, but each is a key.
    if(is(rest, "A"))
    {
        press(ag, HFP_BUTTON_ANSWER);
        error(ag, HFP_CME_NOT_ALLOWED);
        return;
    }

    if(starts(rest, "D", &rest))
    {
        press(ag, HFP_BUTTON_DIAL);
        error(ag, HFP_CME_NOT_ALLOWED);
        return;
    }

    if(is(rest, "+CHUP"))
    {
        press(ag, HFP_BUTTON_HANG_UP);
        error(ag, HFP_CME_NOT_ALLOWED);
        return;
    }

    if(is(rest, "+BLDN"))
    {
        press(ag, HFP_BUTTON_REDIAL);
        error(ag, HFP_CME_NOT_ALLOWED);
        return;
    }

    if(starts(rest, "+CKPD=", &rest))
    {
        press(ag, HFP_BUTTON_HEADSET);
        ok(ag);
        return;
    }

    if(starts(rest, "+BVRA=", &rest))
    {
        if(!only_number(rest, &value) || value > 1)
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        press(ag, value ? HFP_BUTTON_VOICE_ON : HFP_BUTTON_VOICE_OFF);

        if(!(ag->features & HFP_AG_VOICE_RECOGNITION))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ok(ag);
        return;
    }

    // The volumes the headset reports as its own buttons change them (4.28).
    if(starts(rest, "+VGS=", &rest) || starts(rest, "+VGM=", &rest))
    {
        bool speaker = rest[-2] == 'S';

        if(!only_number(rest, &value) || value > HFP_GAIN_MAX)
        {
            error(ag, HFP_CME_INVALID_INDEX);
            return;
        }

        if(speaker)
        {
            ag->speaker_gain = (uint8_t)value;
            ag->events |= HFP_EVENT_SPEAKER;
        }
        else
        {
            ag->microphone_gain = (uint8_t)value;
            ag->events |= HFP_EVENT_MICROPHONE;
        }

        ok(ag);
        return;
    }

    // The codec connection (4.11): the headset asks for one, or answers DOS64's proposal.
    if(is(rest, "+BCC"))
    {
        if(!ag->connected || !both(ag, HFP_AG_CODEC_NEGOTIATION, HFP_HF_CODEC_NEGOTIATION))
        {
            error(ag, HFP_CME_NOT_ALLOWED);
            return;
        }

        ok(ag);
        ag->events |= HFP_EVENT_AUDIO_REQUEST;
        return;
    }

    if(starts(rest, "+BCS=", &rest))
    {
        if(!only_number(rest, &value) || ag->proposed == 0)
        {
            error(ag, HFP_CME_NOT_ALLOWED);
            return;
        }

        if(value != ag->proposed)
        {
            ag->proposed = 0;
            ag->events |= HFP_EVENT_AUDIO_FAILED;
            error(ag, HFP_CME_NOT_ALLOWED);
            return;
        }

        ag->codec    = (uint8_t)value;
        ag->proposed = 0;
        ok(ag);
        ag->events |= HFP_EVENT_AUDIO;
        return;
    }

    // The headset's indicators' values (4.36).
    if(starts(rest, "+BIEV=", &rest))
    {
        unsigned indicator, level;

        if(!number(&rest, &indicator) || *rest++ != ',' || !only_number(rest, &level))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        if(indicator != HFP_HF_INDICATOR_BATTERY && indicator != HFP_HF_INDICATOR_SAFETY)
        {
            error(ag, HFP_CME_INVALID_INDEX);
            return;
        }

        if(!(ag->hf_indicators & 1u << indicator) || (indicator == HFP_HF_INDICATOR_BATTERY && level > 100) ||
           (indicator == HFP_HF_INDICATOR_SAFETY && level > 1))
        {
            error(ag, HFP_CME_NOT_ALLOWED);
            return;
        }

        if(indicator == HFP_HF_INDICATOR_BATTERY)
        {
            ag->battery = (uint8_t)level;
            ag->events |= HFP_EVENT_BATTERY;
        }

        ok(ag);
        return;
    }

    if(starts(rest, "+BIA=", &rest))
    {
        indicators_activation(ag, rest);
        return;
    }

    if(starts(rest, "+CMEE=", &rest))
    {
        if(!(ag->features & HFP_AG_EXTENDED_ERRORS) || !only_number(rest, &value) || value > 1)
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ag->cme = value == 1;
        ok(ag);
        return;
    }

    // What a headset asks after the Service Level Connection, which DOS64 answers as a phone with no call would.
    if(starts(rest, "+CLIP=", &rest) || starts(rest, "+CCWA=", &rest) || is(rest, "+CLCC") || is(rest, "+CNUM") ||
       is(rest, "+BTRH?") || starts(rest, "+COPS=", &rest))
    {
        ok(ag);
        return;
    }

    if(is(rest, "+COPS?"))
    {
        result(ag, "+COPS: 0");
        ok(ag);
        return;
    }

    if(starts(rest, "+NREC=", &rest))
    {
        if(!(ag->features & HFP_AG_EC_NR) || !only_number(rest, &value) || value != 0)
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        ok(ag);
        return;
    }

    // Apple's extension, which many headsets use to tell their battery: AT+XAPL=<vendor>-<product>-<version>,
    // <features> asks which of the headset's reports the gateway takes, answered with the features it takes, which
    // for DOS64 is the battery alone; AT+IPHONEACCEV=<count>,<key>,<value>... then gives them.
    if(starts(rest, "+XAPL=", &rest))
    {
        while(*rest && *rest != ',') rest++;

        if(*rest++ != ',' || !only_number(rest, &value))
        {
            error(ag, HFP_CME_NOT_SUPPORTED);
            return;
        }

        begin(ag);
        put_text(ag, "+XAPL=iPhone,");
        put_number(ag, value & HFP_XAPL_BATTERY);
        end(ag);
        ok(ag);
        return;
    }

    if(starts(rest, "+IPHONEACCEV=", &rest))
    {
        accessory_values(ag, rest);
        return;
    }

    if(starts(rest, "+CHLD=", &rest) && *rest != '?')
    {
        error(ag, HFP_CME_NOT_ALLOWED);
        return;
    }

    slc_command(ag, line + 2);
}

void hfp_ag_init(hfp_ag *ag, uint32_t features, bool msbc_allowed)
{
    uint8_t *bytes = (uint8_t *)ag;

    for(size_t i = 0; i < sizeof(*ag); i++) bytes[i] = 0;

    ag->features     = features;
    ag->msbc_allowed = msbc_allowed;
    ag->battery      = 0xFF;

    // A computer that is on: in service, full signal, on its own power.
    ag->indicators[HFP_INDICATOR_SERVICE] = 1;
    ag->indicators[HFP_INDICATOR_SIGNAL]  = 5;
    ag->indicators[HFP_INDICATOR_BATTCHG] = 5;
    ag->speaker_gain = ag->microphone_gain = 8;
}

/** Ends the command gathered: upper case and without spaces outside quotes, then answered. */
static void finish_line(hfp_ag *ag)
{
    if(ag->overlong)
    {
        ag->overlong    = false;
        ag->line_length = 0;
        error(ag, HFP_CME_NOT_SUPPORTED);
        return;
    }

    if(ag->line_length == 0) return;

    ag->line[ag->line_length] = 0;
    ag->line_length           = 0;
    command(ag, ag->line);
}

void hfp_ag_receive(hfp_ag *ag, const uint8_t *data, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        char c = (char)data[i];

        if(c == '\r' || c == '\n')
        {
            finish_line(ag);
            continue;
        }

        bool quoted = false;

        for(size_t j = 0; j < ag->line_length; j++)
            if(ag->line[j] == '"') quoted = !quoted;

        if(!quoted && (c == ' ' || c == '\t')) continue;

        if(!quoted && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');

        if(c == 0) continue;

        if(ag->line_length + 1 >= HFP_LINE_MAX)
            ag->overlong = true;
        else if(!ag->overlong)
            ag->line[ag->line_length++] = c;
    }
}

size_t hfp_ag_output(hfp_ag *ag, uint8_t *data, size_t size)
{
    size_t count = ag->out_length < size ? ag->out_length : size;

    for(size_t i = 0; i < count; i++) data[i] = ag->out[i];

    for(size_t i = count; i < ag->out_length; i++) ag->out[i - count] = ag->out[i];

    ag->out_length -= count;
    return count;
}

unsigned hfp_ag_events(hfp_ag *ag)
{
    unsigned events = ag->events;

    ag->events = 0;
    return events;
}

unsigned hfp_ag_button(hfp_ag *ag)
{
    if(ag->button_count == 0) return 0;

    unsigned button = ag->buttons[0];

    for(unsigned i = 1; i < ag->button_count; i++) ag->buttons[i - 1] = ag->buttons[i];

    ag->button_count--;
    return button;
}

bool hfp_ag_connect_audio(hfp_ag *ag)
{
    if(!ag->connected) return false;

    if(both(ag, HFP_AG_CODEC_NEGOTIATION, HFP_HF_CODEC_NEGOTIATION) && ag->hf_codecs)
    {
        propose(ag);
        return true;
    }

    ag->codec = HFP_CODEC_CVSD;
    ag->events |= HFP_EVENT_AUDIO;
    return true;
}

void hfp_ag_codec_timeout(hfp_ag *ag)
{
    if(ag->proposed == 0) return;

    ag->proposed = 0;
    ag->events |= HFP_EVENT_AUDIO_FAILED;
}

static bool set_gain(hfp_ag *ag, unsigned gain, const char *code, uint8_t *field)
{
    if(gain > HFP_GAIN_MAX) gain = HFP_GAIN_MAX;

    *field = (uint8_t)gain;

    if(!ag->connected || !(ag->hf_features & HFP_HF_REMOTE_VOLUME)) return false;

    result_number(ag, code, gain);
    return true;
}

bool hfp_ag_set_speaker_gain(hfp_ag *ag, unsigned gain) { return set_gain(ag, gain, "+VGS: ", &ag->speaker_gain); }

bool hfp_ag_set_microphone_gain(hfp_ag *ag, unsigned gain)
{ return set_gain(ag, gain, "+VGM: ", &ag->microphone_gain); }

void hfp_ag_set_indicator(hfp_ag *ag, unsigned indicator, unsigned value)
{
    static const uint8_t maximum[HFP_INDICATORS + 1] = {0, 1, 1, 3, 2, 5, 1, 5};

    if(indicator < 1 || indicator > HFP_INDICATORS || value > maximum[indicator] || ag->indicators[indicator] == value)
        return;

    ag->indicators[indicator] = (uint8_t)value;

    if(!(ag->steps & STEP_REPORTING) || !ag->reporting || ag->inactive & 1u << indicator) return;

    begin(ag);
    put_text(ag, "+CIEV: ");
    put_number(ag, indicator);
    put_text(ag, ",");
    put_number(ag, value);
    end(ag);
}

uint16_t hfp_ag_sdp_features(uint32_t features, bool msbc)
{
    uint16_t sdp = (uint16_t)(features & 0x1F);

    if(msbc) sdp |= HFP_SDP_WIDE_BAND;

    return (uint16_t)(sdp | (features >> 12 & 3) << 6);
}

bool hfp_hf_sdp_wide_band(uint16_t features) { return (features & HFP_SDP_WIDE_BAND) != 0; }

unsigned hfp_gain_from_volume(unsigned volume)
{
    if(volume > 100) volume = 100;

    return (volume * HFP_GAIN_MAX + 50) / 100;
}

unsigned hfp_volume_from_gain(unsigned gain)
{
    if(gain > HFP_GAIN_MAX) gain = HFP_GAIN_MAX;

    return (gain * 100 + HFP_GAIN_MAX / 2) / HFP_GAIN_MAX;
}

size_t hfp_audio_settings(const hfp_ag *ag, unsigned codec, hfp_audio_setting out[4])
{
    // Table 5.8. The packet types: EV3 0008h, HV3 0004h; 2-EV3 0040h, 3-EV3 0080h, 2-EV5 0100h, 3-EV5 0200h are
    // EDR's, set where they may NOT be used.
    static const hfp_audio_setting t2 = {"T2", 0x0388, 13, 2, 0x0063}, t1 = {"T1", 0x03C8, 8, 2, 0x0063};
    static const hfp_audio_setting s4 = {"S4", 0x0388, 12, 2, 0x0060}, s3 = {"S3", 0x0388, 10, 1, 0x0060};
    static const hfp_audio_setting s1 = {"S1", 0x03C8, 7, 1, 0x0060}, d1 = {"D1", 0x03C4, 0xFFFF, 0xFF, 0x0060};

    size_t count = 0;

    if(codec == HFP_CODEC_MSBC)
    {
        out[count++] = t2;
        out[count++] = t1;
        return count;
    }

    if(both(ag, HFP_AG_ESCO_S4, HFP_HF_ESCO_S4)) out[count++] = s4;

    out[count++] = s3;
    out[count++] = s1;
    out[count++] = d1;
    return count;
}