// Which DLLs a fresh Windows installation has.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cleanpc {

struct WindowsBuild {
  std::string_view dataName;  // the name Winbindex uses
  std::string_view name;
  int build;
};

inline constexpr std::array<WindowsBuild, 19> kWindowsBuilds{{
    {"1507", "Windows 10 1507", 10240},       {"1511", "Windows 10 1511", 10586},
    {"1607", "Windows 10 1607", 14393},       {"1703", "Windows 10 1703", 15063},
    {"1709", "Windows 10 1709", 16299},       {"1803", "Windows 10 1803", 17134},
    {"1809", "Windows 10 1809", 17763},       {"1903", "Windows 10 1903", 18362},
    {"1909", "Windows 10 1909", 18363},       {"2004", "Windows 10 2004", 19041},
    {"20H2", "Windows 10 20H2", 19042},       {"21H1", "Windows 10 21H1", 19043},
    {"21H2", "Windows 10 21H2", 19044},       {"22H2", "Windows 10 22H2", 19045},
    {"11-21H2", "Windows 11 21H2", 22000},    {"11-22H2", "Windows 11 22H2", 22621},
    {"11-23H2", "Windows 11 23H2", 22631},    {"11-24H2", "Windows 11 24H2", 26100},
    {"11-25H2", "Windows 11 25H2", 26200},
}};

inline constexpr int kDefaultBuild = 19045;

enum class Arch { x86, x64, arm64 };

enum class Presence {
  always,   // on the oldest supported build and every later one
  partly,   // on some of those builds only
  never,
};

struct DllPresence {
  Presence state = Presence::never;
  std::string where;  // for "partly": the builds that have it
};

std::string lower(std::string_view s);

// oldestBuild is the oldest Windows the program has to start on.
DllPresence inWindows(std::string_view dll, Arch arch, int oldestBuild = kDefaultBuild);

// api-ms-win-*, ext-ms-* and two others are names Windows maps to real DLLs by itself.
// It never looks for them next to the program on Windows 10 and later.
bool isApiSet(std::string_view dll);

// Whether Windows 10 is known to have something behind that name.
bool isKnownApiSet(std::string_view dll);

}  // namespace cleanpc
