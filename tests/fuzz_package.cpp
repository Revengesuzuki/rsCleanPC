// Whole packages with damaged, cut, oversized and nested files, from the zip to the finished report.
// It must never crash, hang or print something that a terminal could take for a command.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "pe_builder.hpp"
#include "zip_builder.hpp"

#include <random>
#include <stdexcept>

using namespace cleanpc;

namespace {

std::mt19937 random_(20261226);
size_t below(size_t n) { return random_() % n; }
template <class List>
auto pick(const List& l) {
  return l[below(std::size(l))];
}

const std::vector<std::string> kFolders = {"", "bin/", "bin/x86/", "_internal/", "lib/", "a/b/c/", "plugins/platforms/"};
const std::vector<std::string> kDlls = {"a.dll", "b.dll", "c.dll", "KERNEL32.dll", "VCRUNTIME140.dll", "msvcp140.dll", "msvcr90.dll", "vcruntime140d.dll", "ucrtbase.dll", "Qt6Gui.dll", "app.exe",
                                        "api-ms-win-crt-heap-l1-1-0.dll", "api-ms-win-none-l9-9-9.dll", "vulkan-1.dll", "coreclr.dll", "hostfxr.dll", "x", "\x1b[31m.dll", "\xC2\x9B.dll", "libgcc_s_seh-1.dll",
                                        "icu.dll", "api-ms-win-core-console-l1-2-0.dll", "api-ms-win-core-processthreads-l1-1-3.dll"};
const std::vector<std::string> kNames = {"app.exe", "tool.exe", "app.dll", "a.dll", "b.dll", "c.dll", "msvcp140.dll", "vcruntime140.dll", "hostfxr.dll", "vc_redist.x64.exe", "d.bin", "s.scr", "\xFF\xFE.exe", "n\nl.dll", "Qt6Gui.dll", "qwindows.dll"};
const std::vector<std::string> kSettings = {"app.deps.json", "app.runtimeconfig.json", "app.exe.config", "app.exe.manifest", "tool.exe.config"};
const std::vector<std::string> kTexts = {
    R"({"runtimeTarget":{"name":"t"},"targets":{"t":{"x/1":{"runtime":{"lib/a.dll":{},"b.dll":{}},"native":{"coreclr.dll":{}},"runtimeTargets":{"r/c.dll":{"rid":"win-x64"}}}}}})",
    R"({"runtimeOptions":{"framework":{"name":"Microsoft.NETCore.App","version":"8.0.0"}}})",
    R"({"runtimeOptions":{"includedFrameworks":[{"name":"Microsoft.NETCore.App","version":"8.0.0"}]}})",
    R"(<configuration><startup><supportedRuntime version="v4.0" sku=".NETFramework,Version=v4.8.1"/></startup></configuration>)",
    R"(<assembly><dependency><dependentAssembly><assemblyIdentity name="Microsoft.VC90.CRT"/></dependentAssembly></dependency></assembly>)",
};

std::vector<uint8_t> program(bool isDll) {
  PeBuilder b;
  b.isDll = isDll;
  b.is64 = below(4) != 0;
  if (!below(8)) b.machine = pick(std::vector<uint16_t>{0xAA64, 0x1C4, 0x200, 0});
  if (!below(12)) b.subsystem = pick(std::vector<uint16_t>{0, 1, 2, 10, 0xFFFF});
  b.linkerMinor = int(below(60));
  for (size_t n = below(6); n; n--) {
    PeBuilder::Dll d{pick(kDlls), {}, below(4) == 0};
    for (size_t f = below(4); f; f--) d.functions.push_back(pick(std::vector<std::string>{"f", "g", "#1", "#7", "_Mtx_lock", "_Mtx_init_in_situ", "memset", "CreatePseudoConsole", "SetThreadDescription"}));
    b.dlls.push_back(d);
  }
  if (isDll)
    for (size_t n = below(5); n; n--) b.exports.push_back({pick(std::vector<std::string>{"f", "g", "h", "_Mtx_lock"}), below(3) ? "" : pick(std::vector<std::string>{"a.f", "b.g", "C.#1", "KERNEL32.Sleep", "."})});
  if (!below(3)) b.version = {14, uint16_t(below(60)), 1, 2};
  if (!below(4)) b.manifest = pick(kTexts);
  if (!below(3)) {
    b.dotNet = true;
    b.mixed = !below(3);
    b.references = {"mscorlib", pick(std::vector<std::string>{"a", "b", "System.Core", "\x1b"})};
    b.calls = {pick(kDlls)};
    if (!below(3)) b.packedFiles = {"costura.a.dll.compressed"}, b.event = "AssemblyResolve";
    if (!below(3)) b.dotNetVersion = "v2.0.50727";
  }
  std::vector<uint8_t> f = b.build();
  if (!below(4)) {  // what an apphost has inside
    for (char c : std::string("hostfxr.dll")) f.push_back(uint8_t(c)), f.push_back(0);
    for (char c : std::string("app.dll")) f.push_back(uint8_t(c));
    f.push_back(0);
  }
  if (!below(6))
    for (char c : std::string("redist\\vc_redist.x64.exe")) f.push_back(uint8_t(c));
  return f;
}

void damage(std::vector<uint8_t>& f) {
  for (size_t n = below(5); n && !f.empty(); n--) f[below(2) ? below(f.size()) : below(std::min<size_t>(f.size(), 0x400))] = below(2) ? uint8_t(random_()) : pick(std::vector<uint8_t>{0, 1, 0x7F, 0x80, 0xFF});
  if (!below(6)) f.resize(below(f.size() + 1));
}

void sound(const std::string& s) {
  CHECK(utf8Only(s) == s);
  for (char c : s) CHECK((c >= 32 || c < 0 || c == '\n') && c != 127);
}

void run(const std::vector<uint8_t>& zip) {
  try {
    const Package p = readZip(zip);
    Options o;
    if (!below(3)) o.allowed = {"a.dll", "dotnet", "vcruntime140.dll", "qwindows.dll"};
    if (!below(3)) o.skipped = {"*app*", "bin/*"};
    if (!below(3)) o.oldestBuild = 10240;
    const Report r = check(p, o);
    const int code = r.exitCode(below(2));
    CHECK(!r.oldest.looked || r.unread.empty());
    CHECK(code >= 0 && code <= 2 && (code != 0 || (r.checked && r.unread.empty() && !r.errors())));
    sound(textReport(r, o, false));
    sound(githubReport(r, o, true, "token"));
    for (const Finding& f : r.findings) CHECK(!f.chain.empty() && !f.dlls.empty());
    // a release has no difference to itself, and what is new in one direction is gone in the other
    const Comparison same = compare(p, r, p, r, "same");
    CHECK(same.worse.empty() && same.better.empty());
    static Package last;
    const Report before = check(last, o);
    const Comparison there = compare(last, before, p, r, "last"), back = compare(p, r, last, before, "last");
    const auto count = [](const std::vector<std::string>& lines, const char* start) { return std::count_if(lines.begin(), lines.end(), [&](const std::string& l) { return l.starts_with(start) && l.find(" too, which older") == std::string::npos; }); };
    CHECK(count(there.worse, "new: ") == count(back.better, "no longer: ") && count(there.better, "no longer: ") == count(back.worse, "new: "));
    sound(textReport(r, o, false, &there));
    sound(githubReport(r, o, true, "token", &there));
    last = p;
  } catch (const std::runtime_error&) {
  }
}

}  // namespace

int main(int argc, char** argv) {
  const int rounds = argc > 1 ? atoi(argv[1]) : 4000;
  if (argc > 2) random_.seed(unsigned(atoi(argv[2])));
  for (int round = 0; round < rounds; round++) {
    ZipBuilder z;
    for (size_t n = below(12) + 1; n; n--) {
      ZipBuilder::Entry e;
      const std::string name = below(5) ? pick(kNames) : pick(kSettings);
      e.name = pick(kFolders) + name;
      if (name.ends_with(".json") || name.ends_with(".config") || name.ends_with(".manifest")) {
        const std::string t = pick(kTexts);
        e.content.assign(t.begin(), t.end());
      } else {
        e.content = program(name.ends_with(".dll"));
      }
      if (!below(3)) damage(e.content);
      z.entries.push_back(e);
    }
    std::vector<uint8_t> f = z.build();
    if (!below(5)) damage(f);
    run(f);
  }
  return failures ? 1 : 0;
}
