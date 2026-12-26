// Files that are made to keep a reader busy for hours. CTest stops this test after a minute.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "check.hpp"
#include "pe_builder.hpp"
#include "zip_builder.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace cleanpc;

static std::vector<uint8_t> repeated(const std::string& s, size_t times) {
  std::vector<uint8_t> b;
  for (size_t i = 0; i < times; i++) b.insert(b.end(), s.begin(), s.end());
  return b;
}

static std::vector<uint8_t> withImports(size_t functions) {
  PeBuilder b;
  b.dlls = {{"kernel32.dll", std::vector<std::string>(functions, "f")}};
  return b.build();
}

// Puts empty sections in front of the only one, all at the same place or one after the other.
static std::vector<uint8_t> withSections(const std::vector<uint8_t>& pe, uint16_t count, bool inOrder) {
  constexpr size_t kTable = 0x80 + 24 + 240;
  const size_t raw = (kTable + 40 * (count + 1u) + 0x1FF) / 0x200 * 0x200;
  std::vector<uint8_t> f(pe.begin(), pe.begin() + kTable);
  f.resize(raw);
  f[0x86] = uint8_t(count + 1), f[0x87] = uint8_t((count + 1) >> 8);
  auto put = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) f[at + size_t(i)] = uint8_t(v >> (8 * i));
  };
  // the real one first when they are in order, because it has the lowest address
  const size_t real = kTable + (inOrder ? 0 : 40u * count);
  std::copy_n(pe.begin() + kTable, 40, f.begin() + ptrdiff_t(real));
  put(real + 20, uint32_t(raw));
  for (uint32_t i = 0; i < count; i++) {
    const size_t s = kTable + 40 * (i + (inOrder ? 1 : 0));
    put(s + 8, 1), put(s + 12, 0x10000000 + (inOrder ? i * 0x1000 : 0));
  }
  f.insert(f.end(), pe.begin() + PeBuilder::kRaw, pe.end());
  return f;
}

int main() {
  const std::vector<uint8_t> big = withImports(200000);
  const PeFile sorted = readPe(withSections(big, 60000, true)).file, mixed = readPe(withSections(big, 60000, false)).file;
  CHECK(sorted.problems.empty() && sorted.imports.size() == 1 && sorted.imports[0].functions.size() == 200000);
  CHECK(mixed.problems.size() == 1 && mixed.problems[0] == "its sections are not in order");

  // a program that names the installer of the runtime very often, each time in another folder
  PeBuilder b;
  b.dlls = {{"kernel32.dll", {"Sleep"}}};
  std::vector<uint8_t> names = b.build();
  for (int i = 0; i < 400000; i++)
    for (char c : std::to_string(i) + "/vc_redist.x64.exe|") names.push_back(uint8_t(c));
  Package p;
  p.add("a.exe", names);
  CHECK(p.files.size() == 1 && !p.files[0].runtimeInstallers.empty());

  // many programs, and every DLL needs another one. Only the last one is missing.
  Package chain;
  const auto link = [](size_t i) { return "link" + std::to_string(i) + ".dll"; };
  PeBuilder first;
  first.dlls = {{link(0), {"run"}}};
  for (size_t i = 0; i < 200; i++) chain.add("tool" + std::to_string(i) + ".exe", first.build());
  for (size_t i = 0; i < 4000; i++) {
    PeBuilder d;
    d.isDll = true;
    d.exports = {{"run", ""}};
    d.dlls = {{link(i + 1), {"run"}}};
    chain.add(link(i), d.build());
  }
  const Report followed = check(chain);
  CHECK(followed.findings.size() == 1 && followed.findings[0].programs.size() == 200);
  const std::vector<std::string>& how = followed.findings[0].chain;
  CHECK(how.size() == 4002 && how.front() == "tool0.exe" && how[1] == link(0) && how.back() == link(4000));

  // DLLs that all load each other, without a program, take the number of files to the power of three
  Package tangled;
  PeBuilder each;
  each.isDll = true;
  each.exports = {{"run", ""}};
  for (size_t i = 0; i < 100; i++) each.dlls.push_back({link(i), {"run"}});
  for (size_t i = 0; i < 100; i++) tangled.add(link(i), each.build());
  CHECK(check(tangled).exitCode(false) == 0);
  Options few;
  few.maxSteps = 100000;
  const Report stopped = check(tangled, few);
  CHECK(stopped.exitCode(false) == 2 && stopped.unread.size() == 1 && stopped.unread[0].path == link(0));

  // functions that are passed on without an end, in one DLL and through 4,000 of them
  Package passed;
  PeBuilder all;
  all.isDll = true;
  for (size_t i = 0; i < 60000; i++) all.exports.push_back({"f" + std::to_string(i), "all.f" + std::to_string((i + 1) % 60000)});
  passed.add("all.dll", all.build());
  PeBuilder user;
  user.dlls = {{"all.dll", {}}, {"pass0.dll", {"run"}}};
  for (size_t i = 0; i < 60000; i += 3) user.dlls[0].functions.push_back("f" + std::to_string(i));
  passed.add("app.exe", user.build());
  for (size_t i = 0; i < 4000; i++) {
    PeBuilder d;
    d.isDll = true;
    d.exports = {{"run", "pass" + std::to_string(i + 1) + ".run"}};
    passed.add("pass" + std::to_string(i) + ".dll", d.build());
  }
  CHECK(check(passed).findings.empty());

  // settings with elements that never end
  PeBuilder net;
  net.dotNet = true;
  Package settings;
  settings.add("a.exe", net.build());
  settings.add("a.exe.config", repeated("<supportedRuntime ", 1000000));
  settings.add("b.exe", b.build());
  settings.add("b.exe.manifest", repeated("<dependentAssembly name=", 1000000));
  CHECK(check(settings).checked == 2);

  // the same limit for a folder as for a zip, instead of reading all of it into memory
  const std::filesystem::path folder = std::filesystem::temp_directory_path() / "rscleanpc-test-hostile";
  std::filesystem::create_directories(folder);
  std::ofstream(folder / "huge.exe", std::ios::binary) << "MZ";
  std::filesystem::resize_file(folder / "huge.exe", (uint64_t(1) << 31) + 1);
  const Package huge = readFolder(folder);
  std::filesystem::remove_all(folder);
  CHECK(huge.unread.size() == 1 && huge.unread[0].path == "huge.exe" && huge.unread[0].why == "it is larger than 2 GB");

  // thousands of files in a small zip that are all the same bytes
  ZipBuilder z;
  z.entries.assign(3, {"a.exe", b.build(), {}});
  for (size_t i = 1; i < 3; i++) z.entries[i].again = true;
  try {
    readZip(z.build());
    CHECK(!"files that overlap were read");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()) == "files in the zip file overlap");
  }
  return failures ? 1 : 0;
}
