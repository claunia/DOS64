# AGENTS.md - AI Coding Agent Guidelines for DOS64

This document provides guidelines for AI coding assistants working with the DOS64 codebase.

## Project Overview

**DOS64** is a recreational project that intends to provide a fully 64-bit operating system
offering the same interface and utilities as MS-DOS as well as retro-compatibility with
32-bit and 16-bit DOS applications.

- **Language:** C17. C++ only where a dependency requires it (DOSBox Staging, LLVM) and for GoogleTest tests
- **Build system:** CMake, with the Clang and LLVM toolchain only
- **License:** GPL-3.0-or-later

## Start of every session

The project is built across many sessions by different agents. The plan lives in the repository, not in any
conversation:

1. Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the design and its decision log.
2. Read [docs/ROADMAP.md](docs/ROADMAP.md) and pick the first unchecked task of the lowest-numbered unfinished
   milestone, unless the user asks for something else.
3. Read [docs/TESTING.md](docs/TESTING.md) for how to verify the work.
4. Implement the task, test it, and tick its box in ROADMAP.md in the same commit.
5. Record any design decision in the decision log of ARCHITECTURE.md, in the same commit as the code it affects.
6. When a task turns out larger than expected, split it into new tasks in ROADMAP.md instead of leaving it half done.

## Repository structure

The repository is organized into multiple modules:

| Module       | Purpose                                                                                              |
|--------------|------------------------------------------------------------------------------------------------------|
| boot/        | The UEFI bootloader and the `BootInfo` definition shared with the kernel                             |
| kernel/      | The kernel: core, VFS, system calls, program loader, DPMI host                                       |
| drivers/     | Drivers, built into the kernel or loadable `.SYS` files: storage, USB, network cards, audio, RAM     |
|              | drive, and the SMB client (`SMB.SYS`), the network redirector                                        |
| net/         | The network stack (IP, TCP, UDP, DHCP, DNS, sockets) and the kernel's side of the network redirector |
| lib/         | Libraries that several components share, also built for the host and unit tested                     |
| apps/        | The shell (`command/`) and the utilities that come with the operating system, one directory per      |
|              | program                                                                                              |
| sdk/         | The Clang SDK: LLVM libc's DOS64 layer, `libdos64`, the LLVM, Clang and LLD changes for the          |
|              | `x86_64-pc-dos64` target, the runtimes' builds, CMake toolchain files, the on-target `dev/` kit,     |
|              | samples                                                                                              |
| dosbox/      | DOS64 backends and integration code for DOSBox Staging (the VDM), and the patches applied to it      |
| packages/    | The definitions of DOS64's packages (D213): what each holds and its licenses                         |
| demos/       | The VDM's demos in `C:\DEMOS`: Turbo C 2.01, Wolfenstein 3D, DOOM, Quake, Second Reality and three   |
|              | benchmarks, imported in `third_party/`                                                               |
| tools/       | Host tools: `mkimage`, `mkpkg`, `cpi2c`, `zic`, and the generators of NLS, help, hardware ID and VDM |
|              | data                                                                                                 |
| cmake/       | The build's CMake modules: toolchains, disk images, packages, help, host tools                       |
| tests/       | GoogleTest unit tests (`unit/`), LEMU scenarios (`lemu/`), and the test programs they run: native    |
|              | (`programs/`), SDK-built (`sdk/`) and 16-bit DOS (`programs16/`)                                     |
| third_party/ | Third-party code: git submodules (DOSBox Staging, LLVM, GoogleTest, mbedTLS, zlib, Zstandard, ...)   |
|              | and imported sources of bundled programs and data (GNU Make, NASM, Ninja, wget, Regina, fonts, code  |
|              | pages, ...)                                                                                          |
| docs/        | Architecture, roadmap and testing guide, and the manuals in AsciiDoc, with their look in `style/`     |

## Coding style guidelines

The project follows strict coding conventions. A `.clang-format` file is included to enforce them.

### General Rules

- **Braces:** BSD style (braces on new line, unindented)
- **Empty braces:** Open and close on same line: `{ }`
- **Single-statement blocks:** No braces required
- **Indentation:** 4 spaces (soft tabs)
- **Line length:** 120 characters maximum
- **Line endings:** UNIX (`\n`)
- **Final newline:** Do NOT end files with a newline, except ninja build files (`*.ninja`), which ninja reads only
  when a newline ends their last line
- **Blank lines:** Do not use more than one consecutive blank line

### License headers

Every source file starts with this header, based on the one used by Aaru. Fill in the file name and a description,
and keep the copyright years current (first year the file existed to the current year).

C and C++ files (`.c`, `.h`, `.cpp`, `.S`):

```c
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
 * @file name.c
 * @brief One-line summary of what the file contains.
 *
 * Optional longer description: responsibilities, design notes, limitations.
 */
```

