// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_names.hpp"

#include <algorithm>
#include <iterator>

namespace cleanpc {
namespace {

constexpr std::string_view kFamilies[] = {"vcruntime", "msvcp", "msvcr", "concrt", "vccorlib", "vcomp", "vcamp", "mfcm", "mfc", "atl"};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Splits "msvcp140d_atomic_wait.dll" into 140 and "d_atomic_wait".
int split(std::string_view dll, std::string_view& rest) {
  if (!dll.ends_with(".dll")) return 0;
  dll.remove_suffix(4);
  for (std::string_view family : kFamilies) {
    if (!dll.starts_with(family)) continue;
    std::string_view s = dll.substr(family.size());
    size_t n = 0;
    int version = 0;
    while (n < s.size() && n < 4 && isDigit(s[n])) version = version * 10 + (s[n++] - '0');
    // 70, 71, 80, 90, 100, 110, 120, 140. msvcp60 and mfc42 are part of Windows.
    if (version < 70 || version > 199) return 0;
    rest = s.substr(n);
    return version;
  }
  return 0;
}

}  // namespace

int visualCppRuntime(std::string_view dll) {
  std::string_view rest;
  const int version = split(dll, rest);
  return rest.ends_with("_clr0400") ? 0 : version;  // comes with .NET, which is part of Windows
}

bool isDebugRuntime(std::string_view dll) {
  if (dll == "ucrtbased.dll" || dll == "msvcrtd.dll" || dll == "msvcp60d.dll") return true;
  std::string_view rest;
  if (!split(dll, rest)) return false;
  // vcruntime140d, msvcp140d_atomic_wait, mfc140ud, vcruntime140_1d, vcruntime140_threadsd, vcruntime140d_app
  static constexpr std::string_view kEndings[] = {"d", "ud", "d_atomic_wait", "d_codecvt_ids", "_1d", "_2d", "_threadsd", "d_app", "_1d_app", "_2d_app"};
  return std::find(std::begin(kEndings), std::end(kEndings), rest) != std::end(kEndings);
}

bool isSideBySideRuntime(std::string_view dll) {
  static constexpr std::string_view kNames[] = {"msvcr80.dll", "msvcp80.dll", "msvcm80.dll", "msvcr90.dll", "msvcp90.dll", "msvcm90.dll"};
  return std::find(std::begin(kNames), std::end(kNames), dll) != std::end(kNames);
}

bool isMinGwRuntime(std::string_view dll) {
  return dll.starts_with("libgcc_s_") || dll == "libstdc++-6.dll" || dll == "libwinpthread-1.dll" || dll == "libc++.dll" || dll == "libunwind.dll" || dll == "libgomp-1.dll";
}

bool isRuntimeInstaller(std::string_view file) {
  return (file.starts_with("vc_redist") || file.starts_with("vcredist") || file.starts_with("vc_runtime")) && (file.ends_with(".exe") || file.ends_with(".msi"));
}

}  // namespace cleanpc
