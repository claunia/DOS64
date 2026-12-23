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
 * @file leresp.c
 * @brief LE pairing through SMP as the peripheral (D387): the Pairing Request answered, LE legacy pairing and LE Secure
 * Connections from the responder's side, the controller's LTK request, and the keys distributed both ways.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H, 2.3 to 2.4 and 3. Every value is kept as SMP
 * sends it, least significant byte first; smpcrypto.c's functions turn them round as they need. Where the specification
 * names the initiator A and the responder B, A is the central that sent the Pairing Request and B is DOS64.
 */

#include "leresp.h"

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

static bool all_zero(const uint8_t *a, size_t length)
{
    uint8_t any = 0;

    for(size_t i = 0; i < length; i++) any |= a[i];

    return !any;
}

/** Keeps a key's @p size least significant bytes, as the key size negotiated asks (2.3.4). */
static void mask(uint8_t key[16], uint8_t size)
{
    for(int i = size; i < 16; i++) key[i] = 0;
}

static void send(leresp *s, const smp_packet *p)
{
    uint8_t pdu[SMP_PACKET_MAX];
    size_t  length = smp_build(p, pdu, sizeof(pdu));

    // The timer starts again with each command sent (3.4).
    s->deadline = s->now + LEPAIR_TIMEOUT;

    if(length) s->ops->send(s->context, pdu, length);
}

static void send_value(leresp *s, uint8_t code, const uint8_t value[16])
{
    smp_packet p = {.code = code};

    copy(p.value, value, 16);
    send(s, &p);
}

/** Forgets what a session computed. */
static void forget(leresp *s)
{
    zero(s->private_key, sizeof(s->private_key));
    zero(s->dhkey, sizeof(s->dhkey));
    zero(s->tk, sizeof(s->tk));
    zero(s->mac_key, sizeof(s->mac_key));
    zero(s->key, sizeof(s->key));
    zero(s->early, sizeof(s->early));
    zero(s->local_nonce, sizeof(s->local_nonce));
}

static void end(leresp *s, uint32_t value)
{
    s->state = LERESP_FAILED;
    forget(s);
    s->ops->event(s->context, LEPAIR_EVENT_FAILED, value);
}

/** Fails the pairing, telling the initiator with Pairing Failed. */
static void fail(leresp *s, uint8_t reason)
{
    smp_packet p = {.code = SMP_PAIRING_FAILED, .reason = reason};

    send(s, &p);
    end(s, reason);
}

static void random_fill(leresp *s, void *out, size_t length) { s->ops->random(s->context, out, length); }

