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
 * @file lepair.c
 * @brief LE pairing through SMP as the central (D374): the Pairing Feature Exchange, LE legacy pairing and LE Secure
 * Connections, the encryption, and the keys the peripheral distributes.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H, 2.3 to 2.4 and 3. Every value is kept as SMP
 * sends it, least significant byte first; smpcrypto.c's functions turn them round as they need.
 */

#include "lepair.h"

static void zero(void *p, size_t length)
{
    volatile uint8_t *b = p;

    for(size_t i = 0; i < length; i++) b[i] = 0;
}

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

static bool same(const uint8_t *a, const uint8_t *b, size_t length)
{
    uint8_t difference = 0;

    for(size_t i = 0; i < length; i++) difference |= (uint8_t)(a[i] ^ b[i]);

    return !difference;
}

/** Keeps a key's @p size least significant bytes, as the key size negotiated asks (2.3.4). */
static void mask(uint8_t key[16], uint8_t size)
{
    for(int i = size; i < 16; i++) key[i] = 0;
}

static void send(lepair *s, const smp_packet *p)
{
    uint8_t pdu[SMP_PACKET_MAX];
    size_t  length = smp_build(p, pdu, sizeof(pdu));

    // The timer starts again with each command sent (3.4).
    s->deadline = s->now + LEPAIR_TIMEOUT;

    if(length) s->ops->send(s->context, pdu, length);
}

static void send_value(lepair *s, uint8_t code, const uint8_t value[16])
{
    smp_packet p = {.code = code};

    copy(p.value, value, 16);
    send(s, &p);
}

/** Forgets what a session computed. */
static void forget(lepair *s)
{
    zero(s->private_key, sizeof(s->private_key));
    zero(s->dhkey, sizeof(s->dhkey));
    zero(s->tk, sizeof(s->tk));
    zero(s->mac_key, sizeof(s->mac_key));
    zero(s->key, sizeof(s->key));
    zero(s->early, sizeof(s->early));
    zero(s->local_nonce, sizeof(s->local_nonce));
}

static void end(lepair *s, uint32_t value)
{
    s->state = LEPAIR_FAILED;
    forget(s);
    s->ops->event(s->context, LEPAIR_EVENT_FAILED, value);
}

/** Fails the pairing, telling the peer with Pairing Failed. */
static void fail(lepair *s, uint8_t reason)
{
    smp_packet p = {.code = SMP_PAIRING_FAILED, .reason = reason};

    send(s, &p);
    end(s, reason);
}

static bool random_bytes(lepair *s, void *out, size_t length)
{
    s->ops->random(s->context, out, length);
    return true;
}

