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
  PeBuilder::setImageSize(f);
  const auto start = std::chrono::steady_clock::now();
  const PeResult r = readPe(f);
  CHECK(r.status == PeStatus::ok && !r.file.problems.empty());
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}

static uint32_t get32(const std::vector<uint8_t>& f, size_t o) { return f[o] | uint32_t(f[o + 1]) << 8 | uint32_t(f[o + 2]) << 16 | uint32_t(f[o + 3]) << 24; }

// Where things are in a file of the builder. The optional header begins at kOptional.
static constexpr size_t kOptional = 0x80 + 24;
static size_t tableAt(bool is64) { return kOptional + (is64 ? 112 : 96); }
static size_t sectionAt(bool is64) { return kOptional + (is64 ? 240 : 224); }
static size_t place(uint32_t rva) { return rva - PeBuilder::kBase + PeBuilder::kRaw; }
static size_t startOf(const std::vector<uint8_t>& f, size_t directory, bool is64 = true) { return place(get32(f, tableAt(is64) + directory * 8)); }

static PeFile good(const std::vector<uint8_t>& f) {
  const PeResult r = readPe(f);
  CHECK(r.status == PeStatus::ok && r.file.problems.empty());
  return r.file;
}

static void complains(const std::vector<uint8_t>& f, const std::string& problem) {
  const PeResult r = readPe(f);
  if (r.status == PeStatus::ok && r.file.problems == std::vector<std::string>{problem}) return;
  fprintf(stderr, "expected only \"%s\"\n", problem.c_str());
  failures++;
}

static void namesAreCleaned() {
  PeBuilder b;
  b.dlls = {{"A\x1F ~\x7F[Z@`az{.dll", {"\x01 ~\x7F"}}};
  const PeFile f = good(b.build());
  CHECK(f.imports.at(0).name == "a? ~?[z@`az{.dll" && f.imports[0].functions.at(0).name == "? ~?");
  b.dlls[0].name = "a \x80~.dll";
  std::vector<uint8_t> v = b.build();
  PeBuilder::set32(v, place(get32(v, startOf(v, 1))), 0x7000000);
  complains(v, "the functions imported from a ?~.dll cannot all be read");
}

static void onlyWindowsPrograms() {
  std::vector<uint8_t> v = PeBuilder().build();
  v[0] = 'X';
  CHECK(readPe(v).status == PeStatus::notPe);
  v[0] = 'M', v[0x82] = 1;
  CHECK(readPe(v).status == PeStatus::damaged);
  CHECK(machineName(0x1C4) == "0x01c4" && machineName(0xAA64) == "arm64");
}

static void unusualSections() {
  for (bool is64 : {true, false}) {
    PeBuilder b = full(is64);
    const std::vector<uint8_t> usual = b.build();
    const PeFile expected = good(usual);
    const size_t s = sectionAt(is64);

    std::vector<uint8_t> v = usual;
    PeBuilder::set32(v, s + 8, 0);  // some old linkers leave the size in memory out
    CHECK(same(good(v), expected));
    PeBuilder::set32(v, s + 8, 1);  // the whole page is there all the same
    CHECK(same(good(v), expected));
    v = usual;
    PeBuilder::set32(v, s + 20, PeBuilder::kRaw + 0x1FF);  // Windows rounds this down
    CHECK(same(good(v), expected));

    // more sections behind it, which are only in memory
    v = usual;
    PeBuilder::set16(v, 0x80 + 6, 3);
    for (uint32_t i : {1u, 2u}) PeBuilder::set32(v, s + i * 40 + 8, 0x1000), PeBuilder::set32(v, s + i * 40 + 12, PeBuilder::kBase + i * 0x1000), PeBuilder::set32(v, s + i * 40 + 16, 0);
    PeBuilder::setImageSize(v);
    CHECK(same(good(v), expected));

    // a header that ends after two directories, so the section comes earlier
    PeBuilder few;
    few.is64 = is64;
    few.dlls = {{"a.dll", {"f"}}};
    v = few.build();
    const size_t early = tableAt(is64) + 2 * 8;
    std::copy_n(v.begin() + ptrdiff_t(s), 40, v.begin() + ptrdiff_t(early));
    PeBuilder::set16(v, 0x80 + 20, uint16_t(early - kOptional));
    CHECK(good(v).imports.size() == 1);
    // the same with a full header that says how many directories count
    v = usual;
    PeBuilder::set32(v, tableAt(is64) - 4, 2);
    const PeFile two = good(v);
    CHECK(two.imports.size() == 2 && two.exports.size() == 2 && !two.isDotNet && !two.version);
  }
}

