// SPDX-License-Identifier: Apache-2.0
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0, as ninja is; see third_party/ninja/COPYING.
 */
/**
 * @file subprocess-dos64.cc
 * @brief ninja's subprocesses on DOS64's API.
 *
 * DOS64's EXEC runs a program to its end (D119): a command runs when SubprocessSet::DoWork() takes it, one at a
 * time, with its standard output and error in a temporary file that becomes its output. A command whose first word
 * is an .EXE or .COM program runs directly, as ninja runs commands on Windows; any other, one of COMMAND.COM's own
 * commands or a batch file, runs as COMSPEC /C command. The current drive and directory, which are the system's, are
 * put back after each command.
 */

#include "subprocess.h"

#include <dos64/dos64.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "util.h"

using namespace std;

namespace
{

bool IsSeparator(char c) { return c == '\\' || c == '/'; }

bool IsFile(const string &path)
{
    int64_t attributes = dos64_get_attributes(path.c_str());

    return attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY);
}

/// The program at @p path, with .EXE or .COM added when it has no extension; empty when there is none.
string ProgramAt(const string &path)
{
    size_t name = path.find_last_of("\\/:");
    size_t dot  = path.find('.', name == string::npos ? 0 : name + 1);

    if(dot != string::npos)
    {
        string extension = path.substr(dot);

        if((!dos64_stricmp(extension.c_str(), ".EXE") || !dos64_stricmp(extension.c_str(), ".COM")) && IsFile(path))
            return path;

        return string();
    }

    for(const char *extension : {".EXE", ".COM"})
        if(IsFile(path + extension)) return path + extension;

    return string();
}

/// The program @p name, found as COMMAND.COM finds it: where it is named, else in the current directory and
/// along PATH. Empty when it is not an .EXE or .COM program.
string FindProgram(const string &name)
{
    if(name.find_first_of("\\/:") != string::npos) return ProgramAt(name);

    string found = ProgramAt(name);

    if(!found.empty()) return found;

    const char *path = getenv("PATH");

    while(path && *path)
    {
        size_t length = strcspn(path, ";");

        if(length > 0)
        {
            string directory(path, length);

            if(!IsSeparator(directory.back()) && directory.back() != ':') directory += '\\';

            found = ProgramAt(directory + name);

            if(!found.empty()) return found;
        }

        path += length;

        if(*path == ';') path++;
    }

    return string();
}

/// Splits @p command into its first word, quotes removed, and what follows it.
void SplitCommand(const string &command, string *program, string *arguments)
{
    size_t at = command.find_first_not_of(" \t");

    if(at == string::npos) at = command.size();

    bool quoted = false;

    for(; at < command.size(); at++)
    {
        char c = command[at];

        if(c == '"')
            quoted = !quoted;
        else if(!quoted && (c == ' ' || c == '\t'))
            break;
        else
            *program += c;
    }

    size_t rest = command.find_first_not_of(" \t", at);
    *arguments  = rest == string::npos ? string() : command.substr(rest);
}

/// A new temporary file for a command's output, in TMP, TEMP or the current directory; its handle, or -1.
int64_t CreateOutputFile(string *name)
{
    static unsigned counter;
    const char     *directory = getenv("TMP");

    if(!directory || !*directory) directory = getenv("TEMP");

    string prefix = directory && *directory ? directory : ".";

    if(!IsSeparator(prefix.back()) && prefix.back() != ':') prefix += '\\';

    for(int attempt = 0; attempt < 100; attempt++)
    {
        char file[16];

        snprintf(file, sizeof(file), "NJ%06X.TMP", (unsigned)((dos64_get_pib()->id * 4099 + counter++) & 0xFFFFFF));
        *name = prefix + file;

        int64_t handle = dos64_open(name->c_str(), DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

        if(handle >= 0) return handle;
    }

    return -1;
}

}  // namespace

Subprocess::Subprocess(bool use_console) : exit_status_(ExitFailure), done_(false), use_console_(use_console) {}

Subprocess::~Subprocess() {}

bool Subprocess::Start(SubprocessSet *set, const string &command)
{
    (void)set;
    command_ = command;

    return true;
}

void Subprocess::OnPipeReady() {}

