// SPDX-License-Identifier: GPL-3.0-or-later
#include "dotnet.hpp"

#include "windows_list.hpp"

#include <algorithm>
#include <array>
#include <cctype>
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

// Walks through JSON and tells where every object and text is. Stops at the first mistake.
class Json {
 public:
  using Path = std::vector<std::string>;  // the keys that lead to a place
  // Called with an empty text for an object, and with the text for "key": "text".
  using Visit = std::function<void(const Path&, const std::string&)>;

  Json(std::string_view text, Visit visit) : s_(text), visit_(std::move(visit)) {}
  bool run() { return value(); }

 private:
  bool take(char c) {
    at_ = std::min(s_.find_first_not_of(kSpace, at_), s_.size());
    if (at_ == s_.size() || s_[at_] != c) return false;
    at_++;
    return true;
  }

  bool string(std::string& out) {
    out.clear();
    if (!take('"')) return false;
    while (at_ < s_.size()) {
      const char c = s_[at_++];
      if (c == '"') return true;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (at_ == s_.size()) return false;
      const char e = s_[at_++];
      if (e != 'u') {
        out += e == 'n' || e == 'r' || e == 't' || e == 'b' || e == 'f' ? ' ' : e;
        continue;
      }
      unsigned v = 0;
      for (int i = 0; i < 4; i++) {
        const char h = at_ < s_.size() ? s_[at_++] : 'x';
        if (!isxdigit(static_cast<unsigned char>(h))) return false;
        v = v * 16 + unsigned(h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
      }
      if (v < 0x80) {
        out += char(v);
      } else if (v < 0x800) {
        out += char(0xC0 | v >> 6), out += char(0x80 | (v & 63));
      } else {
        out += char(0xE0 | v >> 12), out += char(0x80 | (v >> 6 & 63)), out += char(0x80 | (v & 63));
      }
    }
    return false;
  }

  bool value() {
    if (path_.size() + lists_ > 32) return false;  // no real file is as deep
    std::string text;
    if (take('{')) {
      visit_(path_, "");
      if (take('}')) return true;
      do {
        if (!string(text) || !take(':')) return false;
        path_.push_back(text);
        if (!value()) return false;
        path_.pop_back();
      } while (take(','));
      return take('}');
    }
    if (take('[')) {
      if (take(']')) return true;
      lists_++;
      do {
        if (!value()) return false;
      } while (take(','));
      lists_--;
      return take(']');
    }
    if (at_ < s_.size() && s_[at_] == '"') {
      if (!string(text)) return false;
      visit_(path_, text);
      return true;
    }
    const size_t end = std::min(s_.find_first_of(",]} \t\r\n", at_), s_.size());
    const bool any = end > at_;
    at_ = end;
    return any;
  }

  std::string_view s_;
  Visit visit_;
  Path path_;
  size_t at_ = 0, lists_ = 0;
};

// The build writes the place of the packed files in front of this mark (dotnet/runtime, src/native/corehost).
// Returns that place, or 0 when nothing is packed into the exe.
uint64_t number(std::span<const uint8_t> b, uint64_t at, int bytes) {
  uint64_t v = 0;
  if (at > b.size() || b.size() - at < uint64_t(bytes)) return 0;
  for (int i = bytes; i-- > 0;) v = v << 8 | b[size_t(at) + size_t(i)];
  return v;
}

template <class Found>
void eachBundle(std::span<const uint8_t> exe, Found found) {
  static constexpr uint8_t kMark[] = {0x8b, 0x12, 0x02, 0xb9, 0x6a, 0x61, 0x20, 0x38, 0x72, 0x7b, 0x93, 0x02, 0x14, 0xd7, 0xa0, 0x32,
                                      0x13, 0xf5, 0xb9, 0xe6, 0xef, 0xae, 0x33, 0x18, 0xee, 0x3b, 0x2d, 0xce, 0x24, 0xb3, 0x6a, 0xae};
  const std::boyer_moore_horspool_searcher search(std::begin(kMark), std::end(kMark));
  for (auto it = std::search(exe.begin(), exe.end(), search); it != exe.end(); it = std::search(it + 1, exe.end(), search)) {
    const uint64_t mark = uint64_t(it - exe.begin()), header = mark < 8 ? 0 : number(exe, mark - 8, 8);
    if (header && header < exe.size() && found(header)) return;
  }
}

}  // namespace

