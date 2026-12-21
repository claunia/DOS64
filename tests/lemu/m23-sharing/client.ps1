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
# The Windows client of the M23 sharing scenario: maps DOS64's share SHARE through the tunnel to the VM's SERVER, and
# opens SHARE.TXT on it with Windows' share modes and byte-range locks, saying what each gave. Copy it to Windows and
# run it from the host, which maps the share in each run, as each SSH logon is a session of its own:
#
#   scp tests/lemu/m23-sharing/client.ps1 user@windows:
#   ssh user@windows "powershell -NoProfile -ExecutionPolicy Bypass -File client.ps1 -Mode try"
#
# try: opens the file for reading and writing, sharing both, reads ten bytes, locks byte 3 and byte 8, then opens it
# for its attributes alone. hold-none: opens it sharing nothing for -Seconds. hold-lock: opens it sharing both and
# locks bytes 0 to 4 for -Seconds.

param(
    [ValidateSet('try', 'hold-none', 'hold-lock')] [string] $Mode = 'try',
    [int] $Seconds = 60,
    [int] $Port = 4450,
    [string] $User = 'DOS64\dos64',
    [string] $Password = 'Dos64Test!'
)

$ErrorActionPreference = 'Stop'
New-SmbMapping -RemotePath \\127.0.0.1\SHARE -TcpPort $Port -UserName $User -Password $Password | Out-Null
$path = '\\127.0.0.1\SHARE\SHARE.TXT'

function Try-Step([string] $name, [scriptblock] $step) {
    try {
        $result = & $step
        Write-Output "${name}: ok $result"
    } catch {
        $e = $_.Exception
        while ($e.InnerException) { $e = $e.InnerException }
        Write-Output "${name}: $($e.GetType().Name): $($e.Message.Trim())"
    }
}

try {
    switch ($Mode) {
        'try' {
            $file = $null
            Try-Step 'open, sharing reading and writing' {
                $script:file = [IO.File]::Open($path, 'Open', 'ReadWrite', 'ReadWrite'); ''
            }
            if ($file) {
                Try-Step 'read 0-9' { $b = New-Object byte[] 10; $file.Position = 0; $file.Read($b, 0, 10) }
                Try-Step 'lock byte 3' { $file.Lock(3, 1); '' }
                Try-Step 'lock byte 8' { $file.Lock(8, 1); '' }
                $file.Close()
            }
            Try-Step 'attributes' { (Get-Item $path).Length }
        }
        'hold-none' {
            $file = [IO.File]::Open($path, 'Open', 'ReadWrite', 'None')
            Write-Output "holding SHARE.TXT, sharing nothing, for $Seconds s"
            Start-Sleep $Seconds
            $file.Close()
        }
        'hold-lock' {
            $file = [IO.File]::Open($path, 'Open', 'ReadWrite', 'ReadWrite')
            $file.Lock(0, 5)
            Write-Output "holding bytes 0 to 4 of SHARE.TXT locked for $Seconds s"
            Start-Sleep $Seconds
            $file.Close()
        }
    }
} finally {
    Remove-SmbMapping -RemotePath \\127.0.0.1\SHARE -Force -UpdateProfile -ErrorAction SilentlyContinue
}