// The part before the first section is in memory as well.
static void namesInTheHeader() {
  PeBuilder b;
  b.dlls = {{"a.dll", {"f"}}};
  std::vector<uint8_t> v = b.build();
  const size_t row = startOf(v, 1);
  for (size_t i = 0; i < 6; i++) v[0x300 + i] = uint8_t("b.dll"[i]);
  PeBuilder::set32(v, row + 12, 0x300);
  CHECK(good(v).imports.at(0).name == "b.dll");
  for (uint32_t nowhere : {PeBuilder::kRaw, PeBuilder::kBase - 1, 0x900000u}) {
    PeBuilder::set32(v, row + 12, nowhere);
    complains(v, "an imported DLL has no readable name");
  }
  PeBuilder::set32(v, row + 12, 0x310);  // empty
  complains(v, "an imported DLL has no readable name");
}

static void importRows() {
  PeBuilder b;
  b.dlls = {{"a.dll", {"f", "#7"}}, {"b.dll", {"g"}}, {"c.dll", {}}};
  const std::vector<uint8_t> usual = b.build();
  const size_t row = startOf(usual, 1);
  std::vector<uint8_t> v = usual;
  PeBuilder::set32(v, row, 0);  // Borland's linker only writes the second list
  CHECK(good(v).imports.at(0).functions.size() == 2);
  PeBuilder::set32(v, row + 20 + 16, 0);  // Windows stops at a row without it
  CHECK(good(v).imports.size() == 1);
  v = usual;
  PeBuilder::set32(v, row + 20 + 12, 0);
  CHECK(good(v).imports.size() == 1);
  v = usual;
  const size_t function = place(get32(v, row));
  PeBuilder::set32(v, function, 0x380);  // an empty name
  complains(v, "the functions imported from a.dll cannot all be read");
  // the same problem twice is said once
  v = usual;
  PeBuilder::set32(v, row + 12, 0x900000), PeBuilder::set32(v, row + 20 + 12, 0x900000);
  complains(v, "an imported DLL has no readable name");
  CHECK(readPe(v).file.imports.size() == 1);
}

// Visual C++ 6 wrote addresses that already include the place in memory where the program wants to be.
static void oldDelayLoads() {
  PeBuilder b;
  b.is64 = false;
  b.dlls = {{"a.dll", {"first", "#7", "second"}, true}, {"b.dll", {"f"}, true}};
  const uint32_t base = 0x400000;
  std::vector<uint8_t> v = b.build();
  for (size_t row = startOf(v, 13, false); get32(v, row + 4); row += 32) {
    PeBuilder::set32(v, row, 0);
    for (size_t t = place(get32(v, row + 16)); get32(v, t); t += 4)
      if (!(get32(v, t) & 0x80000000)) PeBuilder::set32(v, t, get32(v, t) + base);
    for (size_t at : {4u, 12u, 16u}) PeBuilder::set32(v, row + at, get32(v, row + at) + base);
  }
  const PeFile f = good(v);
  CHECK(f.imports.size() == 2);
  if (f.imports.size() != 2) return;
  CHECK(f.imports[0].name == "a.dll" && f.imports[0].delayed && f.imports[1].name == "b.dll");
  CHECK(f.imports[0].functions.size() == 3 && f.imports[0].functions[0].name == "first" && f.imports[0].functions[1].ordinal == 7 && f.imports[0].functions[2].name == "second");
  // an address below that place, for one DLL and then the other
  const size_t row = startOf(v, 13, false);
  std::vector<uint8_t> bad = v;
  PeBuilder::set32(bad, row + 4, base - 1);
  complains(bad, "the delay-load table has a wrong address");
  CHECK(readPe(bad).file.imports.size() == 1);
  bad = v;
  PeBuilder::set32(bad, row + 16, base - 1);
  complains(bad, "the delay-load table has a wrong address");
  bad = v;
  PeBuilder::set32(bad, place(get32(v, row + 16) - base), base - 8);
  complains(bad, "the functions imported from a.dll cannot all be read");
  // there are no such 64-bit programs
  b.is64 = true;
  bad = b.build();
  PeBuilder::set32(bad, startOf(bad, 13), 0);
  complains(bad, "the delay-load table has a wrong address");
}

