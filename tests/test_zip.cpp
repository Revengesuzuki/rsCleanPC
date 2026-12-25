// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/inflate.hpp"
#include "../src/package.hpp"
#include "check.hpp"
#include "zip_builder.hpp"

#include <stdexcept>

using namespace cleanpc;

static std::vector<uint8_t> program() {
  PeBuilder b;
  b.dlls = {{"own.dll", {"run"}}};
  return b.build();
}

static std::string failure(const std::vector<uint8_t>& zip) {
  try {
    readZip(zip);
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  return {};
}

static std::string why(const ZipBuilder& z) {
  const Package p = readZip(z.build());
  if (p.files.empty() && p.unread.size() == 1) return p.unread[0].why;
  return "read";
}

static void inflating() {
  const std::vector<uint8_t> text = plainText();
  std::vector<uint8_t> out(text.size());
  CHECK(inflate(kDeflatedText, out).complete && out == text);

  std::vector<uint8_t> two(2);
  CHECK(inflate(kDeflatedText, two).written == 2 && two[0] == 'M' && two[1] == 'Z');

  std::vector<uint8_t> more(text.size() + 1), less(text.size() - 1);
  CHECK(!inflate(kDeflatedText, more).complete && !inflate(kDeflatedText, less).complete);
  for (size_t cut = 0; cut < kDeflatedText.size(); cut++) CHECK(!inflate(std::span(kDeflatedText).first(cut), out).complete);

  // the letter a twice with the built-in codes, then a repeat for the other eight
  const std::vector<uint8_t> repeated{0x4B, 0x4C, 0x84, 0x01, 0x00};
  std::vector<uint8_t> ten(10);
  CHECK(inflate(repeated, ten).complete && ten == std::vector<uint8_t>(10, 'a'));

  const std::vector<uint8_t> tooFarBack{0x4B, 0x04, 0x12, 0x00}, noSuchBlock{0x07};
  CHECK(!inflate(tooFarBack, ten).complete && !inflate(noSuchBlock, ten).complete);
}

// The codes that only Deflate64 has, written by hand. The inflate64 package for Python unpacks this to the same bytes.
static std::vector<uint8_t> farApart() {
  std::vector<uint8_t> r;
  unsigned used = 0;
  auto bits = [&](uint32_t v, unsigned n) {
    for (unsigned i = 0; i < n; i++, used++) {
      if (used % 8 == 0) r.push_back(0);
      r.back() = uint8_t(r.back() | (v >> i & 1) << used % 8);
    }
  };
  auto code = [&](uint32_t v, unsigned n) {
    while (n--) bits(v >> n & 1, 1);
  };
  auto run = [&](uint32_t length) { code(0xC0 + 285 - 280, 8), bits(length - 3, 16); };
  bits(1, 1), bits(1, 2);  // the last block, with the built-in codes
  for (char c : {'M', 'Z', 'a'}) code(0x30u + uint8_t(c), 8);
  run(39997), code(0, 5);                          // 'a' up to 40000
  run(3), code(30, 5), bits(40000 - 32769, 14);    // the first three again
  run(19997), code(0, 5);                          // 'a' up to 60000
  run(65538), code(31, 5), bits(60000 - 49153, 14);
  code(0, 7);
  return r;
}

static void inflating64() {
  std::string s = "MZa" + std::string(39997, 'a') + "MZa" + std::string(19997, 'a');
  while (s.size() < 60000 + 65538) s += s[s.size() - 60000];
  const std::vector<uint8_t> expected(s.begin(), s.end()), packed = farApart();
  std::vector<uint8_t> out(expected.size());
  CHECK(inflate(packed, out, true).complete && out == expected);
  CHECK(!inflate(packed, out).complete);
  for (size_t cut = 0; cut < packed.size(); cut++) CHECK(!inflate(std::span(packed).first(cut), out, true).complete);
  // what the two have in common
  std::vector<uint8_t> text(plainText().size());
  CHECK(inflate(kDeflatedText, text, true).complete && text == plainText());

  ZipBuilder z;
  std::vector<uint8_t> app = program();
  z.entries = {{"a.exe", app, ZipBuilder::copyBlock(app), 9}, {"b.exe", expected, packed, 9}};
  const Package p = readZip(z.build());
  CHECK(p.files.size() == 1 && p.unread.empty() && p.notPrograms.size() == 1);

  z.entries = {{"a.exe.manifest", {'<', 'a', '/', '>'}, {}}};
  CHECK(readZip(z.build()).manifests.at("a.exe") == "<a/>");
}

static void everyWayToStoreAFile() {
  ZipBuilder z;
  z.entries = {{"App/app.exe", program(), {}}, {"App\\Lib\\b.exe", program(), ZipBuilder::copyBlock(program()), 8}, {"./c.exe", program(), {}, 0, 0, true}, {"empty/", {}, {}}, {"readme.txt", {'h', 'i'}, {}}, {"none", {}, {}}};
  for (const char* before : {"", "a program in front of the zip"})
    for (const char* comment : {"", "a comment"})
      for (bool wide : {false, true}) {
        if (wide && *before) continue;  // no known tool writes this
        z.before = before, z.comment = comment, z.wideEnd = wide;
        const Package p = readZip(z.build());
        CHECK(p.unread.empty() && p.files.size() == 3);
        if (p.files.size() != 3) continue;
        CHECK(p.files[0].path == "App/Lib/b.exe" && p.files[0].folder == "app/lib" && p.files[1].path == "App/app.exe" && p.files[2].path == "c.exe");
        for (const PackagedFile& f : p.files) CHECK(f.pe.imports.size() == 1 && f.pe.imports[0].name == "own.dll");
      }
}

static void whatCannotBeReadIsNamed() {
  ZipBuilder z;
  z.entries = {{"a.exe", program(), {}, 0, 1}};
  CHECK(why(z) == "it is encrypted");
  z.entries = {{"a.exe", program(), {}, 93}};
  CHECK(why(z).find("method 93") != std::string::npos);

  z.entries = {{"a.exe", program(), ZipBuilder::copyBlock(program()), 8}};
  CHECK(why(z) == "read");
  z.entries[0].packed.pop_back();
  CHECK(why(z) == "the zip file is damaged there");
  z.entries[0].packed.push_back(uint8_t(program().back() ^ 1));  // only the checksum notices this
  CHECK(why(z) == "the zip file is damaged there");

  z.entries = {{"a.exe", program(), {}}};
  std::vector<uint8_t> zip = z.build();
  zip[60] ^= 1;
  const Package p = readZip(zip);
  CHECK(p.files.empty() && p.unread.size() == 1);
}

static void aSmallFileCannotClaimToBeHuge() {
  ZipBuilder z;
  z.entries = {{"a.exe", {'M', 'Z'}, ZipBuilder::copyBlock({'M', 'Z'}), 8, 0, true}};
  std::vector<uint8_t> zip = z.build();
  // the size is the first number of the zip64 field, 24 bytes before the 22 of the end record
  const size_t at = zip.size() - 22 - 24;
  CHECK(zip[at] == 2);
  zip[at + 3] = 0x70;  // 1.75 GB
  CHECK(readZip(zip).unread.size() == 1);
  zip[at + 4] = 1;
  CHECK(readZip(zip).unread.size() == 1 && readZip(zip).unread[0].why == "it is larger than 2 GB");
}

static void notAZip() {
  CHECK(!failure({}).empty() && !failure(program()).empty());
  ZipBuilder z;
  z.entries = {{"a.exe", program(), {}}, {"b.exe", program(), {}}};
  const std::vector<uint8_t> good = z.build();
  CHECK(failure(good).empty());
  for (size_t cut = 1; cut < 200; cut++) CHECK(!failure({good.begin(), good.end() - ptrdiff_t(cut)}).empty());
}

static void namesCannotAddLines() {
  ZipBuilder z;
  z.entries = {{"a\n::error::b.exe", program(), {}}, {"c\x1b[2J.exe", program(), {}, 0, 1}};
  const Package p = readZip(z.build());
  CHECK(p.files.size() == 1 && p.files[0].path == "a?::error::b.exe");
  CHECK(p.unread.size() == 1 && p.unread[0].path == "c?[2J.exe");
}

int main() {
  inflating();
  inflating64();
  everyWayToStoreAFile();
  whatCannotBeReadIsNamed();
  aSmallFileCannotClaimToBeHuge();
  notAZip();
  namesCannotAddLines();
  return failures != 0;
}
