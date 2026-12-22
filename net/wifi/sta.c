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
 * @brief The 802.11 layer's station (D291, D295): joining a network, SAE, WPA2 and WPA3-Personal's handshakes,
 * protected management frames, and its data frames.
 *
 * A join goes through open system authentication, or SAE's commit and confirm (IEEE 802.11-2020 12.4) when the network
 * offers SAE, and association, each request sent up to its tries, each waited for; then, with security, the 4-way
 * handshake (12.7.6), which installs the pairwise and group keys, and the IGTK when management frames are protected
 * (12.6); the group key handshake (12.7.7) changes the group keys later. The connection ends when the access point
 * deauthenticates or disassociates the station, with a protected frame once management frames are protected, or when
 * it is not heard for WIFI_SILENT_LOST beacon intervals. Data frames are turned into Ethernet frames and back, and CCMP
 * is done here, for data frames unless the device installed the key, for management frames always.
 *
 * A device with QoS joins a network with WMM sending QoS data frames, of TID 0, and one with 802.11n's HT
 * capabilities too an 802.11n network, its association request carrying them (D297), on 40 MHz when both allow it;
 * one with 802.11ax's HE capabilities an 802.11ax network at 2.4 and 6 GHz with them, on the 6 GHz network's width up
 * to the device's (D306). A 6 GHz network is joined only with WPA3-Personal, SAE's hash-to-element and protected
 * management frames (IEEE 802.11ax-2021 12.13.2). A-MSDUs received are taken apart; the Block Ack sessions, in which
 * A-MPDUs are received and sent, are blockack.c's (D309), which hands the frames of a session back in their order. A
 * frame the access point sent again that had already come is dropped, by its sequence number (10.3.2.14).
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
#define TYPE_CONTROL             1
#define FC1_RETRY                0x08
#define FC1_PROTECTED            0x40
#define EAPOL_MAX                400  ///< The longest EAPOL-Key frame the station takes.
#define KEY_DATA_MAX             256
#define REASON_HANDSHAKE_TIMEOUT 15
#define ERRORS_LOGGED            5  ///< Decryption failures and replays logged before they are only counted.
#define MGMT_HEADER              24
#define MGMT_ROOM                (WIFI_CCMP_HEADER + WIFI_CCMP_MIC)  ///< What protecting a management frame adds.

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

static const char *akm_name(uint32_t akm)
{
    return akm == WIFI_AKM_SAE          ? "SAE"
           : akm == WIFI_AKM_PSK_SHA256 ? "PSK-SHA256"
           : akm == WIFI_AKM_PSK        ? "PSK"
                                        : "none";
}

static uint16_t next_sequence(wifi_sta *s)
{
    uint16_t sequence = s->sequence;

    s->sequence = (s->sequence + 1) & 0xFFF;
    return sequence;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** Forgets the keys, the PMK, SAE's values and the handshake's state. */
static void wipe(wifi_sta *s)
{
    base_memset(s->pmk, 0, sizeof(s->pmk));
    base_memset(&s->sae, 0, sizeof(s->sae));
    base_memset(s->sae_token, 0, sizeof(s->sae_token));
    base_memset(&s->tptk, 0, sizeof(s->tptk));
    base_memset(&s->ptk, 0, sizeof(s->ptk));
    base_memset(&s->pairwise, 0, sizeof(s->pairwise));
    base_memset(s->group, 0, sizeof(s->group));
    base_memset(s->igtk, 0, sizeof(s->igtk));
    base_memset(s->anonce, 0, sizeof(s->anonce));
    base_memset(s->snonce, 0, sizeof(s->snonce));
    s->sae_token_length = 0;
    s->sae_step         = WIFI_SAE_NONE;
    s->tptk_valid       = false;
    s->ptk_valid        = false;
    s->replay_valid     = false;
    s->message2_sent    = false;
    s->sa_query         = false;
    wifi_ba_reset(s);
}

void wifi_sta_device(wifi_sta *sta, uint32_t flags, const uint8_t *ht_cap)
{
    sta->device_flags    = flags;
    sta->device_ht_valid = ht_cap != NULL;

    if(ht_cap)
        base_memcpy(sta->device_ht, ht_cap, WIFI_HT_CAP);
    else
        base_memset(sta->device_ht, 0, WIFI_HT_CAP);
}

void wifi_sta_device_wide(wifi_sta *sta, uint8_t widths, const uint8_t *vht_cap)
{
    sta->device_widths    = widths & (WIFI_WIDTH_40 | WIFI_WIDTH_80 | WIFI_WIDTH_160);
    sta->device_vht_valid = vht_cap != NULL;

    if(vht_cap)
        base_memcpy(sta->device_vht, vht_cap, WIFI_VHT_CAP);
    else
        base_memset(sta->device_vht, 0, WIFI_VHT_CAP);
}

void wifi_sta_device_he(wifi_sta *sta, const wifi_he *he)
{
    sta->device_he_valid = he != NULL;

    if(he)
        sta->device_he = *he;
    else
        base_memset(&sta->device_he, 0, sizeof(sta->device_he));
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

/** Whether management frames are protected now: negotiated, and the pairwise key installed. */
static bool protecting(const wifi_sta *s) { return s->pmf && s->pairwise.valid; }

/**
 * Sends a robust management frame built at @p frame, with MGMT_ROOM bytes of room after it: protected with CCMP and
 * the pairwise key once management frames are protected (12.6.8), its body after the CCMP header. The station
 * encrypts it itself, even when the device has the key: a device encrypts data frames only.
 */
static void send_robust(wifi_sta *s, uint8_t *frame, size_t length)
{
    if(length > MGMT_HEADER && protecting(s))
    {
        size_t body = length - MGMT_HEADER;

        base_memmove(frame + MGMT_HEADER + WIFI_CCMP_HEADER, frame + MGMT_HEADER, body);
        length = wifi_ccmp_encrypt(s->pairwise.tk, ++s->tx_pn, s->pairwise.index, frame, MGMT_HEADER, body);
        s->mgmt_protected_tx++;
    }

    send_frame(s, frame, length);
}

void wifi_sta_send_robust(wifi_sta *sta, uint8_t *frame, size_t length) { send_robust(sta, frame, length); }

uint16_t wifi_sta_next_sequence(wifi_sta *sta) { return next_sequence(sta); }

static void send_deauth(wifi_sta *s, uint16_t reason)
{
    uint8_t frame[32 + MGMT_ROOM];
    bool    protect = protecting(s);

    send_robust(s, frame, wifi_deauth(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), reason));

    if(protect) say(s, "deauthentication sent protected: reason %u", reason);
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

static void send_sae_commit(wifi_sta *s, uint64_t now)
{
    uint8_t frame[24 + 8 + WIFI_SAE_SCALAR + WIFI_SAE_ELEMENT + 3 + WIFI_SAE_TOKEN_MAX];

    s->tries++;
    s->deadline = now + WIFI_SAE_TRY_MS;
    send_frame(s, frame,
               wifi_sae_commit_frame(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s),
                                     s->sae_h2e ? WIFI_STATUS_SAE_H2E : 0, s->sae_token, s->sae_token_length,
                                     s->sae.scalar, s->sae.element));
    say(s, "SAE commit sent to %02X:%02X:%02X:%02X:%02X:%02X: group %u, %s, status %u, try %u of %u%s", s->bssid[0],
        s->bssid[1], s->bssid[2], s->bssid[3], s->bssid[4], s->bssid[5], WIFI_SAE_GROUP,
        s->sae_h2e ? "hash-to-element" : "hunting and pecking", s->sae_h2e ? WIFI_STATUS_SAE_H2E : 0, s->tries,
        WIFI_SAE_TRIES, s->sae_token_length ? ", with the anti-clogging token" : "");
}

static void send_sae_confirm(wifi_sta *s, uint64_t now)
{
    uint8_t frame[64], confirm[32];

    if(s->send_confirm < 0xFFFF) s->send_confirm++;

    s->tries++;
    s->deadline = now + WIFI_SAE_TRY_MS;

    if(!wifi_sae_confirm(&s->sae, s->send_confirm, confirm)) return;

    send_frame(
        s, frame,
        wifi_sae_confirm_frame(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), s->send_confirm, confirm));
    say(s, "SAE confirm sent: send-confirm %u, try %u of %u", s->send_confirm, s->tries, WIFI_SAE_TRIES);
}

/** The HT Capabilities element's body the station sends: the device's, its 40 MHz bits only on 40 MHz. */
static void station_ht(const wifi_sta *s, uint8_t out[WIFI_HT_CAP])
{
    base_memcpy(out, s->device_ht, WIFI_HT_CAP);

    if(s->width >= 40) return;

    out[0] &= (uint8_t)~(WIFI_HT_40MHZ_BITS & 0xFF);
    out[1] &= (uint8_t)~(WIFI_HT_40MHZ_BITS >> 8);
}

/**
 * The VHT Capabilities element's body the station sends: the device's, with MPDUs of 3895 bytes at most, the longest
 * the layer takes.
 */
static void station_vht(const wifi_sta *s, uint8_t out[WIFI_VHT_CAP])
{
    base_memcpy(out, s->device_vht, WIFI_VHT_CAP);
    out[0] &= (uint8_t)~0x03;  // Maximum MPDU Length: 0, 3895 bytes.
}

/**
 * The 802.11ax elements of the station's association request in @p out: its HE Capabilities, without the widths past
 * the channel's it uses, as an access point sends a station as wide as it says it takes, and at 6 GHz its HE 6 GHz
 * Band Capabilities. Their length, 0 without HE.
 */
static size_t station_he(const wifi_sta *s, uint8_t *out, size_t size)
{
    if(!s->he) return 0;

    wifi_he he = s->device_he;

    if(s->width < 160) he.phy[0] &= (uint8_t)~(WIFI_HE_PHY0_160MHZ | WIFI_HE_PHY0_80P80MHZ);

    if(s->width < 40) he.phy[0] &= (uint8_t)~(WIFI_HE_PHY0_40MHZ_24GHZ | WIFI_HE_PHY0_80MHZ);

    size_t n = wifi_he_element(out, size, &he);

    if(n && wifi_band(s->mhz) == WIFI_BAND_6GHZ) n += wifi_he_6ghz_element(out + n, size - n, s->device_he.band_6ghz);

    return n;
}

