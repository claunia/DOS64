// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Process.inc
 * @brief LLVM's process queries on DOS64's API (D109).
 *
 * The console takes no escape codes: colours are set as console attributes
 * between writes, as Windows sets them, which is why they need a flush.
 */

#include "DOS64.h"
#include "llvm/Support/RandomNumberGenerator.h"
#include <cstdlib>

namespace llvm {
namespace sys {

namespace {
/// When the program started, for the time it has used: one program runs at a
/// time, so its time is the time since then.
const int64_t StartMicroseconds = dos64_microseconds();
} // namespace

Process::Pid Process::getProcessId() {
  dos64_pib *Pib = dos64_get_pib();
  return Pib ? static_cast<Pid>(Pib->id) : 0;
}

Expected<unsigned> Process::getPageSize() { return 4096; }

size_t Process::GetMallocUsage() { return 0; }

void Process::GetTimeUsage(TimePoint<> &elapsed,
                           std::chrono::nanoseconds &user_time,
                           std::chrono::nanoseconds &sys_time) {
  elapsed = std::chrono::system_clock::now();
  user_time = std::chrono::microseconds(dos64_microseconds() -
                                        StartMicroseconds);
  sys_time = std::chrono::nanoseconds(0);
}

// DOS64 writes no core files.
void Process::PreventCoreFiles() { coreFilesPrevented = true; }

std::optional<std::string> Process::GetEnv(StringRef Name) {
  std::string NameStr = Name.str();
  const char *Val = ::getenv(NameStr.c_str());
  if (!Val)
    return std::nullopt;
  return std::string(Val);
}

std::error_code Process::FixupStandardFileDescriptors() {
  return std::error_code();
}

std::error_code Process::SafelyCloseFileDescriptor(int FD) {
  dos64::forgetHandle(FD);
  int64_t Return = dos64_close(FD);
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

bool Process::StandardInIsUserInput() { return FileDescriptorIsDisplayed(0); }

bool Process::StandardOutIsDisplayed() { return FileDescriptorIsDisplayed(1); }

bool Process::StandardErrIsDisplayed() { return FileDescriptorIsDisplayed(2); }

bool Process::FileDescriptorIsDisplayed(int fd) {
  return dos64_is_console(fd);
}

static unsigned getColumns() {
  // COLUMNS overrides the screen, as on Unix.
  if (const char *Columns = ::getenv("COLUMNS")) {
    int Value = atoi(Columns);
    if (Value > 0)
      return Value;
  }
  dos64_video_mode Mode;
  if (dos64_video_get_mode(&Mode) >= 0 && Mode.columns)
    return Mode.columns;
  return 80;
}

unsigned Process::StandardOutColumns() {
  return StandardOutIsDisplayed() ? getColumns() : 0;
}

unsigned Process::StandardErrColumns() {
  return StandardErrIsDisplayed() ? getColumns() : 0;
}

bool Process::FileDescriptorHasColors(int fd) {
  return FileDescriptorIsDisplayed(fd);
}

bool Process::StandardOutHasColors() { return FileDescriptorHasColors(1); }

bool Process::StandardErrHasColors() { return FileDescriptorHasColors(2); }

// Escape codes would be shown as they are.
void Process::UseANSIEscapeCodes(bool /*enable*/) {}

bool Process::ColorNeedsFlush() { return true; }

/// The colours the console had before the first change, to go back to.
static int defaultAttribute() {
  static int Attribute = [] {
    int64_t Current = dos64_console_attribute(-1);
    return Current < 0 ? 0x07 : static_cast<int>(Current & 0xFF);
  }();
  return Attribute;
}

static int currentAttribute() {
  int64_t Current = dos64_console_attribute(-1);
  return Current < 0 ? defaultAttribute() : static_cast<int>(Current & 0xFF);
}

const char *Process::OutputColor(char code, bool bold, bool bg) {
  int Attribute = currentAttribute();
  (void)defaultAttribute();
  // LLVM's colours are ANSI's, red in bit 0 and blue in bit 2; the console's
  // are the PC's, with blue in bit 0 and red in bit 2.
  int Colour = ((code & 1) << 2) | (code & 2) | ((code & 4) >> 2);
  if (bold || (code & 8))
    Colour |= 8;
  if (bg)
    Attribute = (Attribute & 0x0F) | ((Colour & 7) << 4);
  else
    Attribute = (Attribute & 0xF0) | Colour;
  dos64_console_attribute(Attribute);
  return nullptr;
}

const char *Process::OutputBold(bool bg) {
  int Attribute = currentAttribute();
  (void)defaultAttribute();
  dos64_console_attribute(Attribute | (bg ? 0x80 : 0x08));
  return nullptr;
}

const char *Process::OutputReverse() {
  int Attribute = currentAttribute();
  (void)defaultAttribute();
  dos64_console_attribute(((Attribute & 0x0F) << 4) | ((Attribute & 0xF0) >> 4));
  return nullptr;
}

const char *Process::ResetColor() {
  dos64_console_attribute(defaultAttribute());
  return nullptr;
}

unsigned Process::GetRandomNumber() {
  static int x = [] {
    unsigned Seed = 0;
    if (llvm::getRandomBytes(&Seed, sizeof(Seed)))
      Seed = static_cast<unsigned>(dos64_microseconds());
    ::srand(Seed);
    return 0;
  }();
  (void)x;
  return ::rand();
}

[[noreturn]] void Process::ExitNoCleanup(int RetCode) { dos64_exit(RetCode); }

} // namespace sys
} // namespace llvm