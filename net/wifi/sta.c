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
 * @file sta.c
 * @brief The 802.11 layer's station (D291): joining a network, WPA2-Personal's handshakes, and its data frames.
 *
 * A join goes through open system authentication and association, each request sent up to WIFI_TRIES times, each
 * waited for WIFI_TRY_MS; then, for WPA2-Personal, the 4-way handshake (IEEE 802.11-2020 12.7.6), which installs the
 * pairwise and group keys; the group key handshake (12.7.7) changes the group key later. The connection ends when the
 * access point deauthenticates or disassociates the station, or is not heard for WIFI_SILENT_LOST beacon intervals.
 * Data frames are turned into Ethernet frames and back, and CCMP is done here unless the device installed the key.
 *
 * Nothing here touches a device: the kernel's side, wifi.c, queues the frames built, and hands in those received and
 * the time; the host's unit tests play the access point. The passphrase and the keys are never logged.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/syscalls.h>
#include <net/wifi.h>

#define TYPE_MANAGEMENT          0
#define TYPE_DATA                2
#define SUBTYPE_PROBE_RESPONSE   5
#define SUBTYPE_BEACON           8
#define FC1_PROTECTED            0x40
#define EAPOL_MAX                400  ///< The longest EAPOL-Key frame the station takes.
#define KEY_DATA_MAX             256
#define REASON_HANDSHAKE_TIMEOUT 15
#define ERRORS_LOGGED            5  ///< Decryption failures and replays logged before they are only counted.

static const uint8_t broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static void say(wifi_sta *s, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(wifi_sta *s, const char *format, ...)
{
    char    line[240];
    va_list arguments;

    if(!s->ops.log) return;

    va_start(arguments, format);
    base_vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    s->ops.log(s->ops.context, line);
}

const char *wifi_state_name(unsigned state)
{
    static const char *const names[] = {"disconnected", "searching", "authenticating", "associating",
                                        "handshake",    "connected", "failed"};

    return state < sizeof(names) / sizeof(names[0]) ? names[state] : "?";
}

const char *wifi_failure_name(unsigned failure)
{
    static const char *const names[] = {"none",
                                        "network not found",
                                        "security not supported",
                                        "passphrase does not suit the network",
                                        "no answer",
                                        "refused",
                                        "wrong passphrase",
                                        "handshake failed",
                                        "deauthenticated",
                                        "disassociated",
                                        "access point lost",
                                        "device error"};

    return failure < sizeof(names) / sizeof(names[0]) ? names[failure] : "?";
}

static uint16_t next_sequence(wifi_sta *s)
{
    uint16_t sequence = s->sequence;

    s->sequence = (s->sequence + 1) & 0xFFF;
    return sequence;
}

/** Forgets the keys, the PMK and the handshake's state. */
static void wipe(wifi_sta *s)
{
    base_memset(s->pmk, 0, sizeof(s->pmk));
    base_memset(&s->tptk, 0, sizeof(s->tptk));
    base_memset(&s->ptk, 0, sizeof(s->ptk));
    base_memset(&s->pairwise, 0, sizeof(s->pairwise));
    base_memset(s->group, 0, sizeof(s->group));
    base_memset(s->anonce, 0, sizeof(s->anonce));
    base_memset(s->snonce, 0, sizeof(s->snonce));
    s->tptk_valid    = false;
    s->ptk_valid     = false;
    s->replay_valid  = false;
    s->message2_sent = false;
}

void wifi_sta_init(wifi_sta *sta, const wifi_sta_ops *ops, const uint8_t mac[6], const uint8_t *rates,
                   unsigned rate_count)
{
    base_memset(sta, 0, sizeof(*sta));
    sta->ops = *ops;
    base_memcpy(sta->mac, mac, 6);

    if(!rates)
    {
        rates      = wifi_rates_bg;
        rate_count = sizeof(wifi_rates_bg);
    }

    for(unsigned i = 0; i < rate_count && i < WIFI_RATES_MAX; i++)
        sta->device_rates[sta->device_rate_count++] = rates[i];
}

static void send_frame(wifi_sta *s, const uint8_t *frame, size_t length)
{
    if(length && s->ops.send) s->ops.send(s->ops.context, frame, length, 0);
}

static void send_deauth(wifi_sta *s, uint16_t reason)
{
    uint8_t frame[32];

    send_frame(s, frame, wifi_deauth(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), reason));
}

