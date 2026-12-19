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
 * @file rxutil.h
 * @brief PC-DOS 7's REXX utilities, RXCHDIR to RXWRSCR, as Regina's built-in functions (D222).
 */

#ifndef DOS64_REXX_RXUTIL_H
#define DOS64_REXX_RXUTIL_H

streng *rx_chdir(tsd_t *TSD, cparamboxptr parms);
streng *rx_chdrv(tsd_t *TSD, cparamboxptr parms);
streng *rx_cls(tsd_t *TSD, cparamboxptr parms);
streng *rx_create(tsd_t *TSD, cparamboxptr parms);
streng *rx_crstat(tsd_t *TSD, cparamboxptr parms);
streng *rx_delete(tsd_t *TSD, cparamboxptr parms);
streng *rx_dinfo(tsd_t *TSD, cparamboxptr parms);
streng *rx_dosver(tsd_t *TSD, cparamboxptr parms);
streng *rx_finfo(tsd_t *TSD, cparamboxptr parms);
streng *rx_getdir(tsd_t *TSD, cparamboxptr parms);
streng *rx_getdrv(tsd_t *TSD, cparamboxptr parms);
streng *rx_getkey(tsd_t *TSD, cparamboxptr parms);
streng *rx_getmem(tsd_t *TSD, cparamboxptr parms);
streng *rx_getpos(tsd_t *TSD, cparamboxptr parms);
streng *rx_isdir(tsd_t *TSD, cparamboxptr parms);
streng *rx_mkdir(tsd_t *TSD, cparamboxptr parms);
streng *rx_netdrv(tsd_t *TSD, cparamboxptr parms);
streng *rx_qsys(tsd_t *TSD, cparamboxptr parms);
streng *rx_rmdir(tsd_t *TSD, cparamboxptr parms);
streng *rx_scrsiz(tsd_t *TSD, cparamboxptr parms);
streng *rx_setpos(tsd_t *TSD, cparamboxptr parms);
streng *rx_sleep(tsd_t *TSD, cparamboxptr parms);
streng *rx_wrscr(tsd_t *TSD, cparamboxptr parms);

#endif  // DOS64_REXX_RXUTIL_H