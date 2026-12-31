// SPDX-License-Identifier: GPL-3.0-or-later
#include "windows_list.hpp"

#include <algorithm>
#include <iterator>
#include <tuple>
#include <utility>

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

struct ApiSet {
  std::string_view name;
  uint32_t images;
  std::string_view dll;
};

constexpr ApiSet kApiSets[] = {
#include "api_sets.inc"
};

struct FunctionRow {
  std::string_view dll, name;
  uint32_t x64, x86;
};

constexpr FunctionRow kFunctions[] = {
#include "windows_functions.inc"
};

struct Image {
  int build;
  bool updated;  // Microsoft still puts updates into it, and they can bring functions that the first version of that Windows does not have
};

// Server 2022 stands for the time between Windows 10 and 11.
constexpr Image kImages[] = {{14393, true}, {17134, false}, {17763, true}, {18362, false}, {18363, false}, {19041, false}, {19042, false}, {20348, true}, {26100, true}};

InEachBuild fromImages(uint32_t states) {
  constexpr size_t kCount = std::size(kImages);
  std::array<Known, kCount> image;
  for (size_t i = 0; i < kCount; i++) image[i] = Known(states >> 2 * i & 3);
  // what an update of an older Windows brought and what every newer Windows has, an update has probably brought to this one as well
  for (size_t i = 0; i < kCount; i++) {
    if (kImages[i].updated || image[i] != Known::missing) continue;
    const auto there = [&](size_t from, size_t to) { return std::find(image.begin() + ptrdiff_t(from), image.begin() + ptrdiff_t(to), Known::there) != image.begin() + ptrdiff_t(to); };
    if (there(0, i) && there(i + 1, kCount)) image[i] = Known::unknown;
  }
  InEachBuild r{};
  for (size_t b = 0; b < r.size(); b++) {
    const auto next = std::lower_bound(std::begin(kImages), std::end(kImages), kWindowsBuilds[b].build, [](const Image& i, int build) { return i.build < build; });
    const size_t after = size_t(next - std::begin(kImages));
    if (after < kCount && next->build == kWindowsBuilds[b].build) r[b] = image[after];
    else if (after == kCount) r[b] = image[kCount - 1] == Known::there ? Known::there : Known::unknown;
    else if (after && image[after - 1] == image[after]) r[b] = image[after];
  }
  return r;
}

const ApiSet* findApiSet(std::string_view dll) {
  const std::string n = lower(dll);
  const std::string_view name = std::string_view(n).substr(0, n.rfind('-'));
  const auto it = std::lower_bound(std::begin(kApiSets), std::end(kApiSets), name, [](const ApiSet& a, std::string_view s) { return a.name < s; });
  return it != std::end(kApiSets) && it->name == name ? it : nullptr;
}

}  // namespace

std::string lower(std::string_view s) {
  std::string r(s);
  for (char& c : r)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return r;
}

namespace {

// 0 when it is not in the list
uint32_t maskOf(std::string_view dll, Arch arch) {
  const std::string name = lower(dll);
  auto it = std::lower_bound(std::begin(kRows), std::end(kRows), name, [](const Row& r, const std::string& n) { return r.name < n; });
  if (it == std::end(kRows) || it->name != name) return 0;
  // arm64 has the DLLs of x64, except for a few
  if (arch == Arch::arm64 && std::binary_search(std::begin(kNotOnArm64), std::end(kNotOnArm64), std::string_view(name))) return 0;
  return arch == Arch::x86 ? it->x86 : it->x64;
}

}  // namespace

DllPresence inWindows(std::string_view dll, Arch arch, int oldestBuild) {
  const uint32_t mask = maskOf(dll, arch);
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

bool isKnownApiSet(std::string_view dll) { return findApiSet(dll) != nullptr; }

InEachBuild apiSetInEachBuild(std::string_view dll) { return fromImages(findApiSet(dll)->images); }

std::string_view behindApiSet(std::string_view dll) { return findApiSet(dll)->dll; }

InEachBuild dllInEachBuild(std::string_view dll, Arch arch) {
  InEachBuild r;
  const uint32_t mask = maskOf(dll, arch);
  for (size_t i = 0; i < r.size(); i++) r[i] = mask >> i & 1 ? Known::there : Known::missing;
  return r;
}

std::optional<InEachBuild> functionInEachBuild(std::string_view dll, std::string_view function, Arch arch) {
  if (arch == Arch::arm64) return {};
  const std::string name = lower(dll);
  const auto it = std::lower_bound(std::begin(kFunctions), std::end(kFunctions), std::pair<std::string_view, std::string_view>(name, function), [](const FunctionRow& r, const auto& key) { return std::tie(r.dll, r.name) < std::tie(key.first, key.second); });
  if (it == std::end(kFunctions) || it->dll != name || it->name != function) return {};
  return fromImages(arch == Arch::x86 ? it->x86 : it->x64);
}

}  // namespace cleanpc
