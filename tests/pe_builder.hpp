// Makes small exe and DLL files in memory, so the tests need no Windows compiler.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct PeBuilder {
  struct Dll {
    std::string name;
    std::vector<std::string> functions;  // "#12" imports by number
    bool delayed = false;
  };
  struct Exported {
    std::string name;
    std::string forwardedTo;
  };

  bool hybrid = false;  // code for both arm64 and x64, or x64 code that works together with arm64
  uint32_t sizeOfCode = 0x200, startCode = 0x1000;  // the second is the address of a function that Windows calls when it loads the file, unless there are only zeros
  bool is64 = true, isDll = false, dotNet = false, mixed = false;  // mixed: .NET with native code
  int linkerMajor = 14, linkerMinor = 44;
  uint16_t subsystem = 3, machine = 0;  // machine 0 follows is64
  std::vector<Dll> dlls;
  std::vector<Exported> exports;
  std::vector<uint16_t> version;  // four numbers
  std::string manifest, dotNetVersion = "v4.0.30319";
  std::vector<std::string> references, packedFiles;  // for .NET: the DLLs it refers to, and the names of its resources
  std::vector<std::string> calls;  // for .NET: native DLLs that it calls
  bool onlyForwards = false;       // for .NET: no types of its own, like netstandard.dll
  std::string event;                                 // for .NET: an event that it handles
  size_t code = 0;  // bytes after the tables, which the reader has no use for

  static constexpr uint32_t kBase = 0x1000, kRaw = 0x400;
  // Drivers made with old tools keep everything at the same place in memory and in the file, in steps of 128 bytes.
  bool packed = false;
  size_t gameData = 0;  // Godot can put its data into a section of which only 8 bytes belong to the program

  std::vector<uint8_t> build() {
    body.clear();
    base = packed ? 0x480 : gameData ? kBase + 0x1000 : kBase;
    const uint32_t raw = packed ? base : kRaw;
    uint32_t dirs[16][2] = {};
    imports(false, dirs[1]);
    imports(true, dirs[13]);
    if (!exports.empty()) exportTable(dirs[0]);
    if (dotNet) {
      align(8);
      dirs[14][0] = here(), dirs[14][1] = 72;
      size_t o = body.size();
      body.resize(o + 72);
      set32(body, o + 16, mixed ? 0 : 1);
      const uint32_t metadata = here();
      metadataTables();
      set32(body, o + 8, metadata);
    }
    if (hybrid) {
      align(8);
      dirs[10][0] = here(), dirs[10][1] = 0xD0;
      const size_t o = body.size();
      body.resize(o + 0xD0);
      set32(body, o, 0xD0), set32(body, o + 0xC8, 0x401000);
    }
    if (!version.empty() || !manifest.empty()) resources(dirs[2]);
    body.resize(std::max(body.size() + code, size_t(1)));

    std::vector<uint8_t> f(raw);
    static constexpr uint8_t kDos[] = {'M', 'Z', 0x90, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0x40};
    std::copy(std::begin(kDos), std::end(kDos), f.begin());
    const size_t pe = 0x80, opt = pe + 24, optSize = is64 ? 240 : 224;
    set32(f, 0x3C, pe);
    set32(f, pe, 0x4550);
    set16(f, pe + 4, machine ? machine : is64 ? 0x8664 : 0x14C);
    set16(f, pe + 6, gameData ? 2 : 1);
    set16(f, pe + 20, uint16_t(optSize));
    set16(f, pe + 22, isDll ? 0x2002 : 0x0002);
    set16(f, opt, is64 ? 0x20B : 0x10B);
    f[opt + 2] = uint8_t(linkerMajor), f[opt + 3] = uint8_t(linkerMinor);
    set32(f, opt + (is64 ? 24 : 28), 0x400000);
    set32(f, opt + 4, sizeOfCode), set32(f, opt + 16, startCode != kBase ? startCode : std::any_of(body.begin(), body.begin() + ptrdiff_t(std::min(body.size(), size_t(16))), [](uint8_t b) { return b; }) ? base : 0);
    set32(f, opt + 32, packed ? 0x80 : 0x1000), set32(f, opt + 36, packed ? 0x80 : 0x200);
    set16(f, opt + 48, 6);  // the oldest Windows, a number that every real file has
    set32(f, opt + 60, raw);
    set16(f, opt + 68, subsystem);
    const size_t table = opt + (is64 ? 112 : 96);
    set32(f, table - 4, 16);
    for (size_t i = 0; i < 16; i++) set32(f, table + i * 8, dirs[i][0]), set32(f, table + i * 8 + 4, dirs[i][1]);
    size_t s = opt + optSize;
    if (gameData) {
      body.resize((body.size() + 0x1FF) / 0x200 * 0x200);
      set32(f, s + 8, 8), set32(f, s + 12, kBase), set32(f, s + 16, uint32_t(gameData)), set32(f, s + 20, uint32_t(raw + body.size()));
      s += 40;
    }
    std::copy_n(".text", 5, f.begin() + ptrdiff_t(s));
    set32(f, s + 8, uint32_t(body.size()));
    set32(f, s + 12, base);
    set32(f, s + 16, uint32_t(body.size()));
    set32(f, s + 20, raw);
    f.insert(f.end(), body.begin(), body.end());
    f.resize(f.size() + gameData, 'g');
    setImageSize(f);
    return f;
  }

  // The size in memory, up to the end of the last section. Windows refuses a file where it is wrong.
  static void setImageSize(std::vector<uint8_t>& f) {
    const auto number = [&](size_t at) { return uint32_t(f[at] | f[at + 1] << 8 | f[at + 2] << 16) | uint32_t(f[at + 3]) << 24; };
    const size_t opt = 0x80 + 24, last = opt + (number(0x80 + 20) & 0xFFFF) + 40 * ((number(0x80 + 4) >> 16) - 1);
    const uint32_t page = number(opt + 32), size = number(last + 8) ? number(last + 8) : number(last + 16);
    set32(f, opt + 56, (number(last + 12) + size + page - 1) / page * page);
  }

  static void set16(std::vector<uint8_t>& v, size_t o, uint16_t x) { v[o] = uint8_t(x), v[o + 1] = uint8_t(x >> 8); }
  static void set32(std::vector<uint8_t>& v, size_t o, uint32_t x) { set16(v, o, uint16_t(x)), set16(v, o + 2, uint16_t(x >> 16)); }

 private:
  std::vector<uint8_t> body;
  uint32_t base = kBase;

  uint32_t here() const { return base + uint32_t(body.size()); }
  void align(size_t n) {
    while (body.size() % n) body.push_back(0);
  }
  uint32_t text(const std::string& s) {
    uint32_t at = here();
    body.insert(body.end(), s.begin(), s.end());
    body.push_back(0);
    return at;
  }
  void word(uint32_t v) {
    body.resize(body.size() + 4);
    set32(body, body.size() - 4, v);
  }

  // The parts of ECMA-335 II.24 that say which other files a .NET program needs.
  void metadataTables() {
    std::vector<uint8_t> names{0}, tables(24);
    auto add16 = [&](size_t v) { tables.push_back(uint8_t(v)), tables.push_back(uint8_t(v >> 8)); };
    auto add32 = [&](size_t v) { add16(v), add16(v >> 16); };
    auto name = [&](const std::string& s) {
      const size_t at = names.size();
      names.insert(names.end(), s.begin(), s.end());
      names.push_back(0);
      return at;
    };
    const uint64_t present = 1 | 1 << 2 | uint64_t(calls.empty() ? 0 : 1) << 0x1A | uint64_t(event.empty() ? 0 : 1) << 0x0A | uint64_t(references.empty() ? 0 : 1) << 0x23 | uint64_t(packedFiles.empty() ? 0 : 1) << 0x28;
    tables[4] = 2;
    set32(tables, 8, uint32_t(present)), set32(tables, 12, uint32_t(present >> 32));
    add32(1), add32(onlyForwards ? 1 : 2);
    for (size_t n : {size_t(event.empty() ? 0 : 1), calls.size(), references.size(), packedFiles.size()})
      if (n) add32(n);
    add16(0), add16(name("app")), add16(0), add16(0), add16(0);           // Module
    for (int i = onlyForwards ? 1 : 0; i < 2; i++) add32(0), add16(name("Type")), add16(0), add16(0), add16(1), add16(1);  // TypeDef
    if (!event.empty()) add16(0), add16(name("add_" + event)), add16(0);  // MemberRef
    for (const std::string& s : calls) add16(name(s));                    // ModuleRef
    for (const std::string& s : references) {                             // AssemblyRef
      const bool windowsRuntime = s == "Windows";
      add32(4), add32(0), add32(windowsRuntime ? 0x200 : 0), add16(0), add16(name(s)), add16(0), add16(0);
    }
    for (const std::string& s : packedFiles) add32(0), add32(1), add16(name(s)), add16(0);  // ManifestResource

    std::string runtime = dotNetVersion + '\0';
    while (runtime.size() % 4) runtime += '\0';
    while (tables.size() % 4) tables.push_back(0);
    while (names.size() % 4) names.push_back(0);
    const size_t head = 16 + runtime.size() + 4 + 12 + 20;
    word(0x424A5342), word(0x00010001), word(0), word(uint32_t(runtime.size()));
    body.insert(body.end(), runtime.begin(), runtime.end());
    word(2u << 16);
    word(uint32_t(head)), word(uint32_t(tables.size())), word(0x7E23);  // #~
    word(uint32_t(head + tables.size())), word(uint32_t(names.size())), word(0x72745323), word(0x73676E69), word(0);  // #Strings
    body.insert(body.end(), tables.begin(), tables.end());
    body.insert(body.end(), names.begin(), names.end());
  }

  uint32_t thunks(const Dll& d) {
    std::vector<uint32_t> at;
    for (auto& f : d.functions) {
      if (f[0] == '#') {
        at.push_back(0);
        continue;
      }
      align(2);
      at.push_back(here());
      body.push_back(0), body.push_back(0);  // hint
      text(f);
    }
    align(8);
    uint32_t start = here();
    for (size_t i = 0; i <= at.size(); i++) {
      const bool number = i < at.size() && !at[i];
      uint32_t low = i == at.size() ? 0 : number ? uint32_t(std::stoi(d.functions[i].substr(1))) : at[i];
      const uint32_t flag = number ? 0x80000000u : 0;
      if (is64)
        word(low), word(flag);
      else
        word(low | flag);
    }
    return start;
  }

  void imports(bool delayed, uint32_t (&dir)[2]) {
    std::vector<std::pair<uint32_t, uint32_t>> rows;
    for (auto& d : dlls)
      if (d.delayed == delayed) {
        uint32_t n = text(d.name);
        rows.emplace_back(n, thunks(d));
      }
    if (rows.empty()) return;
    align(8);
    dir[0] = here();
    rows.emplace_back(0, 0);
    for (auto [name, table] : rows) {
      if (delayed) {
        word(name ? 1 : 0), word(name), word(0), word(table), word(table), word(0), word(0), word(0);
      } else {
        word(table), word(0), word(0), word(name), word(table);
      }
    }
    dir[1] = here() - dir[0];
  }

  void exportTable(uint32_t (&dir)[2]) {
    align(4);
    dir[0] = here();
    const uint32_t n = uint32_t(exports.size());
    const uint32_t functions = here() + 40, names = functions + 4 * n, ordinals = names + 4 * n;
    word(0), word(0), word(0), word(0), word(1), word(n), word(n), word(functions), word(names), word(ordinals);
    const size_t f = body.size();
    body.resize(f + 10 * n);
    for (uint32_t i = 0; i < n; i++) {
      set32(body, f + 4 * i, exports[i].forwardedTo.empty() ? 0x10 : text(exports[i].forwardedTo));
      set32(body, f + 4 * n + 4 * i, text(exports[i].name));
      set16(body, f + 8 * n + 2 * i, uint16_t(i));
    }
    dir[1] = here() - dir[0];
  }

  void resources(uint32_t (&dir)[2]) {
    align(8);
    dir[0] = here();
    const uint32_t root = here();
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> items;
    if (!version.empty()) {
      std::vector<uint8_t> v(92);
      set32(v, 40, 0xFEEF04BD);
      set16(v, 50, version[0]), set16(v, 48, version[1]), set16(v, 54, version[2]), set16(v, 52, version[3]);
      items.emplace_back(16, v);
    }
    if (!manifest.empty()) items.emplace_back(24, std::vector<uint8_t>(manifest.begin(), manifest.end()));
    const uint32_t n = uint32_t(items.size()), top = 16 + 8 * n;
    auto node = [&](uint32_t count) { word(0), word(0), word(0), word(count << 16); };
    node(n);
    for (uint32_t i = 0; i < n; i++) word(items[i].first), word(0x80000000u | (top + i * 64));
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t at = top + i * 64;
      node(1), word(1), word(0x80000000u | (at + 24));
      node(1), word(1033), word(at + 48);
      word(0), word(0), word(0), word(0);  // filled in below
    }
    for (uint32_t i = 0; i < n; i++) {
      const size_t entry = root - base + top + i * 64 + 48;
      align(8);
      set32(body, entry, here());
      set32(body, entry + 4, uint32_t(items[i].second.size()));
      body.insert(body.end(), items[i].second.begin(), items[i].second.end());
    }
    dir[1] = here() - dir[0];
  }
};
