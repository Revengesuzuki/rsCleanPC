// Small packages that say the same thing thousands of times over. CTest stops this test after two minutes.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/dotnet.hpp"
#include "../src/inflate.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "pe_builder.hpp"
#include "zip_builder.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace cleanpc;

using Bytes = std::vector<uint8_t>;
using Dlls = std::vector<PeBuilder::Dll>;

static Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }

// with zeros in front, so that all of them have the same length
static std::string number(size_t i) {
  const std::string s = std::to_string(i);
  return std::string(6 - s.size(), '0') + s;
}

static Bytes program(const Dlls& dlls) {
  PeBuilder b;
  b.dlls = dlls;
  return b.build();
}

static Bytes library(const Dlls& dlls, const std::string& manifest = "") {
  PeBuilder b;
  b.isDll = true;
  b.exports = {{"run", ""}};
  b.dlls = dlls;
  b.manifest = manifest;
  return b.build();
}

static Bytes dotNet(bool isDll, const std::vector<std::string>& references) {
  PeBuilder b;
  b.dotNet = true;
  b.isDll = isDll;
  b.references = references;
  return b.build();
}

// the small exe that starts a .NET program
static Bytes host(const std::string& dll) {
  Bytes b = program({{"kernel32.dll", {"Sleep"}}});
  for (char c : std::string("hostfxr.dll")) b.push_back(uint8_t(c)), b.push_back(0);
  b.push_back(0);
  b.insert(b.end(), dll.begin(), dll.end());
  b.push_back(0);
  return b;
}

static uint32_t get32(const Bytes& b, size_t at) { return uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16) | uint32_t(b[at + 3]) << 24; }

// where the list of imported DLLs begins in the file
static size_t importTable(const Bytes& b) { return get32(b, 0x80 + 24 + 112 + 8) - PeBuilder::kBase + PeBuilder::kRaw; }

static bool stops(const Package& p) {
  Options few;
  few.maxSteps = 20'000'000;  // a tenth of the usual
  const Report r = check(p, few);
  return !r.unread.empty() && r.unread.back().why == "the files of this package load each other too often to follow all of them" && r.exitCode(false) != 0;
}

