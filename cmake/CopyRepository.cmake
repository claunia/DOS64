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
# Copies the repository of DOS64's packages in FROM to TO, as the USB installer's \PACKAGES: the packages, their
# signatures, the index and its signature, SETUP.INI and its signature, and nothing else the build keeps there.
#
#   cmake -DFROM=<dir> -DTO=<dir> -P CopyRepository.cmake

file(GLOB files "${FROM}/*.PKG" "${FROM}/*.SIG" "${FROM}/INDEX.INI" "${FROM}/SETUP.INI")
file(MAKE_DIRECTORY "${TO}")
file(COPY ${files} DESTINATION "${TO}")