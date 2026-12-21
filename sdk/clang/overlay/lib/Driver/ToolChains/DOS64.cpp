// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file DOS64.cpp
 * @brief clang's toolchain for x86_64-pc-dos64 (D123).
 *
 * The sysroot is --sysroot's, or else the directory above clang's own, as the
 * self-hosted SDK in \DEV has it: BIN, INCLUDE and LIB. Its include directory
 * follows clang's own headers, after libc++'s for C++; its lib directory holds
 * the start-up code and the libraries a program is linked with.
 */

#include "DOS64.h"
#include "clang/Driver/CommonArgs.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Options/Options.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Support/Path.h"

using namespace clang::driver;
using namespace clang::driver::toolchains;
using namespace clang;
using namespace llvm::opt;

DOS64::DOS64(const Driver &D, const llvm::Triple &Triple, const ArgList &Args)
    : ToolChain(D, Triple, Args) {
  getProgramPaths().push_back(getDriver().Dir);

  SmallString<128> Lib(computeSysRoot());
  llvm::sys::path::append(Lib, "lib");
  getFilePaths().push_back(std::string(Lib));
}

std::string DOS64::computeSysRoot() const {
  if (!getDriver().SysRoot.empty())
    return getDriver().SysRoot;

  SmallString<128> Dir(getDriver().Dir);
  llvm::sys::path::append(Dir, "..");
  return std::string(Dir);
}

Tool *DOS64::buildLinker() const { return new tools::dos64::Linker(*this); }

void DOS64::AddClangSystemIncludeArgs(const ArgList &DriverArgs,
                                      ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc))
    return;

  if (!DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    SmallString<128> Dir(getDriver().ResourceDir);
    llvm::sys::path::append(Dir, "include");
    addSystemInclude(DriverArgs, CC1Args, Dir);
  }

  if (DriverArgs.hasArg(options::OPT_nostdlibinc))
    return;

  SmallString<128> Dir(computeSysRoot());
  llvm::sys::path::append(Dir, "include");
  addSystemInclude(DriverArgs, CC1Args, Dir);
}

void DOS64::AddClangCXXStdlibIncludeArgs(const ArgList &DriverArgs,
                                         ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc, options::OPT_nostdlibinc,
                        options::OPT_nostdincxx))
    return;

  SmallString<128> Dir(computeSysRoot());
  llvm::sys::path::append(Dir, "include", "c++", "v1");
  addSystemInclude(DriverArgs, CC1Args, Dir);
}

// libc++ needs its ABI library and the unwinder, which DOS64 links statically;
// -fexperimental-library adds its experimental parts, as the time zone
// database of <chrono> (D275), as on other systems.
void DOS64::AddCXXStdlibLibArgs(const ArgList &Args,
                                ArgStringList &CmdArgs) const {
  if (Args.hasArg(options::OPT_fexperimental_library))
    CmdArgs.push_back("-lc++experimental");
  CmdArgs.push_back("-lc++");
  CmdArgs.push_back("-lc++abi");
  CmdArgs.push_back("-lunwind");
}

void tools::dos64::Linker::ConstructJob(Compilation &C, const JobAction &JA,
                                        const InputInfo &Output,
                                        const InputInfoList &Inputs,
                                        const ArgList &Args,
                                        const char *LinkingOutput) const {
  const ToolChain &TC = getToolChain();
  ArgStringList CmdArgs;

  Args.ClaimAllArgs(options::OPT_g_Group);
  Args.ClaimAllArgs(options::OPT_emit_llvm);
  Args.ClaimAllArgs(options::OPT_w);

  bool Shared = Args.hasArg(options::OPT_shared);

  // lld's GNU mode for PE32+. The user's -Wl options come later and override
  // the entry point and the subsystem, as drivers' do.
  CmdArgs.push_back("-m");
  CmdArgs.push_back("i386pep");
  CmdArgs.push_back("--subsystem");
  CmdArgs.push_back("console");
  CmdArgs.push_back("--dynamicbase");
  if (Shared)
    CmdArgs.push_back("--shared");
  CmdArgs.push_back("--entry");
  CmdArgs.push_back(Shared ? "dos64_dll_start" : "dos64_start");
  if (Args.hasArg(options::OPT_s))
    CmdArgs.push_back("-s");

  CmdArgs.push_back("-o");
  CmdArgs.push_back(Output.getFilename());

  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles))
    CmdArgs.push_back(
        Args.MakeArgString(TC.GetFilePath(Shared ? "dllcrt1.o" : "crt1.o")));

  Args.AddAllArgs(CmdArgs, options::OPT_L);
  TC.AddFilePathLibArgs(Args, CmdArgs);
  Args.AddAllArgs(CmdArgs, options::OPT_u_Group);

  AddLinkerInputs(TC, Inputs, Args, CmdArgs, JA);

  if (auto LTO = TC.getLTOMode(Args); LTO != LTOK_None)
    addLTOOptions(TC, Args, CmdArgs, Output, Inputs, LTO == LTOK_Thin);

  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nodefaultlibs)) {
    if (TC.ShouldLinkCXXStdlib(Args))
      TC.AddCXXStdlibLibArgs(Args, CmdArgs);
    if (!Args.hasArg(options::OPT_nolibc)) {
      CmdArgs.push_back("-lc");
      CmdArgs.push_back("-lm");
      CmdArgs.push_back("-ldos64");
    }
    CmdArgs.push_back("-lclang_rt.builtins-x86_64");
  }

  const char *Exec = Args.MakeArgString(TC.GetLinkerPath());
  C.addCommand(std::make_unique<Command>(JA, *this,
                                         ResponseFileSupport::AtFileCurCP(),
                                         Exec, CmdArgs, Inputs, Output));
}