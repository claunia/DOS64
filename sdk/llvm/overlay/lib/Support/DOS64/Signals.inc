// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Signals.inc
 * @brief LLVM's signal handling on DOS64's API (D109).
 *
 * DOS has no signals. Ctrl-C and Ctrl-Break come to the program's Ctrl-C
 * handler, which removes the files LLVM asked to remove, runs the interrupt
 * function and ends the program. A program that raises an exception is ended
 * by DOS64, which tells nobody: LLVM cannot clean up after a crash.
 */

#include "DOS64.h"
#include "llvm/Support/ExitCodes.h"
#include <vector>

using namespace llvm;

namespace {
using SignalHandlerFunctionType = void (*)();
SignalHandlerFunctionType InterruptFunction = nullptr;
SignalHandlerFunctionType InfoSignalFunction = nullptr;
SignalHandlerFunctionType OneShotPipeSignalFunction = nullptr;
bool HandlersRegistered = false;

std::vector<std::string> &filesToRemove() {
  static std::vector<std::string> Files;
  return Files;
}
} // namespace

static StringRef Argv0;

static void RemoveFilesToRemove() {
  for (const std::string &File : filesToRemove()) {
    // Only files LLVM made: never a directory.
    int64_t Attributes = dos64_get_attributes(File.c_str());
    if (Attributes >= 0 && !(Attributes & DOS64_ATTR_DIRECTORY) &&
        File.find_first_of("*?") == std::string::npos)
      dos64_delete(File.c_str());
  }
}

/// The program's Ctrl-C handler: cleans up, then ends the program.
static int CtrlCHandler() {
  RemoveFilesToRemove();
  if (SignalHandlerFunctionType Function = InterruptFunction) {
    InterruptFunction = nullptr;
    Function();
  }
  sys::RunSignalHandlers();
  return 0;
}

static void RegisterHandlers() {
  if (HandlersRegistered)
    return;
  HandlersRegistered = true;
  dos64_set_handler(DOS64_HANDLER_CTRL_C,
                    reinterpret_cast<void *>(&CtrlCHandler));
}

void sys::unregisterHandlers() {
  if (!HandlersRegistered)
    return;
  HandlersRegistered = false;
  dos64_set_handler(DOS64_HANDLER_CTRL_C, nullptr);
}

void sys::CleanupOnSignal(uintptr_t Context) {
  // Only Ctrl-C comes to the program, and its handler cleans up.
}

void sys::RunInterruptHandlers() {
  // Let's not interfere with stack trace symbolication and friends.
  auto BypassSandbox = sandbox::scopedDisable();

  RemoveFilesToRemove();
}

void llvm::sys::SetInterruptFunction(void (*IF)()) {
  InterruptFunction = IF;
  RegisterHandlers();
}

void llvm::sys::SetInfoSignalFunction(void (*Handler)()) {
  // No key asks for information, as SIGINFO does.
  InfoSignalFunction = Handler;
}

void llvm::sys::SetOneShotPipeSignalFunction(void (*Handler)()) {
  // Pipes are files: they never break.
  OneShotPipeSignalFunction = Handler;
}

void llvm::sys::DefaultOneShotPipeSignalHandler() { exit(EX_IOERR); }

bool llvm::sys::RemoveFileOnSignal(StringRef Filename, std::string *ErrMsg) {
  filesToRemove().push_back(Filename.str());
  RegisterHandlers();
  return false;
}

void llvm::sys::DontRemoveFileOnSignal(StringRef Filename) {
  auto &Files = filesToRemove();
  auto It = std::find(Files.rbegin(), Files.rend(), Filename);
  if (It != Files.rend())
    Files.erase(std::next(It).base());
}

void llvm::sys::AddSignalHandler(sys::SignalHandlerCallback FnPtr, void *Cookie,
                                 bool NeedsPOSIXUtilitySignalHandling) {
  insertSignalHandler(FnPtr, Cookie);
  RegisterHandlers();
}

static bool findModulesAndOffsets(void **StackTrace, int Depth,
                                  const char **Modules, intptr_t *Offsets,
                                  const char *MainExecutableName,
                                  StringSaver &StrPool) {
  return false;
}

static bool printMarkupContext(raw_ostream &OS, const char *MainExecutableName) {
  return false;
}

// DOS64 has no stack walker yet.
void llvm::sys::PrintStackTrace(raw_ostream &OS, int Depth) {}

static void PrintStackTraceSignalHandler(void *) {
  sys::PrintStackTrace(llvm::errs());
}

void llvm::sys::DisableSystemDialogsOnCrash() {}

void llvm::sys::PrintStackTraceOnErrorSignal(StringRef Argv0,
                                             bool DisableCrashReporting) {
  ::Argv0 = Argv0;
  AddSignalHandler(PrintStackTraceSignalHandler, nullptr);
}