static void exportsByNumber() {
  PeBuilder b;
  b.isDll = true;
  b.exports = {{"first", ""}, {"second", "OTHER.f"}, {"third", ""}, {"fourth", ""}};
  const std::vector<uint8_t> usual = b.build();
  const size_t table = startOf(usual, 0), functions = place(get32(usual, table + 28)), numbers = place(get32(usual, table + 36));
  std::vector<uint8_t> v = usual;
  PeBuilder::set32(v, table + 16, 5);     // the first number
  PeBuilder::set32(v, table + 24, 1);     // only one of the four has a name
  PeBuilder::set16(v, numbers, 3);        // and it is the last one
  PeBuilder::set32(v, functions + 8, 0);  // a number that is not used
  const PeFile f = good(v);
  CHECK(f.exports.size() == 3);
  if (f.exports.size() == 3) {
    CHECK(f.exports[0].name == "first" && f.exports[0].ordinal == 8);
    CHECK(f.exports[1].name.empty() && f.exports[1].ordinal == 5 && f.exports[1].forwardedTo.empty());
    CHECK(f.exports[2].name.empty() && f.exports[2].ordinal == 6 && f.exports[2].forwardedTo == "OTHER.f");
  }
  // code right behind the table is not the name of another function
  v = usual;
  const uint32_t rva = get32(v, tableAt(true)), size = get32(v, tableAt(true) + 4);
  PeBuilder::set32(v, functions, rva + size);
  CHECK(good(v).exports.at(0).forwardedTo.empty());
  for (uint16_t wrong : {uint16_t(4), uint16_t(2)}) {
    v = usual;
    PeBuilder::set32(v, functions + 8, 0);
    PeBuilder::set16(v, numbers, wrong);  // one too many, and one that is not used
    complains(v, "the export table cannot be read to its end");
    CHECK(!readPe(v).file.exportsKnown);
  }
  v = usual;
  PeBuilder::set32(v, table + 20, 1 << 21);
  complains(v, "the export table is too large to be real");
  v = usual;
  PeBuilder::set32(v, table + 24, 1 << 21);
  complains(v, "the export table is too large to be real");
}

static void hybridFiles() {
  PeBuilder b;
  CHECK(!good(b.build()).isHybrid);
  b.hybrid = true;
  std::vector<uint8_t> v = b.build();
  CHECK(good(v).isHybrid);
  const size_t settings = startOf(v, 10);
  PeBuilder::set32(v, settings, 0xCF);  // too short to say it
  CHECK(!good(v).isHybrid);
  PeBuilder::set32(v, settings, 0x140), PeBuilder::set32(v, settings + 0xC8, 0);
  CHECK(!good(v).isHybrid);
  b.is64 = false;
  CHECK(!good(b.build()).isHybrid);
}