void Subprocess::Run()
{
    string program, arguments, output_name;
    char   directory[1024];
    bool   have_directory = dos64_getcwd(0, directory, sizeof(directory)) >= 0;

    SplitCommand(command_, &program, &arguments);

    string path = FindProgram(program);
    string line = arguments;

    // What is not a program is the shell's: one of its commands, or a batch file.
    if(path.empty())
    {
        const char *shell = getenv("COMSPEC");

        path = shell && *shell ? shell : "C:\\COMMAND.COM";
        line = "/C " + command_;
    }

    int64_t output = -1, saved_out = -1, saved_err = -1;

    if(!use_console_)
    {
        output = CreateOutputFile(&output_name);

        if(output < 0)
        {
            buf_         = "ninja: cannot create a temporary file for the output of " + program + "\n";
            done_        = true;
            exit_status_ = ExitFailure;
            return;
        }

        fflush(stdout);
        fflush(stderr);
        saved_out = dos64_duplicate(1);
        saved_err = dos64_duplicate(2);
        dos64_redirect(output, 1);
        dos64_redirect(output, 2);
    }

    int64_t result = dos64_exec(path.c_str(), line.c_str(), NULL, 0);

    if(!use_console_)
    {
        dos64_redirect(saved_out, 1);
        dos64_redirect(saved_err, 2);
        dos64_close(saved_out);
        dos64_close(saved_err);
    }

    // The current drive and directory are the system's: a command's CD or C: would be ninja's too.
    if(have_directory)
    {
        dos64_chdir(directory);
        dos64_set_drive(directory[0] - 'A');
    }

    if(output >= 0)
    {
        char    buffer[4 << 10];
        int64_t read;

        dos64_seek(output, 0, DOS64_SEEK_SET);

        while((read = dos64_read(output, buffer, sizeof(buffer))) > 0) buf_.append(buffer, static_cast<size_t>(read));

        dos64_close(output);
        dos64_delete(output_name.c_str());
    }

    done_ = true;

    if(result < 0)
    {
        buf_ += "ninja: cannot run " + path + ": " + strerror(dos64_to_errno(result)) + "\n";
        exit_status_ = ExitFailure;
        return;
    }

    int ending = static_cast<int>((result >> 8) & 0xFF);
    int code   = static_cast<int>(result & 0xFF);

    if(ending == DOS64_ENDED_CTRL_C)
    {
        SubprocessSet::interrupted_ = 1;
        exit_status_                = ExitInterrupted;
    }
    else if(ending == DOS64_ENDED_CRITICAL || ending == DOS64_ENDED_FAULT)
        exit_status_ = ExitFailure;
    else
        exit_status_ = static_cast<ExitStatus>(code);
}

ExitStatus Subprocess::Finish() { return exit_status_; }

bool Subprocess::Done() const { return done_; }

const string &Subprocess::GetOutput() const { return buf_; }

volatile int SubprocessSet::interrupted_;

int SubprocessSet::OnBreak()
{
    interrupted_ = 1;

    return 1;
}

SubprocessSet::SubprocessSet() { dos64_set_handler(DOS64_HANDLER_CTRL_C, reinterpret_cast<void *>(&OnBreak)); }

SubprocessSet::~SubprocessSet()
{
    Clear();
    dos64_set_handler(DOS64_HANDLER_CTRL_C, NULL);
}

Subprocess *SubprocessSet::Add(const string &command, bool use_console)
{
    Subprocess *subprocess = new Subprocess(use_console);

    subprocess->Start(this, command);
    running_.push_back(subprocess);

    return subprocess;
}

bool SubprocessSet::DoWork()
{
    if(interrupted_) return true;

    if(running_.empty()) return false;

    Subprocess *subprocess = running_.front();

    running_.erase(running_.begin());
    subprocess->Run();
    finished_.push(subprocess);

    return interrupted_ != 0;
}

Subprocess *SubprocessSet::NextFinished()
{
    if(finished_.empty()) return NULL;

    Subprocess *subprocess = finished_.front();

    finished_.pop();

    return subprocess;
}

void SubprocessSet::Clear()
{
    for(Subprocess *subprocess : running_) delete subprocess;

    running_.clear();
}