static void send_auth(wifi_sta *s, uint64_t now)
{
    uint8_t frame[32];

    s->tries++;
    s->deadline = now + WIFI_TRY_MS;
    send_frame(s, frame, wifi_auth_request(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s)));
    say(s, "authenticating with %02X:%02X:%02X:%02X:%02X:%02X, try %u of %u", s->bssid[0], s->bssid[1], s->bssid[2],
        s->bssid[3], s->bssid[4], s->bssid[5], s->tries, WIFI_TRIES);
}

static void send_assoc(wifi_sta *s, uint64_t now)
{
    uint8_t  frame[160];
    uint16_t capabilities = WIFI_CAPABILITY_ESS | WIFI_CAPABILITY_SHORT_SLOT;

    if(s->capabilities & WIFI_CAPABILITY_PRIVACY) capabilities |= WIFI_CAPABILITY_PRIVACY;

    s->tries++;
    s->deadline = now + WIFI_TRY_MS;
    send_frame(s, frame,
               wifi_assoc_request(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), capabilities, s->ssid,
                                  s->ssid_length, s->rates, s->rate_count, s->rsn, s->rsn_length));
    say(s, "associating, try %u of %u: %u rates%s", s->tries, WIFI_TRIES, s->rate_count,
        s->rsn_length ? ", RSN element of CCMP and PSK" : "");
}

/** Ends the attempt or the connection, deauthenticating with @p reason when not 0. */
static void end(wifi_sta *s, uint8_t failure, uint16_t reason)
{
    if(reason) send_deauth(s, reason);

    wipe(s);
    s->state   = DOS64_WIFI_STATE_FAILED;
    s->failure = failure;
    say(s, "failed: %s", wifi_failure_name(failure));
}

void wifi_sta_fail(wifi_sta *sta, uint8_t failure) { end(sta, failure, 0); }

void wifi_sta_leave(wifi_sta *sta)
{
    if(sta->state >= DOS64_WIFI_STATE_ASSOCIATING && sta->state <= DOS64_WIFI_STATE_CONNECTED)
        send_deauth(sta, WIFI_REASON_LEAVING);

    if(sta->state >= DOS64_WIFI_STATE_SEARCHING && sta->state <= DOS64_WIFI_STATE_CONNECTED)
        say(sta, "left the network");

    wipe(sta);
    sta->state   = DOS64_WIFI_STATE_DISCONNECTED;
    sta->failure = DOS64_WIFI_FAIL_NONE;
}

