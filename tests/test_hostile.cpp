// Files that are made to keep a reader busy for hours. CTest stops this test after two minutes.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/report.hpp"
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

// Puts empty sections behind the only one, which are only in memory.
static std::vector<uint8_t> withSections(const std::vector<uint8_t>& pe, uint16_t count) {
  constexpr size_t kTable = 0x80 + 24 + 240;
  const size_t raw = (kTable + 40 * (count + 1u) + 0x1FF) / 0x200 * 0x200;
  std::vector<uint8_t> f(pe.begin(), pe.begin() + kTable + 40);
  f.resize(raw);
  PeBuilder::set16(f, 0x86, uint16_t(count + 1));
  PeBuilder::set32(f, kTable + 20, uint32_t(raw));
  const uint32_t next = PeBuilder::kBase + uint32_t((pe.size() - PeBuilder::kRaw + 0xFFF) / 0x1000 * 0x1000);
  for (uint32_t i = 0; i < count; i++) {
    const size_t s = kTable + 40 * (i + 1);
    PeBuilder::set32(f, s + 8, 1), PeBuilder::set32(f, s + 12, next + i * 0x1000);
  }
  PeBuilder::setImageSize(f);
  f.insert(f.end(), pe.begin() + PeBuilder::kRaw, pe.end());
  return f;
}