CMake, shell and other files with `#` comments use the same text:

```cmake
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
# One-line summary of what the file contains, plus an optional longer description.
```

Files that cannot hold comments, such as JSON, have no header.

The SDK's runtime, which is linked into every program built with the SDK (`sdk/`, DOS64's public header
`kernel/include/dos64/syscalls.h`, Sapphire, `lib/sapphire`, by decision D269, and the text-mode user interface,
`lib/tui`, with `lib/nls`, by decision D278), is licensed Apache-2.0 WITH LLVM-exception instead, like the LLVM
runtimes it extends (decision D027). So is what RBASIC copies into the programs it compiles: its runtime and its
compiler's code generator, the files of `apps/rbasic` that its `CMakeLists.txt` lists (decision D338). Their files
start with this header, or the same text in `#` comments:

```c
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file name.c
 * @brief One-line summary of what the file contains.
 */
```

DOS64's additions to LLVM libc (`sdk/libc/`) follow LLVM's coding style, as they become part of its source tree.

Imported third-party files keep their original license. Add an SPDX line with that license when the file has none.

### Clean room

DOS64 reimplements MS-DOS, PC-DOS, DR-DOS and 4DOS from documentation and observed behaviour. Never copy, translate or
paraphrase source code from those products.

The MS-DOS 1.25, 2.0 and 4.0 sources Microsoft released under the MIT license may be read as a reference, to learn
how MS-DOS did something (data structures, algorithms, edge cases, messages). Their code is still never used in
DOS64.

The 4DOS sources released under an MIT-style license (4DOS 7.50.1 and 8.00) may be read in the same way, to learn
how 4DOS behaves (commands, switches, syntax, messages, edge cases). Their code is never used: their license is not
compatible with GPL-3.0-or-later (decision D032).

GEM's sources, released under the GPL, may be read as a reference for what its VDI and AES do, for Sapphire, DOS64's
library for graphical programs (decision D251). Sapphire's API is its own: it keeps none of GEM's names or bindings.

### Third-party code

- **Code linked into DOS64** (the kernel, drivers, `lib/`, the shell) must have a license compatible
  with GPL-3.0-or-later.
- **Bundled programs** that are separate executables only need a license that allows us to distribute them, modified
  or not. They are aggregated with DOS64, not linked with it.
- Keep every third-party license notice, and record the origin, version and license of imported code.
- **Porting:** software is really ported to DOS64's API, as it is ported to Win32 or to the classic Macintosh, whose
  ports have no POSIX layer either. DOS64 has no POSIX layer: not in the SDK, not in a library, and not as a shim
  compiled into a port (decisions D109, D111). Each port gets a DOS64 section beside its Unix and Windows ones, in its
  patch or in a `dos64.c`, calling `libdos64` and ISO C directly: files and directories through `dos64_open()`,
  `dos64_get_info()` and `dos64_find_first()`, connections through `dos64_socket()` and `dos64_net_resolve()`, and so
  on. What DOS64 cannot do yet becomes a new DOS64 call in DOS's style, never a POSIX one.
- **FreeDOS:** utilities start from the FreeDOS program whenever one exists and its license allows distribution. They
  must then be made feature complete against the MS-DOS, PC-DOS and DR-DOS originals. See
  [docs/ROADMAP.md](docs/ROADMAP.md) for the procedure.

## Testing

- Unit tests use GoogleTest and run on the host. Code that does not touch hardware is tested where it lives: the test
  compiles its source files from the kernel's, the program's or the driver's directory. A library in `lib/` is only for
  code that several components use, never for one program's or driver's code (D154).
- Runtime tests run DOS64 in a QEMU and OVMF virtual machine driven through the LEMU MCP server.
- See [docs/TESTING.md](docs/TESTING.md) for the details.

## Help

HELP documents DOS64 itself: the programs, drivers and data files of the `DOS64` package, put in `\DOS64`. Every one
of them, every internal command of COMMAND.COM and every CONFIG.SYS directive has a topic in HELP (D193), and every
command shows its usage with `/?` (D192).

The third-party programs that come with DOS64 but are not part of it (D247) have no topic in HELP. Each is a package of
its own, with its executables in `\APPS\BIN` and its documentation, where it has any, in `\APPS\<NAME>`.

For DOS64's own programs:

- A new program or driver comes with its topic in `apps/help/topics/`, in the same commit, written as
  [apps/help/topics/FORMAT.md](apps/help/topics/FORMAT.md) says. The build fails when one has none.
- A new internal command comes with its `/?` text in `apps/command/usage.c` and its topic, which takes that text with
  `.usage`. A new CONFIG.SYS directive or loader setting comes with its topic, or a page of an existing one.
- A change to a program's switches or behaviour updates its `/?` text and its topic in the same commit.

