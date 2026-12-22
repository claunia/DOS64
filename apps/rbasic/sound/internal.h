// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file internal.h
 * @brief What the files of RBASIC's sound part share: the queue's operations.
 */

#ifndef RBASIC_SOUND_INTERNAL_H
#define RBASIC_SOUND_INTERNAL_H

#include "sound/sound.h"

/** The notes, pauses and SOUNDs waiting in the queue: PLAY(n). */
int      rbsnd_waiting(const rbsnd_state *s);
/** Puts a note's, a pause's or a SOUND's entries in the queue, waiting while it is full. */
void     rbsnd_queue_item(rbsnd_state *s, const rbsnd_entry *e, size_t n);
/** The end of PLAY or SOUND: in the foreground, waits until the last item put is the next to sound. */
void     rbsnd_finish(rbsnd_state *s, bool queued);
/** A duration in seconds as ticks of the music clock, as QBasic counts them. */
uint32_t rbsnd_seconds_ticks(double seconds);

#endif