static uint32_t random_passkey(lepair *s)
{
    uint8_t b[4];

    random_bytes(s, b, 4);
    return ((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24) % 1000000;
}

static bool passkey_method(smp_method m)
{
    return m == SMP_METHOD_PASSKEY_INITIATOR_INPUTS || m == SMP_METHOD_PASSKEY_RESPONDER_INPUTS ||
           m == SMP_METHOD_PASSKEY_BOTH_INPUT;
}

// ----- LE legacy pairing (2.3.5.5)

static void legacy_confirm(lepair *s)
{
    uint8_t confirm[16];

    random_bytes(s, s->local_nonce, 16);

    if(!smp_c1(s->tk, s->local_nonce, s->preq, s->pres, s->iat, s->ia, s->rat, s->ra, confirm))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    s->state = LEPAIR_CONFIRM;
    send_value(s, SMP_PAIRING_CONFIRM, confirm);
}

static void legacy_random(lepair *s)
{
    uint8_t expected[16];

    if(!smp_c1(s->tk, s->peer_nonce, s->preq, s->pres, s->iat, s->ia, s->rat, s->ra, expected) ||
       !same(expected, s->peer_confirm, 16))
    {
        fail(s, SMP_ERR_CONFIRM_VALUE_FAILED);
        return;
    }

    // STK = s1(TK, Srand, Mrand), cut to the key size.
    if(!smp_s1(s->tk, s->peer_nonce, s->local_nonce, s->key))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    const uint8_t rand[8] = {0};

    mask(s->key, s->pairing.key_size);
    s->state = LEPAIR_ENCRYPTING;
    s->ops->encrypt(s->context, s->key, 0, rand);
}

// ----- LE Secure Connections (2.3.5.6)

/** Passkey Entry's next round: DOS64's nonce and Cai = f4(PKax, PKbx, Nai, rai). */
static void passkey_round(lepair *s)
{
    uint8_t confirm[16], r = (uint8_t)(0x80 | ((s->passkey >> s->round) & 1));

    random_bytes(s, s->local_nonce, 16);

    if(!smp_f4(s->public_key, s->peer_key, s->local_nonce, r, confirm))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    s->state = LEPAIR_CONFIRM;
    send_value(s, SMP_PAIRING_CONFIRM, confirm);
}

/** The DHKey check: MacKey and LTK from f5, then Ea = f6(MacKey, Na, Nb, rb, IOcapA, A, B). */
static void dhkey_check(lepair *s)
{
    uint8_t r[16] = {0}, check[16];

    if(passkey_method(s->pairing.method)) smp_passkey_value(s->passkey, r);

    if(!smp_f5(s->dhkey, s->local_nonce, s->peer_nonce, s->iat, s->ia, s->rat, s->ra, s->mac_key, s->key) ||
       !smp_f6(s->mac_key, s->local_nonce, s->peer_nonce, r, s->preq + 1, s->iat, s->ia, s->rat, s->ra, check))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    s->state = LEPAIR_DHKEY_CHECK;
    send_value(s, SMP_PAIRING_DHKEY_CHECK, check);
}

static void sc_random(lepair *s)
{
    uint8_t expected[16];

    if(passkey_method(s->pairing.method))
    {
        uint8_t r = (uint8_t)(0x80 | ((s->passkey >> s->round) & 1));

        if(!smp_f4(s->peer_key, s->public_key, s->peer_nonce, r, expected) || !same(expected, s->peer_confirm, 16))
        {
            fail(s, SMP_ERR_CONFIRM_VALUE_FAILED);
            return;
        }

        // Twenty rounds, a bit of the passkey each; the last nonces are Na and Nb.
        if(++s->round < 20)
            passkey_round(s);
        else
            dhkey_check(s);

        return;
    }

    // Just Works and Numeric Comparison: Cb = f4(PKbx, PKax, Nb, 0).
    if(!smp_f4(s->peer_key, s->public_key, s->peer_nonce, 0, expected) || !same(expected, s->peer_confirm, 16))
    {
        fail(s, SMP_ERR_CONFIRM_VALUE_FAILED);
        return;
    }

    if(s->pairing.method == SMP_METHOD_NUMERIC_COMPARISON)
    {
        uint32_t number;

        if(!smp_g2(s->public_key, s->peer_key, s->local_nonce, s->peer_nonce, &number))
        {
            fail(s, SMP_ERR_UNSPECIFIED);
            return;
        }

        s->state = LEPAIR_USER_CONFIRM;
        s->ops->event(s->context, LEPAIR_EVENT_COMPARE, number % 1000000);
        return;
    }

    dhkey_check(s);
}

/** The passkey is known: the confirm values begin. */
static void passkey_known(lepair *s)
{
    if(s->pairing.secure_connections)
    {
        s->round = 0;
        passkey_round(s);
        return;
    }

    zero(s->tk, 16);
    smp_passkey_value(s->passkey, s->tk);
    legacy_confirm(s);
}

/** The method decided by the features, and the keys exchanged with Secure Connections: what the user does next. */
static void authenticate(lepair *s)
{
    switch(s->pairing.method)
    {
        case SMP_METHOD_PASSKEY_RESPONDER_INPUTS:
            // DOS64 shows the passkey; the peer's user types it.
            s->passkey = random_passkey(s);
            s->ops->event(s->context, LEPAIR_EVENT_DISPLAY, s->passkey);
            passkey_known(s);
            break;
        case SMP_METHOD_PASSKEY_INITIATOR_INPUTS:
        case SMP_METHOD_PASSKEY_BOTH_INPUT:
            s->state = LEPAIR_USER_PASSKEY;
            s->ops->event(s->context, LEPAIR_EVENT_ENTER, 0);
            break;
        default:
            if(s->pairing.secure_connections)
            {
                // Just Works and Numeric Comparison: the responder's confirm value comes first.
                random_bytes(s, s->local_nonce, 16);
                s->state = LEPAIR_CONFIRM;
            }
            else
            {
                zero(s->tk, 16);
                legacy_confirm(s);
            }

            break;
    }
}

static void features(lepair *s, const smp_packet *p)
{
    copy(s->pres,
         (const uint8_t[]){SMP_PAIRING_RESPONSE, p->features.io, p->features.oob, p->features.auth,
                           p->features.key_size, p->features.init_dist, p->features.resp_dist},
         7);

    smp_features request = {s->preq[1], s->preq[2], s->preq[3], s->preq[4], s->preq[5], s->preq[6]};
    int          r       = smp_negotiate(&request, &p->features, SMP_KEY_SIZE_MIN, &s->pairing);

    if(r)
    {
        fail(s, (uint8_t)r);
        return;
    }

    // The responder distributes only what it was asked for.
    if((p->features.resp_dist & ~request.resp_dist) || (p->features.init_dist & ~request.init_dist))
    {
        fail(s, SMP_ERR_INVALID_PARAMETERS);
        return;
    }

    // DOS64 has no out-of-band data: OOB cannot be.
    if(s->pairing.method == SMP_METHOD_OOB)
    {
        fail(s, SMP_ERR_OOB_NOT_AVAILABLE);
        return;
    }

    if(!s->pairing.secure_connections)
    {
        authenticate(s);
        return;
    }

    if(!smp_p256_generate(s->ops->random, s->context, s->private_key, s->public_key))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    smp_packet key = {.code = SMP_PAIRING_PUBLIC_KEY};

    copy(key.public_key, s->public_key, SMP_PUBLIC_SIZE);
    s->state = LEPAIR_PUBLIC_KEY;
    send(s, &key);
}

static void public_key(lepair *s, const smp_packet *p)
{
    copy(s->peer_key, p->public_key, SMP_PUBLIC_SIZE);

    // A point off the curve, or DOS64's own key sent back, fails the pairing (2.3.5.6.1).
    if(!smp_p256_valid(s->peer_key) || smp_p256_reflected(s->public_key, s->peer_key) ||
       !smp_p256_dhkey(s->private_key, s->peer_key, s->ops->random, s->context, s->dhkey))
    {
        fail(s, SMP_ERR_DHKEY_CHECK_FAILED);
        return;
    }

    authenticate(s);
}

static void peer_check(lepair *s, const smp_packet *p)
{
    uint8_t r[16] = {0}, expected[16];

    if(passkey_method(s->pairing.method)) smp_passkey_value(s->passkey, r);

    // Eb = f6(MacKey, Nb, Na, ra, IOcapB, B, A).
    if(!smp_f6(s->mac_key, s->peer_nonce, s->local_nonce, r, s->pres + 1, s->rat, s->ra, s->iat, s->ia, expected) ||
       !same(expected, p->value, 16))
    {
        fail(s, SMP_ERR_DHKEY_CHECK_FAILED);
        return;
    }

    const uint8_t rand[8] = {0};

    mask(s->key, s->pairing.key_size);
    s->state = LEPAIR_ENCRYPTING;
    s->ops->encrypt(s->context, s->key, 0, rand);
}

// ----- Keys distributed (3.6)

/** DOS64's own keys, when asked for: random, as DOS64 is never the peripheral that would use them. */
static void distribute(lepair *s)
{
    smp_packet p;

    if(s->pairing.init_dist & SMP_DIST_ENC && !s->pairing.secure_connections)
    {
        p = (smp_packet){.code = SMP_ENCRYPTION_INFO};
        random_bytes(s, p.value, 16);
        mask(p.value, s->pairing.key_size);
        send(s, &p);
        p = (smp_packet){.code = SMP_CENTRAL_ID};
        random_bytes(s, &p.central_id.ediv, 2);
        random_bytes(s, p.central_id.rand, 8);
        send(s, &p);
    }

    if(s->pairing.init_dist & SMP_DIST_ID)
    {
        p = (smp_packet){.code = SMP_IDENTITY_INFO};
        random_bytes(s, p.value, 16);
        send(s, &p);
        p                 = (smp_packet){.code = SMP_IDENTITY_ADDRESS};
        p.identity.random = s->iat;
        copy(p.identity.address, s->ia, 6);
        send(s, &p);
    }

    if(s->pairing.init_dist & SMP_DIST_SIGN)
    {
        p = (smp_packet){.code = SMP_SIGNING_INFO};
        random_bytes(s, p.value, 16);
        send(s, &p);
    }
}

static void finish_if_done(lepair *s)
{
    if(s->expected) return;

    distribute(s);
    s->state = LEPAIR_DONE;
    forget(s);
    s->ops->event(s->context, LEPAIR_EVENT_DONE, 0);
}

static void key_received(lepair *s, const smp_packet *p)
{
    switch(p->code)
    {
        case SMP_ENCRYPTION_INFO:
            if(!(s->expected & SMP_DIST_ENC) || s->have_ltk_value) break;

            copy(s->bond.ltk, p->value, 16);
            s->have_ltk_value = true;
            return;
        case SMP_CENTRAL_ID:
            if(!(s->expected & SMP_DIST_ENC) || !s->have_ltk_value) break;

            s->bond.ediv = p->central_id.ediv;
            copy(s->bond.rand, p->central_id.rand, 8);
            s->bond.keys |= BT_BOND_LTK;
            s->expected &= (uint8_t)~SMP_DIST_ENC;
            finish_if_done(s);
            return;
        case SMP_IDENTITY_INFO:
            if(!(s->expected & SMP_DIST_ID) || (s->bond.keys & BT_BOND_IRK)) break;

            copy(s->bond.irk, p->value, 16);
            s->bond.keys |= BT_BOND_IRK;
            return;
        case SMP_IDENTITY_ADDRESS:
            if(!(s->expected & SMP_DIST_ID) || !(s->bond.keys & BT_BOND_IRK)) break;

            copy(s->bond.identity, p->identity.address, 6);
            s->bond.identity_random = p->identity.random != 0;
            s->bond.keys |= BT_BOND_IDENTITY;
            s->expected &= (uint8_t)~SMP_DIST_ID;
            finish_if_done(s);
            return;
        case SMP_SIGNING_INFO:
            // The CSRK, for signed writes, which DOS64 does not use.
            if(!(s->expected & SMP_DIST_SIGN)) break;

            s->expected &= (uint8_t)~SMP_DIST_SIGN;
            finish_if_done(s);
            return;
        default:
            break;
    }

    fail(s, SMP_ERR_UNSPECIFIED);
}

// ----- The interface

void lepair_init(lepair *s, const lepair_ops *ops, void *context, const uint8_t ia[6], bool iat, const uint8_t ra[6],
                 bool rat)
{
    zero(s, sizeof(*s));
    s->ops     = ops;
    s->context = context;
    copy(s->ia, ia, 6);
    copy(s->ra, ra, 6);
    s->iat = iat;
    s->rat = rat;
}

void lepair_start(lepair *s, uint64_t now, const smp_features *request)
{
    smp_packet p = {.code = SMP_PAIRING_REQUEST, .features = *request};

    s->now = now;
    copy(s->preq,
         (const uint8_t[]){SMP_PAIRING_REQUEST, request->io, request->oob, request->auth, request->key_size,
                           request->init_dist, request->resp_dist},
         7);
    s->state = LEPAIR_FEATURES;
    send(s, &p);
}

bool lepair_active(const lepair *s)
{ return s->state != LEPAIR_IDLE && s->state != LEPAIR_DONE && s->state != LEPAIR_FAILED; }

void lepair_receive(lepair *s, uint64_t now, const uint8_t *data, size_t length)
{
    smp_packet p;

    s->now = now;

    if(!lepair_active(s)) return;

    int r = smp_parse(data, length, &p);

    if(r == SMP_PARSE_IGNORE) return;

    if(r != SMP_PARSE_OK)
    {
        fail(s, (uint8_t)r);
        return;
    }

    switch(p.code)
    {
        case SMP_PAIRING_FAILED:
            end(s, LEPAIR_FAILED_PEER | p.reason);
            return;
        case SMP_KEYPRESS_NOTIFICATION:
            s->ops->event(s->context, LEPAIR_EVENT_KEYPRESS, p.keypress);
            return;
        case SMP_SECURITY_REQUEST:
            // The peripheral asks for what is going on already.
            return;
        default:
            break;
    }

    switch(s->state)
    {
        case LEPAIR_FEATURES:
            if(p.code == SMP_PAIRING_RESPONSE)
            {
                features(s, &p);
                return;
            }

            break;
        case LEPAIR_PUBLIC_KEY:
            if(p.code == SMP_PAIRING_PUBLIC_KEY)
            {
                public_key(s, &p);
                return;
            }

            break;
        case LEPAIR_CONFIRM:
            if(p.code == SMP_PAIRING_CONFIRM)
            {
                copy(s->peer_confirm, p.value, 16);
                s->state = LEPAIR_RANDOM;
                send_value(s, SMP_PAIRING_RANDOM, s->local_nonce);
                return;
            }

            break;
        case LEPAIR_RANDOM:
            if(p.code == SMP_PAIRING_RANDOM)
            {
                copy(s->peer_nonce, p.value, 16);

                if(s->pairing.secure_connections)
                    sc_random(s);
                else
                    legacy_random(s);

                return;
            }

            break;
        case LEPAIR_DHKEY_CHECK:
            if(p.code == SMP_PAIRING_DHKEY_CHECK)
            {
                peer_check(s, &p);
                return;
            }

            break;
        case LEPAIR_KEYS:
            key_received(s, &p);
            return;
        case LEPAIR_ENCRYPTING:
            // A key the peer sent once the link was encrypted, come before the controller's event says it is.
            if(p.code >= SMP_ENCRYPTION_INFO && p.code <= SMP_SIGNING_INFO && length <= LEPAIR_EARLY_SIZE &&
               s->early_count < LEPAIR_EARLY_MAX)
            {
                copy(s->early[s->early_count], data, length);
                s->early_length[s->early_count++] = (uint8_t)length;
                return;
            }

            break;
        default:
            break;
    }

    // A command out of its place.
    fail(s, SMP_ERR_UNSPECIFIED);
}

void lepair_confirm(lepair *s, uint64_t now, bool yes)
{
    s->now = now;

    if(s->state != LEPAIR_USER_CONFIRM) return;

    if(yes)
        dhkey_check(s);
    else
        fail(s, SMP_ERR_NUMERIC_COMPARISON_FAILED);
}

void lepair_passkey(lepair *s, uint64_t now, uint32_t passkey)
{
    s->now = now;

    if(s->state != LEPAIR_USER_PASSKEY) return;

    if(passkey > 999999)
    {
        fail(s, SMP_ERR_PASSKEY_ENTRY_FAILED);
        return;
    }

    s->passkey = passkey;
    passkey_known(s);
}

void lepair_encrypted(lepair *s, uint64_t now, uint8_t status, bool on)
{
    s->now = now;

    if(s->state != LEPAIR_ENCRYPTING) return;

    if(status || !on)
    {
        end(s, LEPAIR_FAILED_ENCRYPTION | (status ? status : 0xFF));
        return;
    }

    s->bond.key_size  = s->pairing.key_size;
    s->bond.ltk_flags = (uint8_t)((s->pairing.authenticated ? BT_LTK_AUTHENTICATED : 0) |
                                  (s->pairing.secure_connections ? BT_LTK_SECURE : 0));

    // Secure Connections' LTK is f5's, with EDIV and Rand 0; legacy pairing's is distributed, the STK forgotten.
    if(s->pairing.secure_connections)
    {
        copy(s->bond.ltk, s->key, 16);
        s->bond.ediv = 0;
        zero(s->bond.rand, 8);
        s->bond.keys |= BT_BOND_LTK;
    }

    // Over LE with Secure Connections, EncKey asks for nothing; LinkKey never asks for a command.
    s->expected = (uint8_t)(s->pairing.resp_dist & (SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN));

    if(s->pairing.secure_connections) s->expected &= (uint8_t)~SMP_DIST_ENC;

    s->state    = LEPAIR_KEYS;
    s->deadline = now + LEPAIR_TIMEOUT;

    // The keys that came before this event, in their order.
    uint8_t early = s->early_count;

    s->early_count = 0;

    for(uint8_t i = 0; i < early && s->state == LEPAIR_KEYS; i++)
        lepair_receive(s, now, s->early[i], s->early_length[i]);

    if(s->state == LEPAIR_KEYS) finish_if_done(s);
}

void lepair_tick(lepair *s, uint64_t now)
{
    s->now = now;

    // After a timeout no command is sent on the channel (3.4).
    if(lepair_active(s) && now >= s->deadline) end(s, LEPAIR_FAILED_TIMEOUT);
}

void lepair_cancel(lepair *s, uint8_t reason)
{
    if(lepair_active(s)) fail(s, reason);
}