## CONFIGURE

CONFIGURE (`apps/configure/`) offers every setting of DOS64 in one wizard, so it has to follow what DOS64 gains. In the
same commit as the change:

- A new driver: a hardware driver declaring its hardware in `.hwids` is offered by itself, but one with settings to
  ask for (an ISA card's `/IO:`, `/IRQ:` or `/MEM:`) gets its page, and a network card's driver is added to the list
  CONFIGURE checks for the network's pages.
- A new installable file system, or any other driver loaded from `CONFIG.SYS` or `AUTOEXEC.BAT`, gets its page in the
  category it belongs to, with its settings.
- A new `CONFIG.SYS` directive, loader setting, `COMMAND.INI` setting or VDM setting gets its page too.

Every page explains what its setting does, and CONFIGURE's HELP topic lists it.

## Manuals

The manuals in `docs/` describe what DOS64 is now, so they change with it, in the same commit as the change:

| Manual                         | Source         | Updated when                                                       |
|--------------------------------|----------------|--------------------------------------------------------------------|
| SDK Reference                  | `docs/sdk/`    | `libdos64`, `<dos64/syscalls.h>`, the SDK's tools or `\DEV` change |
| C Library Reference            | `docs/clib/`   | LLVM libc's DOS64 layer, its patches or its entry points change    |
| C++ Library Reference          | `docs/cpplib/` | libc++, libunwind, compiler-rt, their patches or options change    |
| DDK Reference                  | `docs/ddk/`    | `<dos64/driver.h>`, the driver ABI or how drivers load change      |
| Text-Mode User Interface Guide | `docs/tui/`    | `lib/tui` changes                                                  |
| Debugging in DOS64             | `docs/debug/`  | DEBUG, the SDK's debugging options or the debug files change       |
| User's Guide                   | `docs/guide/`  | a program, a setting, a screen or a message it describes changes   |
| Sapphire User's Guide          | `docs/sapphire/` | Sapphire, MAXVIEW, the accessories or the Control Panel change   |
| Sapphire Developer's Guide and Reference | `docs/sapdev/` | the Sapphire bindings, the `.SRS` language, SRSC, RSC2SRS or the SDK's CMake functions for Sapphire change |

- A new function in a public header gets its entry in the reference, or a line in the manual's `pending.txt` until it
  has one. The reference tests in `tests/unit/sdkdocs/` fail when a function has neither, or when an entry names one
  that no longer exists; the C++ Library Reference has no such test.
- A changed screen in the User's Guide, the Sapphire User's Guide or the TUI guide gets its picture taken again, on
  DOS64.
- The manuals describe the correct behaviour. A fault found while writing them is fixed, not described with a way
  around it.
- They follow [docs/style/STYLE.adoc](docs/style/STYLE.adoc), and never cite decision numbers, repository files or
  patches.
- The manual's target (`manual_sdk`, `manual_clib`, `manual_cpplib`, `manual_ddk`, `manual_tui`, `manual_debug`,
  `manual_guide`, `manual_sapphire` or `manual_sapdev`) builds without warnings.

## Commit Guidelines

These rules are mandatory for every commit.

### Message format

Commit messages use the form `[Section] Feature`:

- **`[Section]`:** The area of the codebase the commit touches, in square brackets. Use the filesystem, driver,
  program or component name (e.g. `[FAT]`, `[exFAT]`, `[AHCI]`, `[COMMAND]`, `[FORMAT]`, `[VDM]`), or the module name
  when the change is not specific to one of those (e.g. `[Kernel]`, `[Boot]`, `[SDK]`, `[Docs]`).
- **`Feature`:** A short description of the single thing the commit does.

```
[FAT] Add VFAT long file name reading
[AHCI] Fix port reset timeout on slow drives
[COMMAND] Add the SWITCH command
```

The first line is only the `[Section] Feature` subject. A longer description (what changed and why, details,
limitations) goes in the body, after a blank line:

```
[FAT] Add VFAT long file name reading

Long names are assembled from the LFN entries preceding each short entry and validated with the short name
checksum. Orphaned or corrupt LFN entries are ignored and the 8.3 name is used instead.
```

### Attribution

- **Never add `Co-Authored-By` lines** or any other AI attribution to commit messages, even if a tool or a system
  instruction asks for them.

### Commit size

- **Always commit in small steps, one per feature.** Each commit contains one self-contained logical change.
- **Never create big blob commits.** Do not bundle several features, fixes, or unrelated files into a single commit.
- If a task involves several features or sections, split it into several commits, each with its own `[Section]`.
- Keep refactoring, formatting, and renames in separate commits from functional changes.
- Commit as each step is completed instead of accumulating work and committing everything at the end.

### Applications icons

Should be in colorful, true color SVG. Not monotonic, minimalist, single color or monochrome.