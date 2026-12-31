// SPDX-License-Identifier: GPL-3.0-or-later
#include "dotnet.hpp"

#include "package.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <iterator>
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
  bool isObject() {
    skipSpace();
    return at_ < s_.size() && s_[at_] == '{' && value();
  }

 private:
  // .NET allows comments in its settings
  void skipSpace() {
    while ((at_ = std::min(s_.find_first_not_of(kSpace, at_), s_.size())) < s_.size()) {
      const bool line = s_.substr(at_, 2) == "//";
      if (!line && s_.substr(at_, 2) != "/*") return;
      const size_t end = s_.find(line ? "\n" : "*/", at_ + 2);
      at_ = end == std::string_view::npos ? s_.size() : end + (line ? 1 : 2);
    }
  }

  bool take(char c) {
    skipSpace();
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

// Calls found with the place that stands in front of each mark, until it returns true.
template <class Found>
void eachMark(std::span<const uint8_t> exe, Found found) {
  static constexpr uint8_t kMark[] = {0x8b, 0x12, 0x02, 0xb9, 0x6a, 0x61, 0x20, 0x38, 0x72, 0x7b, 0x93, 0x02, 0x14, 0xd7, 0xa0, 0x32,
                                      0x13, 0xf5, 0xb9, 0xe6, 0xef, 0xae, 0x33, 0x18, 0xee, 0x3b, 0x2d, 0xce, 0x24, 0xb3, 0x6a, 0xae};
  const std::boyer_moore_horspool_searcher search(std::begin(kMark), std::end(kMark));
  for (auto it = std::search(exe.begin(), exe.end(), search); it != exe.end(); it = std::search(it + 1, exe.end(), search)) {
    const uint64_t mark = uint64_t(it - exe.begin()), header = mark < 8 ? 0 : number(exe, mark - 8, 8);
    if (header && found(header)) return;
  }
}

template <class Found>
void eachBundle(std::span<const uint8_t> exe, Found found) {
  eachMark(exe, [&](uint64_t header) { return header < exe.size() && found(header); });
}

constexpr std::string_view kFramework[] = {
#include "framework_dlls.inc"
};
static_assert(std::is_sorted(std::begin(kFramework), std::end(kFramework)));

// The tables of ECMA-335 II.22 up to ManifestResource, one letter for each column:
// 2 and 4 are numbers, S, G and B point into the lists of names, GUIDs and blobs, a to l into one of several tables, see kChoices.
// Any other column is ! and the number of the table that it points into, as a character.
struct Choice {
  int bits;
  std::string_view tables;
};
constexpr Choice kChoices[] = {
    {2, "\x02\x01\x1B"},                                                                              // a TypeDefOrRef
    {2, "\x04\x08\x17"},                                                                              // b HasConstant
    {5, "\x06\x04\x01\x02\x08\x09\x0A\x20\x0E\x17\x14\x11\x1A\x1B\x23\x26\x27\x28\x2A\x2C\x2B"},  // c HasCustomAttribute, without Module, which has one row
    {1, "\x04\x08"},                                                                                  // d HasFieldMarshal
    {2, "\x02\x06\x20"},                                                                              // e HasDeclSecurity
    {3, "\x02\x01\x1A\x06\x1B"},                                                                      // f MemberRefParent
    {1, "\x14\x17"},                                                                                  // g HasSemantics
    {1, "\x06\x0A"},                                                                                  // h MethodDefOrRef
    {1, "\x04\x06"},                                                                                  // i MemberForwarded
    {3, "\x06\x0A"},                                                                                  // j CustomAttributeType
    {2, "\x1A\x23\x01"},                                                                              // k ResolutionScope, without Module
    {2, "\x26\x23\x27"},                                                                              // l Implementation
};
constexpr std::string_view kTables[] = {
    "2SGGG", "kSS", "4SSa!\x04!\x06", "!\x04", "2SB", "!\x06", "422SB!\x08", "!\x08", "22S", "!\x02" "a", "fSB",  // 00 Module to 0A MemberRef
    "2bB", "cjB", "dB", "2eB", "24!\x02", "4!\x04", "B", "!\x02!\x14", "!\x14", "2Sa", "!\x02!\x17", "!\x17",     // 0B Constant to 16 PropertyPtr
    "2SB", "2!\x06g", "!\x02hh", "S", "B", "2iS!\x1A", "4!\x04", "44", "4", "422224BSS", "4", "444",               // 17 Property to 22 AssemblyOS
    "22224BSSB", "4!\x23", "444!\x23", "4SB", "44SSl", "44Sl",                                                    // 23 AssemblyRef to 28 ManifestResource
};
constexpr size_t kTypeDef = 2, kModuleRef = 0x1A, kAssemblyRef = 0x23, kResource = 0x28;

}  // namespace