static void damagedResources() {
  PeBuilder b;
  b.version = {1, 2, 3, 4};
  std::vector<uint8_t> v = b.build();
  const PeFile f = good(v);
  CHECK(f.version && f.manifest.empty());
  // one of each: the type, the name and the language, 24 bytes each, then the place and the size
  const size_t entry = startOf(v, 2) + 72;
  PeBuilder::set32(v, entry + 4, 56);
  CHECK(good(v).version == (FileVersion{1, 2, 3, 4}));
  PeBuilder::set32(v, entry + 4, 55);
  CHECK(!good(v).version && good(v).versionDamaged);

  b.version.clear();
  b.manifest = "<assembly/>";
  v = b.build();
  CHECK(good(v).manifest == "<assembly/>" && !good(v).version && !good(v).versionDamaged);
  for (uint32_t size : {12u, (1u << 20) + 1, 0xFFFFFFFFu}) {
    PeBuilder::set32(v, entry + 4, size);
    complains(v, "the manifest cannot be read");
  }
  b.code = 1 << 20;
  v = b.build();
  PeBuilder::set32(v, entry + 4, (1u << 20) + 1);
  complains(v, "the manifest cannot be read");
  PeBuilder::set32(v, entry + 4, 11);
  PeBuilder::set32(v, entry, 0x900000);
  complains(v, "the manifest cannot be read");
}

// UPX packs the table of delayed DLLs with everything else and leaves its old address behind. Only the unpacked program reads it.
static void packedDelayLoads() {
  for (bool is64 : {true, false}) {
    PeBuilder b;
    b.is64 = is64;
    b.dlls = {{"kernel32.dll", {"Sleep"}}, {"a.dll", {"first", "second"}, true}, {"b.dll", {"f"}, true}};
    const std::vector<uint8_t> v = b.build();
    const size_t flags = sectionAt(is64) + 36, directory = tableAt(is64) + 13 * 8, row = startOf(v, 13, is64);
    const auto written = [&](uint32_t how, auto change) {
      std::vector<uint8_t> f = v;
      PeBuilder::set32(f, flags, how);
      change(f);
      return f;
    };
    const auto nothing = [](std::vector<uint8_t>&) {};
    const auto noName = [&](std::vector<uint8_t>& f) { PeBuilder::set32(f, row + 32 + 4, 0x7FFFFFFF); };
    const auto noFunctions = [&](std::vector<uint8_t>& f) { PeBuilder::set32(f, row + 32 + 16, 0x7FFFFFFF); };
    const auto noTable = [&](std::vector<uint8_t>& f) { PeBuilder::set32(f, directory, PeBuilder::kBase + uint32_t(f.size() - PeBuilder::kRaw) - 4); };
    for (uint32_t how : {0xE0000040u, 0xE0000020u}) {
      CHECK(good(written(how, nothing)).imports.size() == 3);  // a table that can be read is not packed
      CHECK(good(written(how, noName)).imports.size() == 1 && good(written(how, noFunctions)).imports.size() == 1 && good(written(how, noTable)).imports.size() == 1);
    }
    // where a program cannot unpack anything the file is broken
    for (uint32_t how : {0x60000020u, 0xC0000040u, 0x40000040u}) {
      complains(written(how, noName), "an imported DLL has no readable name");
      complains(written(how, noTable), "the delay-load table cannot be read to its end");
    }
    // Windows reads the other table before any of the program runs
    std::vector<uint8_t> f = written(0xE0000040u, nothing);
    PeBuilder::set32(f, startOf(f, 1, is64) + 12, 0x7FFFFFFF);
    complains(f, "an imported DLL has no readable name");
    // the same problem in both tables
    noName(f);
    complains(f, "an imported DLL has no readable name");
    CHECK(readPe(f).file.imports.empty());

    // with two sections, only the one that has the table counts, from its first byte to its last page
    b.gameData = 0x200;
    const std::vector<uint8_t> two = b.build();
    const size_t table = PeBuilder::kRaw + startOf(two, 13, is64) - place(PeBuilder::kBase + 0x1000);
    for (uint32_t first : {0xE0000040u, 0x40000040u})
      for (uint32_t second : {0xE0000040u, 0x40000040u}) {
        std::vector<uint8_t> g = two;
        PeBuilder::set32(g, flags, first), PeBuilder::set32(g, flags + 40, second);
        PeBuilder::set32(g, table + 4, 0x7FFFFFFF);
        const auto check = [&](bool ignored) {
          if (ignored) CHECK(good(g).imports.size() == 1);
          else CHECK(!readPe(g).file.problems.empty());
        };
        check(second == 0xE0000040u);
        PeBuilder::set32(g, PeBuilder::kRaw + 4, 0x7FFFFFFF);  // a field that Windows does not read in the table that begins there
        PeBuilder::set32(g, directory, PeBuilder::kBase + 0x1000);
        check(second == 0xE0000040u);
        PeBuilder::set32(g, directory, PeBuilder::kBase + 0x1000 - 32);
        check(first == 0xE0000040u);
      }
  }
}

