// SPDX-License-Identifier: GPL-3.0-or-later
#include "windows_list.hpp"

#include <algorithm>

namespace cleanpc {
namespace {

struct Row {
  std::string_view name;
  uint32_t x64, x86;
};

constexpr Row kRows[] = {
#include "windows_dlls.inc"
};

constexpr std::string_view kNotOnArm64[] = {
#include "not_on_arm64.inc"
};

constexpr std::string_view kApiSets[] = {
#include "api_sets.inc"
};

}  // namespace

std::string lower(std::string_view s) {
  std::string r(s);
  for (char& c : r)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return r;
}

DllPresence inWindows(std::string_view dll, Arch arch, int oldestBuild) {
  const std::string name = lower(dll);
  auto it = std::lower_bound(std::begin(kRows), std::end(kRows), name, [](const Row& r, const std::string& n) { return r.name < n; });
  if (it == std::end(kRows) || it->name != name) return {};
  // arm64 has the DLLs of x64, except for a few
  if (arch == Arch::arm64 && std::binary_search(std::begin(kNotOnArm64), std::end(kNotOnArm64), std::string_view(name))) return {};
  const uint32_t mask = arch == Arch::x86 ? it->x86 : it->x64;
  bool all = true, any = false;
  std::string where;
  for (size_t i = 0; i < kWindowsBuilds.size(); i++) {
    if (kWindowsBuilds[i].build < oldestBuild) continue;
    if (mask >> i & 1) {
      any = true;
      where += (where.empty() ? "" : ", ") + std::string(kWindowsBuilds[i].name);
    } else {
      all = false;
    }
  }
  if (!any) return {};
  if (all) return {Presence::always, ""};
  return {Presence::partly, where};
}

bool isApiSet(std::string_view dll) {
  const std::string n = lower(dll);
  return n.starts_with("api-ms-win-") || n.starts_with("ext-ms-") || isKnownApiSet(n);
}

bool isKnownApiSet(std::string_view dll) {
  std::string n = lower(dll);
  if (n.ends_with(".dll")) n.resize(n.size() - 4);
  const size_t last = n.rfind('-');
  if (last == std::string::npos) return false;
  return std::binary_search(std::begin(kApiSets), std::end(kApiSets), std::string_view(n).substr(0, last));
}

}  // namespace cleanpc
