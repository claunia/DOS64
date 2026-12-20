// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file DOS64.h
 * @brief What the DOS64 parts of LLVM's Support library share: errors and
 * times of DOS64's API in LLVM's terms (D109).
 */

#ifndef LLVM_LIB_SUPPORT_DOS64_DOS64_H
#define LLVM_LIB_SUPPORT_DOS64_DOS64_H

#include <dos64/dos64.h>
#include <cerrno>
#include <cstdint>
#include <string>
#include <system_error>
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Chrono.h"

namespace llvm
{
namespace sys
{
namespace dos64
{

/// The longest path DOS64 gives, with its terminator.
constexpr size_t MaxPath = 1024;

/// A negated DOS64 error, as syscalls return it, as an error_code; it also
/// goes to errno, for code that reads it.
inline std::error_code errorCode(int64_t Result)
{
    int Error = dos64_to_errno(Result);
    errno     = Error;
    return std::error_code(Error, std::generic_category());
}

/// Fills an error message, as the Unix MakeErrMsg() does; returns true.
inline bool makeErrMsg(std::string *ErrMsg, const std::string &Prefix, int64_t Result)
{
    if(ErrMsg) *ErrMsg = Prefix + ": " + errorCode(Result).message();
    return true;
}

/// Days since 1970-01-01 of a civil date, in the proleptic Gregorian calendar.
inline int64_t daysFromCivil(int64_t Year, unsigned Month, unsigned Day)
{
    Year -= Month <= 2;
    const int64_t  Era       = (Year >= 0 ? Year : Year - 399) / 400;
    const unsigned YearOfEra = static_cast<unsigned>(Year - Era * 400);
    const unsigned DayOfYear = (153 * (Month > 2 ? Month - 3 : Month + 9) + 2) / 5 + Day - 1;
    const unsigned DayOfEra  = YearOfEra * 365 + YearOfEra / 4 - YearOfEra / 100 + DayOfYear;
    return Era * 146097 + static_cast<int64_t>(DayOfEra) - 719468;
}

/// Seconds since the epoch, in UTC, of a DOS64 time, and the nanoseconds past
/// them. DOS keeps local time, which DOS64 converts to and from UTC in its zone,
/// at the offset in force then, as libc does (D257). An unknown time (year 0) is
/// the epoch.
inline int64_t toSeconds(const dos64_time &Time, uint32_t *Nanoseconds)
{
    if(Nanoseconds) *Nanoseconds = Time.year ? Time.hundredths * 10000000u : 0;
    if(!Time.year) return 0;
    dos64_zone_time Zone = {};
    Zone.local =
        daysFromCivil(Time.year, Time.month, Time.day) * 86400 + Time.hour * 3600 + Time.minute * 60 + Time.second;
    return dos64_convert_time(&Zone, DOS64_CONVERT_FROM_LOCAL) < 0 ? Zone.local : Zone.utc;
}

/// A time point as a DOS64 time.
inline dos64_time fromTimePoint(TimePoint<> Point)
{
    using namespace std::chrono;
    int64_t Nanoseconds = duration_cast<nanoseconds>(Point.time_since_epoch()).count();
    int64_t Seconds     = Nanoseconds / 1000000000;
    int64_t Fraction    = Nanoseconds % 1000000000;
    if(Fraction < 0)
    {
        Fraction += 1000000000;
        Seconds--;
    }
    dos64_zone_time Zone = {};
    Zone.utc             = Seconds;
    if(dos64_convert_time(&Zone, DOS64_CONVERT_FROM_UTC) >= 0) Seconds = Zone.local;
    int64_t Days = Seconds / 86400;
    int64_t Rest = Seconds % 86400;
    if(Rest < 0)
    {
        Rest += 86400;
        Days--;
    }
    Days += 719468;
    const int64_t  Era        = (Days >= 0 ? Days : Days - 146096) / 146097;
    const unsigned DayOfEra   = static_cast<unsigned>(Days - Era * 146097);
    const unsigned YearOfEra  = (DayOfEra - DayOfEra / 1460 + DayOfEra / 36524 - DayOfEra / 146096) / 365;
    const unsigned DayOfYear  = DayOfEra - (365 * YearOfEra + YearOfEra / 4 - YearOfEra / 100);
    const unsigned MonthIndex = (5 * DayOfYear + 2) / 153;
    const unsigned Month      = MonthIndex < 10 ? MonthIndex + 3 : MonthIndex - 9;
    dos64_time     Time       = {};
    Time.year                 = static_cast<uint16_t>(static_cast<int64_t>(YearOfEra) + Era * 400 + (Month <= 2));
    Time.month                = static_cast<uint8_t>(Month);
    Time.day                  = static_cast<uint8_t>(DayOfYear - (153 * MonthIndex + 2) / 5 + 1);
    Time.hour                 = static_cast<uint8_t>(Rest / 3600);
    Time.minute               = static_cast<uint8_t>(Rest / 60 % 60);
    Time.second               = static_cast<uint8_t>(Rest % 60);
    Time.hundredths           = static_cast<uint8_t>(Fraction / 10000000);
    return Time;
}

/// Remembers the canonical path a handle was opened with, which gives the
/// handle's file its identity, as DOS has no file numbers (Path.inc).
void rememberHandle(int Handle, StringRef CanonicalPath);

/// Forgets what rememberHandle() remembered, when the handle is closed.
void forgetHandle(int Handle);

}  // namespace dos64
}  // namespace sys
}  // namespace llvm

#endif  // LLVM_LIB_SUPPORT_DOS64_DOS64_H