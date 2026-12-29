// SPDX-License-Identifier: GPL-3.0-or-later
// From Aionios Native (Puddz), xc3/src/xc3_save_date.
// xc3_save_date: saves that carry a date which cannot be ([xc3] save_dates).
//
// "Continue" on the title screen loads the save with the newest date inside. Until 2026-12-28 the game was told a wrong time: ahead by as
// long as the PC had been on, less an hour (services/time.cpp). Its saves are dated days ahead that way, and a save made after them with
// the right date looked older: "Continue" would have gone back to an old save until the calendar had caught up.
//
// Here a save's date is looked at when the game reads the file. A date later than the time the file was written cannot be right, and the
// game is given the file's time instead. The files themselves are not changed; the right date is in them once the game saves again. A
// save from a console was made before its file was written here, so its date stays.
//
// The date inside an XC3 save file, and what makes one impossible.
//
// A save (bf3game*.sav, bf3dlc*.sav) starts with the number 0xb368fa6a; at 0x18 is one 64-bit number, from the top: year 14 bits,
// month 4, day of the year (from 0) 9, day 5, hour 6, minute 6, second 6, milliseconds 14. Local time. A later date is a greater number.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>

#include "nxrt/config.h"
#include "nxrt/log.h"
#include "nxrt/services_api.h"

namespace xc3::save_date {

constexpr uint32_t kMagic = 0xb368fa6a;
constexpr uint64_t kAt = 0x18, kNeed = 0x20;

struct Date {
    uint32_t year = 0, month = 0, year_day = 0, day = 0, hour = 0, minute = 0, second = 0, ms = 0;
};

inline Date unpack(uint64_t v) {
    return {static_cast<uint32_t>(v >> 50), static_cast<uint32_t>(v >> 46 & 15), static_cast<uint32_t>(v >> 37 & 511), static_cast<uint32_t>(v >> 32 & 31),
            static_cast<uint32_t>(v >> 26 & 63), static_cast<uint32_t>(v >> 20 & 63), static_cast<uint32_t>(v >> 14 & 63), static_cast<uint32_t>(v & 0x3fff)};
}
inline uint64_t pack(const Date& d) {
    return uint64_t{d.year} << 50 | uint64_t{d.month} << 46 | uint64_t{d.year_day} << 37 | uint64_t{d.day} << 32 | uint64_t{d.hour} << 26 |
           uint64_t{d.minute} << 20 | uint64_t{d.second} << 14 | d.ms;
}
inline Date of(const std::tm& t) {
    return {static_cast<uint32_t>(t.tm_year + 1900), static_cast<uint32_t>(t.tm_mon + 1), static_cast<uint32_t>(t.tm_yday), static_cast<uint32_t>(t.tm_mday),
            static_cast<uint32_t>(t.tm_hour), static_cast<uint32_t>(t.tm_min), static_cast<uint32_t>(t.tm_sec), 0};
}

// `data`: the first `size` bytes of a save. `written`: when the file was written, local time; `limit`: a minute after that. A save cannot
// be made after its file was written: a date past `limit` is wrong and becomes `written`. True when it was changed; `was` is the old one.
inline bool correct(uint8_t* data, uint64_t size, const std::tm& written, const std::tm& limit, Date* was) {
    uint32_t magic = 0;
    uint64_t v = 0;
    if (size < kNeed) return false;
    std::memcpy(&magic, data, 4);
    std::memcpy(&v, data + kAt, 8);
    if (magic != kMagic || v <= std::max(pack(of(limit)), pack(of(written)))) return false;   // the clock may go back an hour in that minute
    *was = unpack(v);
    v = pack(of(written));
    std::memcpy(data + kAt, &v, 8);
    return true;
}

inline bool g_utc = false;      // [time] zone: the game is told UTC instead of the PC's own time

inline bool local(int64_t posix, std::tm* out) {
    const std::time_t t = static_cast<std::time_t>(posix);
#if defined(_WIN32)
    return (g_utc ? gmtime_s(out, &t) : localtime_s(out, &t)) == 0;
#else
    return (g_utc ? gmtime_r(&t, out) : localtime_r(&t, out)) != nullptr;
#endif
}

inline void on_save_io(const char* path, int64_t offset, uint8_t* data, uint64_t size, bool write, int64_t written) {
    if (write || offset != 0 || written <= 0) return;
    if (std::strncmp(path, "/bf3game", 8) != 0 && std::strncmp(path, "/bf3dlc", 7) != 0) return;
    std::tm at{}, limit{};
    Date was;
    if (!local(written, &at) || !local(written + 60, &limit) || !correct(data, size, at, limit, &was)) return;
    NXLOG_I("xc3", "save date: %s says %04u-%02u-%02u %02u:%02u, but the file was written %04d-%02d-%02d %02d:%02d: the game is given that", path + 1, was.year,
            was.month, was.day, was.hour, was.minute, at.tm_year + 1900, at.tm_mon + 1, at.tm_mday, at.tm_hour, at.tm_min);
}

inline void install() {
    if (!nxrt::config_get_bool("xc3", "save_dates", true)) return;
    std::string zone = nxrt::config_get_str("time", "zone", "host");
    for (char& c : zone) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    g_utc = zone == "utc";
    nxrt::services::fsapi::set_save_io_hook(on_save_io);
}

}  // namespace xc3::save_date
