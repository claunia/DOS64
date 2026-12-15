# AGENTS.md - AI Coding Agent Guidelines for DOS64

This document provides guidelines for AI coding assistants working with the DOS64 codebase.

## Project Overview

**DOS64** is a recreational project that intends to provide a fully 64-bit operating system
offering the same interface and utilities as MS-DOS as well as retro-compatibility with
32-bit and 16-bit DOS applications.

- **Language** C
- **Build system** CMake

## Repository structure

The repository is organized into multiple modules:

| Module    | Purpose
|-----------|---------
| kernel/   | Contains the kernel of the operating system
| apps/     | Contains the applications that come with the operating system
| drivers/  | Contains the driver modules that extend the hardware support of the kernel
| boot/     | Contains the bootloader

## Coding style guidelines

The project follows strict coding conventions. A `.clang-format` file is included to enforce them.

### General Rules

- **Braces:** BSD style (braces on new line, unindented)
- **Empty braces:** Open and close on same line: `{ }`
- **Single-statement blocks:** No braces required
- **Indentation:** 4 spaces (soft tabs)
- **Line length:** 120 characters maximum
- **Line endings:** UNIX (`\n`)
- **Final newline:** Do NOT end files with a newline
- **Blank lines:** Do not use more than one consecutive blank line

## Testing
- Unit testing would be done using GoogleTest
- Other testing would be done using LEMU and its MCP server

## Commit Guidelines

These rules are mandatory for every commit.

### Message format

Commit messages use the form `[Section] Feature`:

- **`[Section]`:** The area of the codebase the commit touches, in square brackets. Use the image format, filesystem,
  partition scheme, archive format, or component name (e.g. `[AaruFormat]`, `[HFS+]`, `[GPT]`, `[Zoo]`), or the
  module name when the change is not specific to one of those (e.g. `[Aaru.Compression]`, `[Aaru.Gui]`).
- **`Feature`:** A short description of the single thing the commit does.

```
[AaruFormat] Add support for reading flux captures
[HFS+] Fix extent overflow lookup for fragmented files
[Aaru.Compression] Add P/Invoke binding for native LZH decoder
```

The first line is only the `[Section] Feature` subject. A longer description (what changed and why, details,
limitations) goes in the body, after a blank line:

```
[AaruFormat] Add support for reading flux captures

Captures are read from the flux block and returned with their index and data streams. Images written by
older versions have no flux block and report no captures.
```

### Commit size

- **Always commit in small steps, one per feature.** Each commit contains one self-contained logical change.
- **Never create big blob commits.** Do not bundle several features, fixes, or unrelated files into a single commit.
- If a task involves several features or sections, split it into several commits, each with its own `[Section]`.
- Keep refactoring, formatting, and renames in separate commits from functional changes.
- Commit as each step is completed instead of accumulating work and committing everything at the end.