bool isDotNetHost(std::span<const uint8_t> exe, std::string_view dll) {
  static constexpr uint8_t kLooksFor[] = {'h', 0, 'o', 0, 's', 0, 't', 0, 'f', 0, 'x', 0, 'r', 0, '.', 0, 'd', 0, 'l', 0, 'l', 0};
  const std::boyer_moore_horspool_searcher search(std::begin(kLooksFor), std::end(kLooksFor));
  if (std::search(exe.begin(), exe.end(), search) == exe.end()) return false;
  const std::string name = std::string(dll) + '\0';
  if (std::search(exe.begin(), exe.end(), name.begin(), name.end(), [](uint8_t a, char b) { return char(a >= 'A' && a <= 'Z' ? a + 32 : a) == b; }) == exe.end()) return false;
  bool packed = false;
  eachBundle(exe, [&](uint64_t) { return packed = true; });
  return !packed;
}

std::set<std::string> dllsPackedByCostura(std::span<const uint8_t> file) {
  // costura.name.dll, costura.name.dll.compressed, costura64.name.dll, costura_win_x64.name.dll
  static constexpr std::string_view kStart = "costura", kEnd = ".dll";
  constexpr size_t kMaxName = 260;
  const std::boyer_moore_horspool_searcher search(kStart.begin(), kStart.end());
  std::set<std::string> dlls;
  for (auto it = std::search(file.begin(), file.end(), search); it != file.end(); it = std::search(it + 1, file.end(), search)) {
    std::string name;
    for (auto c = it; c != file.end() && *c && name.size() < kMaxName; ++c) name += char(*c);
    const size_t dot = name.find('.'), end = name.rfind(kEnd);
    if (dot != std::string::npos && end != std::string::npos && end > dot) dlls.insert(lower(std::string_view(name).substr(dot + 1, end - dot - 1 + kEnd.size())));
  }
  return dlls;
}

std::set<std::string> filesInDeps(std::string_view depsJson, std::string_view rid) {
  std::string target;
  Json(depsJson, [&](const Json::Path& p, const std::string& text) {
    if (p.size() == 2 && p[0] == "runtimeTarget" && p[1] == "name") target = text;
  }).run();
  std::set<std::string> files;
  // targets, the target, a library, what kind of files, a file
  Json(depsJson, [&](const Json::Path& p, const std::string& text) {
    if (p.size() < 5 || p[0] != "targets" || p[1] != target) return;
    const std::string file = lower(p[4].substr(p[4].rfind('/') + 1));
    if (!file.ends_with(".dll")) return;
    if (p.size() == 5 && (p[3] == "runtime" || p[3] == "native")) files.insert(file);
    if (p.size() == 6 && p[3] == "runtimeTargets" && p[5] == "rid" && text == rid) files.insert(file);
  }).run();
  return files;
}

bool isDotNetSettings(std::string_view name) { return name.ends_with(".exe.config") || name.ends_with(".runtimeconfig.json") || name.ends_with(".deps.json"); }

bool bringsRuntime(std::string_view runtimeConfig) { return runtimeConfig.find("\"includedFrameworks\"") != std::string_view::npos; }

std::string separateRuntime(std::string_view config) {
  if (bringsRuntime(config)) return {};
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
  std::string_view config;
  eachBundle(exe, [&](uint64_t header) {
    // two numbers for the version, the number of files, a short name with its length, then where deps.json and runtimeconfig.json are
    if (number(exe, header, 4) < 2) return false;
    const uint64_t length = number(exe, header + 12, 1), places = header + 13 + length;
    if (length > 127) return false;
    const uint64_t at = number(exe, places + 16, 8), size = number(exe, places + 24, 8);
    if (!at || at >= exe.size() || size > exe.size() - at || exe[size_t(at)] != '{') return false;
    config = {reinterpret_cast<const char*>(exe.data()) + at, size_t(size)};
    return true;
  });
  return config;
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
