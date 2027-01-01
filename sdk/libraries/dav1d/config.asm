; SPDX-License-Identifier: BSD-2-Clause
;
; This file is part of DOS64.
; Copyright (c) 2027 Natalia Portillo.
;
; Licensed under the terms of dav1d's license, as what it configures: see third_party/dav1d/COPYING.
;
; What dav1d's Meson build would give its assembly on DOS64, whose calling convention is Windows'.

%define private_prefix dav1d
%define ARCH_X86_64 1
%define ARCH_X86_32 0
%define PIC 1
%define FORCE_VEX_ENCODING 0
%define STACK_ALIGNMENT 16