static void send_assoc(wifi_sta *s, uint64_t now)
{
    uint8_t  frame[320], ht[WIFI_HT_CAP], vht[WIFI_VHT_CAP], he[48];
    uint16_t capabilities = WIFI_CAPABILITY_ESS | WIFI_CAPABILITY_SHORT_SLOT;
    size_t   he_length    = station_he(s, he, sizeof(he));

    if(s->capabilities & WIFI_CAPABILITY_PRIVACY) capabilities |= WIFI_CAPABILITY_PRIVACY;

    station_ht(s, ht);
    station_vht(s, vht);
    s->tries++;
    s->deadline = now + WIFI_TRY_MS;
    send_frame(s, frame,
               wifi_assoc_request(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), capabilities, s->ssid,
                                  s->ssid_length, s->rates, s->rate_count, s->rsn, s->rsn_length, s->rsnx,
                                  s->rsnx_length, s->ht ? ht : NULL, s->vht ? vht : NULL, s->qos, he, he_length));
    say(s, "associating, try %u of %u: %u rates%s%s%s%s%s%s%s%s%s", s->tries, WIFI_TRIES, s->rate_count,
        s->rsn_length ? ", RSN element of CCMP and " : "", s->rsn_length ? akm_name(s->akm) : "",
        s->pmf ? ", management frames protected" : "", s->rsnx_length ? ", RSN Extension of hash-to-element" : "",
        s->ht ? ", HT Capabilities" : "", s->vht ? ", VHT Capabilities" : "", s->he ? ", HE Capabilities" : "",
        s->he && wifi_band(s->mhz) == WIFI_BAND_6GHZ ? ", HE 6 GHz Band Capabilities" : "", s->qos ? ", WMM" : "");

    if(s->he && s->tries == 1)
    {
        const wifi_he *h = &s->device_he;

        say(s,
            "HE Capabilities sent: MAC %02X%02X%02X%02X%02X%02X, PHY %02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X, "
            "HE-MCS RX %04X TX %04X, at 160 MHz RX %04X TX %04X; 6 GHz band capabilities %04X",
            h->mac[0], h->mac[1], h->mac[2], h->mac[3], h->mac[4], h->mac[5], h->phy[0], h->phy[1], h->phy[2],
            h->phy[3], h->phy[4], h->phy[5], h->phy[6], h->phy[7], h->phy[8], h->phy[9], h->phy[10], h->mcs[0],
            h->mcs[1], h->phy[0] & WIFI_HE_PHY0_160MHZ ? h->mcs[2] : 0xFFFF,
            h->phy[0] & WIFI_HE_PHY0_160MHZ ? h->mcs[3] : 0xFFFF,
            wifi_band(s->mhz) == WIFI_BAND_6GHZ ? h->band_6ghz : 0);
    }

    if(s->ht && s->tries == 1)
        say(s,
            "HT Capabilities sent: information %02X%02X, A-MPDU parameters %02X, MCS %02X %02X %02X %02X, highest %u "
            "Mbit/s, TX MCS set %02X",
            ht[1], ht[0], ht[2], ht[3], ht[4], ht[5], ht[6], le16(ht + 13) & 0x3FF, ht[15]);

    if(s->vht && s->tries == 1)
        say(s,
            "VHT Capabilities sent: information %02X%02X%02X%02X, RX MCS map %04X, TX MCS map %04X, highest %u Mbit/s",
            vht[3], vht[2], vht[1], vht[0], le16(vht + 4), le16(vht + 8), le16(vht + 6) & 0x1FFF);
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

/** Whether the network's rates ask for SAE's hash-to-element alone: its basic BSS membership selector, 123. */
static bool h2e_only(const wifi_bss *bss)
{
    for(unsigned i = 0; i < bss->rate_count; i++)
        if(bss->rates[i] == (WIFI_RATE_BASIC | 123)) return true;

    return false;
}

/**
 * Whether the network's security is one the station takes, and how it joins: the AKM, SAE when the network offers
 * it and a passphrase is given, else PSK-SHA256, else PSK; and protected management frames, when both sides are
 * capable of them. A PSK of 64 hexadecimal digits, @p raw, is WPA2's key itself, never SAE's password, where the
 * network takes PSK too, as wpa_supplicant tells its psk from its sae_password (D355). DOS64_WIFI_FAIL_NONE, or why
 * not.
 */
