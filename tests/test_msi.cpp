// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/cab.hpp"
#include "../src/check.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "msi_builder.hpp"

#include <chrono>
#include <stdexcept>

using namespace cleanpc;

namespace {

struct Got {
  std::string name, bytes, why;
};

std::vector<Got> files(const Buffer& cab) {
  std::vector<Got> all;
  size_t effort = size_t(1) << 31;
  const Buffer exact = cab;
  readCab(exact, effort, [&](const std::string& name, std::span<const uint8_t> b, const char* why) { all.push_back({name, std::string(b.begin(), b.end()), why ? why : ""}); });
  return all;
}

// Why it cannot be read, or nothing.
std::string reason(const Buffer& msi) {
  const Buffer exact = msi;
  try {
    readMsi(exact);
    return "";
  } catch (const std::runtime_error& e) {
    return e.what();
  }
}

std::string text(const Buffer& msi) {
  const Buffer exact = msi;
  return textReport(check(readMsi(exact)), {}, false);
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

Buffer program(std::vector<PeBuilder::Dll> dlls) {
  PeBuilder b;
  b.dlls = std::move(dlls);
  return b.build();
}

Buffer library(std::vector<PeBuilder::Dll> dlls = {}) {
  PeBuilder b;
  b.isDll = true;
  b.dlls = std::move(dlls);
  b.exports = {{"run", ""}};
  return b.build();
}

void cabinets() {
  std::string large;
  for (int i = 0; large.size() < 100000; i++) large += std::to_string(i * 7919);
  for (int method : {0, 1})
    for (int reserved : {0, 6}) {
      CabBuilder c;
      c.reserved = reserved;
      c.add("a", bytesOf(large), method);
      c.add("b", bytesOf("short"), method);
      c.files.push_back({"part", 10, 32760, 0});
      const auto got = files(c.build());
      CHECK(got.size() == 3);
      for (const Got& g : got) {
        CHECK(g.why.empty());
        CHECK(g.bytes == (g.name == "a" ? large : g.name == "b" ? "short" : large.substr(32760, 10)));
      }
    }

  // a block of MSZIP can repeat what stands in the block before it: here 258 times the letter in front of it, and the end
  CabBuilder c;
  const std::string first(32768, 'x');
  c.add("a", bytesOf(first));
  c.folders[0].blocks.push_back({{'C', 'K', 0x1B, 0x05, 0x00}, 258});
  c.files[0].size = 32768 + 258;
  auto got = files(c.build());
  CHECK(got.size() == 1 && got[0].bytes == std::string(32768 + 258, 'x'));

  // the checksum of a block: 'h' 'e' 'l' 'l' as one number, 'o' and the two sizes
  CabBuilder s;
  s.add("a", bytesOf("hello"), 0);
  Buffer sums = s.build();
  const size_t block = sums.size() - 8 - 5;
  const uint32_t right = 0x6C6C6568 ^ 'o' ^ 0x00050005;
  for (int i = 0; i < 4; i++) sums[block + size_t(i)] = uint8_t(right >> (8 * i));
  CHECK(files(sums)[0].bytes == "hello");
  sums.back() = 'x';
  CHECK(!files(sums)[0].why.empty());

  // what is damaged has a reason and no content
  for (int what = 0; what < 6; what++) {
    CabBuilder d;
    d.add("a", bytesOf("hello"), what == 3 ? 0 : 1);
    if (what == 0) d.folders[0].blocks[0].packed[0] = 'X';
    if (what == 1) d.files[0].size = 6;
    if (what == 2) d.files[0].folder = 0xFFFE;
    if (what == 3) d.folders[0].blocks[0].size = 4;
    if (what == 4) d.folders[0].method = 2;
    if (what == 5) d.folders[0].blocks[0].packed.pop_back();
    got = files(d.build());
    CHECK(got.size() == 1 && !got[0].why.empty() && got[0].bytes.empty());
  }
}

std::string unpacked(const LzxWriter& w, size_t size) {
  Buffer out(size);
  const Buffer in = w.out;
  return unpackLzx(in, out, 15) ? std::string(out.begin(), out.end()) : "damaged";
}

void lzx() {
  for (unsigned kind : {1u, 2u}) {
    LzxWriter bad;
    bad.bits(0, 1);
    bad.begin(kind, 28);
    for (char c : std::string("abcdefgh")) bad.letter(uint8_t(c));
    bad.repeat(8, 5), bad.bits(1, 3);  // 15 back, and there are only eight letters
    bad.align();
    CHECK(unpacked(bad, 28) == "damaged");

    LzxWriter good;
    good.bits(0, 1);
    good.begin(kind, 40);
    for (char c : std::string("abcdefghijklmnopqrst")) good.letter(uint8_t(c));
    good.repeat(8, 5), good.bits(1, 3);  // slot 8 begins at 16 and has three more bits: 16 + 1 - 2 = 15 back
    good.repeat(5, 3), good.bits(1, 1);  // slot 5 begins at 6 and has one: 5 back
    good.repeat(1, 2);                   // the place before the last one again, 15 back
    good.repeat(0, 10);                  // and once more, longer than a short repeat can be
    good.align();
    std::string want = "abcdefghijklmnopqrst";
    for (const auto& [back, n] : std::vector<std::pair<size_t, size_t>>{{15, 5}, {5, 3}, {15, 2}, {15, 10}})
      for (size_t i = 0; i < n; i++) want += want[want.size() - back];
    CHECK(unpacked(good, 40) == want);
  }

  // a block that is not compressed, with an odd size, and then the target of a call
  LzxWriter w;
  w.bits(1, 1), w.bits(0, 16), w.bits(1000, 16);
  w.bits(3, 3), w.bits(0, 8), w.bits(21, 16);
  w.align();
  for (int i = 0; i < 3; i++) put(w.out, 1, 4);
  const Buffer code{0x90, 0xE8, 0x65, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  w.out.insert(w.out.end(), code.begin(), code.end());
  w.out.push_back(0);
  Buffer out(21);
  CHECK(unpackLzx(w.out, out, 15));
  Buffer want = code;
  want[2] = 0x64;  // 0x65 from the start is 0x64 from the instruction, which is at 1
  CHECK(out == want);
  Buffer shorter(w.out.begin(), w.out.end() - 6);
  CHECK(!unpackLzx(shorter, out, 15));
}

void installers() {
  MsiBuilder m;
  m.add("app", "APP~1.EXE|My program.exe", program({{"own.dll", {"run"}}}));
  m.add("app", "own.dll", library());
  m.add("app", "readme.txt", bytesOf("hello"));
  std::string r = text(m.build());
  CHECK(has(r, "2 files checked for Windows 10 22H2 and later: 0 errors, 0 warnings"));

  // the name of a folder, and what is missing in it
  m = {};
  m.add("app", "APP~1.EXE|My program.exe", program({{"VCRUNTIME140.dll", {"memcpy"}}}));
  r = text(m.build());
  CHECK(has(r, "error: My App/My program.exe will not start: vcruntime140.dll is missing"));

  // Windows finds what an installer puts into System32, but not what lies in a folder there
  PeBuilder runtime;
  runtime.isDll = true;
  runtime.exports = {{"memcpy", ""}};
  m.add("system", "vcruntime140.dll", runtime.build());
  m.tables["Component"].rows[1][1] = "SystemFolder";
  CHECK(has(text(m.build()), ": 0 errors"));
  m.tables["Directory"].rows.push_back({"deeper", "SystemFolder", "drivers"});
  m.tables["Component"].rows[1][1] = "deeper";
  CHECK(has(text(m.build()), "vcruntime140.dll is in another folder"));

  m.tables["Directory"].rows.back() = {"deeper", "WindowsFolder", "System32"};
  m.tables["Directory"].rows.push_back({"WindowsFolder", "", "."});
  CHECK(has(text(m.build()), ": 0 errors"));

  // A merge module puts the runtime of Visual C++ 2008 into WinSxS, whatever folder the table names. With a program in File_Application it stays there.
  m = {};
  m.tables["Directory"].rows.push_back({"deeper", "TARGETDIR", "winsxs"});
  m.tables["Component"].rows[1][1] = "deeper";
  m.add("app", "app.exe", program({{"MSVCR90.dll", {"memcpy"}}}));
  m.add("system", "msvcr90.dll", runtime.build());
  CHECK(has(text(m.build()), "msvcr90.dll is in another folder"));
  m.tables["MsiAssembly"] = {{{"Component_", 0xD48}, {"File_Application", 0xD00}, {"Attributes", 0x502}}, {{"system", "", "1"}}};
  CHECK(has(text(m.build()), ": 0 errors, 0 warnings"));
  m.tables["MsiAssembly"].rows[0][1] = "file1";
  CHECK(has(text(m.build()), "msvcr90.dll is in another folder"));

  // two folders of Windows with the same name in the table
  m = {};
  m.tables["Directory"].rows = {{"TARGETDIR", "", "SourceDir"}, {"ProgramFiles64Folder", "TARGETDIR", "."}, {"CommonFiles64Folder.0A1B", "TARGETDIR", "."}, {"INSTALLDIR", "ProgramFiles64Folder", "App"}, {"SHARED", "CommonFiles64Folder.0A1B", "App"}};
  m.tables["Component"].rows[1][1] = "SHARED";
  m.add("app", "app.exe", program({{"own.dll", {"run"}}}));
  m.add("system", "own.dll", library());
  r = text(m.build());
  CHECK(has(r, "Program Files/App/app.exe") && has(r, "in the package as Program Files/Common Files/App/own.dll"));

  // the installer of the runtime can be in the table Binary
  MsiBuilder b;
  b.add("app", "app.exe", program({{"VCRUNTIME140.dll", {"memcpy"}}}));
  b.tables["Binary"] = {{{"Name", 0xD48}, {"Data", 0x900}}, {{"Redist", ""}}};
  Buffer redist = program({});
  for (char c : std::string("Microsoft Visual C++ 2022 Redistributable (x64)")) redist.push_back(uint8_t(c)), redist.push_back(0);
  b.tables["Binary"].columns.pop_back();
  b.streams["Binary.Redist"] = redist;
  r = text(b.build());
  CHECK(has(r, "vcruntime140.dll is only there after Redist in the table Binary has run"));
  CHECK(has(r, ": 0 errors, 1 warning"));
  b.streams["Binary.Redist"] = program({});
  CHECK(has(text(b.build()), ": 1 error"));

  // what is not inside is named, and the exit code says that the check is not complete
  m = {};
  m.add("app", "app.exe", program({}));
  m.tables["File"].rows.push_back({"other", "app", "other.dll", "5", "7"});
  Package p = readMsi(m.build());
  CHECK(p.files.size() == 1 && p.unread.size() == 1 && p.unread[0].path == "My App/other.dll");
  m.tables["Media"].rows.push_back({"2", "9", "two.cab"});
  p = readMsi(m.build());
  CHECK(p.unread.size() == 1 && has(p.unread[0].why, "next to it"));
  CHECK(check(p).exitCode(false) == 2);
  m.tables["Media"].rows[0][2] = "#two.cab";
  p = readMsi(m.build());
  CHECK(p.unread.size() == 1 && has(p.unread[0].why, "damaged"));
  m.streams["two.cab"] = bytesOf("no cabinet");
  p = readMsi(m.build());
  CHECK(p.files.size() == 1 && p.unread.size() == 1);

  // folders that contain each other, and a table that is not there
  m = {};
  m.add("app", "app.exe", program({}));
  m.tables["Directory"].rows = {{"INSTALLDIR", "other", "a"}, {"other", "INSTALLDIR", "b"}};
  CHECK(readMsi(m.build()).files.size() == 1);
  m.tables.erase("Directory"), m.tables.erase("Component");
  p = readMsi(m.build());
  CHECK(p.files.size() == 1 && p.files[0].path == "app.exe");

  // other files of this kind, such as old documents of Word
  CHECK(reason(MsiBuilder::compound({{"WordDocument", bytesOf("text")}})) == "this is not an installer for Windows");
  CHECK(!reason(bytesOf("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1")).empty());
}

// What is made to use up the memory or the time.
void hostile() {
  const auto start = std::chrono::steady_clock::now();
  MsiBuilder m;
  const std::string longText(60000, 'x');
  for (int i = 0; i < 20000; i++) m.tables["Component"].rows.push_back({"long", "long"});
  m.longer["long"] = longText;
  CHECK(has(reason(m.build()), "too much in its tables"));

  m = {};
  m.tables["Directory"].rows.push_back({"long", "TARGETDIR", longText});
  CHECK(has(reason(m.build()), "damaged"));

  // the same cabinet for many disks
  m = {};
  m.add("app", "zeros.bin", Buffer(3000000));
  for (int i = 0; i < 20000; i++) m.tables["Media"].rows.push_back({"1", "1", "#one.cab"});
  CHECK(readMsi(m.build()).unread.empty());

  // folders of a cabinet that all use the same data
  CabBuilder c;
  c.add("a", Buffer(3000000, 'a'), 0);
  Buffer cab = c.build();
  constexpr int kFolders = 3000;
  Buffer many(cab.begin(), cab.begin() + 26);
  put(many, kFolders, 2), put(many, kFolders, 2), put(many, 0, 6);
  const size_t list = 36 + 8 * kFolders, data = list + 18 * kFolders;
  for (int i = 0; i < 4; i++) many[size_t(16 + i)] = uint8_t(list >> (8 * i));
  for (int i = 0; i < kFolders; i++) put(many, data, 4), put(many, c.folders[0].blocks.size(), 2), put(many, 0, 2);
  for (int i = 0; i < kFolders; i++) put(many, 3000000, 4), put(many, 0, 4), put(many, uint64_t(i), 2), put(many, 0, 6), put(many, 'a', 2);
  many.insert(many.end(), cab.begin() + 36 + 8 + 18, cab.end());
  size_t good = 0;
  size_t effort = size_t(1) << 31;
  readCab(many, effort, [&](const std::string&, std::span<const uint8_t>, const char* why) { good += !why; });
  CHECK(good > 1 && good < 1000);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(60));
}

}  // namespace

int main() {
  cabinets();
  lzx();
  installers();
  hostile();
  return failures != 0;
}
