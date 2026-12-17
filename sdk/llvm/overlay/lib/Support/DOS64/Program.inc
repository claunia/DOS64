// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Program.inc
 * @brief Running programs, for LLVM, on DOS64's API (D109).
 *
 * DOS64 runs one program at a time: EXEC returns when the child ends, so a
 * child "started" here has already ended, and waiting for it gives the code it
 * ended with. Arguments are joined into a command line the way the SDK's
 * start-up code splits it: blanks separate them, double quotes group them, and
 * two double quotes inside quotes stand for one.
 */

#include "DOS64.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/Errc.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include <map>

using namespace llvm;
using namespace sys;

ProcessInfo::ProcessInfo() : Pid(0), ReturnCode(0) {}

/// Children that ended, by the number Execute() gave them, with their codes.
static std::map<procid_t, int> &endedChildren() {
  static std::map<procid_t, int> Children;
  return Children;
}

/// The program @p Path names: the file itself, or the one with ".EXE" or
/// ".COM" added, as DOS finds a program named without its extension. A name
/// like "ld.lld" has a dot but not a program's extension.
static std::optional<std::string> findProgram(StringRef Path) {
  if (sys::fs::is_regular_file(Path))
    return std::string(Path);
  for (const char *Extension : {".EXE", ".COM"}) {
    std::string WithExtension = (Path + Extension).str();
    if (sys::fs::is_regular_file(WithExtension))
      return WithExtension;
  }
  return std::nullopt;
}

ErrorOr<std::string> sys::findProgramByName(StringRef Name,
                                            ArrayRef<StringRef> Paths) {
  assert(!Name.empty() && "Must have a name!");
  // A name with a drive or a directory is used as it is.
  if (Name.find_first_of("\\/:") != StringRef::npos) {
    if (std::optional<std::string> Program = findProgram(Name))
      return *Program;
    return errc::no_such_file_or_directory;
  }

  SmallVector<StringRef, 16> EnvironmentPaths;
  if (Paths.empty())
    if (const char *PathEnv = std::getenv("PATH")) {
      SplitString(PathEnv, EnvironmentPaths, ";");
      Paths = EnvironmentPaths;
    }

  for (auto Path : Paths) {
    if (Path.empty())
      continue;
    SmallString<128> FilePath(Path);
    sys::path::append(FilePath, Name);
    if (std::optional<std::string> Program = findProgram(FilePath))
      return *Program;
  }
  return errc::no_such_file_or_directory;
}

/// Appends @p Arg to @p Line, quoted when it must be.
static void appendArgument(std::string &Line, StringRef Arg) {
  if (!Line.empty())
    Line += ' ';
  if (!Arg.empty() && Arg.find_first_of(" \t\"") == StringRef::npos) {
    Line += Arg;
    return;
  }
  Line += '"';
  for (char C : Arg) {
    if (C == '"')
      Line += '"';
    Line += C;
  }
  Line += '"';
}

/// Makes standard handle @p Handle refer to @p Path; the old one is kept in
/// @p Saved, to be put back.
static bool redirectHandle(std::optional<StringRef> Path, int Handle,
                           int64_t &Saved, std::string *ErrMsg) {
  if (!Path)
    return false;
  // An empty path means nowhere, the NUL device.
  std::string File = Path->empty() ? std::string("NUL") : Path->str();
  int64_t Opened =
      Handle == 0
          ? dos64_open(File.c_str(), DOS64_OPEN_READ, 0)
          : dos64_open(File.c_str(),
                       DOS64_OPEN_WRITE | DOS64_OPEN_CREATE |
                           DOS64_OPEN_TRUNCATE,
                       0);
  if (Opened < 0)
    return dos64::makeErrMsg(ErrMsg,
                             "Cannot open file '" + File + "' for " +
                                 (Handle == 0 ? "input" : "output"),
                             Opened);
  Saved = dos64_duplicate(Handle);
  int64_t Return = dos64_redirect(Opened, Handle);
  dos64_close(Opened);
  if (Saved < 0 || Return < 0)
    return dos64::makeErrMsg(ErrMsg, "Cannot redirect",
                             Return < 0 ? Return : Saved);
  return false;
}

static void restoreHandle(int Handle, int64_t &Saved) {
  if (Saved < 0)
    return;
  dos64_redirect(Saved, Handle);
  dos64_close(Saved);
  Saved = -1;
}