static int choose_security(wifi_sta *s, const wifi_bss *bss, bool psk, bool password, bool raw)
{
    if(!bss->security)
    {
        if(psk || password)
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

    say(s, "its RSN element: group cipher %s, pairwise ciphers %08X, AKMs %08X, capabilities %04X, %s",
        rsn.group == WIFI_CIPHER_CCMP   ? "CCMP"
        : rsn.group == WIFI_CIPHER_TKIP ? "TKIP"
                                        : "other",
        rsn.pairwise, rsn.akms, rsn.capabilities,
        !rsn.group_mgmt_named                    ? "no group management cipher named"
        : rsn.group_mgmt == WIFI_CIPHER_BIP_CMAC ? "group management cipher BIP-CMAC-128"
                                                 : "another group management cipher");

    bool sae = rsn.akms & WIFI_AKM_SAE, psk256 = rsn.akms & WIFI_AKM_PSK_SHA256, psk2 = rsn.akms & WIFI_AKM_PSK;

    if(!sae && !psk256 && !psk2)
    {
        say(s, "it takes neither SAE nor PSK: %s is not supported", wifi_security_name(bss->security));
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(rsn.group != WIFI_CIPHER_CCMP || !(rsn.pairwise & WIFI_CIPHER_CCMP))
    {
        say(s, "it does not use CCMP for every frame: TKIP is not supported");
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    // Protected management frames, with BIP-CMAC-128, the default, for the group's.
    bool mfpc = rsn.capabilities & WIFI_RSN_CAPABILITY_MFPC, mfpr = rsn.capabilities & WIFI_RSN_CAPABILITY_MFPR;
    bool bip = !rsn.group_mgmt_named || rsn.group_mgmt == WIFI_CIPHER_BIP_CMAC;

    if(mfpr && !bip)
    {
        say(s, "it requires protected management frames with a group management cipher other than BIP-CMAC-128");
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(!psk && !password)
    {
        say(s, "it needs a passphrase");
        return DOS64_WIFI_FAIL_PASSPHRASE;
    }

    if(sae && password && !(raw && psk && (psk256 || psk2)))
        s->akm = WIFI_AKM_SAE;
    else if(psk256 && psk)
        s->akm = WIFI_AKM_PSK_SHA256;
    else if(psk2 && psk)
        s->akm = WIFI_AKM_PSK;
    else
    {
        say(s, "the passphrase does not suit it: PSK takes 8 to 63 characters, or 64 hexadecimal digits");
        return DOS64_WIFI_FAIL_PASSPHRASE;
    }

    s->pmf = mfpc && bip;

    uint16_t capabilities = s->pmf ? WIFI_RSN_CAPABILITY_MFPC | (mfpr ? WIFI_RSN_CAPABILITY_MFPR : 0) : 0;

    s->rsn_length = (uint8_t)wifi_rsn_build(s->rsn, s->akm, capabilities, s->pmf && rsn.group_mgmt_named);
    say(s, "joining with %s%s; management frames %s", akm_name(s->akm),
        s->akm == WIFI_AKM_SAE ? (psk2 || psk256 ? ", WPA3-Personal of a WPA2/WPA3 network" : ", WPA3-Personal")
        : sae                  ? ", WPA2-Personal of a WPA2/WPA3 network, with a PSK of 64 hexadecimal digits"
                               : ", WPA2-Personal",
        s->pmf ? (mfpr ? "protected, as the network requires" : "protected") : "not protected");
    return DOS64_WIFI_FAIL_NONE;
}

/** Reckons SAE's password element and commit for the network: false when they cannot be. */
static bool sae_prepare(wifi_sta *s, const wifi_bss *bss, const char *password, size_t length)
{
    if(!s->ops.random || length > WIFI_SAE_PASSWORD_MAX) return false;

    bool ok;

    s->sae_h2e = h2e_only(bss) || (bss->rsnx_length >= 3 && (bss->rsnx[2] & WIFI_RSNX_H2E));

    // Hunting and pecking is not taken at 6 GHz (IEEE 802.11ax-2021 12.13.2).
    if(!s->sae_h2e && wifi_band(s->mhz) == WIFI_BAND_6GHZ)
    {
        say(s, "SAE: the network does not offer hash-to-element, and hunting and pecking is not taken at 6 GHz");
        return false;
    }

    if(s->sae_h2e)
    {
        uint8_t pt[WIFI_SAE_ELEMENT];

        ok = wifi_sae_pt(s->ssid, s->ssid_length, (const uint8_t *)password, length, NULL, 0, pt) &&
             wifi_sae_pwe_h2e(pt, s->mac, s->bssid, s->ops.random, s->ops.context, s->sae.pwe);
        base_memset(pt, 0, sizeof(pt));

        // The station's RSN Extension element says it does hash-to-element.
        s->rsnx[0]     = 244;
        s->rsnx[1]     = 1;
        s->rsnx[2]     = WIFI_RSNX_H2E;
        s->rsnx_length = 3;
    }
    else
        ok = wifi_sae_pwe_hnp((const uint8_t *)password, length, s->mac, s->bssid, s->ops.random, s->ops.context,
                              s->sae.pwe);

    say(s, "SAE: the password element by %s%s, %s", s->sae_h2e ? "hash-to-element" : "hunting and pecking",
        s->sae_h2e ? (h2e_only(bss) ? ", which the network requires" : ", which the network offers") : "",
        ok ? "reckoned" : "not reckoned");

    return ok && wifi_sae_commit(&s->sae, s->ops.random, s->ops.context);
}

static const char *const ac_names[WIFI_ACS] = {"BE", "BK", "VI", "VO"};

void wifi_sta_width(const wifi_bss *bss, uint8_t channel, uint8_t widths, bool vht, uint8_t *width, uint8_t *center)
{
    *width  = 20;
    *center = channel;

    if(!(widths & WIFI_WIDTH_40) || !bss->ht || !bss->ht_op_valid) return;

    // The HT Operation's secondary channel, above (1) or below (3), any width allowed, and 40 MHz in its capabilities;
    // not when the access point is 40 MHz intolerant, as 20/40 MHz coexistence asks at 2.4 GHz, nor when the secondary
    // channel, 4 channels away, is not one of 2.4 GHz's, 1 to 13.
    unsigned secondary = bss->ht_op[1] & 3;

    if((secondary != 1 && secondary != 3) || !(bss->ht_op[1] & 0x04) || !(bss->ht_cap[0] & 0x02) ||
       (bss->ht_cap[1] & 0x40))
        return;

    if(channel <= 14 && (secondary == 1 ? channel + 4 > 13 : channel < 5)) return;

    *width  = 40;
    *center = (uint8_t)(secondary == 1 ? channel + 2 : channel - 2);

    if(!vht || !(widths & WIFI_WIDTH_80) || !bss->vht_op_valid || bss->vht_op[0] == 0) return;

    // 80 MHz or more: segment 0 is the centre of the primary's 80 MHz, but in 160 MHz's old signalling (2), where it is
    // the centre of the 160.
    uint8_t seg0 = bss->vht_op[1];
    int     c80  = bss->vht_op[0] == 2 ? (channel < seg0 ? seg0 - 8 : seg0 + 8) : seg0;
    int     off  = (int)channel - c80;

    if(off == -6 || off == -2 || off == 2 || off == 6)
    {
        *width  = 80;
        *center = (uint8_t)c80;
    }
}

/**
 * Whether the connection is an 802.11ax one: at 2.4 GHz with 802.11n, at 5 GHz with 802.11ac, as an HE station is a
 * VHT one there too (IEEE 802.11ax-2021 26.1), at 6 GHz with the network's 6 GHz operation information. Logged.
 */
static void choose_he(wifi_sta *s, const wifi_bss *bss)
{
    unsigned   band = wifi_band(bss->mhz);
    wifi_he_op op;
    bool       op_ok = bss->he_op_length && wifi_he_op_parse(bss->he_op, bss->he_op_length, &op);

    if(bss->he)
    {
        const wifi_he *h = &bss->he_cap;

        say(s,
            "its HE capabilities: MAC %02X%02X%02X%02X%02X%02X, PHY %02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X, "
            "HE-MCS RX %04X TX %04X, at 160 MHz RX %04X TX %04X; 6 GHz band capabilities %04X",
            h->mac[0], h->mac[1], h->mac[2], h->mac[3], h->mac[4], h->mac[5], h->phy[0], h->phy[1], h->phy[2],
            h->phy[3], h->phy[4], h->phy[5], h->phy[6], h->phy[7], h->phy[8], h->phy[9], h->phy[10], h->mcs[0],
            h->mcs[1], h->mcs[2], h->mcs[3], h->band_6ghz);
    }

    if(op_ok)
    {
        if(op.six)
            say(s,
                "its HE operation: parameters %06X, BSS color %u%s, basic HE-MCS %04X; 6 GHz: primary channel %u, %u "
                "MHz, centre segments %u and %u, minimum rate %u Mbit/s",
                (unsigned)op.parameters, op.bss_color & 0x3F, op.bss_color & 0x80 ? " (disabled)" : "", op.basic_mcs,
                op.primary, op.width, op.ccfs0, op.ccfs1, op.min_rate);
        else
            say(s, "its HE operation: parameters %06X, BSS color %u%s, basic HE-MCS %04X", (unsigned)op.parameters,
                op.bss_color & 0x3F, op.bss_color & 0x80 ? " (disabled)" : "", op.basic_mcs);
    }

    const char *why = NULL;

    if(!bss->he || !op_ok)
        why = "no, the network has none";
    else if(!s->device_he_valid)
        why = "no, the device has none";
    else if(!s->qos)
        why = "no, without QoS";
    else if(band == WIFI_BAND_5GHZ && !s->vht)
        why = "no: at 5 GHz an HE station is a VHT one, and the station does not join with VHT";
    else if(band == WIFI_BAND_2GHZ && !s->ht)
        why = "no: at 2.4 GHz an HE station is an HT one";
    else if(band == WIFI_BAND_6GHZ && !op.six)
        why = "no, the network gives no 6 GHz operation information";

    s->he = why == NULL;

    if(s->he)
    {
        s->ap_he = bss->he_cap;
        base_memcpy(s->ap_he_op, bss->he_op, bss->he_op_length);
        s->ap_he_op_length = bss->he_op_length;
    }

    say(s, "802.11ax: %s", why ? why : "yes, with the device's HE capabilities");
}

/**
 * The width of the channel the station uses, and its centre: at 6 GHz the network's, of its HE operation, up to the
 * device's and its channel's; elsewhere what wifi_sta_width() chose of HT's and VHT's operation, narrowed to what the
 * device's channel allows. The centre's frequency too, which tells its band.
 */
static void choose_width(wifi_sta *s, const wifi_bss *bss)
{
    unsigned   band = wifi_band(bss->mhz);
    wifi_he_op op;

    if(s->he && band == WIFI_BAND_6GHZ && wifi_he_op_parse(s->ap_he_op, s->ap_he_op_length, &op))
    {
        const uint8_t *d      = s->device_he.phy;
        unsigned       device = d[0] & WIFI_HE_PHY0_160MHZ ? 160 : d[0] & WIFI_HE_PHY0_80MHZ ? 80 : 20;
        unsigned       ap     = op.width;

        // The channels the device tunes itself, and its channel's widths, may be fewer.
        if(device > 80 && !(s->device_widths & WIFI_WIDTH_160)) device = 80;
        if(device > 40 && !(s->device_widths & WIFI_WIDTH_80)) device = 40;
        if(device > 20 && !(s->device_widths & WIFI_WIDTH_40)) device = 20;
        if(bss->max_width && device > bss->max_width) device = bss->max_width;

        // The access point's capabilities may say less than its operation: the least of all.
        if(ap == 160 && !(s->ap_he.phy[0] & WIFI_HE_PHY0_160MHZ)) ap = 80;

        // A wider channel's centre is a channel number of its own, between those of 20 MHz.
        s->width      = (uint8_t)(device < ap ? device : ap);
        s->center     = (uint8_t)wifi_6ghz_center(op.primary, s->width);
        s->center_mhz = (uint16_t)(5950 + 5 * s->center);

        say(s, "6 GHz: the network is on %u MHz, the device takes %u: %u MHz centred on %u MHz (channel %u)", op.width,
            device, s->width, s->center_mhz, s->center);
        return;
    }

    if(!s->width)
    {
        s->width  = 20;
        s->center = s->channel;
    }

    // The device's channel may not allow the width the network's operation gives: narrower, and without VHT when the
    // network's is of 80 MHz, as wifi_sta_width()'s caller does.
    if(bss->max_width && s->width > bss->max_width)
    {
        uint8_t widths = bss->max_width >= 40 ? (uint8_t)(s->device_widths & WIFI_WIDTH_40) : 0;

        say(s, "the device's channel allows %u MHz alone", bss->max_width);
        wifi_sta_width(bss, s->channel, widths, false, &s->width, &s->center);

        if(s->vht && bss->vht_op_valid && bss->vht_op[0]) s->vht = false;
    }

    s->center_mhz = (uint16_t)wifi_mhz(band, s->center);

    if(!s->center_mhz) s->center_mhz = bss->mhz;
}

/**
 * Whether the connection is a QoS one and an 802.11n one: QoS when the device sends QoS data frames and the network
 * has WMM, its EDCA parameters taken; HT when QoS is, and both the device and the network have HT, its HT
 * Capabilities and HT Operation elements taken, but at 6 GHz, which has no HT; and 802.11ax and the channel's width.
 * Each step logged.
 */
static void choose_ht(wifi_sta *s, const wifi_bss *bss)
{
    s->qos = (s->device_flags & WIFI_DEVICE_QOS) && bss->wmm;
    s->ht  = s->qos && s->device_ht_valid && bss->ht && bss->ht_op_valid && wifi_band(bss->mhz) != WIFI_BAND_6GHZ;

    base_memcpy(s->edca, s->qos ? bss->edca : wifi_edca_default, sizeof(s->edca));

    if(bss->ht)
    {
        const uint8_t *c = bss->ht_cap;

        say(s,
            "its HT capabilities: information %02X%02X, A-MPDU parameters %02X, MCS %02X %02X %02X %02X, TX MCS set "
            "%02X",
            c[1], c[0], c[2], c[3], c[4], c[5], c[6], c[15]);
    }

    if(bss->ht_op_valid)
    {
        const uint8_t *o = bss->ht_op;

        say(s, "its HT operation: primary channel %u, secondary channel %s, %s, protection %u%s, basic MCS %02X %02X",
            o[0],
            (o[1] & 3) == 1   ? "above"
            : (o[1] & 3) == 3 ? "below"
                              : "none",
            o[1] & 0x04 ? "any width" : "20 MHz", o[2] & 3, o[2] & 0x04 ? ", stations without greenfield" : "", o[6],
            o[7]);
    }

    if(bss->wmm)
        for(unsigned ac = 0; ac < WIFI_ACS; ac++)
        {
            const wifi_edca *e = &bss->edca[ac];

            say(s, "its WMM %s: AIFSN %u, CW %u to %u, TXOP %u us%s", ac_names[ac], e->aifsn, (1u << e->ecw_min) - 1,
                (1u << e->ecw_max) - 1, e->txop * 32u, e->acm ? ", admission control" : "");
        }

    // The ERP element's protection and preamble, for the device (D310).
    s->ap_erp_valid = bss->erp_valid;
    s->ap_erp       = bss->erp;

    if(s->ht)
    {
        s->ht_40mhz = (bss->ht_op[1] & 3) != 0 && (bss->ht_op[1] & 0x04) && (bss->ht_cap[0] & 0x02);
        base_memcpy(s->ap_ht_cap, bss->ht_cap, WIFI_HT_CAP);
        base_memcpy(s->ap_ht_op, bss->ht_op, WIFI_HT_OP);

        // 802.11ac, at 5 GHz, for a device of 80 MHz channels, which a VHT station takes.
        s->vht = s->device_vht_valid && (s->device_widths & WIFI_WIDTH_80) && bss->vht && s->channel > 14;
        wifi_sta_width(bss, s->channel, s->device_widths, s->vht, &s->width, &s->center);

        // On a network of 80 MHz, a VHT station is sent 80 MHz frames: without its 80 MHz, it joins with HT alone.
        if(s->vht && bss->vht_op_valid && bss->vht_op[0] && s->width < 80)
        {
            s->vht = false;
            wifi_sta_width(bss, s->channel, s->device_widths, false, &s->width, &s->center);
        }

        if(s->vht)
        {
            base_memcpy(s->ap_vht_cap, bss->vht_cap, WIFI_VHT_CAP);

            if(bss->vht_op_valid) base_memcpy(s->ap_vht_op, bss->vht_op, WIFI_VHT_OP);
        }
    }

    if(bss->vht)
    {
        const uint8_t *c = bss->vht_cap;
        const uint8_t *o = bss->vht_op;

        say(s, "its VHT capabilities: information %02X%02X%02X%02X, RX MCS map %04X, TX MCS map %04X%s", c[3], c[2],
            c[1], c[0], le16(c + 4), le16(c + 8), bss->vht_op_valid ? "" : "; no VHT operation");

        if(bss->vht_op_valid)
            say(s, "its VHT operation: channel width %u, segments %u and %u, basic MCS %02X%02X", o[0], o[1], o[2],
                o[4], o[3]);
    }

    choose_he(s, bss);
    choose_width(s, bss);

    say(s, "802.11n: %s; QoS: %s",
        s->ht                 ? (s->width >= 40 ? "yes, on its wider channel"
                                 : s->ht_40mhz  ? "yes, on 20 MHz of the network's 40"
                                                : "yes, on 20 MHz")
        : !bss->ht            ? "no, the network has none"
        : !s->device_ht_valid ? "no, the device has none"
        : !bss->ht_op_valid   ? "no, the network gives no HT operation"
                              : "no, without QoS",
        s->qos      ? "yes, WMM's, data frames of TID 0"
        : !bss->wmm ? "no, the network has no WMM"
                    : "no, the device sends no QoS data frames");

    if(s->ht)
        say(s, "channel: %u MHz, centred on channel %u; 802.11ac: %s", s->width, s->center,
            s->vht                                ? "yes"
            : !bss->vht                           ? "no, the network has none"
            : !s->device_vht_valid                ? "no, the device has none"
            : s->channel <= 14                    ? "no, at 2.4 GHz"
            : !(s->device_widths & WIFI_WIDTH_80) ? "no, the device has no 80 MHz channels"
                                                  : "no, the network's 80 MHz is not the station's");

    say(s, "the channel: %u MHz centred on %u MHz, channel %u of %s", s->width, s->center_mhz, s->center,
        wifi_band_name(bss->mhz));
}

int wifi_sta_join(wifi_sta *sta, const wifi_bss *bss, const uint8_t *pmk, const char *password, size_t password_length,
                  uint64_t now)
{
    wifi_sta_ops ops = sta->ops;
    uint8_t      mac[6], rates[WIFI_RATES_MAX], rate_count = sta->device_rate_count, ht[WIFI_HT_CAP];
    uint8_t      vht[WIFI_VHT_CAP], widths = sta->device_widths;
    uint32_t     flags     = sta->device_flags;
    bool         ht_valid  = sta->device_ht_valid;
    bool         vht_valid = sta->device_vht_valid, he_valid = sta->device_he_valid;
    wifi_he      he = sta->device_he;

    wifi_reorder_pool *pool = sta->reorder_pool;

    // The frames the last connection's sessions held are dropped.
    wifi_ba_reset(sta);
    base_memcpy(mac, sta->mac, 6);
    base_memcpy(rates, sta->device_rates, sizeof(rates));
    base_memcpy(ht, sta->device_ht, sizeof(ht));
    base_memcpy(vht, sta->device_vht, sizeof(vht));
    wifi_sta_init(sta, &ops, mac, rates, rate_count);
    wifi_sta_device(sta, flags, ht_valid ? ht : NULL);
    wifi_sta_device_wide(sta, widths, vht_valid ? vht : NULL);
    wifi_sta_device_he(sta, he_valid ? &he : NULL);
    wifi_sta_reorder_pool(sta, pool);

    base_memcpy(sta->bssid, bss->bssid, 6);
    base_memcpy(sta->ssid, bss->ssid, bss->ssid_length);
    sta->ssid_length  = bss->ssid_length;
    sta->channel      = bss->channel;
    sta->mhz          = bss->mhz;
    sta->interval     = bss->interval ? bss->interval : 100;
    sta->capabilities = bss->capabilities;
    sta->signal       = bss->signal;
    sta->dtim_period  = bss->dtim_period;
    sta->last_heard   = now;
    sta->width        = 20;
    sta->center       = bss->channel;

    if(!password) password_length = 0;

    const char *why;
    bool        six = wifi_band(bss->mhz) == WIFI_BAND_6GHZ;

    // 6 GHz takes WPA3-Personal with hash-to-element and protected management frames, or OWE, which is not done.
    if(six && !wifi_6ghz_security(bss, &why))
    {
        say(sta, "%s", why);
        end(sta, DOS64_WIFI_FAIL_UNSUPPORTED, 0);
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    // 64 hexadecimal digits are a PSK itself, which wifi_pmk() takes as it is.
    bool raw = password_length == 2 * WIFI_PMK_LENGTH && wifi_passphrase_valid(password, password_length);

    int failure = choose_security(sta, bss, pmk != NULL, password_length != 0, raw);

    if(!failure && six && (sta->akm != WIFI_AKM_SAE || !sta->pmf))
    {
        say(sta, "6 GHz takes WPA3 alone: SAE with protected management frames, which this join would not use");
        failure = DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(failure)
    {
        end(sta, (uint8_t)failure, 0);
        return failure;
    }

    choose_ht(sta, bss);

    if(six && !sta->he)
    {
        say(sta, "6 GHz takes 802.11ax's stations alone, and this join would not be one");
        end(sta, DOS64_WIFI_FAIL_UNSUPPORTED, 0);
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    bool     unsupported;
    uint8_t  band_rates[WIFI_RATES_MAX];
    unsigned band_count = wifi_band_rates(bss->mhz, sta->device_rates, sta->device_rate_count, band_rates);

    sta->rate_count = (uint8_t)wifi_common_rates(bss->rates, bss->rate_count, band_rates, band_count,
                                                 sta->he    ? WIFI_PHY_HE
                                                 : sta->vht ? WIFI_PHY_VHT
                                                 : sta->ht  ? WIFI_PHY_HT
                                                            : WIFI_PHY_LEGACY,
                                                 sta->rates, &unsupported);

    if(unsupported || !sta->rate_count)
    {
        say(sta, "it asks for a rate or a PHY (%s) the device does not have",
            sta->he    ? "802.11be only"
            : sta->vht ? "802.11ax or later only"
            : sta->ht  ? "802.11ac or later only"
                       : "802.11n or later only");
        end(sta, DOS64_WIFI_FAIL_UNSUPPORTED, 0);
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    if(h2e_only(bss) && sta->akm != WIFI_AKM_SAE)
    {
        say(sta, "it takes SAE's hash-to-element alone, and SAE is not used");
        end(sta, DOS64_WIFI_FAIL_UNSUPPORTED, 0);
        return DOS64_WIFI_FAIL_UNSUPPORTED;
    }

    sta->data_rate = wifi_data_rate(sta->rates, sta->rate_count);

    if(bss->security)
    {
        sta->security =
            DOS64_WIFI_SECURITY_RSN | (sta->akm == WIFI_AKM_SAE ? DOS64_WIFI_SECURITY_SAE : DOS64_WIFI_SECURITY_PSK);
        base_memcpy(sta->ap_rsn, bss->rsn, bss->rsn_length);
        sta->ap_rsn_length = bss->rsn_length;
        base_memcpy(sta->ap_rsnx, bss->rsnx, bss->rsnx_length);
        sta->ap_rsnx_length = bss->rsnx_length;

        if(sta->akm != WIFI_AKM_SAE) base_memcpy(sta->pmk, pmk, WIFI_PMK_LENGTH);
    }

    char name[40];

    wifi_printable_ssid(sta->ssid, sta->ssid_length, name, sizeof(name));
    say(sta,
        "joining \"%s\", %02X:%02X:%02X:%02X:%02X:%02X on channel %u of %s (%u MHz), %s, beacon interval %u TU; "
        "data at %u%s Mbit/s",
        name, sta->bssid[0], sta->bssid[1], sta->bssid[2], sta->bssid[3], sta->bssid[4], sta->bssid[5], sta->channel,
        wifi_band_name(sta->mhz), sta->mhz,
        !sta->security             ? "open"
        : sta->akm == WIFI_AKM_SAE ? "WPA3-Personal (SAE, CCMP)"
                                   : "WPA2-Personal (PSK, CCMP)",
        sta->interval, sta->data_rate / 2, sta->data_rate & 1 ? ".5" : "");

    sta->state = DOS64_WIFI_STATE_AUTHENTICATING;

    if(sta->akm == WIFI_AKM_SAE)
    {
        if(!sae_prepare(sta, bss, password, password_length))
        {
            say(sta, "SAE's commit cannot be reckoned");
            end(sta, DOS64_WIFI_FAIL_HANDSHAKE, 0);
            return DOS64_WIFI_FAIL_HANDSHAKE;
        }

        sta->sae_step = WIFI_SAE_COMMITTED;
        send_sae_commit(sta, now);
    }
    else
        send_auth(sta, now);

    return DOS64_WIFI_FAIL_NONE;
}

static void connected(wifi_sta *s, uint64_t now)
{
    char name[40];

    s->state        = DOS64_WIFI_STATE_CONNECTED;
    s->connected_at = now;
    base_memset(&s->sae, 0, sizeof(s->sae));
    wifi_printable_ssid(s->ssid, s->ssid_length, name, sizeof(name));
    say(s, "connected to \"%s\", %02X:%02X:%02X:%02X:%02X:%02X, channel %u of %s, %u MHz wide, %s%s%s, AID %u", name,
        s->bssid[0], s->bssid[1], s->bssid[2], s->bssid[3], s->bssid[4], s->bssid[5], s->channel,
        wifi_band_name(s->mhz), s->width,
        s->he   ? "802.11ax, "
        : s->ht ? "802.11n, "
                : "",
        !s->security             ? "open"
        : s->akm == WIFI_AKM_SAE ? "WPA3-Personal"
                                 : "WPA2-Personal",
        s->pmf ? ", management frames protected" : "", s->aid);
}

bool wifi_sta_connected(const wifi_sta *sta)
{ return sta->state == DOS64_WIFI_STATE_CONNECTED && (!sta->security || sta->pairwise.valid); }

/** Milliseconds in @p n of the network's beacon intervals, at least @p floor. */
static uint64_t intervals_ms(const wifi_sta *s, unsigned n, uint64_t floor)
{
    uint64_t ms = (uint64_t)s->interval * 1024 * n / 1000;

    return ms < floor ? floor : ms;
}

/// SA Query (11.13): whether the access point still has the association an unprotected frame said it ended.

static void send_sa_query(wifi_sta *s, uint8_t action, const uint8_t id[2])
{
    uint8_t frame[28 + MGMT_ROOM];

    send_robust(s, frame, wifi_sa_query(frame, sizeof(frame), s->mac, s->bssid, next_sequence(s), action, id));
}

static void sa_query_next(wifi_sta *s, uint64_t now)
{
    s->sa_query_tries++;
    s->sa_query_next = now + WIFI_SA_QUERY_MS;
    send_sa_query(s, WIFI_SA_QUERY_REQUEST, s->sa_query_id);
    say(s, "SA Query request %02X%02X sent, try %u of %u", s->sa_query_id[0], s->sa_query_id[1], s->sa_query_tries,
        WIFI_SA_QUERY_TRIES);
}

static void sa_query_start(wifi_sta *s, uint8_t failure, uint16_t reason, uint64_t now)
{
    if(s->sa_query) return;

    s->sa_query         = true;
    s->sa_query_tries   = 0;
    s->sa_query_failure = failure;
    s->sa_query_reason  = reason;

    if(s->ops.random) s->ops.random(s->ops.context, s->sa_query_id, 2);

    sa_query_next(s, now);
}

void wifi_sta_tick(wifi_sta *sta, uint64_t now)
{
    wifi_ba_tick(sta, now);

    switch(sta->state)
    {
        case DOS64_WIFI_STATE_AUTHENTICATING:
        case DOS64_WIFI_STATE_ASSOCIATING:
        {
            if(now < sta->deadline) return;

            bool     sae   = sta->state == DOS64_WIFI_STATE_AUTHENTICATING && sta->sae_step != WIFI_SAE_NONE;
            unsigned tries = sae ? WIFI_SAE_TRIES : WIFI_TRIES;

            if(sta->tries >= tries)
            {
                // A confirm never answered: the access point found it wrong, of another password.
                if(sae && sta->sae_step == WIFI_SAE_CONFIRMED)
                {
                    say(sta, "no answer to the SAE confirm after %u tries: the access point did not take it",
                        sta->tries);
                    end(sta, DOS64_WIFI_FAIL_WRONG_PASSPHRASE, 0);
                    return;
                }

                say(sta, "no answer to the %s after %u tries",
                    sae                                             ? "SAE commit"
                    : sta->state == DOS64_WIFI_STATE_AUTHENTICATING ? "authentication"
                                                                    : "association",
                    sta->tries);
                end(sta, DOS64_WIFI_FAIL_NO_ANSWER,
                    sta->state == DOS64_WIFI_STATE_ASSOCIATING ? WIFI_REASON_LEAVING : 0);
                return;
            }

            if(sae && sta->sae_step == WIFI_SAE_COMMITTED)
                send_sae_commit(sta, now);
            else if(sae)
                send_sae_confirm(sta, now);
            else if(sta->state == DOS64_WIFI_STATE_AUTHENTICATING)
                send_auth(sta, now);
            else
                send_assoc(sta, now);

            return;
        }
        case DOS64_WIFI_STATE_HANDSHAKE:
            if(now >= sta->deadline)
            {
                say(sta, "the 4-way handshake did not end in %u ms: %u first messages, %s", WIFI_HANDSHAKE_MS,
                    sta->message1s, sta->message2_sent ? "the second sent, the third never right" : "none answered");
                end(sta,
                    sta->message2_sent && sta->akm != WIFI_AKM_SAE ? DOS64_WIFI_FAIL_WRONG_PASSPHRASE
                                                                   : DOS64_WIFI_FAIL_HANDSHAKE,
                    REASON_HANDSHAKE_TIMEOUT);
                return;
            }

            break;
        case DOS64_WIFI_STATE_CONNECTED:
            if(sta->sa_query && now >= sta->sa_query_next)
            {
                if(sta->sa_query_tries >= WIFI_SA_QUERY_TRIES)
                {
                    say(sta, "no answer to the SA Query: the access point ended the association, reason %u",
                        sta->sa_query_reason);
                    sta->reason = sta->sa_query_reason;
                    end(sta, sta->sa_query_failure, 0);
                    return;
                }

                sa_query_next(sta, now);
            }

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
        uint8_t  frame[128];
        uint8_t  rates[WIFI_RATES_MAX];
        unsigned count = wifi_band_rates(sta->mhz, sta->device_rates, sta->device_rate_count, rates);
        size_t   length =
            wifi_probe_request(frame, sizeof(frame), sta->mac, next_sequence(sta), sta->ssid, sta->ssid_length, rates,
                               count, wifi_band(sta->mhz) == WIFI_BAND_6GHZ ? 0 : sta->channel, NULL, 0);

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
       size < WIFI_QOS_HEADER + WIFI_CCMP_HEADER + WIFI_CCMP_MIC)
        return 0;

    bool   protect = sta->pairwise.valid;
    size_t room    = protect ? WIFI_CCMP_HEADER : 0;
    size_t header  = sta->qos ? WIFI_QOS_HEADER : WIFI_DATA_HEADER;
    size_t msdu =
        sta->qos ? wifi_ethernet_to_qos_data(ethernet, length, sta->bssid, sta->mac, 0, room, out, size - WIFI_CCMP_MIC)
                 : wifi_ethernet_to_data(ethernet, length, sta->bssid, sta->mac, room, out, size - WIFI_CCMP_MIC);

    if(!msdu) return 0;

    // A QoS data frame is numbered by its TID's counter, the layer's; the others by the device.
    if(sta->qos)
    {
        out[22]           = (uint8_t)(sta->qos_sequence << 4);
        out[23]           = (uint8_t)(sta->qos_sequence >> 4);
        sta->qos_sequence = (sta->qos_sequence + 1) & 0xFFF;
        wifi_ba_sent(sta, 0);
    }

    sta->tx_data++;

    if(!protect) return header + msdu;

    uint64_t pn = ++sta->tx_pn;

    // A device with the key encrypts and adds the MIC itself.
    if(sta->pairwise.hardware)
    {
        out[1] |= FC1_PROTECTED;
        wifi_ccmp_header(out + header, pn, sta->pairwise.index);
        return header + WIFI_CCMP_HEADER + msdu;
    }

    return wifi_ccmp_encrypt(sta->pairwise.tk, pn, sta->pairwise.index, out, header, msdu);
}

/// The 4-way and group key handshakes.

/** The key descriptor version of the connection's AKM (Table 12-11): 0, the AKM's, for SAE; 3; 2 for PSK. */
static uint16_t key_version(const wifi_sta *s)
{
    return s->akm == WIFI_AKM_SAE          ? WIFI_KEY_INFO_VERSION_AKM
           : s->akm == WIFI_AKM_PSK_SHA256 ? WIFI_KEY_INFO_VERSION_3
                                           : WIFI_KEY_INFO_VERSION_2;
}

/** Sends an EAPOL frame to the access point: encrypted once the pairwise key is installed. */
static void send_eapol(wifi_sta *s, const uint8_t *eapol, size_t length)
{
    uint8_t ethernet[14 + EAPOL_MAX], frame[WIFI_QOS_HEADER + WIFI_CCMP_HEADER + WIFI_LLC_SNAP + EAPOL_MAX + 16];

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

/** Installs the IGTK of the key data, unless it is the one installed: false when it gives none that fits. */
static bool install_igtk(wifi_sta *s, const wifi_key_data *data)
{
    if(!data->igtk_valid || data->igtk_index < WIFI_IGTK_INDEX_LOW || data->igtk_index > WIFI_IGTK_INDEX_HIGH)
        return false;

    wifi_sta_igtk *k = &s->igtk[data->igtk_index - WIFI_IGTK_INDEX_LOW];

    if(k->valid && !base_memcmp(k->key, data->igtk, WIFI_IGTK_LENGTH)) return true;

    base_memcpy(k->key, data->igtk, WIFI_IGTK_LENGTH);
    k->index = data->igtk_index;
    k->ipn   = data->igtk_ipn ? data->igtk_ipn - 1 : 0;
    k->valid = true;
    return true;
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

    // SAE's PMKID, which the access point gives in the clear.
    wifi_key_data data;

    if(s->akm == WIFI_AKM_SAE && !(key->info & WIFI_KEY_INFO_ENCRYPTED) &&
       wifi_key_data_parse(key->data, key->data_length, &data) && data.pmkid)
        say(s, "EAPOL-Key 1 of 4 names PMKID %s SAE's",
            s->pmkid_valid && !base_memcmp(data.pmkid, s->pmkid, WIFI_SAE_PMKID) ? "the same as" : "another than");

    // A new ANonce: a new SNonce and PTK; the same again, a retransmission, has the same answer.
    if(!s->tptk_valid || base_memcmp(s->anonce, key->nonce, WIFI_NONCE))
    {
        base_memcpy(s->anonce, key->nonce, WIFI_NONCE);

        if(s->ops.random) s->ops.random(s->ops.context, s->snonce, WIFI_NONCE);

        // The KDF of SHA-256 for SAE and PSK-SHA256, the PRF of SHA-1 for PSK (12.7.1.3).
        if(s->akm == WIFI_AKM_PSK)
            s->tptk_valid = wifi_derive_ptk(s->pmk, s->bssid, s->mac, s->anonce, s->snonce, &s->tptk);
        else
            s->tptk_valid = wifi_derive_ptk_sha256(s->pmk, s->bssid, s->mac, s->anonce, s->snonce, &s->tptk);

        if(!s->tptk_valid)
        {
            say(s, "the PTK cannot be derived");
            return;
        }
    }

    // The key data: the station's RSN element, and its RSN Extension element when the association had it.
    uint8_t elements[WIFI_RSN_STA_MAX + sizeof(s->rsnx)];

    base_memcpy(elements, s->rsn, s->rsn_length);
    base_memcpy(elements + s->rsn_length, s->rsnx, s->rsnx_length);

    uint8_t version = key->version >= 2 ? 2 : 1;
    uint8_t eapol[EAPOL_MAX];
    size_t  length =
        wifi_eapol_key_build(eapol, sizeof(eapol), version, key_version(s) | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_MIC,
                             key->replay, s->snonce, elements, (size_t)s->rsn_length + s->rsnx_length, s->tptk.kck);

    if(!length) return;

    send_eapol(s, eapol, length);
    s->message2_sent = true;
    say(s,
        "EAPOL-Key 2 of 4 sent: %zu bytes, replay counter %llu, key descriptor version %u, MIC by %s, with the "
        "station's RSN element%s",
        length, (unsigned long long)key->replay, key_version(s), s->akm == WIFI_AKM_PSK ? "HMAC-SHA1" : "AES-CMAC",
        s->rsnx_length ? " and RSN Extension element" : "");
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

    say(s,
        "EAPOL-Key 3 of 4: replay counter %llu, MIC right, %d bytes of key data, %s RSN element, %s RSN Extension "
        "element, GTK %s, IGTK %s",
        (unsigned long long)key->replay, n, data.rsn ? "an" : "no", data.rsnx ? "an" : "no",
        data.gtk_length ? "given" : "missing", data.igtk_valid ? "given" : "missing");

    // Its RSN and RSN Extension elements are the beacon's, byte for byte, or someone changed the association's
    // (12.7.6.4): a downgrade from SAE, or from hash-to-element.
    bool rsnx_same = (data.rsnx ? data.rsnx_length : 0) == s->ap_rsnx_length &&
                     (!s->ap_rsnx_length || !base_memcmp(data.rsnx, s->ap_rsnx, s->ap_rsnx_length));

    if(!data.rsn || data.rsn_length != s->ap_rsn_length || base_memcmp(data.rsn, s->ap_rsn, s->ap_rsn_length) ||
       !rsnx_same)
    {
        say(s, "the %s of EAPOL-Key 3 of 4 is not the one the access point beacons",
            rsnx_same ? "RSN element" : "RSN Extension element");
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
    size_t  reply_length =
        wifi_eapol_key_build(reply, sizeof(reply), key->version >= 2 ? 2 : 1,
                             key_version(s) | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE,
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

    bool igtk = s->pmf && install_igtk(s, &data);

    say(s, "keys installed: the pairwise key, CCMP, and group key %u, CCMP%s", data.gtk_index,
        igtk     ? ", and the IGTK, BIP-CMAC-128"
        : s->pmf ? "; no IGTK of BIP-CMAC-128 given: group management frames are not taken"
                 : "");

    if(igtk) say(s, "IGTK %u installed: management frames protected from now on", data.igtk_index);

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

    bool igtk = s->pmf && install_igtk(s, &data);

    uint8_t reply[WIFI_EAPOL_KEY_FIXED];
    size_t  reply_length = wifi_eapol_key_build(reply, sizeof(reply), key->version >= 2 ? 2 : 1,
                                                key_version(s) | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE, key->replay,
                                                NULL, NULL, 0, s->ptk.kck);

    send_eapol(s, reply, reply_length);
    say(s, "group key handshake: replay counter %llu, MIC right, group key %u%s installed, message 2 of 2 sent",
        (unsigned long long)key->replay, data.gtk_index, igtk ? " and the IGTK" : "");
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

    if((key.info & WIFI_KEY_INFO_VERSION) != key_version(s))
    {
        say(s, "EAPOL-Key frame of key descriptor version %u, not %u, %s's: not supported",
            key.info & WIFI_KEY_INFO_VERSION, key_version(s), akm_name(s->akm));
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

/// SAE's frames: the access point's commit and confirm.

static void sae_commit_received(wifi_sta *s, const wifi_mgmt *m, uint64_t now)
{
    const uint8_t *body = m->body;
    size_t         n    = m->body_length;

    if(m->status == WIFI_STATUS_ANTI_CLOGGING)
    {
        if(s->sae_step != WIFI_SAE_COMMITTED || n < 2) return;

        // The group, then the token: in its container for hash-to-element.
        const uint8_t *token  = body + 2;
        size_t         length = n - 2;

        if(s->sae_h2e)
        {
            if(length < 3 || token[0] != 255 || token[2] != 93 || token[1] < 1 || (size_t)token[1] + 2 > length)
            {
                say(s, "SAE: an anti-clogging token asked for, without its container: ignored");
                return;
            }

            length = token[1] - 1u;
            token += 3;
        }

        if(!length || length > WIFI_SAE_TOKEN_MAX)
        {
            say(s, "SAE: an anti-clogging token of %zu bytes: ignored", length);
            return;
        }

        base_memcpy(s->sae_token, token, length);
        s->sae_token_length = (uint16_t)length;
        s->tries            = 0;
        say(s, "SAE: the access point asks for its anti-clogging token, %zu bytes, with the commit (status %u)", length,
            m->status);
        send_sae_commit(s, now);
        return;
    }

    uint16_t expected = s->sae_h2e ? WIFI_STATUS_SAE_H2E : 0;

    if(m->status != expected)
    {
        s->status = m->status;
        say(s, "SAE commit refused: status %u%s", m->status,
            m->status == WIFI_STATUS_UNSUPPORTED_GRP ? ", group 19 not taken"
            : m->status == 0 || m->status == WIFI_STATUS_SAE_H2E
                ? ", the other way to the password element than the station's"
                : "");
        end(s, DOS64_WIFI_FAIL_REFUSED, 0);
        return;
    }

    // Group, scalar, element; the elements after them are not needed.
    if(n < 2 + WIFI_SAE_SCALAR + WIFI_SAE_ELEMENT || le16(body) != WIFI_SAE_GROUP)
    {
        say(s, "SAE commit received: status %u, group %u, %zu bytes: not one of group 19, ignored", m->status,
            n >= 2 ? le16(body) : 0, n);
        return;
    }

    const uint8_t *scalar = body + 2, *element = body + 2 + WIFI_SAE_SCALAR;

    if(s->sae_step == WIFI_SAE_CONFIRMED)
    {
        // The access point's commit again, as the station's confirm was lost: the confirm again.
        if(!base_memcmp(scalar, s->sae.peer_scalar, WIFI_SAE_SCALAR))
        {
            say(s, "SAE commit received again: the confirm sent again");
            send_sae_confirm(s, now);
            return;
        }

        // Another commit: the access point started over, as some do when the station's commit comes twice. Its keys
        // are reckoned again from it, with the station's own commit as it was, and confirmed again: the confirm sent
        // before was of keys the access point no longer has.
        say(s, "SAE commit received with another scalar: the access point started over; its keys reckoned again");
        s->sae_step = WIFI_SAE_COMMITTED;
        s->tries    = 0;
    }

    if(s->sae_step != WIFI_SAE_COMMITTED) return;

    int result = wifi_sae_process(&s->sae, scalar, element, s->ops.random, s->ops.context);

    if(result != WIFI_SAE_OK)
    {
        say(s, "SAE commit received: status %u, group %u, %s: ignored", m->status, WIFI_SAE_GROUP,
            result == WIFI_SAE_REFLECTION ? "the station's own reflected"
            : result == WIFI_SAE_INVALID  ? "its scalar or element not valid"
                                          : "its shared secret not reckoned");
        return;
    }

    say(s, "SAE commit received: status %u, group %u, %s; the shared secret and keys reckoned", m->status,
        WIFI_SAE_GROUP, s->sae_h2e ? "hash-to-element" : "hunting and pecking");
    s->sae_step     = WIFI_SAE_CONFIRMED;
    s->tries        = 0;
    s->send_confirm = 0;
    send_sae_confirm(s, now);
}

static void sae_confirm_received(wifi_sta *s, const wifi_mgmt *m, uint64_t now)
{
    if(s->sae_step != WIFI_SAE_CONFIRMED) return;

    if(m->status)
    {
        s->status = m->status;
        // Status 15 says the station's confirm did not check: with SAE, the password is not the network's.
        say(s, "SAE confirm refused: status %u%s", m->status,
            m->status == WIFI_STATUS_CHALLENGE_FAIL ? ", the password is wrong" : "");
        end(s, m->status == WIFI_STATUS_CHALLENGE_FAIL ? DOS64_WIFI_FAIL_WRONG_PASSPHRASE : DOS64_WIFI_FAIL_REFUSED, 0);
        return;
    }

    if(m->body_length < 2 + 32)
    {
        say(s, "SAE confirm received: %zu bytes, too short: ignored", m->body_length);
        return;
    }

    uint16_t send_confirm = le16(m->body);

    if(!wifi_sae_confirm_ok(&s->sae, send_confirm, m->body + 2))
    {
        say(s, "SAE confirm received: send-confirm %u, its confirm wrong: ignored", send_confirm);
        return;
    }

    // Accepted: the PMK and PMKID are SAE's; the rest of it is forgotten, but for the password element, which an
    // authentication started again (restart()) needs until the station is connected.
    uint8_t pwe[WIFI_SAE_ELEMENT];

    base_memcpy(s->pmk, s->sae.pmk, WIFI_PMK_LENGTH);
    base_memcpy(s->pmkid, s->sae.pmkid, WIFI_SAE_PMKID);
    s->pmkid_valid = true;
    base_memcpy(pwe, s->sae.pwe, sizeof(pwe));
    base_memset(&s->sae, 0, sizeof(s->sae));
    base_memcpy(s->sae.pwe, pwe, sizeof(pwe));
    base_memset(pwe, 0, sizeof(pwe));
    s->sae_step = WIFI_SAE_NONE;

    say(s,
        "SAE confirm received: send-confirm %u, verified; authenticated, PMKID "
        "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X",
        send_confirm, s->pmkid[0], s->pmkid[1], s->pmkid[2], s->pmkid[3], s->pmkid[4], s->pmkid[5], s->pmkid[6],
        s->pmkid[7], s->pmkid[8], s->pmkid[9], s->pmkid[10], s->pmkid[11], s->pmkid[12], s->pmkid[13], s->pmkid[14],
        s->pmkid[15]);
    s->state = DOS64_WIFI_STATE_ASSOCIATING;
    s->tries = 0;
    send_assoc(s, now);
}

/// Management frames.

/** Whether an action frame's category is robust (Table 9-51): protected once management frames are. */
static bool robust_category(uint8_t category)
{
    switch(category)
    {
        case 4:    // Public.
        case 7:    // HT.
        case 11:   // Unprotected WNM.
        case 15:   // Self-protected.
        case 20:   // Unprotected DMG.
        case 21:   // VHT.
        case 22:   // Unprotected S1G.
        case 127:  // Vendor-specific; 126, vendor-specific protected, is robust.
            return false;
        default:
            return true;
    }
}

/**
 * Decrypts a protected management frame with the pairwise key, in place, its body back after its header: its new
 * length, or 0 when it is not to be taken. Here, even when the device has the key, as a device hands management frames
 * on as they came and decrypts data frames only; but one of DOS64_WIFI_DEVICE_MGMT_DECRYPT hands them on decrypted, as
 * its data frames, with their CCMP header and without their MIC, which it checked (D342).
 */
static size_t unprotect(wifi_sta *s, uint8_t *frame, size_t length)
{
    uint64_t pn;
    unsigned index;
    size_t   plaintext;
    bool     device = s->pairwise.hardware && (s->device_flags & WIFI_DEVICE_MGMT_DECRYPT);

    if(!protecting(s) || length < MGMT_HEADER + WIFI_CCMP_HEADER + (device ? 0 : WIFI_CCMP_MIC) ||
       !wifi_ccmp_read_header(frame + MGMT_HEADER, &pn, &index))
        return 0;

    if(device)
        plaintext = length - MGMT_HEADER - WIFI_CCMP_HEADER;
    else if(!wifi_ccmp_decrypt(s->pairwise.tk, frame, length, MGMT_HEADER, &plaintext))
    {
        if(++s->decrypt_errors <= ERRORS_LOGGED)
            say(s, "protected management frame of subtype %u not decrypted: its MIC is wrong", frame[0] >> 4);

        return 0;
    }

    if(pn <= s->pairwise.rx_pn_mgmt)
    {
        if(++s->replays <= ERRORS_LOGGED)
            say(s, "protected management frame replayed: packet number %llu, last %llu", (unsigned long long)pn,
                (unsigned long long)s->pairwise.rx_pn_mgmt);

        return 0;
    }

    s->pairwise.rx_pn_mgmt = pn;
    s->mgmt_protected_rx++;
    base_memmove(frame + MGMT_HEADER, frame + MGMT_HEADER + WIFI_CCMP_HEADER, plaintext);
    frame[1] &= (uint8_t)~FC1_PROTECTED;
    return MGMT_HEADER + plaintext;
}

/** Whether a group addressed robust management frame's MMIE is right, of an IGTK installed, and new. */
static bool bip_ok(wifi_sta *s, const uint8_t *frame, size_t length)
{
    unsigned id;
    uint64_t ipn;

    if(!wifi_bip_read(frame, length, &id, &ipn) || id < WIFI_IGTK_INDEX_LOW || id > WIFI_IGTK_INDEX_HIGH) return false;

    wifi_sta_igtk *k = &s->igtk[id - WIFI_IGTK_INDEX_LOW];

    if(!k->valid || !wifi_bip_verify(k->key, frame, length)) return false;

    if(ipn <= k->ipn)
    {
        s->replays++;
        return false;
    }

    k->ipn = ipn;
    s->mgmt_protected_rx++;
    return true;
}

static void action_received(wifi_sta *s, const wifi_mgmt *m, bool protected_frame, uint64_t now)
{
    // The Block Ack action (9.6.4): the sessions' set-up and end.
    if(m->body_length >= 1 && m->body[0] == WIFI_ACTION_BLOCK_ACK)
    {
        wifi_ba_action(s, m->body, m->body_length, now);
        return;
    }

    if(!protected_frame || !s->pmf || m->body_length < 4 || m->body[0] != WIFI_ACTION_SA_QUERY) return;

    const uint8_t *id = m->body + 2;

    if(m->body[1] == WIFI_SA_QUERY_REQUEST)
    {
        // The access point asks whether the station still has its association: it answers, protected.
        send_sa_query(s, WIFI_SA_QUERY_RESPONSE, id);
        say(s, "SA Query request %02X%02X received: answered", id[0], id[1]);
    }
    else if(m->body[1] == WIFI_SA_QUERY_RESPONSE && s->sa_query && !base_memcmp(id, s->sa_query_id, 2))
    {
        s->sa_query = false;
        say(s,
            "SA Query response %02X%02X received: the access point keeps the association, the unprotected frame "
            "was not its",
            id[0], id[1]);
    }
}

/**
 * An access point that still has the station's last association, one left without a deauthentication, ends it when the
 * station authenticates again, and with it the new authentication: before the association completes, a
 * deauthentication or disassociation saying the station is not authenticated or associated (reasons 6, 7 and 9)
 * starts the authentication again, once, as a station that comes back does. SAE's password element is kept for it.
 */
static bool restart(wifi_sta *s, const wifi_mgmt *m, uint64_t now)
{
    if(s->state > DOS64_WIFI_STATE_ASSOCIATING) return false;

    if(m->reason != WIFI_REASON_CLASS2_FROM_NONAUTH && m->reason != WIFI_REASON_CLASS3_FROM_NONASSOC &&
       m->reason != WIFI_REASON_NOT_AUTHENTICATED)
        return false;

    // While the station authenticates, that it is not authenticated or associated is no news: the answer to a frame
    // of before, such as a second try of the association the access point refused.
    if(s->state == DOS64_WIFI_STATE_AUTHENTICATING)
    {
        say(s, "%s by the access point, reason %u, while authenticating: of an earlier frame, ignored",
            m->subtype == WIFI_SUBTYPE_DEAUTH ? "deauthenticated" : "disassociated", m->reason);
        return true;
    }

    if(s->restarted) return false;

    s->restarted        = true;
    s->state            = DOS64_WIFI_STATE_AUTHENTICATING;
    s->tries            = 0;
    s->sae_token_length = 0;
    s->send_confirm     = 0;
    s->pmkid_valid      = false;

    say(s, "%s by the access point, reason %u, in state associating: authenticating again",
        m->subtype == WIFI_SUBTYPE_DEAUTH ? "deauthenticated" : "disassociated", m->reason);

    if(s->akm != WIFI_AKM_SAE)
    {
        send_auth(s, now);
        return true;
    }

    if(!wifi_sae_commit(&s->sae, s->ops.random, s->ops.context))
    {
        say(s, "SAE's commit cannot be reckoned");
        end(s, DOS64_WIFI_FAIL_HANDSHAKE, 0);
        return true;
    }

    s->sae_step = WIFI_SAE_COMMITTED;
    send_sae_commit(s, now);
    return true;
}

/** A management frame of the access point's. */
static void mgmt_received(wifi_sta *s, uint8_t *frame, size_t length, int8_t signal, uint64_t now)
{
    unsigned subtype = frame[0] >> 4;

    if(subtype == SUBTYPE_BEACON || subtype == SUBTYPE_PROBE_RESPONSE)
    {
        s->signal = signal;
        return;
    }

    bool group = frame[4] & 1;

    if(group ? base_memcmp(frame + 4, broadcast, 6) : base_memcmp(frame + 4, s->mac, 6)) return;

    // A protected frame: CCMP with the pairwise key, and its own replay counter.
    bool protected_frame = frame[1] & FC1_PROTECTED;

    if(protected_frame)
    {
        if(group || !(length = unprotect(s, frame, length))) return;
    }

    wifi_mgmt m;

    if(!wifi_parse_mgmt(frame, length, &m)) return;

    // Once management frames are protected, robust ones in the clear are not taken: a group's must have its MMIE; a
    // unicast deauthentication or disassociation asks the access point with an SA Query whether it was its own.
    bool robust = m.subtype == WIFI_SUBTYPE_DEAUTH || m.subtype == WIFI_SUBTYPE_DISASSOC ||
                  (m.subtype == WIFI_SUBTYPE_ACTION && robust_category(m.body[0]));

    if(robust && !protected_frame && protecting(s))
    {
        if(group)
        {
            if(!bip_ok(s, frame, length))
            {
                if(++s->mgmt_unprotected <= ERRORS_LOGGED)
                    say(s, "group management frame of subtype %u without a right MMIE: ignored", m.subtype);

                return;
            }
        }
        else
        {
            s->mgmt_unprotected++;

            if(m.subtype == WIFI_SUBTYPE_ACTION) return;

            say(s, "unprotected %s, reason %u: ignored; asking the access point with an SA Query",
                m.subtype == WIFI_SUBTYPE_DEAUTH ? "deauthentication" : "disassociation", m.reason);
            sa_query_start(
                s, m.subtype == WIFI_SUBTYPE_DEAUTH ? DOS64_WIFI_FAIL_DEAUTHENTICATED : DOS64_WIFI_FAIL_DISASSOCIATED,
                m.reason, now);
            return;
        }
    }

    switch(m.subtype)
    {
        case WIFI_SUBTYPE_AUTH:
            if(s->state != DOS64_WIFI_STATE_AUTHENTICATING) return;

            if(s->sae_step != WIFI_SAE_NONE)
            {
                if(m.algorithm != WIFI_AUTH_SAE) return;

                if(m.sequence == 1)
                    sae_commit_received(s, &m, now);
                else if(m.sequence == 2)
                    sae_confirm_received(s, &m, now);

                return;
            }

            if(m.algorithm != WIFI_AUTH_OPEN || m.sequence != 2) return;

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

            // Refused for now: the access point checks the association it still has with an SA Query (11.13).
            if(m.status == WIFI_STATUS_TRY_LATER && s->tries < WIFI_TRIES)
            {
                say(s,
                    "association refused for now (status %u): the access point checks its old one; again in a "
                    "second",
                    m.status);
                s->deadline = now + 1000;
                return;
            }

            if(m.status)
            {
                s->status = m.status;
                say(s, "association refused: status %u", m.status);
                end(s, DOS64_WIFI_FAIL_REFUSED, 0);
                return;
            }

            s->aid = m.aid;
            say(s, "associated: AID %u, capabilities %04X%s%s", m.aid, m.capabilities, s->ht ? ", 802.11n" : "",
                s->qos ? ", QoS" : "");

            if(!s->security)
            {
                connected(s, now);
                return;
            }

            s->state    = DOS64_WIFI_STATE_HANDSHAKE;
            s->deadline = now + WIFI_HANDSHAKE_MS;
            say(s, "waiting for the 4-way handshake, %s", akm_name(s->akm));
            return;
        case WIFI_SUBTYPE_DEAUTH:
        case WIFI_SUBTYPE_DISASSOC:
        {
            if(s->state < DOS64_WIFI_STATE_AUTHENTICATING || s->state > DOS64_WIFI_STATE_CONNECTED) return;

            if(restart(s, &m, now)) return;

            bool    deauth  = m.subtype == WIFI_SUBTYPE_DEAUTH;
            uint8_t failure = deauth ? DOS64_WIFI_FAIL_DEAUTHENTICATED : DOS64_WIFI_FAIL_DISASSOCIATED;

            // Ended after the second message of the handshake: the access point found its MIC wrong. Not with SAE,
            // whose confirm already proved the password.
            if(s->state == DOS64_WIFI_STATE_HANDSHAKE && s->message2_sent && s->akm != WIFI_AKM_SAE)
                failure = DOS64_WIFI_FAIL_WRONG_PASSPHRASE;

            s->reason = m.reason;
            say(s, "%s by the access point%s: reason %u, in state %s", deauth ? "deauthenticated" : "disassociated",
                protected_frame          ? ", protected"
                : group && protecting(s) ? ", BIP right"
                                         : "",
                m.reason, wifi_state_name(s->state));
            end(s, failure, 0);
            return;
        }
        case WIFI_SUBTYPE_ACTION:
            action_received(s, &m, protected_frame, now);
            return;
        default:
            return;
    }
}

/// Data frames.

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

/**
 * An MSDU received, from LLC/SNAP, of @p size bytes, for @p da_in from @p sa_in, @p secure when it came protected:
 * turned into an Ethernet frame in place, the Ethernet header ending where LLC/SNAP does, and delivered, or taken by
 * the handshakes for EAPOL.
 */
static void msdu_received(wifi_sta *s, uint8_t *msdu, size_t size, const uint8_t *da_in, const uint8_t *sa_in,
                          bool secure, uint64_t now)
{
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

    base_memcpy(da, da_in, 6);
    base_memcpy(sa, sa_in, 6);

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

    unsigned tid      = d.tid < WIFI_TIDS ? d.tid : WIFI_TIDS - 1;
    uint16_t sequence = le16(frame + 22);

    // A frame of a Block Ack session goes through its window, which hands it on in its order, and drops duplicates.
    if(d.qos && !group && wifi_ba_data(s, tid, sequence >> 4, frame, length, now)) return;

    // Any other frame sent again, to the station, that had already come: the same sequence and fragment numbers as
    // the last one of its TID (10.3.2.14).
    if(!group)
    {
        if((frame[1] & FC1_RETRY) && s->last_sequence_valid[tid] && s->last_sequence[tid] == sequence)
        {
            s->rx_retries++;
            return;
        }

        s->last_sequence[tid]       = sequence;
        s->last_sequence_valid[tid] = true;
    }

    wifi_sta_data_accepted(s, frame, length, now);
}

void wifi_sta_data_accepted(wifi_sta *s, uint8_t *frame, size_t length, uint64_t now)
{
    wifi_data d;

    if(!wifi_parse_data(frame, length, &d)) return;

    bool     group  = d.a1[0] & 1;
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

    if(!d.amsdu)
    {
        msdu_received(s, msdu, size, d.a1, d.a3, secure, now);
        return;
    }

    // An A-MSDU's subframes, each MSDU turned into Ethernet in place: what it overwrites of its subframe header was
    // read, and the next subframe is after it.
    const uint8_t *da, *sa, *sub;
    size_t         at = 0, n, count = 0;

    s->amsdu_rx++;

    while(wifi_amsdu_next(msdu, size, &at, &da, &sa, &sub, &n))
    {
        count++;

        // A group's subframes the station sent itself come back: dropped.
        if(group && !base_memcmp(sa, s->mac, 6))
            s->rx_dropped++;
        else
            msdu_received(s, (uint8_t *)sub, n, da, sa, secure, now);
    }

    if(s->amsdu_rx <= ERRORS_LOGGED)
        say(s, "A-MSDU received: %zu bytes, %zu subframes%s", size, count, at < size ? ", the rest malformed" : "");
}

/// The HT Operation's protection: its second byte of HT Operation Information (IEEE 802.11-2020, Figure 9-399).
#define HT_OP_PROTECTION 2
#define HT_OP_PROTECTION_BITS \
    0x17  ///< HT Protection (bits 0 and 1), Nongreenfield HT STAs Present (2), OBSS Non-HT STAs Present (4).

void wifi_sta_beacon(wifi_sta *sta, const wifi_beacon *beacon)
{
    if(sta->state < DOS64_WIFI_STATE_HANDSHAKE || sta->state > DOS64_WIFI_STATE_CONNECTED || !beacon->bssid ||
       base_memcmp(beacon->bssid, sta->bssid, 6))
        return;

    bool    erp_valid = beacon->erp_valid;
    uint8_t erp       = erp_valid ? beacon->erp : 0;
    bool    erp_moved = erp_valid != sta->ap_erp_valid || erp != (sta->ap_erp_valid ? sta->ap_erp : 0);
    uint8_t ht_now    = beacon->ht_op ? beacon->ht_op[HT_OP_PROTECTION] & HT_OP_PROTECTION_BITS : 0;
    uint8_t ht_was    = sta->ap_ht_op[HT_OP_PROTECTION] & HT_OP_PROTECTION_BITS;
    bool    ht_moved  = sta->ht && beacon->ht_op && ht_now != ht_was;

    if(!erp_moved && !ht_moved) return;

    if(++sta->protection_changes <= ERRORS_LOGGED || sta->protection_changes % 100 == 0)
    {
        char now_erp[8] = "none", was_erp[8] = "none";

        if(erp_valid) base_snprintf(now_erp, sizeof(now_erp), "%02X", erp);

        if(sta->ap_erp_valid) base_snprintf(was_erp, sizeof(was_erp), "%02X", sta->ap_erp);

        say(sta, "the network's protection changed: ERP element %s (was %s), HT protection %02X (was %02X)", now_erp,
            was_erp, sta->ht ? ht_now : 0, sta->ht ? ht_was : 0);
    }

    sta->ap_erp_valid = erp_valid;
    sta->ap_erp       = erp;

    if(ht_moved)
        sta->ap_ht_op[HT_OP_PROTECTION] =
            (uint8_t)((sta->ap_ht_op[HT_OP_PROTECTION] & ~HT_OP_PROTECTION_BITS) | ht_now);

    sta->protection_changed = true;
}

void wifi_sta_receive(wifi_sta *sta, uint8_t *frame, size_t length, int8_t signal, uint64_t now)
{
    if(sta->state < DOS64_WIFI_STATE_AUTHENTICATING || sta->state > DOS64_WIFI_STATE_CONNECTED || length < 16) return;

    // Only the access point's frames: its address is the transmitter's.
    if(base_memcmp(frame + 10, sta->bssid, 6)) return;

    // A control frame, shorter than the others: a Block Ack Request, for a session's window.
    if(((frame[0] >> 2) & 3) == TYPE_CONTROL)
    {
        wifi_ba_control(sta, frame, length, now);
        return;
    }

    if(length < 24) return;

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