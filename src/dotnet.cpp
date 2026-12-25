// SPDX-License-Identifier: GPL-3.0-or-later
#include "dotnet.hpp"

#include "windows_list.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <vector>

namespace cleanpc {
namespace {

constexpr std::string_view kSpace = " \t\r\n";

// The text between the quotes after key and a separator, starting at from. Empty when it is not there.
std::string_view quoted(std::string_view text, std::string_view key, char separator, size_t from = 0) {
  for (size_t at = from; (at = text.find(key, at)) != std::string_view::npos; at++) {
    size_t p = text.find_first_not_of(kSpace, at + key.size());
    if (p == std::string_view::npos || text[p] != separator) continue;
    p = text.find_first_not_of(kSpace, p + 1);
    if (p == std::string_view::npos || (text[p] != '"' && text[p] != '\'')) continue;
    const size_t end = text.find(text[p], p + 1);
    return end == std::string_view::npos ? std::string_view{} : text.substr(p + 1, end - p - 1);
  }
  return {};
}

// "v4.7.2" and "4.7.2,Profile=Client" become {4, 7, 2}.
std::array<int, 3> version(std::string_view s) {
  std::array<int, 3> v{};
  size_t part = 0;
  for (char c : s.substr(s.starts_with('v') ? 1 : 0)) {
    if (c == '.') {
      if (++part == v.size()) break;
    } else if (c >= '0' && c <= '9' && v[part] < 100000) {
      v[part] = v[part] * 10 + (c - '0');
    } else {
      break;
    }
  }
  return v;
}

std::string withoutComments(std::string_view xml) {
  std::string s;
  while (true) {
    const size_t start = xml.find("<!--");
    s += xml.substr(0, start);
    const size_t end = start == std::string_view::npos ? start : xml.find("-->", start);
    if (end == std::string_view::npos) return s;
    xml.remove_prefix(end + 3);
  }
}

}  // namespace

bool isDotNetSettings(std::string_view name) { return name.ends_with(".exe.config") || name.ends_with(".runtimeconfig.json"); }

std::string separateRuntime(std::string_view config) {
  if (config.find("\"includedFrameworks\"") != std::string_view::npos) return {};
  // the most special one contains the others
  struct Kind {
    std::string_view name, before, after;
  };
  static constexpr Kind kKinds[] = {{"Microsoft.WindowsDesktop.App", ".NET ", " Desktop Runtime"}, {"Microsoft.AspNetCore.App", "ASP.NET Core ", " Runtime"}, {"Microsoft.NETCore.App", ".NET ", " Runtime"}};
  for (const Kind& kind : kKinds) {
    const size_t at = config.find("\"" + std::string(kind.name) + "\"");
    if (at == std::string_view::npos) continue;
    // {"name": "Microsoft.NETCore.App", "version": "8.0.0"}
    const std::string_view entry = config.substr(at, config.find('}', at) - at);
    const std::array<int, 3> v = version(quoted(entry, "\"version\"", ':'));
    return std::string(kind.before) + (v[0] ? std::to_string(v[0]) + "." + std::to_string(v[1]) : "") + std::string(v[0] ? kind.after : kind.after.substr(1));
  }
  return {};
}

std::string_view bundledRuntimeConfig(std::span<const uint8_t> exe) {
  // The build writes the place of the packed files in front of this mark (dotnet/runtime, src/native/corehost).
  static constexpr uint8_t kMark[] = {0x8b, 0x12, 0x02, 0xb9, 0x6a, 0x61, 0x20, 0x38, 0x72, 0x7b, 0x93, 0x02, 0x14, 0xd7, 0xa0, 0x32,
                                      0x13, 0xf5, 0xb9, 0xe6, 0xef, 0xae, 0x33, 0x18, 0xee, 0x3b, 0x2d, 0xce, 0x24, 0xb3, 0x6a, 0xae};
  auto number = [&](uint64_t at, int bytes) {
    uint64_t v = 0;
    if (at > exe.size() || exe.size() - at < uint64_t(bytes)) return uint64_t(0);
    for (int i = bytes; i-- > 0;) v = v << 8 | exe[size_t(at) + size_t(i)];
    return v;
  };
  const std::boyer_moore_horspool_searcher search(std::begin(kMark), std::end(kMark));
  for (auto it = std::search(exe.begin(), exe.end(), search); it != exe.end(); it = std::search(it + 1, exe.end(), search)) {
    const uint64_t mark = uint64_t(it - exe.begin());
    const uint64_t header = mark < 8 ? 0 : number(mark - 8, 8);
    // two numbers for the version, the number of files, a short name with its length, then where deps.json and runtimeconfig.json are
    if (!header || header >= exe.size() || number(header, 4) < 2) continue;
    const uint64_t length = number(header + 12, 1), places = header + 13 + length;
    if (length > 127) continue;
    const uint64_t at = number(places + 16, 8), size = number(places + 24, 8);
    if (at && at < exe.size() && size <= exe.size() - at && exe[size_t(at)] == '{') return {reinterpret_cast<const char*>(exe.data()) + at, size_t(size)};
  }
  return {};
}

std::string_view frameworkInWindows(int build) {
  // https://learn.microsoft.com/dotnet/framework/install/versions-and-dependencies
  struct Step {
    int build;
    std::string_view version;
  };
  static constexpr Step kSteps[] = {{22621, "4.8.1"}, {18362, "4.8"}, {17134, "4.7.2"}, {16299, "4.7.1"}, {15063, "4.7"}, {14393, "4.6.2"}, {10586, "4.6.1"}};
  for (const Step& s : kSteps)
    if (build >= s.build) return s.version;
  return "4.6";
}

std::string missingFramework(std::string_view builtFor, std::string_view settings, int build) {
  const std::string xml = withoutComments(settings);
  const std::array<int, 3> has = version(frameworkInWindows(build));
  std::string newer;
  bool any = false;
  for (size_t at = 0; (at = xml.find("<supportedRuntime", at)) != std::string::npos; at++) {
    const std::string_view element = std::string_view(xml).substr(at, xml.find('>', at) - at);
    any = true;
    const std::string_view runtime = quoted(element, " version", '=');
    if (runtime.empty()) return {};  // not understood, so nothing is claimed
    if (!runtime.starts_with("v4")) continue;
    // ".NETFramework,Version=v4.8.1" is the version that has to be there
    const std::string_view sku = quoted(element, " sku", '=');
    const size_t v = sku.find("Version=v");
    if (v == std::string_view::npos || version(sku.substr(v + 8)) <= has) return {};
    if (newer.empty()) newer = sku.substr(v + 9, sku.find(',', v) - v - 9);
  }
  if (!newer.empty()) return newer;
  return any || builtFor.starts_with("v2.") || builtFor.starts_with("v1.") ? "3.5" : "";
}

}  // namespace cleanpc