// The table of sections is the last thing that has to be complete.
static void cutInTheSections() {
  const std::vector<uint8_t> v = PeBuilder{}.build();
  for (size_t n = sectionAt(true); n < sectionAt(true) + 40; n++) CHECK(readPe(std::span(v).first(n)).status == PeStatus::damaged);
  CHECK(readPe(std::span(v).first(PeBuilder::kRaw - 1)).status == PeStatus::damaged && readPe(std::span(v).first(PeBuilder::kRaw)).status == PeStatus::ok);
}

// Headers that contradict themselves. windows.yml starts programs that were changed in the same ways, and none of them runs.
static void headersThatWindowsRefuses() {
  for (bool is64 : {true, false})
    for (bool isDll : {true, false}) {
      PeBuilder b;
      b.is64 = is64, b.isDll = isDll, b.dlls = {{"a.dll", {"f"}}};
      const std::vector<uint8_t> v = b.build();
      good(v);
      const size_t s = sectionAt(is64);
      const auto status = [&](size_t at, uint32_t value, int bytes) {
        std::vector<uint8_t> f = v;
        bytes == 2 ? PeBuilder::set16(f, at, uint16_t(value)) : PeBuilder::set32(f, at, value);
        return readPe(f).status;
      };
      const auto refused = [&](size_t at, uint32_t value, int bytes = 4) { return status(at, value, bytes) == PeStatus::damaged; };
      CHECK(refused(0x84, is64 ? 0x14C : 0x8664, 2) && refused(0x84, is64 ? 0x14C : 0xAA64, 2) && !refused(0x84, 0x1C4, 2));
      CHECK(refused(0x86, 0, 2));                                 // no sections
      CHECK(refused(0x96, isDll ? 0x2000 : 0, 2));                // not marked as something that can run
      CHECK(refused(kOptional + 16, 0x2000) && !refused(kOptional + 16, 0x1FFF));  // starts behind its end
      for (uint32_t no : {0u, 3u, 0x100u, 0x3000u}) CHECK(refused(kOptional + 32, no));  // alignment in memory
      for (uint32_t no : {0u, 3u, 0x100u, 0x300u, 0x2000u}) CHECK(refused(kOptional + 36, no));  // and in the file
      CHECK(!refused(kOptional + 36, 0x1000));
      CHECK(refused(kOptional + 48, 11, 2) != isDll && !refused(kOptional + 48, 10, 2));  // for a later Windows than 10 and 11
      CHECK(refused(kOptional + 56, 0) && refused(kOptional + 56, 0x1000) && !refused(kOptional + 56, 0x1FFF) && !refused(kOptional + 56, 0x3000));
      CHECK(refused(kOptional + 60, 0) && refused(kOptional + 60, uint32_t(v.size() + 1)) && !refused(kOptional + 60, 0x200));
      CHECK(refused(kOptional + 68, 0, 2) != isDll && refused(kOptional + 68, 17, 2) != isDll && !refused(kOptional + 68, 16, 2));
      for (uint32_t no : {0u, 0x800u, 0x2000u}) CHECK(refused(s + 12, no));  // a section somewhere else
      std::vector<uint8_t> f = v;
      f.insert(f.begin() + 0x80, 2, 0);  // the headers have to begin at a multiple of 4
      f[0x3C] = 0x82;
      CHECK(readPe(f).status == PeStatus::damaged);
    }
  // sections smaller than a page only have to be in order
  PeBuilder small;
  small.packed = true, small.dlls = {{"a.dll", {"f"}}};
  std::vector<uint8_t> v = small.build();
  const size_t s = sectionAt(true);
  PeBuilder::set16(v, 0x86, 2);
  PeBuilder::set32(v, s + 40 + 8, 1);
  const uint32_t end = (get32(v, s + 12) + get32(v, s + 8) + 0x7F) / 0x80 * 0x80;
  for (uint32_t second : {end - 1, end, end + 0x500}) {
    PeBuilder::set32(v, s + 40 + 12, second);
    PeBuilder::setImageSize(v);
    CHECK((readPe(v).status == PeStatus::ok) == (second >= end));
  }
}

