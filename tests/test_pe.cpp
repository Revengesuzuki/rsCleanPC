// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/pe.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <chrono>

using namespace cleanpc;

static PeBuilder full(bool is64) {
  PeBuilder b;
  b.is64 = is64;
  b.isDll = true;
  b.dotNet = true;
  b.dlls = {{"KERNEL32.dll", {"Sleep", "#7"}, false}, {"VCRUNTIME140.dll", {"memcpy"}, false}, {"Extra.dll", {"open", "#300"}, true}};
  b.exports = {{"first", ""}, {"second", "OTHER.target"}};
  b.version = {14, 36, 32532, 1};
  b.manifest = "<assembly/>";
  return b;
}

static bool same(const PeFile& a, const PeFile& b) {
  if (a.machine != b.machine || a.isDll != b.isDll || a.isDotNet != b.isDotNet || a.isPureDotNet != b.isPureDotNet || a.version != b.version || a.manifest != b.manifest ||
      a.imports.size() != b.imports.size() || a.exports.size() != b.exports.size())
    return false;
  for (size_t i = 0; i < a.imports.size(); i++)
    if (a.imports[i].name != b.imports[i].name || a.imports[i].functions.size() != b.imports[i].functions.size()) return false;
  return true;
}

static void readsEverything(bool is64, bool packed, size_t gameData = 0) {
  PeBuilder b = full(is64);
  b.packed = packed, b.gameData = gameData;
  const PeResult r = readPe(b.build());
  CHECK(r.status == PeStatus::ok);
  const PeFile& f = r.file;
  CHECK(f.problems.empty());
  CHECK(machineName(f.machine) == (is64 ? "x64" : "x86"));
  CHECK(f.isDll && f.isDotNet && f.isPureDotNet);
  CHECK(f.linkerMajor == 14 && f.linkerMinor == 44);
  CHECK(f.version == (FileVersion{14, 36, 32532, 1}));
  CHECK(f.manifest == "<assembly/>");
  CHECK(f.imports.size() == 3);
  if (f.imports.size() == 3) {
    CHECK(f.imports[0].name == "kernel32.dll" && !f.imports[0].delayed);
    CHECK(f.imports[0].functions.size() == 2 && f.imports[0].functions[0].name == "Sleep" && f.imports[0].functions[1].ordinal == 7);
    CHECK(f.imports[2].name == "extra.dll" && f.imports[2].delayed);
    CHECK(f.imports[2].functions.size() == 2 && f.imports[2].functions[1].ordinal == 300);
  }
  CHECK(f.exports.size() == 2);
  if (f.exports.size() == 2) {
    CHECK(f.exports[0].name == "first" && f.exports[0].forwardedTo.empty() && f.exports[0].ordinal == 1);
    CHECK(f.exports[1].name == "second" && f.exports[1].forwardedTo == "OTHER.target");
  }
}

// Cutting a file short may hide something, but never without saying so.
static void neverSilentWhenCut(const PeBuilder& builder) {
  const std::vector<uint8_t> whole = PeBuilder(builder).build();
  const PeFile expected = readPe(whole).file;
  for (size_t n = 0; n < whole.size(); n++) {
    const PeResult r = readPe(std::span(whole).first(n));
    if (r.status == PeStatus::ok && r.file.problems.empty() && !same(r.file, expected)) {
      fprintf(stderr, "cut at %zu of %zu went unnoticed\n", n, whole.size());
      failures++;
    }
  }
}

// One part at a time, so that a complaint about one cannot hide silence about another.
static void cutEachPart(bool is64) {
  const PeBuilder all = full(is64);
  neverSilentWhenCut(all);
  PeBuilder none;
  none.is64 = is64;
  PeBuilder b = none;
  b.dlls = {all.dlls[0], all.dlls[1]};
  neverSilentWhenCut(b);
  b = none;
  b.dlls = {all.dlls[2]};
  neverSilentWhenCut(b);
  b = none;
  b.exports = all.exports;
  neverSilentWhenCut(b);
  b = none;
  b.version = all.version;
  neverSilentWhenCut(b);
  b = none;
  b.manifest = all.manifest;
  neverSilentWhenCut(b);
  b = none;
  b.dotNet = true;
  neverSilentWhenCut(b);
}

static void otherFiles() {
  CHECK(readPe({}).status == PeStatus::notPe);
  const std::vector<uint8_t> text = {'h', 'e', 'l', 'l', 'o'};
  CHECK(readPe(text).status == PeStatus::notPe);
  std::vector<uint8_t> dos(128);
  dos[0] = 'M', dos[1] = 'Z';
  CHECK(readPe(dos).status == PeStatus::notPe);
  std::vector<uint8_t> win16 = dos;  // 16-bit Windows
  win16[0x3C] = 0x40, win16[0x40] = 'N', win16[0x41] = 'E';
  CHECK(readPe(win16).status == PeStatus::notPe);
  std::vector<uint8_t> bad = PeBuilder().build();
  bad[0x80 + 24] = 0x77;
  CHECK(readPe(bad).status == PeStatus::damaged);
}

// Thousands of import rows that share one long function list must not take forever.
static void hugeTablesStop() {
  PeBuilder b;
  PeBuilder::Dll d{"a.dll", {}, false};
  d.functions.assign(20000, "#1");
  b.dlls.assign(1, d);
  std::vector<uint8_t> f = b.build();
  const uint32_t row = f[0x80 + 24 + 112 + 8] | uint32_t(f[0x80 + 24 + 112 + 9]) << 8 | uint32_t(f[0x80 + 24 + 112 + 10]) << 16;
  const size_t at = row - PeBuilder::kBase + PeBuilder::kRaw;
  const std::vector<uint8_t> entry(f.begin() + ptrdiff_t(at), f.begin() + ptrdiff_t(at + 20));
  f.resize(at);
  for (int i = 0; i < 7000; i++) f.insert(f.end(), entry.begin(), entry.end());
  f.resize(f.size() + 20);
  const size_t section = 0x80 + 24 + 240;
  PeBuilder::set32(f, section + 8, uint32_t(f.size() - PeBuilder::kRaw));
  PeBuilder::set32(f, section + 16, uint32_t(f.size() - PeBuilder::kRaw));
  const auto start = std::chrono::steady_clock::now();
  const PeResult r = readPe(f);
  CHECK(r.status == PeStatus::ok && !r.file.problems.empty());
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}

int main() {
  for (bool is64 : {true, false})
    for (bool packed : {true, false}) readsEverything(is64, packed);
  readsEverything(true, false, 0x5000);
  cutEachPart(true);
  cutEachPart(false);
  otherFiles();
  hugeTablesStop();
  return failures != 0;
}
