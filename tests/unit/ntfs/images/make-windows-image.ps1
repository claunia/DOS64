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
#
# Makes the NTFS volume of windows.img.xz on Windows 11 (run elevated, as attaching a VHD needs it): a fixed VHD of
# 20 MB that diskpart partitions and formats, with Windows' short names turned on, and files written by Windows
# itself: long and Greek names, a folder NTFS compresses, compact files (LZX and XPRESS4K), a sparse file, a named
# stream, a hard link, a hidden file, and symbolic links and a junction (relative, absolute, broken, looping). The
# VHD is detached at the end. On the host, its partition becomes the image:
#
#     dd if=small.vhd of=windows.img bs=512 skip=128 count=38784 && xz -9e windows.img
#
# Usage: powershell -NoProfile -ExecutionPolicy Bypass -File make-windows-image.ps1 -Work <an empty folder>

param([string]$Work)
$ErrorActionPreference = 'Continue'
$vhd = Join-Path $Work 'small.vhd'; $m = Join-Path $Work 's1'
New-Item -ItemType Directory -Force $m | Out-Null
@"
create vdisk file="$vhd" maximum=20 type=fixed
select vdisk file="$vhd"
attach vdisk
convert mbr
create partition primary
format fs=ntfs label="WINSMALL" quick
assign mount="$m"
"@ | Set-Content -Encoding ASCII (Join-Path $Work 'dps.txt')
diskpart /s (Join-Path $Work 'dps.txt') | Select-String 'successfully|error' 
fsutil 8dot3name set "$m\" 0 | Out-Null
fsutil 8dot3name query "$m\" | Select-String 'volume state'
function Text([string]$seed, [int]$lines) {
    $sb = New-Object System.Text.StringBuilder
    for ($i = 0; $i -lt $lines; $i++) {
        [void]$sb.Append(("{0} line {1:D6} of a file Windows wrote.`r`n" -f $seed, $i))
    }
    return [System.Text.Encoding]::ASCII.GetBytes($sb.ToString())
}
function Put([string]$path, [byte[]]$bytes) {
    $d = Split-Path $path; if (-not (Test-Path -LiteralPath $d)) { New-Item -ItemType Directory -Force $d | Out-Null }
    [System.IO.File]::WriteAllBytes($path, $bytes)
}
Put "$m\README.TXT" (Text 'readme' 40)
Put "$m\Letter to the editor.txt" (Text 'letter' 5)
foreach ($i in 1..6) { Put ("$m\Similar\Long File Name {0}.txt" -f $i) (Text "similar$i" 2) }
Put "$m\Ελληνικά.txt" (Text 'greek' 3)
Put "$m\Deep\Level one\Level two\Level three\leaf.txt" (Text 'leaf' 4)
New-Item -ItemType Directory -Force "$m\Compressed" | Out-Null
compact /c "$m\Compressed" | Out-Null
Put "$m\Compressed\text.txt" (Text 'ctext' 3000)
Put "$m\WOF\lzx.txt" (Text 'woflzx' 3000); compact /c /exe:lzx "$m\WOF\lzx.txt" | Out-Null
Put "$m\WOF\xpress4k.txt" (Text 'wofx4' 3000); compact /c /exe:xpress4k "$m\WOF\xpress4k.txt" | Out-Null
New-Item -ItemType Directory -Force "$m\Sparse" | Out-Null
$f = "$m\Sparse\holes.bin"; [System.IO.File]::WriteAllBytes($f, (New-Object byte[] 0))
fsutil sparse setflag $f | Out-Null; fsutil file seteof $f 1048576 | Out-Null
$s = [System.IO.File]::Open($f, 'Open', 'ReadWrite')
foreach ($o in 0, 524288) { $s.Seek($o, 'Begin') | Out-Null; $b = Text "sparse$o" 10; $s.Write($b, 0, $b.Length) }
$s.Close()
Put "$m\Streams\streams.txt" (Text 'main' 4)
Set-Content -LiteralPath "$m\Streams\streams.txt" -Stream 'extra' -Value 'not the data'
Put "$m\Links\target.txt" (Text 'target' 7)
fsutil hardlink create "$m\Links\hard link.txt" "$m\Links\target.txt" | Out-Null
cmd /c mklink "$m\Links\relative.txt" "target.txt"
cmd /c mklink /D "$m\Links\up dir" "..\Similar"
cmd /c mklink "$m\Links\absolute.txt" "C:\README.TXT"
cmd /c mklink /J "$m\Links\root junction" "C:\Deep"
cmd /c mklink "$m\Links\broken.txt" "nothing.txt"
cmd /c mklink "$m\Links\loop" "loop"
Put "$m\Hidden.txt" (Text 'hidden' 2); attrib +h "$m\Hidden.txt"
(Get-Item -LiteralPath "$m\README.TXT").LastWriteTimeUtc = [datetime]::new(2023, 7, 15, 11, 45, 30, [DateTimeKind]::Utc)
chcp 65001 | Out-Null
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
cmd /c "dir /x /a /s `"$m`"" | Out-File -Encoding utf8 (Join-Path $Work 'DIRS.TXT')
"select vdisk file=`"$vhd`"`ndetach vdisk" | Set-Content -Encoding ASCII (Join-Path $Work 'dps2.txt')
diskpart /s (Join-Path $Work 'dps2.txt') | Select-String 'detached'