bool isDotNetHost(std::span<const uint8_t> exe, std::string_view dll) {
  static constexpr uint8_t kLooksFor[] = {'h', 0, 'o', 0, 's', 0, 't', 0, 'f', 0, 'x', 0, 'r', 0, '.', 0, 'd', 0, 'l', 0, 'l', 0};
  const std::boyer_moore_horspool_searcher search(std::begin(kLooksFor), std::end(kLooksFor));
  if (std::search(exe.begin(), exe.end(), search) == exe.end()) return false;
  // compared only where a text ends, because a long name can fit nearly everywhere
  const auto isName = [&](size_t end) {
    return end >= dll.size() && std::equal(dll.rbegin(), dll.rend(), std::make_reverse_iterator(exe.begin() + ptrdiff_t(end)), [](char b, uint8_t a) { return char(a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
  };
  auto end = std::find(exe.begin(), exe.end(), 0);
  while (end != exe.end() && !isName(size_t(end - exe.begin()))) end = std::find(end + 1, exe.end(), 0);
  if (end == exe.end()) return false;
  bool packed = false;
  eachBundle(exe, [&](uint64_t) { return packed = true; });
  return !packed;
}

bool lacksBundle(std::span<const uint8_t> exe) {
  bool lacks = false;
  // A program that looks for the mark has it too, with something else in front, which is hardly ever a place in a file of up to 2 GB.
  eachMark(exe, [&](uint64_t header) { return lacks = header < kMaxFile && !number(exe, header, 4); });
  return lacks;
}

std::set<std::string> dllsPackedByCostura(std::span<const uint8_t> file) {
  // costura.name.dll, costura.name.dll.compressed, costura64.name.dll, costura_win_x64.name.dll
  constexpr std::string_view kEnd = ".dll";
  constexpr size_t kMaxName = 260, kMaxNames = 10000;
  const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
  std::set<std::string> dlls;
  for (size_t at = 0; dlls.size() < kMaxNames && (at = text.find("costura", at)) != std::string_view::npos; at++) {
    std::string_view name = text.substr(at, kMaxName);
    name = name.substr(0, name.find('\0'));
    const size_t dot = name.find('.'), end = name.rfind(kEnd);
    if (dot != std::string_view::npos && end != std::string_view::npos && end > dot) {
      dlls.insert(lower(name.substr(dot + 1, end - dot - 1 + kEnd.size())));
      at += end;
    }
  }
  return dlls;
}

std::set<std::string> filesInDeps(std::string_view depsJson, std::string_view rid) {
  std::string target;
  Json(depsJson, [&](const Json::Path& p, const std::string& text) {
    if (p.size() == 2 && p[0] == "runtimeTarget" && p[1] == "name") target = text;
  }).run();
  std::set<std::string> files;
  std::string file;
  constexpr size_t kMaxKey = 1000;  // no name of a file or target is as long, and it would be compared again for everything below it
  // targets, the target, a library, what kind of files, a file
  Json(depsJson, [&](const Json::Path& p, const std::string& text) {
    if (p.size() < 5 || p[0] != "targets" || p[1].size() > kMaxKey || p[4].size() > kMaxKey || p[1] != target) return;
    // Only once for each file, because it can have millions of texts below it. The name may end up in the report.
    if (p.size() == 5) file = lower(printable(p[4].substr(p[4].rfind('/') + 1)));
    if (!file.ends_with(".dll")) return;
    if (p.size() == 5 && (p[3] == "runtime" || p[3] == "native")) files.insert(file);
    if (p.size() == 6 && p[3] == "runtimeTargets" && p[5] == "rid" && text == rid) files.insert(file);
  }).run();
  return files;
}

bool isCompleteJson(std::string_view text) {
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  return Json(text, [](const Json::Path&, const std::string&) {}).isObject();
}

bool isCompleteXml(std::string_view text) {
  std::string xml = withoutComments(text);
  if (xml.starts_with("\xFF\xFE") || xml.starts_with("\xFE\xFF")) std::erase(xml, '\0');  // UTF-16
  for (size_t at = 0; (at = xml.find('<', at)) != std::string::npos; at++) {
    if (at + 1 == xml.size() || xml[at + 1] == '?' || xml[at + 1] == '!') continue;
    const size_t end = xml.find('>', at), name = std::min(xml.find_first_of(" \t\r\n/>", at), xml.size());
    return end != std::string::npos && (xml[end - 1] == '/' || xml.find("</" + xml.substr(at + 1, name - at - 1), end) != std::string::npos);
  }
  return false;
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
    // learn.microsoft.com/dotnet/core/versions/selection
    const std::string rolls = lower(quoted(config, "\"rollForward\"", ':'));
    return std::string(kind.before) + (v[0] ? std::to_string(v[0]) + "." + std::to_string(v[1]) : "") + std::string(v[0] ? kind.after : kind.after.substr(1)) + (rolls == "major" || rolls == "latestmajor" ? " or a newer one" : "");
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

DotNetNames dotNetNames(std::span<const uint8_t> b) {
  constexpr size_t kMaxNames = 100000;
  if (number(b, 0, 4) != 0x424A5342) return {};
  std::span<const uint8_t> tables, strings;
  uint64_t at = 16 + number(b, 12, 4);
  for (uint64_t streams = number(b, at + 2, 2), i = at += 4; streams && at < b.size(); streams--) {
    const uint64_t start = number(b, at, 4), size = number(b, at + 4, 4);
    std::string name;
    for (i = at + 8; i < b.size() && b[size_t(i)] && name.size() < 32; i++) name += char(b[size_t(i)]);
    at = i + 4 - (i - at) % 4;
    if (start > b.size()) return {};
    const auto stream = b.subspan(size_t(start), size_t(std::min<uint64_t>(size, b.size() - start)));
    if ((name == "#~" || name == "#-") && tables.empty()) tables = stream;
    if (name == "#Strings" && strings.empty()) strings = stream;
  }
  const uint64_t wide = number(tables, 6, 1), present = number(tables, 8, 8);
  uint64_t rows[64] = {};
  at = 24;
  for (size_t t = 0; t < 64; t++)
    if (present >> t & 1) rows[t] = number(tables, at, 4), at += 4;
  if (wide & 0x40) at += 4;

  auto width = [&](std::string_view columns, size_t& c) -> uint64_t {
    const char k = columns[c++];
    if (k == '2' || k == '4') return uint64_t(k - '0');
    if (k == 'S' || k == 'G' || k == 'B') return wide >> (k == 'S' ? 0 : k == 'G' ? 1 : 2) & 1 ? 4 : 2;
    if (k == '!') return rows[size_t(columns[c++])] > 0xFFFF ? 4 : 2;
    const Choice& choice = kChoices[k - 'a'];
    return std::any_of(choice.tables.begin(), choice.tables.end(), [&](char t) { return rows[size_t(t)] >= 1u << (16 - choice.bits); }) ? 4 : 2;
  };
  auto text = [&](uint64_t place) {
    std::string s;
    for (; place < strings.size() && strings[size_t(place)] && s.size() < 1024; place++) {
      const uint8_t c = strings[size_t(place)];
      s += c < 32 || c == 127 ? '?' : char(c);  // it may end up in the report
    }
    return s;
  };

  DotNetNames names;
  const auto add = [&](std::vector<std::string>& to, uint64_t place) {
    to.push_back(text(place));
    names.steps += 64 + (&to == &names.resources ? 16 : 4) * to.back().size();  // bringsDlls searches those again and again
  };
  static constexpr std::string_view kEvent = "AssemblyResolve";
  names.resolvesDlls = std::search(strings.begin(), strings.end(), kEvent.begin(), kEvent.end()) != strings.end();
  for (size_t t = 0; t < std::size(kTables); t++) {
    // every row has the same size, and only the name and the flags matter
    uint64_t size = 0, name = 0, flags = 0;
    int nth = 0;
    for (size_t c = 0; c < kTables[t].size(); nth++) {
      if (nth == (t == kAssemblyRef ? 6 : t == kResource ? 2 : 0)) name = size;
      if (nth == 4) flags = size;
      size += width(kTables[t], c);
    }
    if (rows[t] * size > tables.size() || at > tables.size() - rows[t] * size) return {};
    if (t == kModuleRef || t == kAssemblyRef || t == kResource) {
      if (rows[t] > kMaxNames) return {};
      for (uint64_t i = 0; i < rows[t]; i++) {
        const uint64_t row = at + i * size, place = number(tables, row + name, wide & 1 ? 4 : 2);
        if (t == kResource) {
          add(names.resources, place);
        } else if (t == kModuleRef) {
          add(names.calls, place);
        } else if (!(number(tables, row + flags, 4) & 0x200)) {  // the others belong to the Windows Runtime
          add(names.references, place);
        }
      }
    }
    at += rows[t] * size;
  }
  // The first type is always there. A file without others, such as netstandard.dll, only says where types are now and uses none of them.
  if (rows[kTypeDef] < 2) names.references.clear();
  return names;
}

bool bringsDlls(std::span<const uint8_t> exe, const DotNetNames& names) {
  if (!names.resolvesDlls) return false;
  static constexpr std::string_view kParts[] = {"costura", ".dll", ".exe", ".gz", ".zip", ".7z", ".lzma", ".compressed", ".deflate", ".bin", ".dat", "asmz:"};
  for (const std::string& r : names.resources) {
    const std::string name = lower(r);
    if (std::any_of(std::begin(kParts), std::end(kParts), [&](std::string_view part) { return name.find(part) != std::string::npos; })) return true;
  }
  const std::string_view all(reinterpret_cast<const char*>(exe.data()), exe.size());
  // a zip under any name; the name of each file in it is not compressed
  for (size_t at = 0; (at = all.find("PK\x03\x04", at)) != std::string_view::npos; at += 4) {
    const std::string_view header = all.substr(at, 30);
    if (header.size() < 30) break;
    const size_t length = uint8_t(header[26]) | uint8_t(header[27]) << 8;
    if (length < 4 || length > all.size() - at - 30) continue;
    const std::string ending = lower(all.substr(at + 30 + length - 4, 4));
    if (ending == ".dll" || ending == ".exe") return true;
  }
  // every program begins with this sentence, so a second one belongs to a DLL inside
  static constexpr std::string_view kStart = "This program cannot be run";
  const std::boyer_moore_horspool_searcher search(kStart.begin(), kStart.end());
  const auto first = std::search(all.begin(), all.end(), search);
  return first != all.end() && std::search(first + 1, all.end(), search) != all.end();
}

bool inFramework(std::string_view name) { return std::binary_search(std::begin(kFramework), std::end(kFramework), name); }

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
  for (size_t at = 0, end; (at = xml.find("<supportedRuntime", at)) != std::string::npos && (end = xml.find('>', at)) != std::string::npos; at = end) {
    const std::string_view element = std::string_view(xml).substr(at, end - at);
    any = true;
    const std::string_view runtime = quoted(element, " version", '=');
    if (runtime.empty()) return {};  // not understood, so nothing is claimed
    if (!runtime.starts_with("v4")) continue;
    // ".NETFramework,Version=v4.8.1" is the version that has to be there
    const std::string_view sku = quoted(element, " sku", '=');
    const size_t v = sku.find("Version=v");
    if (v == std::string_view::npos || version(sku.substr(v + 8)) <= has) return {};
    if (newer.empty()) newer = sku.substr(v + 9, std::min(sku.find_first_not_of("0123456789.", v + 9), sku.size()) - v - 9);  // it ends up in the report
  }
  if (!newer.empty()) return newer;
  return any || builtFor.starts_with("v2.") || builtFor.starts_with("v1.") ? "3.5" : "";
}

}  // namespace cleanpc