static uint32_t random_passkey(leresp *s)
{
    uint8_t b[4];

    random_fill(s, b, 4);
    return ((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24) % 1000000;
}

static bool passkey_method(smp_method m)
{
    return m == SMP_METHOD_PASSKEY_INITIATOR_INPUTS || m == SMP_METHOD_PASSKEY_RESPONDER_INPUTS ||
           m == SMP_METHOD_PASSKEY_BOTH_INPUT;
}

// ----- LE legacy pairing (2.3.5.5)

/** The initiator's Mconfirm is known, and TK: DOS64's Sconfirm = c1(TK, Srand, ...). */
static void legacy_confirm(leresp *s)
{
    uint8_t confirm[16];

    random_fill(s, s->local_nonce, 16);

    if(!smp_c1(s->tk, s->local_nonce, s->preq, s->pres, s->iat, s->ia, s->rat, s->ra, confirm))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    s->state = LERESP_RANDOM;
    send_value(s, SMP_PAIRING_CONFIRM, confirm);
}

/** Mrand came: Mconfirm checked, Srand sent, and the STK = s1(TK, Srand, Mrand) kept for the LTK request. */
static void legacy_random(leresp *s)
{
    uint8_t expected[16];

    if(!smp_c1(s->tk, s->peer_nonce, s->preq, s->pres, s->iat, s->ia, s->rat, s->ra, expected) ||
       !same(expected, s->peer_confirm, 16))
    {
        fail(s, SMP_ERR_CONFIRM_VALUE_FAILED);
        return;
    }

    if(!smp_s1(s->tk, s->local_nonce, s->peer_nonce, s->key))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    mask(s->key, s->pairing.key_size);
    s->state = LERESP_ENCRYPTING;
    send_value(s, SMP_PAIRING_RANDOM, s->local_nonce);
}

// ----- LE Secure Connections (2.3.5.6)

/** DOS64's confirm value: Cb = f4(PKbx, PKax, Nb, z), z 0 or Passkey Entry's bit of the round. */
static void sc_confirm(leresp *s, uint8_t z)
{
    uint8_t confirm[16];

    random_fill(s, s->local_nonce, 16);

    if(!smp_f4(s->public_key, s->peer_key, s->local_nonce, z, confirm))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    s->state = LERESP_RANDOM;
    send_value(s, SMP_PAIRING_CONFIRM, confirm);
}

static uint8_t passkey_bit(const leresp *s) { return (uint8_t)(0x80 | ((s->passkey >> s->round) & 1)); }

/** The initiator's confirm value of a round of Passkey Entry, with the passkey known: DOS64's own sent. */
static void passkey_confirm(leresp *s) { sc_confirm(s, passkey_bit(s)); }

/** Ea checked against f6(MacKey, Na, Nb, rb, IOcapA, A, B), then Eb = f6(MacKey, Nb, Na, ra, IOcapB, B, A) sent. */
static void dhkey_checks(leresp *s)
{
    uint8_t r[16] = {0}, expected[16];

    if(passkey_method(s->pairing.method)) smp_passkey_value(s->passkey, r);

    if(!smp_f5(s->dhkey, s->peer_nonce, s->local_nonce, s->iat, s->ia, s->rat, s->ra, s->mac_key, s->key) ||
       !smp_f6(s->mac_key, s->peer_nonce, s->local_nonce, r, s->preq + 1, s->iat, s->ia, s->rat, s->ra, expected))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    if(!same(expected, s->peer_check, 16))
    {
        fail(s, SMP_ERR_DHKEY_CHECK_FAILED);
        return;
    }

    if(!smp_f6(s->mac_key, s->local_nonce, s->peer_nonce, r, s->pres + 1, s->rat, s->ra, s->iat, s->ia, expected))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    mask(s->key, s->pairing.key_size);
    s->state = LERESP_ENCRYPTING;
    send_value(s, SMP_PAIRING_DHKEY_CHECK, expected);
}

/** Na came: checked against the round's confirm for Passkey Entry, Nb sent, and the next step. */
static void sc_random(leresp *s)
{
    if(passkey_method(s->pairing.method))
    {
        uint8_t expected[16];

        // Cai = f4(PKax, PKbx, Nai, rai).
        if(!smp_f4(s->peer_key, s->public_key, s->peer_nonce, passkey_bit(s), expected) ||
           !same(expected, s->peer_confirm, 16))
        {
            fail(s, SMP_ERR_CONFIRM_VALUE_FAILED);
            return;
        }

        send_value(s, SMP_PAIRING_RANDOM, s->local_nonce);

        // Twenty rounds, a bit of the passkey each; the last nonces are Na and Nb.
        s->state = ++s->round < 20 ? LERESP_CONFIRM : LERESP_DHKEY_CHECK;
        return;
    }

    send_value(s, SMP_PAIRING_RANDOM, s->local_nonce);

    if(s->pairing.method == SMP_METHOD_NUMERIC_COMPARISON)
    {
        uint32_t number;

        // Vb = g2(PKax, PKbx, Na, Nb), the same number the initiator shows.
        if(!smp_g2(s->peer_key, s->public_key, s->peer_nonce, s->local_nonce, &number))
        {
            fail(s, SMP_ERR_UNSPECIFIED);
            return;
        }

        s->state = LERESP_USER_CONFIRM;
        s->ops->event(s->context, LEPAIR_EVENT_COMPARE, number % 1000000);
        return;
    }

    s->state = LERESP_DHKEY_CHECK;
}

/** The public keys exchanged, or legacy pairing's features: what the user does, and who sends the next confirm. */
static void authenticate(leresp *s)
{
    switch(s->pairing.method)
    {
        case SMP_METHOD_PASSKEY_INITIATOR_INPUTS:
            // DOS64 shows the passkey; the initiator's user types it.
            s->passkey = random_passkey(s);
            s->ops->event(s->context, LEPAIR_EVENT_DISPLAY, s->passkey);
            s->round = 0;
            zero(s->tk, 16);
            smp_passkey_value(s->passkey, s->tk);
            s->state = LERESP_CONFIRM;
            break;
        case SMP_METHOD_PASSKEY_RESPONDER_INPUTS:
        case SMP_METHOD_PASSKEY_BOTH_INPUT:
            s->round = 0;
            s->state = LERESP_USER_PASSKEY;
            s->ops->event(s->context, LEPAIR_EVENT_ENTER, 0);
            break;
        default:
            // Just Works and Numeric Comparison: with Secure Connections the responder's confirm value comes first;
            // legacy pairing waits for the initiator's, TK 0.
            zero(s->tk, 16);

            if(s->pairing.secure_connections)
                sc_confirm(s, 0);
            else
                s->state = LERESP_CONFIRM;

            break;
    }
}

static void public_key(leresp *s, const smp_packet *p)
{
    copy(s->peer_key, p->public_key, SMP_PUBLIC_SIZE);

    if(!smp_p256_generate(s->ops->random, s->context, s->private_key, s->public_key))
    {
        fail(s, SMP_ERR_UNSPECIFIED);
        return;
    }

    // A point off the curve, or DOS64's own key sent back, fails the pairing (2.3.5.6.1).
    if(!smp_p256_valid(s->peer_key) || smp_p256_reflected(s->public_key, s->peer_key) ||
       !smp_p256_dhkey(s->private_key, s->peer_key, s->ops->random, s->context, s->dhkey))
    {
        fail(s, SMP_ERR_DHKEY_CHECK_FAILED);
        return;
    }

    smp_packet key = {.code = SMP_PAIRING_PUBLIC_KEY};

    copy(key.public_key, s->public_key, SMP_PUBLIC_SIZE);
    send(s, &key);
    authenticate(s);
}

/** The passkey is known: a confirm value that came while the user typed it is answered. */
static void passkey_known(leresp *s)
{
    zero(s->tk, 16);
    smp_passkey_value(s->passkey, s->tk);
    s->state = LERESP_CONFIRM;

    if(!s->have_confirm) return;

    s->have_confirm = false;

    if(s->pairing.secure_connections)
        passkey_confirm(s);
    else
        legacy_confirm(s);
}

// ----- Keys distributed (3.6)

/** DOS64's keys, as the initiator asked: sent first, the responder's, once the link is encrypted. */
static void distribute(leresp *s)
{
    smp_packet p;

    // Legacy pairing's LTK, which the initiator encrypts with when DOS64 is its peripheral, is kept in the bond.
    if(s->pairing.resp_dist & SMP_DIST_ENC && !s->pairing.secure_connections)
    {
        p = (smp_packet){.code = SMP_ENCRYPTION_INFO};
        random_fill(s, p.value, 16);
        mask(p.value, s->pairing.key_size);
        copy(s->bond.ltk, p.value, 16);
        send(s, &p);
        p = (smp_packet){.code = SMP_CENTRAL_ID};
        random_fill(s, &p.central_id.ediv, 2);
        random_fill(s, p.central_id.rand, 8);
        s->bond.ediv = p.central_id.ediv;
        copy(s->bond.rand, p.central_id.rand, 8);
        s->bond.keys |= BT_BOND_LTK;
        s->bond.ltk_flags |= BT_LTK_PERIPHERAL;
        send(s, &p);
    }

    // DOS64's address is its public one, which it never hides: its IRK is a random one, its identity that address.
    if(s->pairing.resp_dist & SMP_DIST_ID)
    {
        p = (smp_packet){.code = SMP_IDENTITY_INFO};
        random_fill(s, p.value, 16);
        send(s, &p);
        p                 = (smp_packet){.code = SMP_IDENTITY_ADDRESS};
        p.identity.random = s->rat;
        copy(p.identity.address, s->ra, 6);
        send(s, &p);
    }

    if(s->pairing.resp_dist & SMP_DIST_SIGN)
    {
        p = (smp_packet){.code = SMP_SIGNING_INFO};
        random_fill(s, p.value, 16);
        send(s, &p);
    }
}

static void finish_if_done(leresp *s)
{
    if(s->expected) return;

    s->state = LERESP_DONE;
    forget(s);
    s->ops->event(s->context, LEPAIR_EVENT_DONE, 0);
}

static void key_received(leresp *s, const smp_packet *p)
{
    switch(p->code)
    {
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
        case SMP_ENCRYPTION_INFO:
            // Legacy pairing's LTK of the initiator, for when DOS64 is the central: one LTK is kept, DOS64's.
            if(!(s->expected & SMP_DIST_ENC)) break;

            return;
        case SMP_CENTRAL_ID:
            if(!(s->expected & SMP_DIST_ENC)) break;

            s->expected &= (uint8_t)~SMP_DIST_ENC;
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

void leresp_init(leresp *s, const lepair_ops *ops, void *context, const uint8_t ra[6], bool rat, const uint8_t ia[6],
                 bool iat)
{
    zero(s, sizeof(*s));
    s->ops     = ops;
    s->context = context;
    copy(s->ra, ra, 6);
    copy(s->ia, ia, 6);
    s->rat = rat;
    s->iat = iat;
}

void leresp_start(leresp *s, uint64_t now, const smp_features *own, const uint8_t *request, size_t length)
{
    smp_packet p;

    s->now = now;

    int r = smp_parse(request, length, &p);

    if(r == SMP_PARSE_IGNORE || (r == SMP_PARSE_OK && p.code != SMP_PAIRING_REQUEST)) return;

    s->state = LERESP_CONFIRM;  // Active, so that a failure is told.

    if(r != SMP_PARSE_OK)
    {
        fail(s, (uint8_t)r);
        return;
    }

    smp_features response = {
        .io        = own->io,
        .oob       = 0,
        .auth      = own->auth,
        .key_size  = own->key_size,
        .init_dist = (uint8_t)(p.features.init_dist & own->init_dist),
        .resp_dist = (uint8_t)(p.features.resp_dist & own->resp_dist),
    };

    copy(s->preq, request, 7);
    copy(s->pres,
         (const uint8_t[]){SMP_PAIRING_RESPONSE, response.io, response.oob, response.auth, response.key_size,
                           response.init_dist, response.resp_dist},
         7);

    r = smp_negotiate(&p.features, &response, SMP_KEY_SIZE_MIN, &s->pairing);

    if(r)
    {
        fail(s, (uint8_t)r);
        return;
    }

    // DOS64 has no out-of-band data, and gave the initiator none: OOB cannot be.
    if(s->pairing.method == SMP_METHOD_OOB)
    {
        fail(s, SMP_ERR_OOB_NOT_AVAILABLE);
        return;
    }

    smp_packet answer = {.code = SMP_PAIRING_RESPONSE, .features = response};

    send(s, &answer);

    if(s->pairing.secure_connections)
        s->state = LERESP_PUBLIC_KEY;
    else
        authenticate(s);
}

bool leresp_active(const leresp *s)
{ return s->state != LERESP_IDLE && s->state != LERESP_DONE && s->state != LERESP_FAILED; }

void leresp_receive(leresp *s, uint64_t now, const uint8_t *data, size_t length)
{
    smp_packet p;

    s->now = now;

    if(!leresp_active(s)) return;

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
        default:
            break;
    }

    switch(s->state)
    {
        case LERESP_PUBLIC_KEY:
            if(p.code == SMP_PAIRING_PUBLIC_KEY)
            {
                public_key(s, &p);
                return;
            }

            break;
        case LERESP_USER_PASSKEY:
            // The initiator's first confirm value, before the user has typed the passkey: kept.
            if(p.code == SMP_PAIRING_CONFIRM && !s->have_confirm)
            {
                copy(s->peer_confirm, p.value, 16);
                s->have_confirm = true;
                return;
            }

            break;
        case LERESP_CONFIRM:
            if(p.code == SMP_PAIRING_CONFIRM)
            {
                copy(s->peer_confirm, p.value, 16);

                if(!s->pairing.secure_connections)
                    legacy_confirm(s);
                else if(passkey_method(s->pairing.method))
                    passkey_confirm(s);
                else
                    break;

                return;
            }

            break;
        case LERESP_RANDOM:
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
        case LERESP_USER_CONFIRM:
            // The initiator's DHKey check, before the user has answered: kept, as Eb waits for the answer (2.3.5.6.5).
            if(p.code == SMP_PAIRING_DHKEY_CHECK && !s->have_check)
            {
                copy(s->peer_check, p.value, 16);
                s->have_check = true;
                return;
            }

            break;
        case LERESP_DHKEY_CHECK:
            if(p.code == SMP_PAIRING_DHKEY_CHECK)
            {
                copy(s->peer_check, p.value, 16);
                dhkey_checks(s);
                return;
            }

            break;
        case LERESP_KEYS:
            key_received(s, &p);
            return;
        case LERESP_ENCRYPTING:
            // A key the initiator sent once the link was encrypted, come before the controller's event says it is.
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

    // A command out of its place: a second Pairing Request, a Security Request, one too early.
    fail(s, SMP_ERR_UNSPECIFIED);
}

void leresp_confirm(leresp *s, uint64_t now, bool yes)
{
    s->now = now;

    if(s->state != LERESP_USER_CONFIRM) return;

    if(!yes)
    {
        fail(s, SMP_ERR_NUMERIC_COMPARISON_FAILED);
        return;
    }

    s->state = LERESP_DHKEY_CHECK;

    if(s->have_check)
    {
        s->have_check = false;
        dhkey_checks(s);
    }
}

void leresp_passkey(leresp *s, uint64_t now, uint32_t passkey)
{
    s->now = now;

    if(s->state != LERESP_USER_PASSKEY) return;

    if(passkey > 999999)
    {
        fail(s, SMP_ERR_PASSKEY_ENTRY_FAILED);
        return;
    }

    s->passkey = passkey;
    passkey_known(s);
}

bool leresp_ltk(leresp *s, uint64_t now, uint16_t ediv, const uint8_t rand[8], uint8_t ltk[16])
{
    s->now = now;

    if(s->state != LERESP_ENCRYPTING) return false;

    // The STK and Secure Connections' LTK are asked for with EDIV and Rand 0 (2.4.4.1).
    if(ediv || !all_zero(rand, 8))
    {
        end(s, LEPAIR_FAILED_ENCRYPTION | 0xFF);
        return false;
    }

    copy(ltk, s->key, 16);
    return true;
}

void leresp_encrypted(leresp *s, uint64_t now, uint8_t status, bool on)
{
    s->now = now;

    if(s->state != LERESP_ENCRYPTING) return;

    if(status || !on)
    {
        end(s, LEPAIR_FAILED_ENCRYPTION | (status ? status : 0xFF));
        return;
    }

    s->bond.key_size  = s->pairing.key_size;
    s->bond.ltk_flags = (uint8_t)((s->pairing.authenticated ? BT_LTK_AUTHENTICATED : 0) |
                                  (s->pairing.secure_connections ? BT_LTK_SECURE : 0));

    // Secure Connections' LTK is f5's, with EDIV and Rand 0, the same in both roles; legacy pairing's is DOS64's own,
    // distributed now, the STK forgotten.
    if(s->pairing.secure_connections)
    {
        copy(s->bond.ltk, s->key, 16);
        s->bond.ediv = 0;
        zero(s->bond.rand, 8);
        s->bond.keys |= BT_BOND_LTK;
    }

    distribute(s);

    // Over LE with Secure Connections, EncKey asks for nothing; LinkKey never asks for a command.
    s->expected = (uint8_t)(s->pairing.init_dist & (SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN));

    if(s->pairing.secure_connections) s->expected &= (uint8_t)~SMP_DIST_ENC;

    s->state    = LERESP_KEYS;
    s->deadline = now + LEPAIR_TIMEOUT;

    // The keys that came before this event, in their order.
    uint8_t early = s->early_count;

    s->early_count = 0;

    for(uint8_t i = 0; i < early && s->state == LERESP_KEYS; i++)
        leresp_receive(s, now, s->early[i], s->early_length[i]);

    if(s->state == LERESP_KEYS) finish_if_done(s);
}

void leresp_tick(leresp *s, uint64_t now)
{
    s->now = now;

    // After a timeout no command is sent on the channel (3.4).
    if(leresp_active(s) && now >= s->deadline) end(s, LEPAIR_FAILED_TIMEOUT);
}

void leresp_cancel(leresp *s, uint8_t reason)
{
    if(leresp_active(s)) fail(s, reason);
}