// Some downloads that were cut short have their full size and only zeros at the end.
static void zerosAtTheEnd() {
  PeBuilder b = full(true);
  b.code = 40;
  std::vector<uint8_t> v = b.build();
  const size_t blocks = v.size() - 40, flags = size_t(v[0x3C] | v[0x3D] << 8) + 23;
  const auto relocations = [&](std::initializer_list<std::pair<uint32_t, uint32_t>> list, uint32_t size) {
    std::vector<uint8_t> f = v;
    PeBuilder::set32(f, tableAt(true) + 5 * 8, PeBuilder::kBase + uint32_t(blocks - PeBuilder::kRaw)), PeBuilder::set32(f, tableAt(true) + 5 * 8 + 4, size);
    size_t at = blocks;
    for (auto [page, length] : list) PeBuilder::set32(f, at, page), PeBuilder::set32(f, at + 4, length), at += length;
    return f;
  };
  good(relocations({}, 0));
  good(relocations({{0x1000, 12}, {0x1000, 8}}, 20));
  good(relocations({{0x1000, 12}, {0x1000, 28}}, 40));
  good(relocations({{0x1000, 12}}, 19));  // too little for another block
  const std::string table = "the relocation table cannot be read to its end";
  complains(relocations({}, 8), table);
  complains(relocations({{0x1000, 12}}, 20), table);
  complains(relocations({{0x1000, 12}, {0x1000, 10}}, 21), table);
  complains(relocations({{0x1000, 9}}, 12), table);
  complains(relocations({{0x2000, 12}}, 12), table);
  complains(relocations({{0x1000, 40}}, 48), table);
  // the header of a program can name a place where the table was before its icons were changed
  v[flags] &= uint8_t(~0x20);  // no DLL
  good(relocations({{0x1000, 9}}, 12));
  good(relocations({{0x2000, 12}}, 12));
  good(relocations({}, 8));
  std::vector<uint8_t> nowhere = relocations({{0x1000, 9}}, 12);
  PeBuilder::set32(nowhere, tableAt(true) + 5 * 8, 0x7F0000);  // where no section is
  complains(nowhere, table);
  // and where a section begins, zeros mean a damaged file
  PeBuilder zeros;
  zeros.code = 40, zeros.startCode = 0;
  std::vector<uint8_t> begin = zeros.build();
  good(begin);
  PeBuilder::set32(begin, tableAt(true) + 5 * 8, PeBuilder::kBase), PeBuilder::set32(begin, tableAt(true) + 5 * 8 + 4, 8);
  complains(begin, table);
  complains(relocations({{0x1000, 12}}, 20), table);
  complains(relocations({{0x1000, 12}, {0x1000, 9}}, 24), table);

  // the resources
  std::vector<uint8_t> f = v;
  const size_t root = startOf(v, 2);
  std::fill(f.begin() + ptrdiff_t(root), f.end(), uint8_t(0));
  complains(f, "the resources cannot be read");
  PeBuilder::set32(f, tableAt(true) + 2 * 8 + 4, 0);
  CHECK(!good(f).version);
  // the names of a .NET file
  f = v;
  const size_t metadata = place(get32(v, startOf(v, 14) + 8));
  f[metadata] ^= 1;
  complains(f, "the .NET header cannot be read");

  // the first instruction
  PeBuilder c;
  c.dlls = {{"a.dll", {"f"}}}, c.code = 32;
  const uint32_t code = uint32_t(c.build().size() - 32 - PeBuilder::kRaw) + PeBuilder::kBase;
  c.startCode = code + 16;
  f = c.build();
  complains(f, "there are only zeros where it starts");
  f.back() = 1;
  good(f);
  for (uint32_t place : {code + 17, 0x1FF0u}) {  // not enough bytes to say anything, and a place that is only in memory
    c.startCode = place;
    good(c.build());
  }
}

