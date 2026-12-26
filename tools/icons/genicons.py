#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
This file is part of DOS64.
Copyright (c) 2026 Natalia Portillo.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <https://www.gnu.org/licenses/>.
"""
"""
genicons.py — Generates simple SVG icons for DOS64 applications (D344).

Each icon is a 32x32 SVG with a coloured rounded rectangle background
and a simple white glyph representing the application's purpose.
"""

import os
import sys

# Icon definitions: name -> (background_color, glyph_svg)
# The glyph is drawn in a 32x32 viewbox with white fill.

ICONS = {
    # Disk utilities
    'format': ('#4a90d9', '<rect x="8" y="8" width="16" height="16" rx="2" fill="white"/><rect x="12" y="12" width="8" height="8" fill="#4a90d9"/>'),
    'fdisk': ('#4a90d9', '<rect x="6" y="10" width="20" height="4" fill="white"/><rect x="6" y="18" width="20" height="4" fill="white"/><rect x="14" y="6" width="4" height="20" fill="white"/>'),
    'chkdsk': ('#4a90d9', '<circle cx="16" cy="16" r="10" fill="none" stroke="white" stroke-width="3"/><path d="M12 16 L15 19 L20 13" stroke="white" stroke-width="2" fill="none"/>'),
    'scandisk': ('#4a90d9', '<circle cx="16" cy="16" r="10" fill="none" stroke="white" stroke-width="3"/><path d="M12 16 L15 19 L20 13" stroke="white" stroke-width="2" fill="none"/><circle cx="16" cy="16" r="3" fill="white"/>'),
    'label': ('#4a90d9', '<rect x="6" y="12" width="20" height="8" rx="1" fill="white"/><rect x="10" y="14" width="12" height="4" fill="#4a90d9"/>'),
    'sys': ('#4a90d9', '<rect x="8" y="6" width="16" height="20" rx="2" fill="white"/><rect x="12" y="10" width="8" height="2" fill="#4a90d9"/><rect x="12" y="14" width="8" height="2" fill="#4a90d9"/><rect x="12" y="18" width="8" height="2" fill="#4a90d9"/>'),
    'mirror': ('#4a90d9', '<rect x="6" y="6" width="20" height="20" rx="2" fill="none" stroke="white" stroke-width="2"/><rect x="10" y="10" width="12" height="12" fill="white"/>'),
    'unformat': ('#4a90d9', '<rect x="8" y="8" width="16" height="16" rx="2" fill="white"/><path d="M12 20 L20 12 M16 12 L20 12 L20 16" stroke="#4a90d9" stroke-width="2" fill="none"/>'),
    'undelete': ('#4a90d9', '<rect x="8" y="8" width="16" height="16" rx="2" fill="white"/><path d="M12 12 L20 20 M20 12 L12 20" stroke="#4a90d9" stroke-width="2"/><circle cx="16" cy="16" r="10" fill="none" stroke="white" stroke-width="2"/>'),

    # File utilities
    'xcopy': ('#50c878', '<rect x="6" y="6" width="12" height="12" rx="1" fill="white"/><rect x="14" y="14" width="12" height="12" rx="1" fill="white"/><path d="M14 10 L18 10 M16 8 L16 12" stroke="#50c878" stroke-width="2"/>'),
    'deltree': ('#50c878', '<path d="M16 6 L26 16 L22 16 L22 26 L10 26 L10 16 L6 16 Z" fill="white"/><rect x="14" y="18" width="4" height="8" fill="#50c878"/>'),
    'replace': ('#50c878', '<rect x="6" y="6" width="12" height="12" rx="1" fill="white"/><rect x="14" y="14" width="12" height="12" rx="1" fill="none" stroke="white" stroke-width="2"/><path d="M18 10 L22 14 M22 10 L18 14" stroke="white" stroke-width="2"/>'),
    'attrib': ('#50c878', '<rect x="8" y="6" width="16" height="20" rx="1" fill="white"/><rect x="11" y="10" width="2" height="12" fill="#50c878"/><rect x="15" y="10" width="2" height="12" fill="#50c878"/><rect x="19" y="10" width="2" height="12" fill="#50c878"/>'),
    'fc': ('#50c878', '<rect x="6" y="8" width="10" height="16" rx="1" fill="white"/><rect x="16" y="8" width="10" height="16" rx="1" fill="none" stroke="white" stroke-width="2"/><path d="M12 14 L16 14 M12 18 L16 18" stroke="white" stroke-width="2"/>'),
    'sort': ('#50c878', '<rect x="8" y="6" width="2" height="20" fill="white"/><rect x="12" y="10" width="2" height="16" fill="white"/><rect x="16" y="14" width="2" height="12" fill="white"/><rect x="20" y="18" width="2" height="8" fill="white"/>'),
    'find': ('#50c878', '<circle cx="14" cy="14" r="8" fill="none" stroke="white" stroke-width="3"/><line x1="20" y1="20" x2="26" y2="26" stroke="white" stroke-width="3"/>'),
    'more': ('#50c878', '<rect x="6" y="8" width="20" height="16" rx="1" fill="white"/><rect x="9" y="12" width="14" height="2" fill="#50c878"/><rect x="9" y="16" width="14" height="2" fill="#50c878"/><rect x="9" y="20" width="10" height="2" fill="#50c878"/>'),
    'touch': ('#50c878', '<rect x="8" y="6" width="16" height="20" rx="1" fill="white"/><circle cx="16" cy="16" r="4" fill="#50c878"/>'),

    # Text utilities
    'edit': ('#e67e22', '<rect x="6" y="6" width="20" height="20" rx="1" fill="white"/><rect x="9" y="10" width="14" height="2" fill="#e67e22"/><rect x="9" y="14" width="14" height="2" fill="#e67e22"/><rect x="9" y="18" width="10" height="2" fill="#e67e22"/><rect x="20" y="20" width="4" height="4" fill="#e67e22"/>'),
    'edlin': ('#e67e22', '<rect x="6" y="6" width="20" height="20" rx="1" fill="white"/><rect x="9" y="10" width="14" height="2" fill="#e67e22"/><rect x="9" y="14" width="10" height="2" fill="#e67e22"/>'),
    'debug': ('#e67e22', '<rect x="6" y="6" width="20" height="20" rx="1" fill="#2c3e50"/><text x="16" y="22" font-family="monospace" font-size="12" fill="white" text-anchor="middle">D</text>'),
    'help': ('#e67e22', '<circle cx="16" cy="16" r="12" fill="white"/><text x="16" y="22" font-family="serif" font-size="16" font-weight="bold" fill="#e67e22" text-anchor="middle">?</text>'),

    # System utilities
    'mem': ('#9b59b6', '<rect x="6" y="10" width="20" height="12" rx="1" fill="white"/><rect x="8" y="12" width="2" height="8" fill="#9b59b6"/><rect x="12" y="12" width="2" height="8" fill="#9b59b6"/><rect x="16" y="12" width="2" height="8" fill="#9b59b6"/><rect x="20" y="12" width="2" height="8" fill="#9b59b6"/>'),
    'mode': ('#9b59b6', '<rect x="4" y="8" width="24" height="16" rx="2" fill="white"/><rect x="7" y="11" width="18" height="10" fill="#9b59b6"/>'),
    'sysinfo': ('#9b59b6', '<rect x="6" y="6" width="20" height="20" rx="2" fill="white"/><circle cx="12" cy="12" r="3" fill="#9b59b6"/><circle cx="20" cy="12" r="3" fill="#9b59b6"/><circle cx="12" cy="20" r="3" fill="#9b59b6"/><circle cx="20" cy="20" r="3" fill="#9b59b6"/>'),
    'smartdrv': ('#9b59b6', '<rect x="6" y="10" width="20" height="12" rx="1" fill="white"/><path d="M10 16 L14 12 L18 16 L22 12" stroke="#9b59b6" stroke-width="2" fill="none"/>'),
    'subst': ('#9b59b6', '<rect x="6" y="6" width="12" height="12" rx="1" fill="white"/><rect x="14" y="14" width="12" height="12" rx="1" fill="none" stroke="white" stroke-width="2"/><path d="M14 10 L18 10" stroke="white" stroke-width="2"/>'),
    'join': ('#9b59b6', '<rect x="6" y="6" width="12" height="12" rx="1" fill="white"/><rect x="14" y="14" width="12" height="12" rx="1" fill="white"/>'),
    'assign': ('#9b59b6', '<text x="10" y="22" font-family="monospace" font-size="14" font-weight="bold" fill="white">A</text><path d="M16 16 L22 16 M19 13 L22 16 L19 19" stroke="white" stroke-width="2" fill="none"/><text x="24" y="22" font-family="monospace" font-size="14" font-weight="bold" fill="white">B</text>'),

    # Network
    'net': ('#e74c3c', '<circle cx="10" cy="16" r="5" fill="white"/><circle cx="22" cy="16" r="5" fill="white"/><line x1="13" y1="16" x2="19" y2="16" stroke="white" stroke-width="2"/>'),
    'ping': ('#e74c3c', '<circle cx="16" cy="16" r="10" fill="none" stroke="white" stroke-width="2"/><circle cx="16" cy="16" r="5" fill="none" stroke="white" stroke-width="2"/><circle cx="16" cy="16" r="2" fill="white"/>'),
    'ipconfig': ('#e74c3c', '<rect x="6" y="8" width="20" height="16" rx="1" fill="white"/><rect x="9" y="12" width="14" height="2" fill="#e74c3c"/><rect x="9" y="16" width="10" height="2" fill="#e74c3c"/>'),
    'ftp': ('#e74c3c', '<rect x="6" y="10" width="20" height="12" rx="1" fill="white"/><path d="M10 16 L22 16 M18 12 L22 16 L18 20" stroke="#e74c3c" stroke-width="2" fill="none"/>'),
    'telnet': ('#e74c3c', '<rect x="4" y="8" width="24" height="16" rx="2" fill="#2c3e50"/><rect x="7" y="11" width="18" height="10" fill="white"/><rect x="9" y="13" width="2" height="6" fill="#e74c3c"/>'),
    'wget': ('#e74c3c', '<circle cx="16" cy="10" r="6" fill="none" stroke="white" stroke-width="2"/><path d="M16 16 L16 26 M12 22 L16 26 L20 22" stroke="white" stroke-width="2" fill="none"/>'),
    'server': ('#e74c3c', '<rect x="8" y="6" width="16" height="8" rx="1" fill="white"/><rect x="8" y="18" width="16" height="8" rx="1" fill="white"/><circle cx="12" cy="10" r="1.5" fill="#e74c3c"/><circle cx="12" cy="22" r="1.5" fill="#e74c3c"/>'),

    # Audio
    'mixer': ('#f39c12', '<rect x="6" y="6" width="4" height="20" rx="1" fill="white"/><rect x="14" y="6" width="4" height="20" rx="1" fill="white"/><rect x="22" y="6" width="4" height="20" rx="1" fill="white"/><rect x="7" y="14" width="2" height="4" fill="#f39c12"/><rect x="15" y="10" width="2" height="4" fill="#f39c12"/><rect x="23" y="18" width="2" height="4" fill="#f39c12"/>'),

    # Development
    'make': ('#34495e', '<rect x="6" y="6" width="20" height="20" rx="1" fill="white"/><path d="M10 12 L14 16 L10 20 M18 12 L22 16 L18 20" stroke="#34495e" stroke-width="2" fill="none"/>'),
    'nasm': ('#34495e', '<rect x="6" y="6" width="20" height="20" rx="1" fill="#2c3e50"/><text x="16" y="22" font-family="monospace" font-size="10" fill="white" text-anchor="middle">ASM</text>'),
    'cmake': ('#34495e', '<rect x="6" y="6" width="20" height="20" rx="1" fill="white"/><text x="16" y="21" font-family="sans-serif" font-size="8" font-weight="bold" fill="#34495e" text-anchor="middle">CMake</text>'),
    'ninja': ('#34495e', '<rect x="6" y="6" width="20" height="20" rx="1" fill="#2c3e50"/><path d="M10 20 L14 12 L18 20 M12 16 L16 16" stroke="white" stroke-width="2" fill="none"/>'),

    # Sapphire
    'sapphire': ('#1abc9c', '<rect x="6" y="6" width="20" height="20" rx="4" fill="white"/><polygon points="16,10 22,16 16,22 10,16" fill="#1abc9c"/>'),
    'maxview': ('#1abc9c', '<rect x="4" y="6" width="24" height="20" rx="2" fill="white"/><rect x="4" y="6" width="24" height="5" fill="#1abc9c"/><rect x="7" y="14" width="8" height="8" fill="#1abc9c"/><rect x="17" y="14" width="8" height="8" fill="#1abc9c"/>'),
    'calc': ('#1abc9c', '<rect x="8" y="4" width="16" height="24" rx="2" fill="white"/><rect x="10" y="7" width="12" height="4" fill="#1abc9c"/><circle cx="12" cy="15" r="1.5" fill="#1abc9c"/><circle cx="16" cy="15" r="1.5" fill="#1abc9c"/><circle cx="20" cy="15" r="1.5" fill="#1abc9c"/><circle cx="12" cy="19" r="1.5" fill="#1abc9c"/><circle cx="16" cy="19" r="1.5" fill="#1abc9c"/><circle cx="20" cy="19" r="1.5" fill="#1abc9c"/><circle cx="12" cy="23" r="1.5" fill="#1abc9c"/><circle cx="16" cy="23" r="1.5" fill="#1abc9c"/><circle cx="20" cy="23" r="1.5" fill="#1abc9c"/>'),
    'clock': ('#1abc9c', '<circle cx="16" cy="16" r="12" fill="white"/><circle cx="16" cy="16" r="10" fill="none" stroke="#1abc9c" stroke-width="1"/><line x1="16" y1="16" x2="16" y2="9" stroke="#1abc9c" stroke-width="2"/><line x1="16" y1="16" x2="21" y2="16" stroke="#1abc9c" stroke-width="2"/>'),

    # Shell
    'command': ('#2c3e50', '<rect x="4" y="6" width="24" height="20" rx="2" fill="#1a1a2e"/><rect x="7" y="10" width="8" height="2" fill="#50c878"/><rect x="7" y="14" width="12" height="2" fill="#50c878"/><rect x="7" y="18" width="6" height="2" fill="#50c878"/><rect x="7" y="22" width="4" height="2" fill="#50c878"/>'),

    # Compression
    'gzip': ('#95a5a6', '<rect x="8" y="6" width="16" height="20" rx="2" fill="white"/><path d="M12 10 L20 10 M12 14 L20 14 M12 18 L16 18" stroke="#95a5a6" stroke-width="2"/><rect x="18" y="20" width="4" height="4" fill="#95a5a6"/>'),
    'bzip2': ('#95a5a6', '<rect x="8" y="6" width="16" height="20" rx="2" fill="white"/><text x="16" y="20" font-family="sans-serif" font-size="8" font-weight="bold" fill="#95a5a6" text-anchor="middle">BZ2</text>'),
    'zstd': ('#95a5a6', '<rect x="8" y="6" width="16" height="20" rx="2" fill="white"/><text x="16" y="20" font-family="sans-serif" font-size="8" font-weight="bold" fill="#95a5a6" text-anchor="middle">ZSTD</text>'),

    # Default fallback
    'default': ('#7f8c8d', '<rect x="8" y="6" width="16" height="20" rx="2" fill="white"/><rect x="11" y="10" width="10" height="2" fill="#7f8c8d"/><rect x="11" y="14" width="10" height="2" fill="#7f8c8d"/><rect x="11" y="18" width="6" height="2" fill="#7f8c8d"/>'),
}

SVG_TEMPLATE = '''<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32" viewBox="0 0 32 32">
  <rect x="2" y="2" width="28" height="28" rx="6" fill="{bg}"/>
  {glyph}
</svg>
'''


def generate_icon(name, output_dir):
    """Generates an SVG icon for the given application name."""
    # Look up the icon definition, falling back to default
    bg, glyph = ICONS.get(name.lower(), ICONS['default'])

    svg = SVG_TEMPLATE.format(bg=bg, glyph=glyph)

    path = os.path.join(output_dir, f'{name}.svg')
    with open(path, 'w') as f:
        f.write(svg)

    return path


def main():
    output_dir = sys.argv[1] if len(sys.argv) > 1 else '.'
    names = sys.argv[2:] if len(sys.argv) > 2 else list(ICONS.keys())

    os.makedirs(output_dir, exist_ok=True)

    for name in names:
        path = generate_icon(name, output_dir)
        print(f'  {path}')


if __name__ == '__main__':
    main()