/** Whether the network's security is one the station takes: DOS64_WIFI_FAIL_NONE, or why not. */
static int check_security(wifi_sta *s, const wifi_bss *bss, bool passphrase)
{
    if(!bss->security)
    {
        if(passphrase)
        {
            say(s, "an open network, joined with a passphrase: refused, as it would not be encrypted");
            return DOS64_WIFI_FAIL_PASSPHRASE;
        }

        return DOS64_WIFI_FAIL_NONE;
    }

    if(!(bss->security & DOS64_WIFI_SECURITY_RSN))
    {
        say(s, "its security, %s, is not supported", wifi_security_name(bss->security));
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    wifi_rsn rsn;

    if(!bss->rsn_length || !wifi_rsn_parse(bss->rsn, bss->rsn_length, &rsn))
    {
        say(s, "its RSN element cannot be read");
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    say(s, "its RSN element: group cipher %s, pairwise ciphers %08X, AKMs %08X, capabilities %04X",
        rsn.group == WIFI_CIPHER_CCMP   ? "CCMP"
        : rsn.group == WIFI_CIPHER_TKIP ? "TKIP"
                                        : "other",
        rsn.pairwise, rsn.akms, rsn.capabilities);

    if(!(rsn.akms & WIFI_AKM_PSK))
    {
        say(s, "it takes no PSK: %s is not supported", wifi_security_name(bss->security));
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(rsn.group != WIFI_CIPHER_CCMP || !(rsn.pairwise & WIFI_CIPHER_CCMP))
    {
        say(s, "it does not use CCMP for every frame: TKIP is not supported");
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(rsn.capabilities & WIFI_RSN_CAPABILITY_MFPR)
    {
        say(s, "it requires protected management frames, which are not supported yet");
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(!passphrase)
    {
        say(s, "it needs a passphrase");
        return DOS64_WIFI_FAIL_PASSPHRASE;
    }

    return DOS64_WIFI_FAIL_NONE;
}

int wifi_sta_join(wifi_sta *sta, const wifi_bss *bss, const uint8_t *pmk, uint64_t now)
{
    wifi_sta_ops ops = sta->ops;
    uint8_t      mac[6], rates[WIFI_RATES_MAX], rate_count = sta->device_rate_count;

    base_memcpy(mac, sta->mac, 6);
    base_memcpy(rates, sta->device_rates, sizeof(rates));
    wifi_sta_init(sta, &ops, mac, rates, rate_count);

    base_memcpy(sta->bssid, bss->bssid, 6);
    base_memcpy(sta->ssid, bss->ssid, bss->ssid_length);
    sta->ssid_length  = bss->ssid_length;
    sta->channel      = bss->channel;
    sta->interval     = bss->interval ? bss->interval : 100;
    sta->capabilities = bss->capabilities;
    sta->signal       = bss->signal;
    sta->last_heard   = now;

    int failure = check_security(sta, bss, pmk != NULL);

    if(failure)
    {
        end(sta, (uint8_t)failure, 0);
        return failure;
    }

    bool unsupported;

    sta->rate_count = (uint8_t)wifi_common_rates(bss->rates, bss->rate_count, sta->device_rates, sta->device_rate_count,
                                                 sta->rates, &unsupported);

    if(unsupported || !sta->rate_count)
    {
        say(sta, "it asks for a rate or a PHY (802.11n or later only) the device does not have");
        end(sta, DOS64_WIFI_FAIL_UNSUPPORTED, 0);
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    sta->data_rate = wifi_data_rate(sta->rates, sta->rate_count);

    if(bss->security)
    {
        sta->security = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK;
        base_memcpy(sta->pmk, pmk, WIFI_PMK_LENGTH);
        base_memcpy(sta->ap_rsn, bss->rsn, bss->rsn_length);
        sta->ap_rsn_length = bss->rsn_length;
        sta->rsn_length    = (uint8_t)wifi_rsn_psk_ccmp(sta->rsn);
    }

    char name[40];

    wifi_printable_ssid(sta->ssid, sta->ssid_length, name, sizeof(name));
    say(sta,
        "joining \"%s\", %02X:%02X:%02X:%02X:%02X:%02X on channel %u, %s, beacon interval %u TU; data at %u%s "
        "Mbit/s",
        name, sta->bssid[0], sta->bssid[1], sta->bssid[2], sta->bssid[3], sta->bssid[4], sta->bssid[5], sta->channel,
        sta->security ? "WPA2-Personal (PSK, CCMP)" : "open", sta->interval, sta->data_rate / 2,
        sta->data_rate & 1 ? ".5" : "");

    sta->state = DOS64_WIFI_STATE_AUTHENTICATING;
    send_auth(sta, now);
    return DOS64_WIFI_FAIL_NONE;
}

static void connected(wifi_sta *s, uint64_t now)
{
    char name[40];

    s->state        = DOS64_WIFI_STATE_CONNECTED;
    s->connected_at = now;
    wifi_printable_ssid(s->ssid, s->ssid_length, name, sizeof(name));
    say(s, "connected to \"%s\", %02X:%02X:%02X:%02X:%02X:%02X, channel %u, %s, AID %u", name, s->bssid[0], s->bssid[1],
        s->bssid[2], s->bssid[3], s->bssid[4], s->bssid[5], s->channel, s->security ? "WPA2-Personal" : "open", s->aid);
}

bool wifi_sta_connected(const wifi_sta *sta)
{ return sta->state == DOS64_WIFI_STATE_CONNECTED && (!sta->security || sta->pairwise.valid); }

/** Milliseconds in @p n of the network's beacon intervals, at least @p floor. */
static uint64_t intervals_ms(const wifi_sta *s, unsigned n, uint64_t floor)
{
    uint64_t ms = (uint64_t)s->interval * 1024 * n / 1000;

    return ms < floor ? floor : ms;
}

void wifi_sta_tick(wifi_sta *sta, uint64_t now)
{
    switch(sta->state)
    {
        case DOS64_WIFI_STATE_AUTHENTICATING:
        case DOS64_WIFI_STATE_ASSOCIATING:
            if(now < sta->deadline) return;

            if(sta->tries >= WIFI_TRIES)
            {
                say(sta, "no answer to the %s after %u tries",
                    sta->state == DOS64_WIFI_STATE_AUTHENTICATING ? "authentication" : "association", sta->tries);
                end(sta, DOS64_WIFI_FAIL_NO_ANSWER,
                    sta->state == DOS64_WIFI_STATE_ASSOCIATING ? WIFI_REASON_LEAVING : 0);
                return;
            }

            if(sta->state == DOS64_WIFI_STATE_AUTHENTICATING)
                send_auth(sta, now);
            else
                send_assoc(sta, now);

            return;
        case DOS64_WIFI_STATE_HANDSHAKE:
            if(now >= sta->deadline)
            {
                say(sta, "the 4-way handshake did not end in %u ms: %u first messages, %s", WIFI_HANDSHAKE_MS,
                    sta->message1s, sta->message2_sent ? "the second sent, the third never right" : "none answered");
                end(sta, sta->message2_sent ? DOS64_WIFI_FAIL_WRONG_PASSPHRASE : DOS64_WIFI_FAIL_HANDSHAKE,
                    REASON_HANDSHAKE_TIMEOUT);
                return;
            }

            break;
        case DOS64_WIFI_STATE_CONNECTED:
            break;
        default:
            return;
    }

    // An access point not heard for a while: a probe request to it, then the connection is lost.
    uint64_t silent = now - sta->last_heard;

    if(silent > intervals_ms(sta, WIFI_SILENT_LOST, 2000))
    {
        say(sta, "nothing heard of the access point for %llu ms", (unsigned long long)silent);
        end(sta, DOS64_WIFI_FAIL_LOST, 0);
    }
    else if(silent > intervals_ms(sta, WIFI_SILENT_PROBE, 1000) && !sta->probed)
    {
        uint8_t frame[128];
        size_t  length = wifi_probe_request(frame, sizeof(frame), sta->mac, next_sequence(sta), sta->ssid,
                                            sta->ssid_length, sta->device_rates, sta->device_rate_count, sta->channel);

        // To the access point, not to everyone.
        if(length)
        {
            base_memcpy(frame + 4, sta->bssid, 6);
            base_memcpy(frame + 16, sta->bssid, 6);
        }

        sta->probed = true;
        say(sta, "no beacon for %llu ms: asking the access point with a probe request", (unsigned long long)silent);
        send_frame(sta, frame, length);
    }
}

size_t wifi_sta_encapsulate(wifi_sta *sta, const uint8_t *ethernet, size_t length, uint8_t *out, size_t size)
{
    if(sta->state < DOS64_WIFI_STATE_HANDSHAKE || sta->state > DOS64_WIFI_STATE_CONNECTED ||
       size < WIFI_DATA_HEADER + WIFI_CCMP_HEADER + WIFI_CCMP_MIC)
        return 0;

    bool   protect = sta->pairwise.valid;
    size_t room    = protect ? WIFI_CCMP_HEADER : 0;
    size_t msdu    = wifi_ethernet_to_data(ethernet, length, sta->bssid, sta->mac, room, out, size - WIFI_CCMP_MIC);

    if(!msdu) return 0;

    sta->tx_data++;

    if(!protect) return WIFI_DATA_HEADER + msdu;

    uint64_t pn = ++sta->tx_pn;

    // A device with the key encrypts and adds the MIC itself.
    if(sta->pairwise.hardware)
    {
        out[1] |= FC1_PROTECTED;
        wifi_ccmp_header(out + WIFI_DATA_HEADER, pn, sta->pairwise.index);
        return WIFI_DATA_HEADER + WIFI_CCMP_HEADER + msdu;
    }

    return wifi_ccmp_encrypt(sta->pairwise.tk, pn, sta->pairwise.index, out, WIFI_DATA_HEADER, msdu);
}

/** Sends an EAPOL frame to the access point: encrypted once the pairwise key is installed. */
static void send_eapol(wifi_sta *s, const uint8_t *eapol, size_t length)
{
    uint8_t ethernet[14 + EAPOL_MAX], frame[WIFI_DATA_HEADER + WIFI_CCMP_HEADER + WIFI_LLC_SNAP + EAPOL_MAX + 16];

    if(length > EAPOL_MAX) return;

    base_memcpy(ethernet, s->bssid, 6);
    base_memcpy(ethernet + 6, s->mac, 6);
    ethernet[12] = WIFI_ETHERTYPE_EAPOL >> 8;
    ethernet[13] = WIFI_ETHERTYPE_EAPOL & 0xFF;
    base_memcpy(ethernet + 14, eapol, length);

    size_t n = wifi_sta_encapsulate(s, ethernet, 14 + length, frame, sizeof(frame));

    // Counted as EAPOL, not as data.
    if(n)
    {
        s->tx_data--;
        s->eapol_tx++;
    }

    send_frame(s, frame, n);
}

/** Installs a key as group key @p index, with its receive sequence counter, unless it is the one installed. */
static void install_group(wifi_sta *s, const wifi_key_data *data, const uint8_t *rsc)
{
    wifi_sta_key *k  = &s->group[data->gtk_index];
    uint64_t      pn = 0;

    for(int i = 5; i >= 0; i--) pn = pn << 8 | rsc[i];

    // The same key again, as a retransmission brings it: its packet numbers are not reset (KRACK).
    if(k->valid && !base_memcmp(k->tk, data->gtk, WIFI_TK_LENGTH)) return;

    base_memset(k, 0, sizeof(*k));
    base_memcpy(k->tk, data->gtk, WIFI_TK_LENGTH);
    k->index = data->gtk_index;
    k->valid = true;

    for(int t = 0; t < WIFI_TIDS; t++) k->rx_pn[t] = pn ? pn - 1 : 0;
}

/** Unwraps a message's key data with the KEK into @p plain: its length, or -1. */
static int unwrap(const wifi_eapol_key *key, const uint8_t kek[16], uint8_t plain[KEY_DATA_MAX])
{
    if(!(key->info & WIFI_KEY_INFO_ENCRYPTED) || key->data_length < 24 || key->data_length % 8 ||
       key->data_length - 8u > KEY_DATA_MAX)
        return -1;

    return wifi_aes_unwrap(kek, key->data, key->data_length, plain) ? -1 : (int)key->data_length - 8;
}

static void message1(wifi_sta *s, const wifi_eapol_key *key, uint64_t now)
{
    (void)now;
    s->message1s++;
    say(s, "EAPOL-Key 1 of 4: replay counter %llu, %u bytes of key data", (unsigned long long)key->replay,
        key->data_length);

    // A new ANonce: a new SNonce and PTK; the same again, a retransmission, has the same answer.
    if(!s->tptk_valid || base_memcmp(s->anonce, key->nonce, WIFI_NONCE))
    {
        base_memcpy(s->anonce, key->nonce, WIFI_NONCE);

        if(s->ops.random) s->ops.random(s->ops.context, s->snonce, WIFI_NONCE);

        s->tptk_valid = wifi_derive_ptk(s->pmk, s->bssid, s->mac, s->anonce, s->snonce, &s->tptk);

        if(!s->tptk_valid)
        {
            say(s, "the PTK cannot be derived");
            return;
        }
    }

    uint8_t version = key->version >= 2 ? 2 : 1;
    uint8_t eapol[EAPOL_MAX];
    size_t  length = wifi_eapol_key_build(eapol, sizeof(eapol), version,
                                          WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_MIC,
                                          key->replay, s->snonce, s->rsn, s->rsn_length, s->tptk.kck);

    if(!length) return;

    send_eapol(s, eapol, length);
    s->message2_sent = true;
    say(s, "EAPOL-Key 2 of 4 sent: %zu bytes, replay counter %llu, with the station's RSN element", length,
        (unsigned long long)key->replay);
}

static void message3(wifi_sta *s, const wifi_eapol_key *key, uint8_t *eapol, size_t length, uint64_t now)
{
    if(!s->tptk_valid)
    {
        say(s, "EAPOL-Key 3 of 4 before the first: ignored");
        return;
    }

    if(base_memcmp(s->anonce, key->nonce, WIFI_NONCE))
    {
        say(s, "EAPOL-Key 3 of 4 with another ANonce than the first's: ignored");
        return;
    }

    if(s->replay_valid && key->replay <= s->replay)
    {
        say(s, "EAPOL-Key 3 of 4 replayed (counter %llu, last %llu): ignored", (unsigned long long)key->replay,
            (unsigned long long)s->replay);
        return;
    }

    if(!wifi_eapol_key_mic_ok(s->tptk.kck, eapol, length))
    {
        say(s, "EAPOL-Key 3 of 4: replay counter %llu, MIC wrong: ignored", (unsigned long long)key->replay);
        return;
    }

    s->replay       = key->replay;
    s->replay_valid = true;

    uint8_t       plain[KEY_DATA_MAX];
    int           n = unwrap(key, s->tptk.kek, plain);
    wifi_key_data data;

    if(n < 0 || !wifi_key_data_parse(plain, (size_t)n, &data))
    {
        say(s, "EAPOL-Key 3 of 4: replay counter %llu, MIC right, its key data cannot be unwrapped",
            (unsigned long long)key->replay);
        base_memset(plain, 0, sizeof(plain));
        end(s, DOS64_WIFI_FAIL_HANDSHAKE, WIFI_REASON_RSN_MISMATCH);
        return;
    }

    say(s, "EAPOL-Key 3 of 4: replay counter %llu, MIC right, %d bytes of key data, %s RSN element, GTK %s",
        (unsigned long long)key->replay, n, data.rsn ? "an" : "no", data.gtk_length ? "given" : "missing");

    // Its RSN element is the beacon's, byte for byte, or someone changed the association's (12.7.6.4).
    if(!data.rsn || data.rsn_length != s->ap_rsn_length || base_memcmp(data.rsn, s->ap_rsn, s->ap_rsn_length))
    {
        say(s, "the RSN element of EAPOL-Key 3 of 4 is not the one the access point beacons");
        base_memset(plain, 0, sizeof(plain));
        end(s, DOS64_WIFI_FAIL_HANDSHAKE, WIFI_REASON_RSN_MISMATCH);
        return;
    }

    if(data.gtk_length != WIFI_TK_LENGTH)
    {
        say(s, "EAPOL-Key 3 of 4 gives no GTK of CCMP (%u bytes)", data.gtk_length);
        base_memset(plain, 0, sizeof(plain));
        base_memset(&data, 0, sizeof(data));
        end(s, DOS64_WIFI_FAIL_HANDSHAKE, REASON_HANDSHAKE_TIMEOUT);
        return;
    }

    // Message 4, before the new key is installed: with the key in use, or none.
    uint8_t reply[WIFI_EAPOL_KEY_FIXED];
    size_t  reply_length = wifi_eapol_key_build(reply, sizeof(reply), key->version >= 2 ? 2 : 1,
                                                WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_MIC |
                                                    WIFI_KEY_INFO_SECURE,
                                                key->replay, NULL, NULL, 0, s->tptk.kck);

    send_eapol(s, reply, reply_length);
    say(s, "EAPOL-Key 4 of 4 sent: %zu bytes, replay counter %llu", reply_length, (unsigned long long)key->replay);

    // The pairwise key, unless it is the one installed (KRACK): its packet numbers start again.
    if(!s->pairwise.valid || base_memcmp(s->pairwise.tk, s->tptk.tk, WIFI_TK_LENGTH))
    {
        base_memset(&s->pairwise, 0, sizeof(s->pairwise));
        base_memcpy(s->pairwise.tk, s->tptk.tk, WIFI_TK_LENGTH);
        s->pairwise.valid = true;
        s->tx_pn          = 0;
    }

    s->ptk       = s->tptk;
    s->ptk_valid = true;
    install_group(s, &data, key->rsc);
    say(s, "keys installed: the pairwise key, CCMP, and group key %u, CCMP", data.gtk_index);
    base_memset(plain, 0, sizeof(plain));
    base_memset(&data, 0, sizeof(data));

    if(s->state == DOS64_WIFI_STATE_HANDSHAKE) connected(s, now);
}

static void group_message1(wifi_sta *s, const wifi_eapol_key *key, uint8_t *eapol, size_t length)
{
    if(!s->ptk_valid)
    {
        say(s, "group key message before the 4-way handshake: ignored");
        return;
    }

    if(s->replay_valid && key->replay <= s->replay)
    {
        say(s, "group key message replayed (counter %llu, last %llu): ignored", (unsigned long long)key->replay,
            (unsigned long long)s->replay);
        return;
    }

    if(!wifi_eapol_key_mic_ok(s->ptk.kck, eapol, length))
    {
        say(s, "group key message 1 of 2: replay counter %llu, MIC wrong: ignored", (unsigned long long)key->replay);
        return;
    }

    s->replay       = key->replay;
    s->replay_valid = true;

    uint8_t       plain[KEY_DATA_MAX];
    int           n = unwrap(key, s->ptk.kek, plain);
    wifi_key_data data;

    if(n < 0 || !wifi_key_data_parse(plain, (size_t)n, &data) || data.gtk_length != WIFI_TK_LENGTH)
    {
        say(s, "group key message 1 of 2: replay counter %llu, no GTK of CCMP in its key data: ignored",
            (unsigned long long)key->replay);
        base_memset(plain, 0, sizeof(plain));
        return;
    }

    install_group(s, &data, key->rsc);

    uint8_t reply[WIFI_EAPOL_KEY_FIXED];
    size_t  reply_length = wifi_eapol_key_build(reply, sizeof(reply), key->version >= 2 ? 2 : 1,
                                                WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE,
                                                key->replay, NULL, NULL, 0, s->ptk.kck);

    send_eapol(s, reply, reply_length);
    say(s, "group key handshake: replay counter %llu, MIC right, group key %u installed, message 2 of 2 sent",
        (unsigned long long)key->replay, data.gtk_index);
    base_memset(plain, 0, sizeof(plain));
    base_memset(&data, 0, sizeof(data));
}

/** An EAPOL frame from the access point: the handshakes' messages go to their steps. */
static void eapol_received(wifi_sta *s, uint8_t *eapol, size_t length, uint64_t now)
{
    wifi_eapol_key key;

    s->eapol_rx++;

    if(!s->security) return;

    if(!wifi_eapol_key_parse(eapol, length, &key))
    {
        say(s, "EAPOL frame of %zu bytes, type %u, not an EAPOL-Key frame of RSN: ignored", length,
            length > 1 ? eapol[1] : 0);
        return;
    }

    if((key.info & WIFI_KEY_INFO_VERSION) != WIFI_KEY_INFO_VERSION_2)
    {
        say(s, "EAPOL-Key frame of key descriptor version %u: not supported", key.info & WIFI_KEY_INFO_VERSION);
        end(s, DOS64_WIFI_FAIL_UNSUPPORTED, REASON_HANDSHAKE_TIMEOUT);
        return;
    }

    uint16_t kind = key.info & (WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_INSTALL);

    if(key.info & (WIFI_KEY_INFO_REQUEST | WIFI_KEY_INFO_ERROR) || !(key.info & WIFI_KEY_INFO_ACK))
        say(s, "EAPOL-Key frame not from an authenticator (Key Information %04X): ignored", key.info);
    else if(kind == (WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK))
        message1(s, &key, now);
    else if(kind == (WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_INSTALL))
        message3(s, &key, eapol, length, now);
    else if(!(key.info & WIFI_KEY_INFO_PAIRWISE) && key.info & WIFI_KEY_INFO_MIC)
        group_message1(s, &key, eapol, length);
    else
        say(s, "EAPOL-Key frame of Key Information %04X: ignored", key.info);
}

/** A management frame of the access point's. */
static void mgmt_received(wifi_sta *s, const uint8_t *frame, size_t length, int8_t signal, uint64_t now)
{
    unsigned subtype = frame[0] >> 4;

    if(subtype == SUBTYPE_BEACON || subtype == SUBTYPE_PROBE_RESPONSE)
    {
        s->signal = signal;
        return;
    }

    wifi_mgmt m;

    if(!wifi_parse_mgmt(frame, length, &m) || (base_memcmp(m.da, s->mac, 6) && base_memcmp(m.da, broadcast, 6))) return;

    switch(m.subtype)
    {
        case WIFI_SUBTYPE_AUTH:
            if(s->state != DOS64_WIFI_STATE_AUTHENTICATING || m.algorithm != 0 || m.sequence != 2) return;

            if(m.status)
            {
                s->status = m.status;
                say(s, "authentication refused: status %u", m.status);
                end(s, DOS64_WIFI_FAIL_REFUSED, 0);
                return;
            }

            say(s, "authenticated");
            s->state = DOS64_WIFI_STATE_ASSOCIATING;
            s->tries = 0;
            send_assoc(s, now);
            return;
        case WIFI_SUBTYPE_ASSOC_RESPONSE:
            if(s->state != DOS64_WIFI_STATE_ASSOCIATING) return;

            if(m.status)
            {
                s->status = m.status;
                say(s, "association refused: status %u", m.status);
                end(s, DOS64_WIFI_FAIL_REFUSED, 0);
                return;
            }

            s->aid = m.aid;
            say(s, "associated: AID %u, capabilities %04X", m.aid, m.capabilities);

            if(!s->security)
            {
                connected(s, now);
                return;
            }

            s->state    = DOS64_WIFI_STATE_HANDSHAKE;
            s->deadline = now + WIFI_HANDSHAKE_MS;
            say(s, "waiting for the 4-way handshake");
            return;
        case WIFI_SUBTYPE_DEAUTH:
        case WIFI_SUBTYPE_DISASSOC:
        {
            if(s->state < DOS64_WIFI_STATE_AUTHENTICATING || s->state > DOS64_WIFI_STATE_CONNECTED) return;

            bool    deauth  = m.subtype == WIFI_SUBTYPE_DEAUTH;
            uint8_t failure = deauth ? DOS64_WIFI_FAIL_DEAUTHENTICATED : DOS64_WIFI_FAIL_DISASSOCIATED;

            // Ended after the second message of the handshake: the access point found its MIC wrong.
            if(s->state == DOS64_WIFI_STATE_HANDSHAKE && s->message2_sent) failure = DOS64_WIFI_FAIL_WRONG_PASSPHRASE;

            s->reason = m.reason;
            say(s, "%s by the access point: reason %u, in state %s", deauth ? "deauthenticated" : "disassociated",
                m.reason, wifi_state_name(s->state));
            end(s, failure, 0);
            return;
        }
        default:
            return;
    }
}

/** The receive packet number check of a key, for the TID @p tid: false for a replay. */
static bool fresh(wifi_sta *s, wifi_sta_key *k, unsigned tid, uint64_t pn)
{
    if(pn <= k->rx_pn[tid])
    {
        if(++s->replays <= ERRORS_LOGGED)
            say(s, "frame replayed: packet number %llu, last %llu, key %u", (unsigned long long)pn,
                (unsigned long long)k->rx_pn[tid], k->index);

        return false;
    }

    k->rx_pn[tid] = pn;
    return true;
}

/** A data frame from the access point. */
static void data_received(wifi_sta *s, uint8_t *frame, size_t length, uint64_t now)
{
    wifi_data d;

    if(s->state < DOS64_WIFI_STATE_HANDSHAKE || !wifi_parse_data(frame, length, &d) || d.null) return;

    // From the network to the station, or to a group, but not the station's own frames coming back.
    bool group = d.a1[0] & 1;

    if(!d.from_ds || d.to_ds || (!group && base_memcmp(d.a1, s->mac, 6)) || (group && !base_memcmp(d.a3, s->mac, 6)))
    {
        s->rx_dropped++;
        return;
    }

    uint8_t *msdu   = frame + d.header;
    size_t   size   = length - d.header;
    unsigned tid    = d.tid < WIFI_TIDS ? d.tid : WIFI_TIDS - 1;
    bool     secure = false;

    if(d.protected_frame)
    {
        uint64_t pn;
        unsigned index;

        if(size < WIFI_CCMP_HEADER || !wifi_ccmp_read_header(msdu, &pn, &index))
        {
            s->rx_dropped++;
            return;
        }

        wifi_sta_key *k = group ? &s->group[index] : &s->pairwise;

        if(!k->valid)
        {
            s->rx_dropped++;
            return;
        }

        if(k->hardware)
            size -= WIFI_CCMP_HEADER;
        else
        {
            size_t plaintext;

            if(!wifi_ccmp_decrypt(k->tk, frame, length, d.header, &plaintext))
            {
                if(++s->decrypt_errors <= ERRORS_LOGGED)
                    say(s, "%s frame not decrypted: its MIC is wrong (packet number %llu, key %u)",
                        group ? "group" : "unicast", (unsigned long long)pn, index);

                return;
            }

            size = plaintext;
        }

        if(!fresh(s, k, tid, pn)) return;

        msdu += WIFI_CCMP_HEADER;
        secure = true;
    }

    if(size < WIFI_LLC_SNAP)
    {
        s->rx_dropped++;
        return;
    }

    bool eapol = msdu[6] == WIFI_ETHERTYPE_EAPOL >> 8 && msdu[7] == (WIFI_ETHERTYPE_EAPOL & 0xFF);

    // A network with security takes only EAPOL in the clear.
    if(s->security && !secure && !eapol)
    {
        s->rx_unprotected++;
        s->rx_dropped++;
        return;
    }

    uint8_t da[6], sa[6];

    base_memcpy(da, d.a1, 6);
    base_memcpy(sa, d.a3, 6);

    // In place: the Ethernet header ends where LLC/SNAP does.
    uint8_t *ethernet = msdu + WIFI_LLC_SNAP - 14;
    size_t   n        = wifi_msdu_to_ethernet(msdu, size, da, sa, ethernet, size + 14 - WIFI_LLC_SNAP);

    if(!n)
    {
        s->rx_dropped++;
        return;
    }

    if(eapol)
    {
        eapol_received(s, ethernet + 14, n - 14, now);
        return;
    }

    if(!wifi_sta_connected(s))
    {
        s->rx_dropped++;
        return;
    }

    s->rx_data++;

    if(s->ops.deliver) s->ops.deliver(s->ops.context, ethernet, n);
}

void wifi_sta_receive(wifi_sta *sta, uint8_t *frame, size_t length, int8_t signal, uint64_t now)
{
    if(sta->state < DOS64_WIFI_STATE_AUTHENTICATING || sta->state > DOS64_WIFI_STATE_CONNECTED || length < 24) return;

    // Only the access point's frames: its address is the transmitter's.
    if(base_memcmp(frame + 10, sta->bssid, 6)) return;

    sta->last_heard = now;
    sta->probed     = false;

    switch((frame[0] >> 2) & 3)
    {
        case TYPE_MANAGEMENT:
            mgmt_received(sta, frame, length, signal, now);
            break;
        case TYPE_DATA:
            data_received(sta, frame, length, now);
            break;
        default:
            break;
    }
}