int main() {
  const std::vector<uint8_t> big = withImports(200000);
  const PeFile sections = readPe(withSections(big, 60000)).file;
  CHECK(sections.problems.empty() && sections.imports.size() == 1 && sections.imports[0].functions.size() == 200000);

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

  // the same with .NET files, for which every program has to be followed on its own
  Package references;
  PeBuilder dotNet;
  dotNet.dotNet = dotNet.isDll = true;
  dotNet.references = {"mscorlib"};
  for (size_t i = 0; i < 100; i++) dotNet.references.push_back("link" + std::to_string(i));
  for (size_t i = 0; i < 100; i++) references.add(link(i), dotNet.build());
  dotNet.isDll = false;
  for (size_t i = 0; i < 100; i++) references.add("tool" + std::to_string(i) + ".exe", dotNet.build());
  CHECK(check(references).exitCode(false) == 0);
  CHECK(check(references, few).exitCode(false) == 2);

  // thousands of installers of the runtime, and as many programs that lack it
  Package installers;
  PeBuilder lacks;
  lacks.dlls = {{"vcruntime140.dll", {"memset"}}};
  for (size_t i = 0; i < 3000; i++) {
    installers.add("d" + std::to_string(i) + "/app.exe", lacks.build());
    installers.add("d" + std::to_string(i) + "/vc_redist.x64.exe", b.build());
  }
  CHECK(check(installers).errors() == 0);

  // plugins for Python that nothing uses, each with a hundred DLLs that are missing
  Package boost;
  PeBuilder python;
  python.isDll = true;
  python.exports = {{"run", ""}};
  for (size_t i = 0; i < 100; i++) python.dlls.push_back({"python" + std::to_string(i) + ".dll", {"run"}});
  boost.add("app.exe", b.build());
  for (size_t i = 0; i < 1000; i++) boost.add("boost_python" + std::to_string(i) + ".dll", python.build());
  CHECK(check(boost).findings.empty());

  // a long manifest that is looked at for every DLL of every program
  Package old;
  PeBuilder uses, runtime90;
  runtime90.isDll = true;
  runtime90.exports = {{"run", ""}};
  runtime90.dlls = {{"msvcr90.dll", {"malloc"}}};
  for (size_t i = 0; i < 300; i++) uses.dlls.push_back({link(i), {"run"}});
  for (size_t i = 0; i < 300; i++) {
    old.add(link(i), runtime90.build());
    old.add("tool" + std::to_string(i) + ".exe", uses.build());
    old.add("tool" + std::to_string(i) + ".exe.manifest", repeated(" ", 1000000));
  }
  check(old);

  // many programs need the same DLLs, and each of those lacks another one
  using Dlls = std::vector<PeBuilder::Dll>;
  const auto file = [](bool isDll, const Dlls& dlls) {
    PeBuilder f;
    f.isDll = isDll;
    if (isDll) f.exports = {{"run", ""}};
    f.dlls = dlls;
    return f.build();
  };
  const auto numbered = [](const char* name, size_t i) { return name + std::to_string(i) + ".dll"; };
  Package same;
  Dlls needed;
  for (size_t i = 0; i < 2000; i++) needed.push_back({numbered("x", i), {"run"}});
  for (size_t i = 0; i < 1000; i++) same.add("tool" + std::to_string(i) + ".exe", file(false, needed));
  for (size_t i = 0; i < 2000; i++) same.add(numbered("x", i), file(true, {{numbered("gone", i), {"run"}}}));
  CHECK(check(same).findings.size() == 2000);

  // DLLs that are missing at the start and later, each for thousands of files
  Package later;
  Dlls gone;
  for (size_t i = 0; i < 600; i++) gone.push_back({numbered("gone", i), {"run"}});
  later.add("app.exe", file(false, gone));
  for (size_t i = 0; i < 1500; i++) later.add(numbered("x", i), file(true, gone));
  CHECK(check(later).errors() == 1);

  // a way of a thousand DLLs, and on each step another one is missing
  Package way;
  for (size_t i = 0; i < 600; i++) way.add("tool" + std::to_string(i) + ".exe", file(false, {{link(0), {"run"}}}));
  for (size_t i = 0; i < 1000; i++) way.add(link(i), file(true, {{numbered("gone", i), {"run"}}, {link(i + 1), {"run"}}}));
  CHECK(!textReport(check(way), {}, false).empty());

  // folders named lib, which cx_Freeze uses together with a library.zip, and thousands of other archives
  Package lib;
  for (size_t i = 0; i < 300; i++) {
    lib.add("p" + std::to_string(i) + "/app.exe", file(false, {{"own.dll", {"run"}}}));
    lib.add("q" + std::to_string(i) + "/lib/own.dll", file(true, {}));
  }
  for (size_t i = 0; i < 10000; i++) lib.add("z" + std::to_string(i) + ".zip", {});
  CHECK(check(lib).errors() == 1);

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

  // 20 million endings of a program name in one file
  std::vector<uint8_t> endings = b.build();
  const std::vector<uint8_t> manyEndings = repeated(".exe", 20000000);
  endings.insert(endings.end(), manyEndings.begin(), manyEndings.end());
  for (char c : std::string("|redist\\vc_redist.x64.exe")) endings.push_back(uint8_t(c));
  Package named;
  named.add("a.exe", endings);
  CHECK(named.files.size() == 1 && named.files[0].runtimeInstallers == std::vector<std::string>{"redist/vc_redist.x64.exe"});

  // a name that fits nearly everywhere in a program that looks for .NET
  std::vector<uint8_t> host = b.build();
  for (char c : std::string("hostfxr.dll")) host.push_back(uint8_t(c)), host.push_back(0);
  host.insert(host.end(), 4000000, uint8_t('a'));
  Package hosts;
  hosts.add(std::string(60000, 'a') + ".exe", host);
  CHECK(hosts.files.size() == 1 && !hosts.files[0].startsDotNet);

  // a small zip can hold files that take many gigabytes when all of them are kept
  Package full;
  full.room = 3000;
  full.add("a.exe", b.build());
  full.add("b.exe", big);
  full.add("c.exe.config", repeated("<a/>", 1000));
  CHECK(full.files.size() == 1 && full.unread.size() == 2 && full.dotNetSettings.empty());
  Package large;
  large.add("a.exe.config", repeated(" ", (16 << 20) + 1));
  CHECK(large.unread.size() == 1 && large.unread[0].why == "it is larger than 16 MB" && large.dotNetSettings.empty());

  // names that begin with the same thing thousands of times
  ZipBuilder dots;
  std::string far;
  for (int i = 0; i < 32000; i++) far += "./";
  for (int i = 0; i < 500; i++) dots.entries.push_back({far + std::to_string(i) + ".txt", {}, {}});
  dots.entries.push_back({far + "b.exe", b.build(), {}});
  const Package here = readZip(dots.build());
  CHECK(here.files.size() == 1 && here.files[0].path == "b.exe");

  // the same DLLs next to thousands of programs, needed at the start and later
  Package copies;
  PeBuilder tool, own, other;
  tool.dlls = {{"own.dll", {"f"}}};
  own.isDll = other.isDll = true;
  own.exports = {{"f", ""}}, other.exports = {{"g", ""}};
  own.dlls = {{"other.dll", {"g"}}};
  for (size_t i = 0; i < 2000; i++) {
    const std::string at = "d" + std::to_string(i) + "/";
    copies.add(at + "app.exe", i % 2 ? tool.build() : b.build());
    copies.add(at + "own.dll", own.build());
    copies.add((i % 3 ? at : "e" + at) + "other.dll", other.build());
  }
  CHECK(check(copies).checked == 6000);

  // a .NET program with millions of places that look like the beginning of a zip
  PeBuilder loads;
  loads.dotNet = true, loads.event = "AssemblyResolve", loads.references = {"mscorlib", "Lib"};
  std::vector<uint8_t> marks = loads.build();
  const std::vector<uint8_t> more = repeated("PK\x03\x04", 3000000);
  marks.insert(marks.end(), more.begin(), more.end());
  CHECK(!readPe(marks).file.dotNetBringsDlls);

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
