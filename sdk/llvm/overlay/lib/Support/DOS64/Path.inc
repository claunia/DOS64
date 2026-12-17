// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Path.inc
 * @brief LLVM's file system layer on DOS64's API (D109).
 *
 * Paths are DOS's, with drive letters and backslashes, as on Windows. DOS has
 * no file numbers: a file's identity is its drive and a hash of its canonical
 * path, which handles opened here remember. It has no links, no owners and no
 * permissions but read-only, nor file mapping: a mapped region is a copy of
 * the file, written back when it was mapped to be written.
 */

#include "DOS64.h"
#include "llvm/Support/IOSandbox.h"
#include <map>

namespace llvm {
namespace sys {

namespace dos64 {

static std::map<int, std::string> &handlePaths() {
  static std::map<int, std::string> Paths;
  return Paths;
}

void rememberHandle(int Handle, StringRef CanonicalPath) {
  handlePaths()[Handle] = CanonicalPath.str();
}

void forgetHandle(int Handle) { handlePaths().erase(Handle); }

} // namespace dos64

namespace fs {

const file_t kInvalidFile = -1;

/// The canonical path of @p Path, as DOS64 gives it.
static std::error_code canonicalPath(StringRef Path, std::string &Result) {
  SmallString<128> Storage(Path);
  char Buffer[dos64::MaxPath];
  int64_t Return = dos64_truename(Storage.c_str(), Buffer, sizeof(Buffer));
  if (Return < 0)
    return dos64::errorCode(Return);
  Result = Buffer;
  return std::error_code();
}

/// A file's number: a hash of its canonical path, letters in upper case.
static uint64_t fileNumber(StringRef CanonicalPath) {
  uint64_t Hash = 14695981039346656037ull;
  for (char C : CanonicalPath) {
    char Letter = C >= 'a' && C <= 'z' ? static_cast<char>(C - 'a' + 'A') : C;
    Hash = (Hash ^ static_cast<unsigned char>(Letter)) * 1099511628211ull;
  }
  return Hash;
}

/// "C:\", a drive's root, which has no directory entry of its own.
static bool isRoot(StringRef CanonicalPath) {
  return CanonicalPath.size() == 3 && CanonicalPath[1] == ':' &&
         (CanonicalPath[2] == '\\' || CanonicalPath[2] == '/');
}

/// The drive of a canonical path, 0 for A:.
static uint32_t driveOf(StringRef CanonicalPath) {
  return CanonicalPath.empty() ? 0 : (CanonicalPath[0] | 0x20) - 'a';
}

static bool hasWildcards(StringRef Path) {
  return Path.find_first_of("*?") != StringRef::npos;
}

std::string getMainExecutable(const char *argv0, void *MainAddr) {
  dos64_pib *Pib = dos64_get_pib();
  if (Pib && Pib->program)
    return Pib->program;
  return argv0 ? argv0 : "";
}

TimePoint<> basic_file_status::getLastAccessedTime() const {
  return toTimePoint(fs_st_atime, fs_st_atime_nsec);
}

TimePoint<> basic_file_status::getLastModificationTime() const {
  return toTimePoint(fs_st_mtime, fs_st_mtime_nsec);
}

UniqueID file_status::getUniqueID() const {
  return UniqueID(fs_st_dev, fs_st_ino);
}

uint32_t file_status::getLinkCount() const { return 1; }

ErrorOr<space_info> disk_space(const Twine &Path) {
  std::string Canonical;
  if (std::error_code EC = canonicalPath(Path.str(), Canonical))
    return EC;
  dos64_drive_info Info;
  int64_t Return = dos64_get_drive_info(driveOf(Canonical) + 1, &Info);
  if (Return < 0)
    return dos64::errorCode(Return);
  space_info SpaceInfo;
  SpaceInfo.capacity = Info.clusters * Info.cluster_size;
  SpaceInfo.free = Info.free_clusters * Info.cluster_size;
  SpaceInfo.available = SpaceInfo.free;
  return SpaceInfo;
}

std::error_code current_path(SmallVectorImpl<char> &result) {
  sandbox::violationIfEnabled();

  result.clear();
  char Buffer[dos64::MaxPath];
  int64_t Return = dos64_getcwd(0, Buffer, sizeof(Buffer));
  if (Return < 0)
    return dos64::errorCode(Return);
  result.append(Buffer, Buffer + strlen(Buffer));
  return std::error_code();
}

std::error_code set_current_path(const Twine &path) {
  sandbox::violationIfEnabled();

  SmallString<128> PathStorage;
  StringRef P = path.toNullTerminatedStringRef(PathStorage);
  int64_t Return = dos64_chdir(P.begin());
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

std::error_code create_directory(const Twine &path, bool IgnoreExisting,
                                 perms Perms) {
  SmallString<128> PathStorage;
  StringRef P = path.toNullTerminatedStringRef(PathStorage);
  int64_t Return = dos64_mkdir(P.begin());
  if (Return < 0) {
    // DOS reports an existing name as access denied: tell it apart.
    int64_t Attributes = dos64_get_attributes(P.begin());
    if (Attributes >= 0)
      return IgnoreExisting && (Attributes & DOS64_ATTR_DIRECTORY)
                 ? std::error_code()
                 : make_error_code(errc::file_exists);
    return dos64::errorCode(Return);
  }
  return std::error_code();
}

// DOS has no links of either kind.
std::error_code create_symlink(const Twine &to, const Twine &from) {
  return make_error_code(errc::operation_not_permitted);
}

std::error_code create_link(const Twine &to, const Twine &from) {
  return make_error_code(errc::operation_not_permitted);
}

std::error_code create_hard_link(const Twine &to, const Twine &from) {
  return make_error_code(errc::operation_not_permitted);
}

std::error_code remove(const Twine &path, bool IgnoreNonExisting) {
  SmallString<128> PathStorage;
  StringRef P = path.toNullTerminatedStringRef(PathStorage);
  // DOS64's delete removes every match of a pattern: never let it see one.
  if (hasWildcards(P))
    return make_error_code(errc::invalid_argument);

  int64_t Attributes = dos64_get_attributes(P.begin());
  if (Attributes < 0) {
    std::error_code EC = dos64::errorCode(Attributes);
    if (EC == errc::no_such_file_or_directory && IgnoreNonExisting)
      return std::error_code();
    return EC;
  }
  int64_t Return;
  if (Attributes & DOS64_ATTR_DIRECTORY) {
    Return = dos64_rmdir(P.begin());
  } else {
    if (Attributes & DOS64_ATTR_READ_ONLY)
      dos64_set_attributes(P.begin(), Attributes & ~DOS64_ATTR_READ_ONLY);
    Return = dos64_delete(P.begin());
  }
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

std::error_code is_local(const Twine &Path, bool &Result) {
  // Network drives will be told apart once DOS64 has them (M15).
  Result = true;
  return std::error_code();
}

std::error_code is_local(int FD, bool &Result) {
  Result = true;
  return std::error_code();
}

std::error_code rename(const Twine &from, const Twine &to) {
  SmallString<128> FromStorage;
  SmallString<128> ToStorage;
  StringRef F = from.toNullTerminatedStringRef(FromStorage);
  StringRef T = to.toNullTerminatedStringRef(ToStorage);
  if (hasWildcards(F) || hasWildcards(T))
    return make_error_code(errc::invalid_argument);

  int64_t Return = dos64_rename(F.begin(), T.begin());
  if (Return >= 0)
    return std::error_code();
  // DOS does not replace an existing file, as POSIX's rename does: remove it
  // first, unless it is the same file under another name.
  int64_t Attributes = dos64_get_attributes(T.begin());
  if (Attributes < 0 || (Attributes & DOS64_ATTR_DIRECTORY))
    return dos64::errorCode(Return);
  std::string FromCanonical, ToCanonical;
  if (!canonicalPath(F, FromCanonical) && !canonicalPath(T, ToCanonical) &&
      fileNumber(FromCanonical) == fileNumber(ToCanonical))
    return dos64::errorCode(Return);
  if (std::error_code EC = fs::remove(T))
    return EC;
  Return = dos64_rename(F.begin(), T.begin());
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

std::error_code resize_file(int FD, uint64_t Size) {
  int64_t Position = dos64_seek(FD, 0, DOS64_SEEK_CURRENT);
  if (Position < 0)
    return dos64::errorCode(Position);
  int64_t Return = dos64_seek(FD, static_cast<int64_t>(Size), DOS64_SEEK_SET);
  if (Return >= 0)
    Return = dos64_truncate(FD);
  dos64_seek(FD, Position, DOS64_SEEK_SET);
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

std::error_code resize_file_sparse(int FD, uint64_t Size) {
  return resize_file(FD, Size);
}

std::error_code access(const Twine &Path, AccessMode Mode) {
  sandbox::violationIfEnabled();

  SmallString<128> PathStorage;
  StringRef P = Path.toNullTerminatedStringRef(PathStorage);
  file_status Status;
  if (std::error_code EC = status(P, Status))
    return EC;
  switch (Mode) {
  case AccessMode::Exist:
    break;
  case AccessMode::Write:
    if (!(Status.permissions() & owner_write))
      return make_error_code(errc::permission_denied);
    break;
  case AccessMode::Execute:
    // Directories are not programs.
    if (Status.type() != file_type::regular_file)
      return make_error_code(errc::permission_denied);
    break;
  }
  return std::error_code();
}

bool can_execute(const Twine &Path) {
  sandbox::violationIfEnabled();

  // A program may be named without its extension, as DOS runs it.
  return !access(Path, AccessMode::Execute) ||
         !access(Path + ".EXE", AccessMode::Execute) ||
         !access(Path + ".COM", AccessMode::Execute);
}

bool equivalent(file_status A, file_status B) {
  assert(status_known(A) && status_known(B));
  return A.fs_st_dev == B.fs_st_dev && A.fs_st_ino == B.fs_st_ino;
}

std::error_code equivalent(const Twine &A, const Twine &B, bool &result) {
  sandbox::violationIfEnabled();

  file_status fsA, fsB;
  if (std::error_code ec = status(A, fsA))
    return ec;
  if (std::error_code ec = status(B, fsB))
    return ec;
  result = equivalent(fsA, fsB);
  return std::error_code();
}

void expand_tilde(const Twine &path, SmallVectorImpl<char> &dest) {
  // DOS has no home directories to expand '~' to.
  dest.clear();
  path.toVector(dest);
}

static file_status statusOf(const dos64_file_info &Info, uint64_t Number) {
  // DOS's only permission is read-only; everything may be read and run.
  perms Perms = all_read | all_exe;
  if (!(Info.attributes & DOS64_ATTR_READ_ONLY))
    Perms |= all_write;
  file_type Type = (Info.attributes & DOS64_ATTR_DIRECTORY)
                       ? file_type::directory_file
                       : file_type::regular_file;
  uint32_t ATimeNSec, MTimeNSec;
  time_t ATime = dos64::toSeconds(Info.accessed, &ATimeNSec);
  time_t MTime = dos64::toSeconds(Info.modified, &MTimeNSec);
  return file_status(Type, Perms, Info.drive, Number, ATime, ATimeNSec, MTime,
                     MTimeNSec, Info.size);
}

std::error_code status(const Twine &Path, file_status &Result, bool Follow) {
  sandbox::violationIfEnabled();

  SmallString<128> PathStorage;
  StringRef P = Path.toNullTerminatedStringRef(PathStorage);
  std::string Canonical;
  std::error_code EC = canonicalPath(P, Canonical);
  dos64_file_info Info;
  int64_t Return = EC ? -1 : dos64_get_info(Canonical.c_str(), &Info);
  if (!EC && Return < 0) {
    // A root is a directory, when its drive is there.
    dos64_drive_info Drive;
    if (isRoot(Canonical) &&
        dos64_get_drive_info(driveOf(Canonical) + 1, &Drive) >= 0) {
      memset(&Info, 0, sizeof(Info));
      Info.attributes = DOS64_ATTR_DIRECTORY;
      Info.drive = static_cast<uint8_t>(driveOf(Canonical));
      Return = 0;
    } else {
      EC = dos64::errorCode(Return);
    }
  }
  if (EC) {
    if (EC == errc::no_such_file_or_directory)
      Result = file_status(file_type::file_not_found);
    else
      Result = file_status(file_type::status_error);
    return EC;
  }
  Result = statusOf(Info, fileNumber(Canonical));
  return std::error_code();
}

std::error_code status(int FD, file_status &Result) {
  sandbox::violationIfEnabled();

  dos64_file_info Info;
  int64_t Return = dos64_handle_info(FD, &Info);
  if (Return < 0) {
    Result = file_status(file_type::status_error);
    return dos64::errorCode(Return);
  }
  // The file's number comes from the path it was opened with; a handle opened
  // elsewhere gets one of its own, as long as it stays open.
  auto &Paths = dos64::handlePaths();
  auto It = Paths.find(FD);
  uint64_t Number = It != Paths.end() ? fileNumber(It->second)
                                      : 0xFFFF000000000000ull | unsigned(FD);
  Result = statusOf(Info, Number);
  return std::error_code();
}

unsigned getUmask() { return 0; }

std::error_code setPermissions(const Twine &Path, perms Permissions) {
  SmallString<128> PathStorage;
  StringRef P = Path.toNullTerminatedStringRef(PathStorage);
  int64_t Attributes = dos64_get_attributes(P.begin());
  if (Attributes < 0)
    return dos64::errorCode(Attributes);
  if (Permissions & all_write)
    Attributes &= ~DOS64_ATTR_READ_ONLY;
  else
    Attributes |= DOS64_ATTR_READ_ONLY;
  int64_t Return = dos64_set_attributes(
      P.begin(), static_cast<unsigned>(Attributes) & ~DOS64_ATTR_DIRECTORY);
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

std::error_code setPermissions(int FD, perms Permissions) {
  auto &Paths = dos64::handlePaths();
  auto It = Paths.find(FD);
  if (It == Paths.end())
    return make_error_code(errc::operation_not_permitted);
  return setPermissions(It->second, Permissions);
}

std::error_code setLastAccessAndModificationTime(int FD, TimePoint<> AccessTime,
                                                 TimePoint<> ModificationTime) {
  dos64_time Accessed = dos64::fromTimePoint(AccessTime);
  dos64_time Modified = dos64::fromTimePoint(ModificationTime);
  int64_t Return = dos64_set_file_times(FD, nullptr, &Modified, &Accessed);
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

/// Reads @p Size bytes at @p Offset without moving the handle's position.
static std::error_code readAt(int FD, void *Buffer, size_t Size,
                              uint64_t Offset, size_t *BytesRead = nullptr) {
  int64_t Position = dos64_seek(FD, 0, DOS64_SEEK_CURRENT);
  if (Position < 0)
    return dos64::errorCode(Position);
  int64_t Return = dos64_seek(FD, static_cast<int64_t>(Offset), DOS64_SEEK_SET);
  size_t Total = 0;
  while (Return >= 0 && Total < Size) {
    Return = dos64_read(FD, static_cast<char *>(Buffer) + Total, Size - Total);
    if (Return <= 0)
      break;
    Total += static_cast<size_t>(Return);
  }
  dos64_seek(FD, Position, DOS64_SEEK_SET);
  if (Return < 0)
    return dos64::errorCode(Return);
  if (BytesRead)
    *BytesRead = Total;
  return std::error_code();
}

// DOS64 maps no files: the region is a copy of the file, and one mapped to be
// written goes back to the file through a handle of its own.
std::error_code mapped_file_region::init(int FD, uint64_t Offset, mapmode Mode,
                                         const char *Name) {
  assert(Size != 0);

  void *Block = dos64_allocate(Size, DOS64_MEMORY_ZERO);
  if (DOS64_FAILED(Block))
    return dos64::errorCode(reinterpret_cast<intptr_t>(Block));
  if (std::error_code EC = readAt(FD, Block, Size, Offset)) {
    dos64_free(Block);
    return EC;
  }
  if (Mode == readwrite) {
    int64_t Handle = dos64_duplicate(FD);
    if (Handle < 0) {
      dos64_free(Block);
      return dos64::errorCode(Handle);
    }
    this->FD = static_cast<int>(Handle);
    this->Offset = Offset;
  }
  Mapping = Block;
  return std::error_code();
}

mapped_file_region::mapped_file_region(int fd, mapmode mode, size_t length,
                                       uint64_t offset, std::error_code &ec,
                                       const char *name)
    : Size(length), Mode(mode) {
  sandbox::violationIfEnabled();

  ec = init(fd, offset, mode, name);
  if (ec)
    copyFrom(mapped_file_region());
}

void mapped_file_region::unmapImpl() {
  if (!Mapping)
    return;
  if (Mode == readwrite) {
    (void)sync();
    dos64_close(FD);
  }
  dos64_free(Mapping);
}

std::error_code mapped_file_region::sync() const {
  if (Mode != readwrite)
    return std::error_code();
  int64_t Return = dos64_seek(FD, static_cast<int64_t>(Offset), DOS64_SEEK_SET);
  size_t Total = 0;
  while (Return >= 0 && Total < Size) {
    Return = dos64_write(FD, static_cast<const char *>(Mapping) + Total,
                         Size - Total);
    if (Return <= 0)
      break;
    Total += static_cast<size_t>(Return);
  }
  if (Return >= 0 && Total < Size)
    return make_error_code(errc::no_space_on_device);
  if (Return >= 0)
    Return = dos64_flush(FD);
  if (Return < 0)
    return dos64::errorCode(Return);
  return std::error_code();
}

void mapped_file_region::dontNeedImpl() {}

void mapped_file_region::willNeedImpl() {}

void mapped_file_region::randomAccessImpl() {}

int mapped_file_region::alignment() { return Process::getPageSizeEstimate(); }

namespace {
/// A directory being read: DOS64's search, and the match it has not given yet.
struct DirectorySearch {
  int64_t Search = -1;
  bool Pending = false;
  dos64_find_data Data;
};
} // namespace

static file_type findType(const dos64_find_data &Data) {
  return (Data.info.attributes & DOS64_ATTR_DIRECTORY)
             ? file_type::directory_file
             : file_type::regular_file;
}

std::error_code detail::directory_iterator_construct(detail::DirIterState &it,
                                                     StringRef path,
                                                     bool follow_symlinks) {
  sandbox::violationIfEnabled();

  SmallString<128> Pattern(path);
  path::append(Pattern, "*.*");
  auto *Search = new DirectorySearch;
  int64_t Return = dos64_find_first(
      Pattern.c_str(),
      DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY,
      &Search->Data);
  if (Return < 0) {
    delete Search;
    std::error_code EC = dos64::errorCode(Return);
    // An empty directory has no matches; a missing one is an error.
    if (Return == -DOS64_E_NO_MORE_FILES ||
        (EC == errc::no_such_file_or_directory &&
         is_directory(Twine(path)))) {
      it.IterationHandle = 0;
      it.CurrentEntry = directory_entry();
      return std::error_code();
    }
    return EC;
  }
  Search->Search = Return;
  Search->Pending = true;
  it.IterationHandle = reinterpret_cast<intptr_t>(Search);
  // Add something for replace_filename to replace.
  SmallString<128> Directory(path);
  path::append(Directory, ".");
  it.CurrentEntry = directory_entry(Directory.str(), follow_symlinks);
  return directory_iterator_increment(it);
}

std::error_code detail::directory_iterator_destruct(detail::DirIterState &it) {
  if (it.IterationHandle) {
    auto *Search = reinterpret_cast<DirectorySearch *>(it.IterationHandle);
    dos64_find_close(Search->Search);
    delete Search;
  }
  it.IterationHandle = 0;
  it.CurrentEntry = directory_entry();
  return std::error_code();
}

std::error_code detail::directory_iterator_increment(detail::DirIterState &It) {
  sandbox::violationIfEnabled();

  auto *Search = reinterpret_cast<DirectorySearch *>(It.IterationHandle);
  if (!Search)
    return directory_iterator_destruct(It);
  while (true) {
    if (!Search->Pending) {
      int64_t Return = dos64_find_next(Search->Search, &Search->Data);
      if (Return == -DOS64_E_NO_MORE_FILES)
        return directory_iterator_destruct(It);
      if (Return < 0)
        return dos64::errorCode(Return);
    }
    Search->Pending = false;
    StringRef Name(Search->Data.name);
    if (Name == "." || Name == "..")
      continue;
    file_status Status = statusOf(Search->Data.info, 0);
    It.CurrentEntry.replace_filename(Name, findType(Search->Data), Status);
    return std::error_code();
  }
}

ErrorOr<basic_file_status> directory_entry::status() const {
  sandbox::violationIfEnabled();

  file_status s;
  if (auto EC = fs::status(Path, s, FollowSymlinks))
    return EC;
  return s;
}

static unsigned nativeOpenFlags(CreationDisposition Disp, OpenFlags Flags,
                                FileAccess Access) {
  unsigned Result = 0;
  if (Access == FA_Read)
    Result |= DOS64_OPEN_READ;
  else if (Access == FA_Write)
    Result |= DOS64_OPEN_WRITE;
  else if (Access == (FA_Read | FA_Write))
    Result |= DOS64_OPEN_READ_WRITE;

  // Append opens an existing file, as on Unix and Windows.
  if (Flags & OF_Append)
    Disp = CD_OpenAlways;

  if (Disp == CD_CreateNew)
    Result |= DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE;
  else if (Disp == CD_CreateAlways)
    Result |= DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
  else if (Disp == CD_OpenAlways)
    Result |= DOS64_OPEN_CREATE;

  if (Flags & OF_Append)
    Result |= DOS64_OPEN_APPEND;
  if (!(Flags & OF_ChildInherit))
    Result |= DOS64_OPEN_NO_INHERIT;
  return Result;
}

std::error_code openFile(const Twine &Name, int &ResultFD,
                         CreationDisposition Disp, FileAccess Access,
                         OpenFlags Flags, unsigned Mode) {
  sandbox::violationIfEnabled();

  SmallString<128> Storage;
  StringRef P = Name.toNullTerminatedStringRef(Storage);
  if (hasWildcards(P))
    return make_error_code(errc::invalid_argument);
  // DOS opens a directory as a file: refuse, as other systems do.
  int64_t Attributes = dos64_get_attributes(P.begin());
  if (Attributes >= 0 && (Attributes & DOS64_ATTR_DIRECTORY))
    return make_error_code(errc::is_a_directory);
  int64_t Return =
      dos64_open(P.begin(), nativeOpenFlags(Disp, Flags, Access),
                 (Mode & owner_write) ? 0 : DOS64_ATTR_READ_ONLY);
  if (Return < 0) {
    ResultFD = -1;
    std::error_code EC = dos64::errorCode(Return);
    // DOS reports an existing file that may not be replaced as access denied.
    if (Disp == CD_CreateNew && Attributes >= 0)
      return make_error_code(errc::file_exists);
    return EC;
  }
  ResultFD = static_cast<int>(Return);
  std::string Canonical;
  if (!canonicalPath(P, Canonical))
    dos64::rememberHandle(ResultFD, Canonical);
  else
    dos64::forgetHandle(ResultFD);
  return std::error_code();
}

Expected<int> openNativeFile(const Twine &Name, CreationDisposition Disp,
                             FileAccess Access, OpenFlags Flags,
                             unsigned Mode) {
  sandbox::violationIfEnabled();

  int FD;
  std::error_code EC = openFile(Name, FD, Disp, Access, Flags, Mode);
  if (EC)
    return errorCodeToError(EC);
  return FD;
}

std::error_code openFileForRead(const Twine &Name, int &ResultFD,
                                OpenFlags Flags,
                                SmallVectorImpl<char> *RealPath) {
  sandbox::violationIfEnabled();

  std::error_code EC =
      openFile(Name, ResultFD, CD_OpenExisting, FA_Read, Flags, 0666);
  if (EC)
    return EC;

  if (!RealPath)
    return std::error_code();
  RealPath->clear();
  auto &Paths = dos64::handlePaths();
  auto It = Paths.find(ResultFD);
  if (It != Paths.end())
    RealPath->append(It->second.begin(), It->second.end());
  return std::error_code();
}

Expected<file_t> openNativeFileForRead(const Twine &Name, OpenFlags Flags,
                                       SmallVectorImpl<char> *RealPath) {
  sandbox::violationIfEnabled();

  file_t ResultFD;
  std::error_code EC = openFileForRead(Name, ResultFD, Flags, RealPath);
  if (EC)
    return errorCodeToError(EC);
  return ResultFD;
}

file_t getStdinHandle() { return 0; }
file_t getStdoutHandle() { return 1; }
file_t getStderrHandle() { return 2; }

Expected<size_t> readNativeFile(file_t FD, MutableArrayRef<char> Buf) {
  sandbox::violationIfEnabled();

  int64_t NumRead = dos64_read(FD, Buf.data(), Buf.size());
  if (NumRead < 0)
    return errorCodeToError(dos64::errorCode(NumRead));
  return static_cast<size_t>(NumRead);
}

Expected<size_t> readNativeFileSlice(file_t FD, MutableArrayRef<char> Buf,
                                     uint64_t Offset) {
  sandbox::violationIfEnabled();

  size_t NumRead = 0;
  if (std::error_code EC = readAt(FD, Buf.data(), Buf.size(), Offset, &NumRead))
    return errorCodeToError(EC);
  return NumRead;
}

// One program runs at a time: a lock is always free.
std::error_code tryLockFile(int FD, std::chrono::milliseconds Timeout,
                            LockKind Kind) {
  return std::error_code();
}

std::error_code lockFile(int FD, LockKind Kind) { return std::error_code(); }

std::error_code unlockFile(int FD) { return std::error_code(); }

std::error_code closeFile(file_t &F) {
  sandbox::violationIfEnabled();

  file_t TmpF = F;
  F = kInvalidFile;
  return Process::SafelyCloseFileDescriptor(TmpF);
}

template <typename T>
static std::error_code remove_directories_impl(const T &Entry,
                                               bool IgnoreErrors) {
  std::error_code EC;
  directory_iterator Begin(Entry, EC, false);
  directory_iterator End;
  while (Begin != End) {
    auto &Item = *Begin;
    ErrorOr<basic_file_status> st = Item.status();
    if (st) {
      if (is_directory(*st)) {
        EC = remove_directories_impl(Item, IgnoreErrors);
        if (EC && !IgnoreErrors)
          return EC;
      }

      EC = fs::remove(Item.path(), true);
      if (EC && !IgnoreErrors)
        return EC;
    } else if (!IgnoreErrors) {
      return st.getError();
    }

    Begin.increment(EC);
    if (EC && !IgnoreErrors)
      return EC;
  }
  return std::error_code();
}

std::error_code remove_directories(const Twine &path, bool IgnoreErrors) {
  auto EC = remove_directories_impl(path, IgnoreErrors);
  if (EC && !IgnoreErrors)
    return EC;
  EC = fs::remove(path, true);
  if (EC && !IgnoreErrors)
    return EC;
  return std::error_code();
}

std::error_code real_path(const Twine &path, SmallVectorImpl<char> &dest,
                          bool expand_tilde) {
  sandbox::violationIfEnabled();

  dest.clear();
  if (path.isTriviallyEmpty())
    return std::error_code();

  std::string Canonical;
  if (std::error_code EC = canonicalPath(path.str(), Canonical))
    return EC;
  // Like realpath(), only names that exist have a real path.
  file_status Status;
  if (std::error_code EC = status(Canonical, Status))
    return EC;
  dest.append(Canonical.begin(), Canonical.end());
  return std::error_code();
}

std::error_code readlink(const Twine &path, SmallVectorImpl<char> &dest) {
  // Nothing is a link.
  dest.clear();
  return make_error_code(errc::invalid_argument);
}

} // end namespace fs

namespace path {

bool home_directory(SmallVectorImpl<char> &result) {
  // DOS has no users, so no homes but one a user may name.
  const char *Home = getenv("HOME");
  if (!Home || !*Home)
    return false;
  result.clear();
  result.append(Home, Home + strlen(Home));
  return true;
}

bool user_config_directory(SmallVectorImpl<char> &result) {
  return home_directory(result);
}

bool cache_directory(SmallVectorImpl<char> &result) {
  return home_directory(result);
}

void system_temp_directory(bool ErasedOnReboot, SmallVectorImpl<char> &Result) {
  Result.clear();
  // TEMP and TMP name it, as on DOS and Windows.
  for (const char *Name : {"TMP", "TEMP"}) {
    const char *Directory = getenv(Name);
    if (Directory && *Directory) {
      Result.append(Directory, Directory + strlen(Directory));
      return;
    }
  }
  // C:\TEMP when there is one, as DOS's tools made it, or else the current
  // directory.
  const char *Default = "C:\\TEMP";
  if (!fs::is_directory(Default))
    Default = ".";
  Result.append(Default, Default + strlen(Default));
}

} // end namespace path

} // end namespace sys
} // end namespace llvm