// Without the signature of a program for Windows it can be one for DOS, or one that was cut off.
static void programsForDos() {
  std::vector<uint8_t> dos(0x500);
  dos[0] = 'M', dos[1] = 'Z', dos[2] = 0x90, dos[4] = 3;  // 2 pages of 512 bytes and 0x90 more
  const auto cut = [](const std::vector<uint8_t>& f, size_t size) { return readPe(std::span(f).first(size)).status == PeStatus::damaged; };
  CHECK(!cut(dos, 0x500) && !cut(dos, 0x490) && cut(dos, 0x48F) && cut(dos, 0x80) && cut(dos, 2) && cut(dos, 5));
  dos[2] = 0xFF, dos[3] = 1;
  dos.resize(0x600);
  CHECK(cut(dos, 0x5FE) && !cut(dos, 0x5FF));
  dos[2] = dos[3] = 0;
  dos.resize(0x500);
  CHECK(cut(dos, 0x500));
  dos[4] = 2;
  CHECK(!cut(dos, 0x400) && cut(dos, 0x3FF));
  for (const std::string says : {"This program cannot be run in DOS mode", "This program must be run under Win32"}) {
    std::vector<uint8_t> f = dos;
    std::copy(says.begin(), says.end(), f.begin() + 0x4E);
    CHECK(cut(f, 0x500));
    f[0x3C] = 0x90;
    for (const char* other : {"NE", "LE", "LX"}) {
      std::copy_n(other, 2, f.begin() + 0x90);
      CHECK(!cut(f, 0x500));
    }
    f[0x91] = 'x';
    CHECK(cut(f, 0x500));
  }
}

constexpr size_t kChecksum = kOptional + 64;

static std::vector<uint8_t> withChecksum(std::vector<uint8_t> f) {
  uint32_t sum = 0;
  PeBuilder::set32(f, kChecksum, 0);
  for (size_t i = 0; i < f.size(); i++) {
    sum += uint32_t(f[i]) << (i % 2 * 8);
    sum = (sum & 0xFFFF) + (sum >> 16);
  }
  PeBuilder::set32(f, kChecksum, sum + uint32_t(f.size()));
  return f;
}