int main() {
  const Bytes plain = program({{"kernel32.dll", {"Sleep"}}});

  // a program that names 999 installers and then the last one again and again
  {
    Bytes b = plain;
    const auto add = [&](size_t i) {
      for (char c : "/" + number(i) + "/vc_redist.x64.exe|") b.push_back(uint8_t(c));
    };
    for (size_t i = 0; i < 999; i++) add(i);
    for (size_t i = 0; i < 1000000; i++) add(998);
    Package p;
    p.add("a.exe", b);
    CHECK(p.files.size() == 1 && p.files[0].runtimeInstallers.size() == 999);
  }

  // thousands of imported DLLs whose functions all have the same text for a name, which never ends
  {
    Bytes b = program(Dlls(8000, {"x.dll", {"f"}}));
    const uint32_t end = PeBuilder::kBase + uint32_t(b.size()) - PeBuilder::kRaw;
    const size_t table = importTable(b), section = 0x80 + 24 + 240;
    for (size_t i = 0; i < 8000; i++) PeBuilder::set32(b, get32(b, table + 20 * i) - PeBuilder::kBase + PeBuilder::kRaw, end);
    b.insert(b.end(), 70000, uint8_t('a'));
    const uint32_t size = uint32_t(b.size()) - PeBuilder::kRaw;
    PeBuilder::set32(b, section + 8, size), PeBuilder::set32(b, section + 16, size);
    PeBuilder::setImageSize(b);
    Package p;
    p.effort = size_t(1) << 29;
    for (size_t i = 0; i < 100; i++) p.add(number(i) + ".exe", b);
    CHECK(p.files.size() < 10 && p.files.size() + p.unread.size() > 100 && p.unread.back().why == kFull);
  }

  // thousands of imported DLLs that share one list of functions
  {
    PeBuilder many;
    many.dlls = Dlls(8000, {"x.dll", {"#7"}});
    many.dlls[0].functions = std::vector<std::string>(120, "#7");
    Bytes b = many.build();
    const size_t table = importTable(b);
    for (size_t i = 1; i < 8000; i++) PeBuilder::set32(b, table + 20 * i, get32(b, table));
    const PeFile f = readPe(b).file;
    CHECK(f.imports.size() == 8000 && f.imports.back().functions.size() == 120 && f.steps > 50'000'000);
  }

  // files that were packed into a .NET program, and all of them have the same long name
  {
    PeBuilder many;
    many.dotNet = true;
    many.packedFiles = std::vector<std::string>(60000, "");
    many.packedFiles[0] = std::string(1100, 'r');
    Bytes b = many.build();
    const Bytes row{0, 0, 0, 0, 1, 0, 0, 0};
    auto first = b.begin() + PeBuilder::kRaw;
    do first = std::search(first + 1, b.end(), row.begin(), row.end());
    while ((!first[8] && !first[9]) || first[16] != 1);
    for (ptrdiff_t i = 1; i < 60000; i++) std::copy_n(first + 8, 2, first + 12 * i + 8);
    CHECK(readPe(b).file.steps > 200'000'000);
  }

  // the same with the names of the installers of the runtime, which are looked at before the others
  {
    PeBuilder many;
    many.dlls = Dlls(8000, {"x.dll", {"#7"}});
    many.dlls[0].functions = std::vector<std::string>(120, "#7");
    Bytes b = many.build();
    const size_t table = importTable(b);
    for (size_t i = 1; i < 8000; i++) PeBuilder::set32(b, table + 20 * i, get32(b, table));
    PeBuilder::set32(b, 0x80 + 24 + 112 + 8 * 4, 0x400);  // it has a signature, and no checksum
    Package p;
    p.effort = 0;
    for (size_t i = 0; i < 5000; i++) p.add(number(i) + "/vc_redist.x64.exe", b);
    CHECK(p.files.empty() && p.unread.size() == 5000 && p.runtimeInstallers.size() == 5000);
  }

  // nothing more is read when all of that would take too long
  {
    Package p;
    p.effort = 0;
    p.add("a.exe", plain);
    CHECK(p.files.empty() && p.unread.size() == 1 && p.unread[0].why == kFull);
    ZipBuilder z;
    std::vector<uint8_t> start = ZipBuilder::copyBlock(plain);
    start[0] = 0;  // not the last block
    z.entries.push_back({"b.exe", plain, start, 8});
    Package small = readZip(z.build());
    CHECK(small.unread.size() == 1 && small.unread[0].why != kFull);
  }

  // the problems of one file, each with the long name of that file
  {
    Dlls missing;
    for (size_t i = 0; i < 60; i++) missing.push_back({number(i) + ".dll", {"f"}});
    Bytes b = program(missing);
    const size_t table = importTable(b);
    for (size_t i = 0; i < 60; i++) PeBuilder::set32(b, table + 20 * i, 0x70000000);
    Package p;
    p.room = 100000;
    p.add(std::string(1000, 'l') + ".exe", b);
    CHECK(p.unread.size() > 10 && p.unread.size() < 30);
  }

  // .deps.json with a very long name, and thousands of texts below it
  {
    const auto deps = [](const std::string& target, const std::string& kind, const std::string& file) {
      std::string s = R"({"runtimeTarget":{"name":")" + target + R"("},"targets":{")" + target + R"(":{"l":{")" + kind + "\":{";
      if (!file.empty()) s += "\"" + file + "\":{";
      for (size_t i = 0; i < 200000; i++) s += i ? ",\"\":\"\"" : "\"\":\"\"";
      return s + (file.empty() ? "}}}}}" : "}}}}}}");
    };
    CHECK(filesInDeps(deps("t", "runtimeTargets", std::string(2000000, 'k')), "win-x64").empty());
    CHECK(filesInDeps(deps(std::string(10000000, 't'), "runtime", ""), "win-x64").empty());
  }

  // thousands of programs with one name in a zip, which all read the same settings
  {
    const std::string text(16000000, ' ');
    Package p;
    p.add("a.exe.config", bytes("<a>" + text + "</a>"));
    for (size_t i = 0; i < 2000; i++) p.add("a.exe", dotNet(false, {"mscorlib"}));
    CHECK(stops(p));
    Package q;
    q.add("a.exe.manifest", bytes("<a>" + text + "</a>"));
    for (size_t i = 0; i < 2000; i++) q.add("a.exe", plain);
    CHECK(stops(q));
  }

  // a manifest that names a folder thousands of times, or one with a very long name, and thousands of programs
  {
    const auto named = [](const std::string& name) { return "<dependentAssembly name='" + name + "'></dependentAssembly>"; };
    std::string often = named("sub"), distinct;
    for (size_t i = 0; i < 15000; i++) often += named("a"), distinct += named(number(i));
    Package p, q;
    for (size_t i = 0; i < 3000; i++) p.add("d" + number(i) + "/a.exe", plain), q.add("d" + number(i) + "/a.exe", plain);
    p.add("x.dll", library({{"own.dll", {"run"}}}, often + named(std::string(200000, 'n'))));
    p.add("sub/own.dll", library({}));
    CHECK(check(p).findings.empty() && check(p).exitCode(false) == 0);
    q.add("x.dll", library({{"gone.dll", {"f"}}}, distinct));
    CHECK(stops(q));
  }

  // thousands of installers of the runtime, thousands of DLLs with the same names, and as many programs that look for them
  {
    Package p, q, r;
    const Bytes lacks = program({{"vcruntime140.dll", {"memset"}}}), small = library({});
    for (size_t i = 0; i < 20000; i++) p.add("d" + number(i) + "/a.exe", lacks), p.add("e" + number(i) + "/vc_redist.x64.exe", plain);
    CHECK(check(p).findings.size() == 1);
    Bytes packed = dotNet(true, {"mscorlib"});
    for (size_t i = 0; i < 1000; i++)
      for (char c : "costura." + number(i) + ".dll" + '\0') packed.push_back(uint8_t(c));
    for (size_t i = 0; i < 1000; i++) q.add("d" + number(i) + "/a.dll", packed), q.add("d" + number(i) + "/a.exe", host("a.dll"));
    CHECK(stops(q));
    for (size_t i = 0; i < 20000; i++) r.add("d" + number(i) + "/a.exe", dotNet(false, {"mscorlib", "x"})), r.add("d" + number(i) + "/x.dll", dotNet(true, {"mscorlib"}));
    CHECK(stops(r));
  }

  // thousands of installers in folders with long names, and programs that name a thousand others
  {
    Bytes names = program({{"vcruntime140.dll", {"memset"}}}), other = plain;
    for (size_t i = 0; i < 999; i++)
      for (char c : "/" + number(i) + "/vc_redist.x64.exe|") other.push_back(uint8_t(c));
    Package p;
    p.add("app.exe", names);
    const std::string folder(6000, 'l');
    for (size_t i = 0; i < 1000; i++) p.add("tool" + number(i) + ".exe", other), p.add(folder + number(i) + "/vc_redist.x64.exe", plain);
    CHECK(stops(p));
  }

  // DLLs without code that name thousands of others, which are looked for next to thousands of programs
  {
    PeBuilder icons;
    icons.isDll = true;
    Package p;
    for (size_t i = 0; i < 3000; i++) {
      icons.dlls.push_back({number(i) + ".dll", {"memcpy"}});
      p.add("d" + number(i) + "/a.exe", plain), p.add("e" + number(i) + "/" + number(i) + ".dll", library({}));
    }
    for (size_t i = 0; i < 10; i++) p.add("f" + number(i) + "/icons.dll", icons.build());
    CHECK(stops(p));
  }

  // DLLs for which no program has the right processor
  {
    PeBuilder old;
    old.is64 = false;
    old.dlls = {{"kernel32.dll", {"Sleep"}}};
    Package p;
    for (size_t i = 0; i < 15000; i++) p.add("d" + number(i) + "/a.exe", old.build()), p.add("e" + number(i) + "/a.dll", library({{"kernel32.dll", {"Sleep"}}}));
    CHECK(check(p).programs == 15000);
  }

  // one finding with thousands of DLLs
  {
    Package p;
    for (size_t j = 0; j < 10; j++) {
      Dlls d;
      for (size_t i = 0; i < 8000; i++) d.push_back({"msvcp140_" + number(8000 * j + i) + ".dll", {"f"}});
      p.add("a" + number(j) + ".exe", program(d));
    }
    for (size_t i = 0; i < 10000; i++) p.add("d" + number(i) + ".dll", library({{"msvcp140_x" + number(i) + ".dll", {"f"}}}));
    const Report r = check(p);
    CHECK(r.findings.size() == 1 && r.findings[0].dlls.size() == 80000 && r.findings[0].later.size() == 10000 && r.findings[0].needLater.size() == 10000);
  }

  // thousands of findings that are the same except for one program
  {
    Dlls d;
    for (size_t i = 0; i < 3000; i++) d.push_back({"gone" + number(i) + ".dll", {"f"}});
    Package p;
    for (size_t i = 0; i < 300; i++) p.add("a" + number(i) + ".exe", program(d));
    for (size_t i = 0; i < 3000; i++) p.add("z" + number(i) + ".exe", program({d[i]}));
    CHECK(check(p).findings.size() == 3000);
  }

  // long names of functions, which are compared again for every program
  {
    std::vector<std::string> names;
    std::vector<PeBuilder::Exported> exported;
    for (size_t i = 0; i < 500; i++) names.push_back(std::string(60000, 'f') + number(i)), exported.push_back({names.back(), ""});
    PeBuilder b;
    b.isDll = true;
    b.exports = exported;
    Package p;
    p.add("a.dll", library({{"b.dll", names}}));
    p.add("b.dll", b.build());
    for (size_t i = 0; i < 3000; i++) p.add("e" + number(i) + ".exe", program({{"a.dll", {"run"}}}));
    CHECK(stops(p));
  }

  // missing functions with very long names, and a DLL that passes a function on to one with a very long name
  {
    const std::string text(60000, 'f');
    Dlls d;
    for (size_t i = 0; i < 300; i++) d.push_back({"a.dll", {text + number(i), text + number(i) + "x", text + number(i) + "y", "z"}});
    Package p;
    p.add("app.exe", program(d));
    p.add("a.dll", library({}));
    const Report r = check(p);
    CHECK(!r.findings.empty() && r.findings[0].detail.size() < 4000 && r.findings[0].detail.ends_with(" and 1 more") && textReport(r, {}, false).size() < 20000);
    PeBuilder b;
    b.isDll = true;
    b.exports = {{"run", std::string(300, 'n') + ".run"}};
    CHECK(!readPe(b.build()).file.exportsKnown);
    b.exports = {{"run", std::string(200, 'n') + "." + text}};
    CHECK(readPe(b.build()).file.exportsKnown);
  }

  // two DLLs that pass a function to each other, in a folder with a very long name
  {
    const std::string folder(60000, 'p');
    PeBuilder a, b;
    a.isDll = b.isDll = true;
    a.exports = {{"f", "b.f"}}, b.exports = {{"f", "a.f"}};
    Package p;
    p.add(folder + "/app.exe", program(Dlls(8000, {"a.dll", {"f"}})));
    p.add(folder + "/a.dll", a.build());
    p.add(folder + "/b.dll", b.build());
    CHECK(check(p).findings.empty());
  }

  // a long way with long names to thousands of missing DLLs
  {
    const std::string folder(10000, 'l');
    const auto link = [](size_t i) { return number(i) + ".dll"; };
    Package p;
    p.add(folder + "/a.exe", program({{link(0), {"run"}}}));
    for (size_t i = 0; i < 100; i++) p.add(folder + "/" + link(i), library({{link(i + 1), {"run"}}}));
    Dlls d;
    for (size_t i = 0; i < 8000; i++) d.push_back({"gone" + number(i) + ".dll", {"f"}});
    p.add(folder + "/" + link(100), library(d));
    CHECK(stops(p));
  }

  // .deps.json that lists thousands of files, and no .NET file that uses any
  {
    std::string s = R"({"runtimeTarget":{"name":"t"},"targets":{"t":{"l":{"runtime":{)";
    for (size_t i = 0; i < 100000; i++) s += (i ? ",\"" : "\"") + number(i) + ".dll\":{}";
    Package p;
    p.add("a.deps.json", bytes(s + "}}}}}"));
    p.add("a.exe", host("a.dll"));
    for (size_t i = 0; i < 10000; i++) p.add("t" + number(i) + ".exe", plain);
    CHECK(check(p).programs == 10001);
  }
  // sections that all show the same part of the file, so that a small file has a table of 2 GB
  {
    constexpr uint32_t kSections = 2048, kPart = 0x100000;
    constexpr size_t kOptional = 0x80 + 24, kTable = kOptional + 240, kRaw = (kTable + 40 * kSections + 0x1FF) / 0x200 * 0x200;
    constexpr uint32_t kFirst = (uint32_t(kRaw) + 0xFFF) / 0x1000 * 0x1000;
    Bytes b(plain.begin(), plain.begin() + kTable);
    b.resize(kRaw);
    PeBuilder::set16(b, 0x86, uint16_t(kSections));
    PeBuilder::set32(b, kOptional + 60, uint32_t(kRaw)), PeBuilder::set32(b, kOptional + 16, 0);
    for (size_t i = 0; i < 16; i++) PeBuilder::set32(b, kOptional + 112 + 8 * i, 0);
    PeBuilder::set32(b, kOptional + 112 + 40, kFirst), PeBuilder::set32(b, kOptional + 112 + 44, kSections * kPart);
    for (uint32_t i = 0; i < kSections; i++) {
      const size_t s = kTable + 40 * i;
      PeBuilder::set32(b, s + 8, kPart), PeBuilder::set32(b, s + 12, kFirst + i * kPart), PeBuilder::set32(b, s + 16, kPart), PeBuilder::set32(b, s + 20, uint32_t(kRaw));
    }
    PeBuilder::setImageSize(b);
    for (uint32_t i = 0; i < kPart; i += 8) b.insert(b.end(), {0, 0, 0, 0, 8, 0, 0, 0});
    for (int i = 0; i < 20; i++) CHECK(readPe(b).file.problems == std::vector<std::string>{"the relocation table cannot be read to its end"});
  }

  // eight million blocks of deflate with nothing in them
  {
    Bytes blocks;
    for (size_t i = 0; i < 2000000; i++) blocks.insert(blocks.end(), {0x02, 0x08, 0x20, 0x80, 0x00});
    uint8_t out[2];
    for (int i = 0; i < 5; i++) CHECK(!inflate(blocks, out).written);
  }

  // files in a .NET program whose names have nothing but dots
  {
    PeBuilder many;
    many.dotNet = true;
    many.event = "AssemblyResolve";
    many.packedFiles = {std::string(1000, '.')};
    CHECK(readPe(many.build()).file.steps > 16000);
  }

  // .deps.json with a long name of a file, and two million texts below it
  {
    std::string s = R"({"runtimeTarget":{"name":"t"},"targets":{"t":{"l":{"runtimeTargets":{")" + std::string(990, 'k') + R"(.dll":{"rid":"win-x64")";
    for (size_t i = 0; i < 2000000; i++) s += ",\"\":\"\"";
    for (int i = 0; i < 5; i++) CHECK(filesInDeps(s + "}}}}}}", "win-x64").size() == 1);
  }

  // the same folders with long names again and again: for DLLs that are needed later, for one that lies elsewhere, and for .NET
  {
    const std::string folder(30000, 'l');
    const Bytes empty = library({}), needs = program({{"b.dll", {"run"}}}), net = dotNet(true, {"mscorlib"}), refers = dotNet(false, {"mscorlib", "a"});
    Package p, q, r, s;
    for (size_t i = 0; i < 1500; i++) {
      const std::string to = folder + number(i) + "/";
      p.add(to + "a.exe", plain), p.add(to + "b.dll", empty);
      q.add(number(i) + "/a.exe", needs), q.add(to + "b.dll", empty);
      r.add(folder + "x" + number(i) + "/a.exe", host("a.dll")), r.add(to + "a.dll", net), r.add(to + "b.exe", host("b.dll"));
      s.add(folder + "x" + number(i) + "/x.exe", refers), s.add(to + "a.dll", net);
    }
    CHECK(stops(p));
    CHECK(stops(q));
    CHECK(stops(r));
    CHECK(stops(s));
  }

  // a thousand installers, and programs that name another one and import thousands of DLLs
  {
    Bytes other = program(Dlls(8000, {"x.dll", {"#7"}}));
    for (char c : std::string("/x/vc_redist.x64.exe|")) other.push_back(uint8_t(c));
    Package p;
    p.add("app.exe", program({{"vcruntime140.dll", {"memset"}}}));
    for (size_t i = 0; i < 400; i++) p.add("tool" + number(i) + ".exe", other);
    for (size_t i = 0; i < 5000; i++) p.add(number(i) + "/vc_redist.x64.exe", plain);
    CHECK(check(p).programs == 401);
  }

  // an installer in a folder with a very long name, which is asked for a million times, with and without a program that runs it
  for (bool runs : {false, true}) {
    const std::string folder(60000, 'q');
    Package p;
    p.add(folder + "/vc_redist.x64.exe", plain);
    Bytes starter = plain;
    for (char c : std::string("|vc_redist.x64.exe|")) starter.push_back(uint8_t(c));
    if (runs) p.add(folder + "/start.exe", starter);
    p.add("a.dll", library(Dlls(8000, {"vcruntime140.dll", {"#1"}})));
    for (size_t i = 0; i < 150; i++) p.add(number(i) + ".exe", program({{"a.dll", {"run"}}}));
    CHECK(stops(p));
  }

  // a hundred thousand installers, and a program that needs every version there could be
  {
    const Bytes start{0xD0, 0xCF};
    Dlls d;
    for (int version = 70; version < 200; version++) d.push_back({"msvcp" + std::to_string(version) + "_x.dll", {"f"}});
    PeBuilder x86;
    x86.is64 = false;
    x86.dlls = d;
    Package p;
    for (size_t i = 0; i < 100000; i++) p.add("vcredist" + number(i) + ".msi", {}, start);
    p.add("a.exe", program(d)), p.add("b.exe", x86.build());
    CHECK(stops(p));
  }

  // the same 8,000 DLLs are missing at the start and for hundreds of files later
  {
    Dlls d;
    for (size_t i = 0; i < 8000; i++) d.push_back({"gone" + number(i) + ".dll", {"f"}});
    const Bytes lacks = library(d);
    Package p;
    p.add("a.exe", program(d));
    for (size_t i = 0; i < 200; i++) p.add(number(i) + ".dll", lacks);
    CHECK(check(p).errors() == 1);
  }

  // one function with a long name that is imported 200,000 times and passed on, and thousands that two DLLs pass to each other
  {
    const std::string text(60000, 'n');
    const auto passes = [&](const std::string& to, size_t n) {
      PeBuilder b;
      b.isDll = true;
      for (size_t i = 0; i < n; i++) b.exports.push_back({text + number(i), to + "." + text + number(i)});
      return b.build();
    };
    Package p, q;
    p.add("a.dll", passes("b", 1)), p.add("b.dll", passes("c", 1));
    p.add("app.exe", program({{"a.dll", std::vector<std::string>(200000, "#1")}}));
    CHECK(check(p).programs == 1);
    std::vector<std::string> all;
    for (size_t i = 0; i < 1000; i++) all.push_back("#" + std::to_string(i + 1));
    q.add("a.dll", passes("b", 1000)), q.add("b.dll", passes("a", 1000));
    q.add("app.exe", program({{"a.dll", all}}));
    CHECK(stops(q));
    // the same for the plugin of a Qt program
    Package r;
    r.add("a.dll", passes("b", 1000)), r.add("b.dll", passes("a", 1000)), r.add("qt6gui.dll", library({})), r.add("qwindows.dll", library({{"a.dll", all}}));
    r.add("app.exe", program({{"qt6gui.dll", {"run"}}}));
    CHECK(stops(r));
  }

  // .NET files in folders with long names that refer to thousands of missing DLLs. Each of these three would need 7 GB or more if the
  // path was kept again for every DLL or every file.
  {
    const std::string folder(60000, 'l');
    const auto names = [](size_t from) {
      std::vector<std::string> all{"mscorlib"};
      for (size_t i = 0; i < 6000; i++) all.push_back(number(from + i));
      return all;
    };
    Package p, q;
    std::vector<std::string> libraries{"mscorlib"};
    for (size_t i = 0; i < 20; i++) {
      p.add(folder + number(i) + "/a.exe", dotNet(false, names(0)));
      q.add(folder + "/lib" + number(i) + ".dll", dotNet(true, names(6000 * i)));
      libraries.push_back("lib" + number(i));
    }
    q.add("a.exe", dotNet(false, libraries));
    CHECK(check(p).findings.size() == 20);
    CHECK(check(q).notChecked.front().starts_with("whether 120000 DLLs are needed, for example 000000.dll. "));
  }

  // the same DLL for another processor thousands of times in one folder, and programs that ask for it again and again
  {
    const Bytes right = library({});
    Bytes other = right;
    other[0x84] = 0x64, other[0x85] = 0xAA;
    const Bytes user = [] {
      PeBuilder b;
      b.dlls = Dlls(8000, {"x.dll", {"run"}});
      b.manifest = "<dependentAssembly name='own'></dependentAssembly>";
      return b.build();
    }();
    Package p;
    for (size_t i = 0; i < 1000; i++) p.add("x.dll", other);
    p.add("own/x.dll", right);
    for (size_t i = 0; i < 20; i++) p.add(number(i) + ".exe", user);
    CHECK(stops(p));
  }

  // tens of thousands of ways to one DLL, which passes each function on to another DLL that is missing
  {
    constexpr size_t kWays = 60000;
    PeBuilder last;
    last.isDll = true;
    Dlls between;
    Package p;
    for (size_t i = 0; i < kWays; i++) {
      last.exports.push_back({"f" + number(i), "gone" + number(i) + ".f"});
      between.push_back({"b" + number(i) + ".dll", {"g"}});
      PeBuilder b;
      b.isDll = true;
      b.exports = {{"g", "last.f" + number(i)}};
      p.add("b" + number(i) + ".dll", b.build());
    }
    p.add("last.dll", last.build());
    for (size_t i = 0; i < kWays; i += 8000) p.add("a.exe", program({between.begin() + ptrdiff_t(i), between.begin() + ptrdiff_t(std::min(i + 8000, kWays))}));
    const auto start = std::chrono::steady_clock::now();
    CHECK(check(p).errors());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
  }

  // a long path that the report repeats for each DLL that is only missing later, or for each of its problems
  {
    const std::string folder(60000, 'l');
    Dlls gone, own;
    Package p, q;
    for (size_t i = 0; i < 8000; i++) gone.push_back({"msvcp140_" + number(i) + ".dll", {"f"}});
    p.add("a.exe", program({{"msvcp140.dll", {"f"}}}));
    p.add(folder + "/a.dll", library(gone));
    for (size_t i = 0; i < 2000; i++) {
      own.push_back({number(i) + ".dll", {"gone"}});
      q.add(folder + "/" + number(i) + ".dll", library({}));
    }
    q.add(folder + "/a.exe", program(own));
    for (const Package* one : {&p, &q}) {
      const Report r = check(*one);
      CHECK(r.errors() && !r.unread.empty() && githubReport(r, {}, false, "t").size() < 250'000'000);
    }
  }

  // hundreds of programs that load the same DLLs, and each brings an old runtime of its own for them
  {
    const std::string folder(6000, 'l');
    PeBuilder tool, own, runtime;
    own.isDll = runtime.isDll = true;
    own.exports = {{"run", ""}}, runtime.exports = {{"_Mtx_lock", ""}};
    own.dlls = {{"msvcp140.dll", {"_Mtx_lock"}}};
    runtime.version = {14, 10, 0, 0};
    for (size_t i = 0; i < 760; i++) tool.dlls.push_back({number(i) + ".dll", {"run"}});
    Package p;
    for (size_t i = 0; i < 760; i++) {
      tool.manifest = "<dependentAssembly name='" + number(i) + "'></dependentAssembly>";
      p.add(folder + "/" + number(i) + ".exe", tool.build()), p.add(folder + "/" + number(i) + ".dll", own.build());
      p.add(folder + "/" + number(i) + "/msvcp140.dll", runtime.build());
    }
    const Report r = check(p);
    CHECK(r.errors() && r.unread.size() == 1);
  }
  // millions of findings, each with another function that is missing
  {
    Package p;
    p.add("own.dll", library({}));
    for (size_t i = 0; i < 40; i++) {
      Dlls d;
      for (size_t j = 0; j < 8000; j++) d.push_back({"own.dll", {"f" + std::to_string(8000 * i + j)}});
      p.add(number(i) + ".exe", program(d));
    }
    CHECK(stops(p));
  }
  // a DLL that asks for the same function of Windows again and again, and thousands of programs that need it
  for (const char* dll : {"kernel32.dll", "api-ms-win-core-processthreads-l1-1-3.dll"}) {
    Package p;
    p.add("own.dll", library({{dll, std::vector<std::string>(100000, dll[0] == 'k' ? "CreatePseudoConsole" : "SetThreadDescription")}}));
    for (size_t i = 0; i < 200; i++) p.add(number(i) + ".exe", program({{"own.dll", {"run"}}}));
    CHECK(stops(p));
  }
#ifndef _WIN32
  // links that all lead to one file
  {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "rscleanpc-test-effort";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    Bytes large = library({});
    large.resize(20000000);
    std::ofstream(folder / "a.dll", std::ios::binary).write(reinterpret_cast<const char*>(large.data()), std::streamsize(large.size()));
    for (size_t i = 0; i < 1000; i++) std::filesystem::create_symlink("a.dll", folder / (number(i) + ".dll"));
    const Package p = readFolder(folder);
    std::filesystem::remove_all(folder);
    CHECK(p.files.size() > 10 && p.files.size() < 100 && p.files.size() + p.unread.size() == 1001 && p.unread.back().why == kFull);
  }
#endif
  return failures ? 1 : 0;
}