static bool Execute(ProcessInfo &PI, StringRef Program,
                    ArrayRef<StringRef> Args,
                    std::optional<ArrayRef<StringRef>> Env,
                    ArrayRef<std::optional<StringRef>> Redirects,
                    unsigned MemoryLimit, std::string *ErrMsg,
                    BitVector *AffinityMask, bool DetachProcess) {
  assert(!AffinityMask && "Starting a process with an affinity mask is "
                          "not supported on DOS64!");

  // The command line is what follows the program's name, argv[0].
  std::string CommandLine;
  for (StringRef Arg : Args.drop_front())
    appendArgument(CommandLine, Arg);

  // NAME=value strings, each ending with a zero byte, then an empty one.
  std::string Environment;
  if (Env) {
    for (StringRef Variable : *Env) {
      Environment += Variable;
      Environment += '\0';
    }
    Environment += '\0';
  }

  int64_t Saved[3] = {-1, -1, -1};
  bool Failed = false;
  if (!Redirects.empty()) {
    Failed = redirectHandle(Redirects[0], 0, Saved[0], ErrMsg) ||
             redirectHandle(Redirects[1], 1, Saved[1], ErrMsg);
    if (!Failed) {
      if (Redirects[1] && Redirects[2] && *Redirects[1] == *Redirects[2]) {
        // Standard error goes where standard output goes.
        Saved[2] = dos64_duplicate(2);
        int64_t Return = dos64_redirect(1, 2);
        if (Return < 0)
          Failed = dos64::makeErrMsg(
              ErrMsg, "Can't redirect stderr to stdout", Return);
      } else {
        Failed = redirectHandle(Redirects[2], 2, Saved[2], ErrMsg);
      }
    }
  }

  int64_t Result = 0;
  if (!Failed) {
    // A program named without its extension is run with it, as DOS runs it.
    std::string Path = Program.str();
    if (std::optional<std::string> Found = findProgram(Path))
      Path = *Found;
    Result = dos64_exec(Path.c_str(), CommandLine.c_str(),
                        Env ? Environment.data() : nullptr, 0);
    if (Result < 0)
      Failed = dos64::makeErrMsg(ErrMsg, "Couldn't execute " + Path, Result);
  }
  for (int Handle = 2; Handle >= 0; Handle--)
    restoreHandle(Handle, Saved[Handle]);
  if (Failed)
    return false;

  // The child's code, or -2 for one that did not end by itself.
  int Ending = static_cast<int>((Result >> 8) & 0xFF);
  int Code = static_cast<int>(Result & 0xFF);
  if (Ending == DOS64_ENDED_CTRL_C || Ending == DOS64_ENDED_CRITICAL ||
      Ending == DOS64_ENDED_FAULT)
    Code = -2 - Ending;
  static procid_t LastChild = 0;
  PI.Pid = ++LastChild;
  PI.Process = PI.Pid;
  endedChildren()[PI.Pid] = Code;
  return true;
}

ProcessInfo sys::Wait(const ProcessInfo &PI,
                      std::optional<unsigned> SecondsToWait,
                      std::string *ErrMsg,
                      std::optional<ProcessStatistics> *ProcStat,
                      bool Polling) {
  assert(PI.Pid && "invalid pid to wait on, process not started?");
  if (ProcStat)
    ProcStat->reset();

  ProcessInfo WaitResult;
  auto &Children = endedChildren();
  auto It = Children.find(PI.Pid);
  if (It == Children.end()) {
    if (ErrMsg)
      *ErrMsg = "Error waiting for child process";
    WaitResult.ReturnCode = -1;
    return WaitResult;
  }
  WaitResult.Pid = PI.Pid;
  WaitResult.ReturnCode = It->second;
  Children.erase(It);
  if (WaitResult.ReturnCode < -1) {
    if (ErrMsg) {
      switch (-WaitResult.ReturnCode - 2) {
      case DOS64_ENDED_CTRL_C:
        *ErrMsg = "Interrupted by Ctrl-C";
        break;
      case DOS64_ENDED_CRITICAL:
        *ErrMsg = "Ended by a critical error";
        break;
      default:
        *ErrMsg = "Ended by an exception";
        break;
      }
    }
    WaitResult.ReturnCode = -2;
  }
  return WaitResult;
}

// DOS64's handles are binary: there is nothing to change.
std::error_code sys::ChangeStdinMode(fs::OpenFlags Flags) {
  return std::error_code();
}

std::error_code sys::ChangeStdoutMode(fs::OpenFlags Flags) {
  return std::error_code();
}

std::error_code sys::ChangeStdinToBinary() { return std::error_code(); }

std::error_code sys::ChangeStdoutToBinary() { return std::error_code(); }

std::error_code
sys::writeFileWithEncoding(StringRef FileName, StringRef Contents,
                           WindowsEncodingMethod Encoding /*unused*/) {
  std::error_code EC;
  raw_fd_ostream OS(FileName, EC, fs::OpenFlags::OF_TextWithCRLF);

  if (EC)
    return EC;

  OS << Contents;

  if (OS.has_error())
    return make_error_code(errc::io_error);

  return EC;
}

// DOS64's command lines have no length limit.
bool sys::commandLineFitsWithinSystemLimits(StringRef Program,
                                            ArrayRef<StringRef> Args) {
  return true;
}