// Zeros in the middle of the code, which Windows does not notice either.
static void holes() {
  const std::string hole = "there is a hole in its code, and its checksum is wrong";
  const auto zeros = [](std::vector<uint8_t> f, size_t from, size_t count) {
    std::fill_n(f.begin() + ptrdiff_t(from), count, uint8_t(0));
    return f;
  };
  for (bool is64 : {true, false}) {
    PeBuilder b;
    b.is64 = is64, b.dlls = {{"a.dll", {"f"}}}, b.code = 0x5000;
    std::vector<uint8_t> v = b.build();
    std::fill(v.end() - 0x4F00, v.end(), uint8_t(0x90));
    v = withChecksum(v);
    good(v);
    complains(zeros(v, 0x2000, 0x1000), hole);
    complains(zeros(v, 0x3000, 0x2000), hole);
    complains(zeros(v, 0x1801, 0x1FFE), hole);  // one whole block in it
    good(zeros(v, 0x2000, 0xFFF));
    good(zeros(v, 0x2001, 0x1FFE));  // of no block everything
    good(zeros(v, v.size() - 0x3FF, 0x3FF));
    good(withChecksum(zeros(v, 0x2000, 0x1000)));  // it was made like that
    std::vector<uint8_t> f = zeros(v, 0x2000, 0x1000);
    PeBuilder::set32(f, kChecksum, 0);
    good(f);  // nothing to compare
    f = v;
    f[0x2000] ^= 1;
    good(f);  // a wrong checksum alone is common
    f = zeros(v, 0x2000, 0x1000);
    PeBuilder::set32(f, kOptional + 16, 0);
    good(f);  // no code of its own
    // what lies behind the part that Windows loads
    f = zeros(v, 0x3000, 0x1000);
    const size_t section = kOptional + (is64 ? 240 : 224);
    PeBuilder::set32(f, section + 8, 0x3000 - 0x400 + 0xFFF);
    PeBuilder::setImageSize(f);
    good(f);
    PeBuilder::set32(f, section + 8, 0x3000 - 0x400 + 0x1000);
    PeBuilder::setImageSize(f);
    complains(f, hole);
    PeBuilder::set32(f, section + 8, 0);  // then only the size in the file counts
    PeBuilder::setImageSize(f);
    complains(f, hole);
    // and what lies behind the section
    f = v;
    f.resize(f.size() + 0x3000);
    good(f);
    PeBuilder::set32(f, section + 8, 0x9000);
    PeBuilder::setImageSize(f);
    good(f);
  }
}

static void signedFiles() {
  PeBuilder b;
  b.dlls = {{"a.dll", {"f"}}};
  std::vector<uint8_t> v = b.build();
  v.resize((v.size() + 7) / 8 * 8);
  const size_t end = v.size(), checksum = kChecksum;
  v.insert(v.end(), 15, 's');
  CHECK(!isChangedSinceSigning(v));  // not signed
  PeBuilder::set32(v, tableAt(true) + 4 * 8, uint32_t(end)), PeBuilder::set32(v, tableAt(true) + 4 * 8 + 4, 15);
  CHECK(!isChangedSinceSigning(v));  // without a checksum
  v = withChecksum(v);
  CHECK(!isChangedSinceSigning(v));
  for (size_t at : {size_t(0x30), checksum, checksum + 4, end - 1, v.size() - 1}) {
    std::vector<uint8_t> f = v;
    f[at] ^= 1;
    CHECK(isChangedSinceSigning(f));
  }
  std::vector<uint8_t> f = v;  // a wrong checksum says nothing about a file without a signature
  PeBuilder::set32(f, tableAt(true) + 4 * 8, 0), f[0x30] ^= 1;
  CHECK(!isChangedSinceSigning(f));
  f = v;  // with an even number of bytes, the last two count together
  f.push_back(0x55);
  f = withChecksum(f);
  CHECK(!isChangedSinceSigning(f));
  f.back()++;
  CHECK(isChangedSinceSigning(f));
  std::vector<uint8_t> cut(v.begin(), v.end() - 1);
  CHECK(isChangedSinceSigning(cut));
  PeBuilder::set32(cut, checksum, 0);
  CHECK(isChangedSinceSigning(cut));
  CHECK(!isChangedSinceSigning({}));
}

int main() {
  headersThatWindowsRefuses();
  zerosAtTheEnd();
  signedFiles();
  holes();
  programsForDos();
  packedDelayLoads();
  cutInTheSections();
  for (bool is64 : {true, false})
    for (bool packed : {true, false}) readsEverything(is64, packed);
  readsEverything(true, false, 0x5000);
  cutEachPart(true);
  cutEachPart(false);
  otherFiles();
  hugeTablesStop();
  namesAreCleaned();
  onlyWindowsPrograms();
  unusualSections();
  namesInTheHeader();
  importRows();
  oldDelayLoads();
  exportsByNumber();
  hybridFiles();
  damagedResources();
  return failures != 0;
}
