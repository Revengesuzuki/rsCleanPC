// Builds src/windows_dlls.inc from a checkout of the Winbindex data.
//   make_windows_list WINBINDEX/data/by_filename_compressed COMMIT > src/windows_dlls.inc
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/windows_list.hpp"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace cleanpc;

namespace {

std::string gunzip(const fs::path& path) {
  gzFile f = gzopen(path.string().c_str(), "rb");
  if (!f) throw std::runtime_error("cannot open");
  gzbuffer(f, 1 << 18);
  std::string out;
  std::vector<char> buf(1 << 20);
  int n;
  while ((n = gzread(f, buf.data(), unsigned(buf.size()))) > 0) out.append(buf.data(), size_t(n));
  int rc = gzclose(f);
  if (n < 0 || rc != Z_OK) throw std::runtime_error("damaged gzip data");
  return out;
}

// Just enough JSON to walk to the few keys we need and skip the rest.
class Json {
 public:
  explicit Json(const std::string& text) : p_(text.data()), end_(p_ + text.size()) {}

  void object(const std::function<void(const std::string&)>& member) {
    expect('{');
    if (take('}')) return;
    do {
      std::string key = string();
      expect(':');
      member(key);
    } while (take(','));
    expect('}');
  }

  void array(const std::function<void()>& item) {
    expect('[');
    if (take(']')) return;
    do item(); while (take(','));
    expect(']');
  }

  std::string string() {
    expect('"');
    std::string s;
    while (true) {
      char c = next();
      if (c == '"') return s;
      if (c == '\\') {
        c = next();
        if (c == 'u') {  // names we care about are ASCII
          for (int i = 0; i < 4; i++) next();
          c = '?';
        }
      }
      s += c;
    }
  }

  long number() {
    space();
    long v = 0;
    const char* start = p_;
    while (p_ < end_ && *p_ >= '0' && *p_ <= '9') v = v * 10 + (*p_++ - '0');
    if (p_ == start) fail();
    return v;
  }

  void skip() {
    int depth = 0;
    do {
      space();
      if (p_ >= end_) fail();
      char c = *p_;
      if (c == '"') {
        p_++;
        while (true) {
          char d = next();
          if (d == '\\') next();
          else if (d == '"') break;
        }
      } else if (c == '{' || c == '[') {
        depth++, p_++;
      } else if (c == '}' || c == ']') {
        depth--, p_++;
      } else if (c == ',' || c == ':') {
        if (!depth) fail();
        p_++;
      } else {
        while (p_ < end_ && !isBreak(*p_)) p_++;
      }
    } while (depth > 0);
  }

 private:
  static bool isBreak(char c) {
    return c == ',' || c == ':' || c == '}' || c == ']' || c == '{' || c == '[' || c == '"' || c == ' ' || c == '\n' || c == '\r' || c == '\t';
  }
  [[noreturn]] static void fail() { throw std::runtime_error("unexpected JSON"); }
  char next() {
    if (p_ >= end_) fail();
    return *p_++;
  }
  void space() {
    while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) p_++;
  }
  bool take(char c) {
    space();
    if (p_ < end_ && *p_ == c) return p_++, true;
    return false;
  }
  void expect(char c) {
    if (!take(c)) fail();
  }
  const char* p_;
  const char* end_;
};

struct Masks { uint32_t x64 = 0, x86 = 0; };

int buildIndex(const std::string& name) {
  for (size_t i = 0; i < kWindowsBuilds.size(); i++)
    if (kWindowsBuilds[i].dataName == name) return int(i);
  return -1;
}

void readFile(const fs::path& path, const std::string& dll, Masks& out) {
  const std::string text = gunzip(path);
  Json j(text);
  j.object([&](const std::string&) {  // one entry per distinct file
    long machine = 0;
    std::vector<std::pair<int, std::string>> places;
    j.object([&](const std::string& key) {
      if (key == "fileInfo") {
        j.object([&](const std::string& k) { k == "machineType" ? void(machine = j.number()) : j.skip(); });
      } else if (key == "windowsVersions") {
        j.object([&](const std::string& version) {
          j.object([&](const std::string& update) {
            if (update != "BASE") return j.skip();  // only what the install image contains
            int b = buildIndex(version);
            if (b < 0) throw std::runtime_error("unknown Windows version " + version);
            j.object([&](const std::string& k) {
              if (k != "sourcePaths") return j.skip();
              j.array([&] { places.emplace_back(b, lower(j.string())); });
            });
          });
        });
      } else {
        j.skip();
      }
    });
    for (auto& [b, where] : places) {
      if (where == "windows\\system32\\" + dll && (machine == 0 || machine == 0x8664)) out.x64 |= 1u << b;
      if (where == "windows\\syswow64\\" + dll && (machine == 0 || machine == 0x14c)) out.x86 |= 1u << b;
    }
  });
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: make_windows_list WINBINDEX_DATA_DIR COMMIT\n");
    return 2;
  }
  std::map<std::string, Masks> all;
  for (auto& e : fs::directory_iterator(argv[1])) {
    std::string name = lower(e.path().filename().string());
    const std::string tail = ".json.gz";
    if (name.size() <= tail.size() || !name.ends_with(tail)) continue;
    name.resize(name.size() - tail.size());
    if (!name.ends_with(".dll") && !name.ends_with(".drv") && !name.ends_with(".cpl") && !name.ends_with(".ocx")) continue;
    try {
      Masks p;
      readFile(e.path(), name, p);
      if (p.x64 || p.x86) all[name] = p;
    } catch (const std::exception& err) {
      fprintf(stderr, "%s: %s\n", name.c_str(), err.what());
      return 2;
    }
  }
  if (all.empty()) {
    fprintf(stderr, "no data found\n");
    return 2;
  }
  printf("// Generated by tools/make_windows_list from Winbindex commit %s. Do not edit.\n", argv[2]);
  printf("// Winbindex: https://github.com/m417z/winbindex, GPL-3.0.\n");
  printf("// name, bit mask of builds with it in System32 (x64), same for SysWOW64 (x86)\n");
  for (auto& [name, p] : all) printf("{\"%s\", 0x%05x, 0x%05x},\n", name.c_str(), p.x64, p.x86);
  for (size_t b = 0; b < kWindowsBuilds.size(); b++) {
    int x64 = 0, x86 = 0;
    for (auto& [name, p] : all) x64 += p.x64 >> b & 1, x86 += p.x86 >> b & 1;
    fprintf(stderr, "%-8s x64 %d  x86 %d\n", std::string(kWindowsBuilds[b].dataName).c_str(), x64, x86);
  }
}
