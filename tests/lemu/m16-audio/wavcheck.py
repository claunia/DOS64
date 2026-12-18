#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Measures what a test VM played, from the WAV file QEMU's wav backend wrote (run-vm.sh's AUDIO): its format, then for
# each tenth of a second the frequency of its tone, from the zero crossings, and its peak on each channel.
# Usage: wavcheck.py [file.wav] (build/uefi-debug/lemu/audio.wav by default)

import struct
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "build/uefi-debug/lemu/audio.wav"
raw = open(path, "rb").read()

# QEMU fills in the header's sizes only when it closes the file: the data is taken to run to the end.
channels, rate = struct.unpack("<HI", raw[22:28])
bits = struct.unpack("<H", raw[34:36])[0]
data = raw[44:]
data = data[:len(data) - len(data) % (channels * bits // 8)]
samples = struct.unpack("<%dh" % (len(data) // 2), data)
print("%d Hz, %d channels, %d bits, %.2f s" % (rate, channels, bits, len(samples) / channels / rate))

tenth = rate // 10
for start in range(0, len(samples) // channels - tenth + 1, tenth):
    peaks, frequency = [], 0
    for c in range(channels):
        part = samples[start * channels + c:(start + tenth) * channels:channels]
        peaks.append(max(abs(v) for v in part))
        if c == 0:
            frequency = 10 * sum(1 for a, b in zip(part, part[1:]) if a < 0 <= b)
    if max(peaks) > 300:
        print("%5.1f s: %5d Hz, peaks %s" % (start / rate, frequency, " ".join("%5d" % p for p in peaks)))