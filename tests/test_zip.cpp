// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/inflate.hpp"
#include "../src/package.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "zip_builder.hpp"

#include <filesystem>
#include <fstream>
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

struct Bits {
  std::vector<uint8_t> bytes;
  unsigned used = 0;
  void bits(uint32_t v, unsigned n) {
    for (unsigned i = 0; i < n; i++, used++) {
      if (used % 8 == 0) bytes.push_back(0);
      bytes.back() = uint8_t(bytes.back() | (v >> i & 1) << used % 8);
    }
  }
  void code(uint32_t v, unsigned n) {
    while (n--) bits(v >> n & 1, 1);
  }
};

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

  // the first and last of each kind of the built-in codes, and one behind them that has no meaning
  Bits built;
  built.bits(0, 1), built.bits(1, 2);
  built.code(0x30, 8), built.code(0x30 + 143, 8), built.code(0x190, 9), built.code(0x1FF, 9), built.code(1, 7), built.code(0, 5), built.code(0xC0 + 5, 8), built.code(1, 5), built.code(0, 7);
  Bits meaningless = built;
  std::vector<uint8_t> expected{0, 143, 144, 255, 255, 255, 255};
  while (expected.size() < 7 + 258) expected.push_back(255);
  // then a block that only copies, which begins at the next whole byte
  built.bits(1, 1), built.bits(0, 2), built.bits(0, (8 - built.used % 8) % 8);
  for (int v : {2, 0, 0xFD, 0xFF, int('o'), int('k')}) built.bits(uint32_t(v), 8);
  expected.push_back('o'), expected.push_back('k');
  std::vector<uint8_t> together(expected.size());
  CHECK(inflate(built.bytes, together).complete && together == expected);
  built.bytes[built.bytes.size() - 3] = 0xFE;  // the size is written twice
  CHECK(!inflate(built.bytes, together).complete);
  meaningless.bits(1, 1), meaningless.bits(1, 2), meaningless.code(0xC0 + 6, 8), meaningless.code(0, 5), meaningless.bits(0, 32);
  CHECK(!inflate(meaningless.bytes, together).complete && inflate(meaningless.bytes, together).written == 7 + 258);

  const std::vector<uint8_t> tooFarBack{0x4B, 0x04, 0x12, 0x00}, noSuchBlock{0x07};
  CHECK(!inflate(tooFarBack, ten).complete && !inflate(noSuchBlock, ten).complete);
}

// A block with codes of its own, made from the length of each code. Length 0 leaves a symbol out.
struct Block : Bits {
  std::vector<unsigned> letters, distances;
  Block(std::vector<unsigned> l, std::vector<unsigned> d) : letters(std::move(l)), distances(std::move(d)) {
    bits(1, 1), bits(2, 2), bits(uint32_t(letters.size() - 257), 5), bits(uint32_t(distances.size() - 1), 5), bits(15, 4);
    // the lengths themselves are written with 4 bits each, and the three symbols for repeats are left out
    for (int i = 0; i < 19; i++) bits(i < 3 ? 0 : 4, 3);
    for (const auto* all : {&letters, &distances})
      for (unsigned n : *all) code(n, 4);
  }
  void symbol(const std::vector<unsigned>& lengths, size_t s) {
    unsigned c = 0;
    for (unsigned l = 1; l <= lengths[s]; l++) {
      c <<= 1;
      for (size_t i = 0; i < lengths.size(); i++) c += lengths[i] == l && (l < lengths[s] || i < s);
    }
    code(c, lengths[s]);
  }
  void letter(size_t s) { symbol(letters, s); }
  void distance(size_t s) { symbol(distances, s); }
};

// Every length and distance that deflate has, with codes of up to 15 bits. zlib unpacks this to the same bytes.
static void everyCode() {
  std::vector<unsigned> letters(286, 14), distances(30, 12);
  const size_t shortest[] = {'M', 'Z', 285, 'a', 0, 143};
  for (unsigned i = 0; i < 6; i++) letters[shortest[i]] = i + 1;
  for (size_t i = 200; i < 248; i++) letters[i] = 15;
  for (unsigned i = 0; i < 8; i++) distances[29 - i] = i + 1;
  distances[3] = 13, distances[20] = distances[21] = 15;
  for (size_t i : {0u, 5u, 9u, 12u, 17u}) distances[i] = 14;
  Block b(letters, distances);
  std::vector<uint8_t> expected;
  const auto put = [&](size_t c) { b.letter(c), expected.push_back(uint8_t(c)); };
  const auto repeat = [&](size_t length, size_t distance) {
    while (length--) expected.push_back(expected[expected.size() - distance]);
  };
  put('M'), put('Z');
  for (size_t c = 0; c < 256; c++) put(c);
  while (expected.size() < 33000) b.letter(285), b.distance(15), b.bits(expected[7] % 2 + 1, 6), repeat(258, 194 + expected[7] % 2);
  for (size_t c = 0; c < 256; c += 3) put(c);
  for (bool most : {false, true}) {
    unsigned length = 3;
    for (unsigned s = 257; s < 285; s++) {
      const unsigned extra = s < 265 ? 0 : (s - 261) / 4, add = most ? (1u << extra) - 1 : 0;
      b.letter(s), b.bits(add, extra), b.distance(4), b.bits(0, 1), repeat(length + add, 5);
      length += 1u << extra;
    }
    unsigned distance = 1;
    for (unsigned s = 0; s < 30; s++) {
      const unsigned extra = s < 4 ? 0 : s / 2 - 1, add = most ? (1u << extra) - 1 : 0;
      put(s);
      b.letter(258), b.distance(s), b.bits(add, extra), repeat(4, distance + add);
      distance += 1u << extra;
    }
  }
  b.letter(256);
  std::vector<uint8_t> out(expected.size());
  CHECK(inflate(b.bytes, out).complete && out == expected);
  CHECK(!inflate(std::span(b.bytes).first(b.bytes.size() - 1), out).complete);
}

static void codesThatCannotBe() {
  std::vector<uint8_t> out(1);
  // 'a' and the end with one bit each
  std::vector<unsigned> letters(257);
  letters['a'] = letters[256] = 1;
  const auto reads = [&](const std::vector<unsigned>& l, const std::vector<unsigned>& d) {
    Block b(l, d);
    b.letter('a'), b.letter(256);
    return inflate(b.bytes, out).complete;
  };
  CHECK(reads(letters, {0}) && reads(letters, {1}) && reads(letters, {1, 1}));
  CHECK(!reads(letters, {1, 2}) && !reads(letters, {1, 1, 1}));  // one too few, one too many
  CHECK(reads(letters, std::vector<unsigned>(30)) && !reads(letters, std::vector<unsigned>(31)));
  std::vector<unsigned> many = letters;
  many.resize(286);
  CHECK(reads(many, {0}));
  many.resize(287);
  CHECK(!reads(many, {0}));
  std::vector<unsigned> three = letters;
  three['b'] = 1;
  CHECK(!reads(three, {0}));
  three['b'] = 0, three['a'] = 2;
  CHECK(!reads(three, {0}));
  three['a'] = 1, three[256] = 0, three['b'] = 1;  // no end
  Block endless(three, {0});
  endless.letter('a');
  CHECK(!inflate(endless.bytes, out).complete);

  // a distance without a code
  letters[256] = 2, letters.push_back(2);
  Block far(letters, {0, 0, 1});
  far.letter('a'), far.letter(257), far.bits(1, 1), far.letter(256);
  std::vector<uint8_t> four(4);
  CHECK(!inflate(far.bytes, four).complete && inflate(far.bytes, four).written == 1);

  // eight letters and eight distances with three bits each, where the last repeat ends with the list
  Bits list;
  list.bits(1, 1), list.bits(2, 2), list.bits(0, 5), list.bits(7, 5), list.bits(10, 4);
  for (int i = 0; i < 14; i++) list.bits(i == 0 || i == 2 ? 2 : i == 13 ? 1 : 0, 3);  // the symbols 16, 18 and 3
  const auto once = [&] { list.code(0, 1); };
  const auto again = [&](uint32_t n) { list.code(2, 2), list.bits(n - 3, 2); };
  const auto none = [&](uint32_t n) { list.code(3, 2), list.bits(n - 11, 7); };
  none(97), once(), again(6), none(138), none(14), once(), once(), once(), again(6);
  for (uint32_t c = 0; c < 8; c++) list.code(c, 3);
  std::vector<uint8_t> seven(7);
  CHECK(inflate(list.bytes, seven).complete && seven == (std::vector<uint8_t>{'a', 'b', 'c', 'd', 'e', 'f', 'g'}));

  // repeats of a length: the last one again, or zeros, but not more than there is room for
  const auto repeats = [&](unsigned first, unsigned zeros, unsigned last) {
    Bits b;
    b.bits(1, 1), b.bits(2, 2), b.bits(0, 5), b.bits(1, 5), b.bits(14, 4);
    // two bits each for 1, 16, 17 and 18, in the order 16, 17, 18, 0, 8, ... 1
    for (int i = 0; i < 18; i++) b.bits(i < 3 || i == 17 ? 2 : 0, 3);
    const auto length = [&](unsigned s) { b.code(s == 1 ? 0 : s - 15, 2); };
    if (first) length(16), b.bits(0, 2);
    length(18), b.bits(97 - 11, 7), length(1);         // zeros up to 'a'
    length(18), b.bits(127, 7), length(18), b.bits(zeros - 11, 7);  // up to 255
    length(1);
    if (last)
      length(16), b.bits(last - 3, 2);
    else
      length(1), length(1);
    b.bits(0, 1), b.bits(1, 1);
    return inflate(b.bytes, out).complete;
  };
  CHECK(repeats(0, 20, 0) && !repeats(1, 20, 0) && !repeats(0, 20, 3));
}

// The codes that only Deflate64 has, written by hand. The inflate64 package for Python unpacks this to the same bytes.
static std::vector<uint8_t> farApart() {
  Bits r;
  auto bits = [&](uint32_t v, unsigned n) { r.bits(v, n); };
  auto code = [&](uint32_t v, unsigned n) { r.code(v, n); };
  auto run = [&](uint32_t length) { code(0xC0 + 285 - 280, 8), bits(length - 3, 16); };
  bits(1, 1), bits(1, 2);  // the last block, with the built-in codes
  for (char c : {'M', 'Z', 'a'}) code(0x30u + uint8_t(c), 8);
  run(39997), code(0, 5);                          // 'a' up to 40000
  run(3), code(30, 5), bits(40000 - 32769, 14);    // the first three again
  run(19997), code(0, 5);                          // 'a' up to 60000
  run(65538), code(31, 5), bits(60000 - 49153, 14);
  code(0, 7);
  return r.bytes;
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
  CHECK(p.files.size() == 1 && p.unread.size() == 1 && p.unread[0].why == "the file is damaged");  // unpacked, but only a text

  z.entries = {{"a.exe.manifest", {'<', 'a', '/', '>'}, {}}};
  CHECK(readZip(z.build()).manifests.at("a.exe") == "<a/>");

  z.entries = {{"data.zip", {'P', 'K'}, {}}, {"text.zip", {'h', 'i'}, {}}, {"none.zip", {}, {}}};
  CHECK(readZip(z.build()).containers == std::vector<std::string>{"data.zip"});
}

static void everyWayToStoreAFile() {
  ZipBuilder z;
  z.entries = {{"App/app.exe", program(), {}}, {"App\\Lib\\b.exe", program(), ZipBuilder::copyBlock(program()), 8}, {"./c.exe", program(), {}, 0, 0, 7}, {"empty/", {}, {}}, {"readme.txt", {'h', 'i'}, {}}, {"none", {}, {}}};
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
  z.entries = {{"a.exe", {'M', 'Z'}, ZipBuilder::copyBlock({'M', 'Z'}), 8, 8, 7}};
  std::vector<uint8_t> zip = z.build();
  // the size is the first number of the zip64 field, 24 bytes before the 22 of the end record
  const size_t at = zip.size() - 22 - 24;
  CHECK(zip[at] == 2);
  zip[at + 3] = 0x70;  // 1.75 GB
  CHECK(readZip(zip).unread.size() == 1);
  zip[at + 4] = 1;
  CHECK(readZip(zip).unread.size() == 1 && readZip(zip).unread[0].why == "it is larger than 2 GB");
}

static void unusualButFine() {
  const std::string field("\x55\x54\x05\x00hello", 9), end("PK\x05\x06", 4);
  std::string large("\x99\x99\x2C\x01", 4);
  large.resize(4 + 300, 'x');
  ZipBuilder z;
  for (int wide = 0; wide < 8; wide++)
    z.entries.push_back({std::string(300, char('a' + wide)) + ".exe", program(), {}, 0, 0, wide, false, wide % 2 ? large : field, wide % 3 ? field : large, std::string(wide % 2 ? 300 : 3, 'c')});
  // the last bytes of a field that is cut off
  z.entries.push_back({"last.exe", program(), {}, 0, 0, 0, false, "", "abc", ""});
  for (const char* missing : {"\1\0", "\0\1", "\xFF\xFF"}) {
    z.comment = end + std::string(16, 'x') + std::string(missing, 2);  // looks like the end of a zip with a longer comment
    CHECK(readZip(z.build()).files.size() == 9 && readZip(z.build()).unread.empty());
  }
  z.comment = std::string(0xFFFF, 'c');
  CHECK(readZip(z.build()).files.size() == 9);
  z.comment += 'c';
  CHECK(!failure(z.build()).empty());

  // only one of the three numbers at the end does not fit
  z.comment = "", z.wideEnd = true;
  const std::vector<uint8_t> wide = z.build();
  z.wideEnd = false;
  const std::vector<uint8_t> small = z.build();
  for (size_t which : {10u, 12u, 16u}) {
    std::vector<uint8_t> f = wide;
    for (size_t i = 8; i < 20; i++)
      if (i < which || i >= (which == 10 ? 12 : which + 4)) f[f.size() - 22 + i] = small[small.size() - 22 + i];
    CHECK(readZip(f).files.size() == 9);
  }
  // the directory at the very end is used when nothing else says so
  std::vector<uint8_t> f = wide;
  std::copy(small.end() - 22, small.end(), f.end() - 22);
  CHECK(!failure(f).empty());

  // one byte, two bytes, no name
  z.entries = {{"one", {'M'}, ZipBuilder::copyBlock({'M'}), 8}, {"one.exe", {'M'}, {}}, {"", program(), {}}, {"folder/", program(), {}}};
  const Package p = readZip(z.build());
  CHECK(p.files.empty() && p.unread.size() == 1 && p.unread[0].path == "one.exe" && p.notPrograms.empty());
  CHECK(failure(ZipBuilder().build()).empty());
}

// A list that is shorter or longer than the end record says, and files whose own header says something else than the list.
static void theZipContradictsItself() {
  ZipBuilder z;
  z.entries = {{"a.exe", program(), {}}, {"b.exe", program(), {}}};
  const std::vector<uint8_t> two = z.build();
  const size_t end = two.size() - 22;
  for (int n : {0, 1, 3, 0x7FFF, 0x8002}) {
    std::vector<uint8_t> f = two;
    PeBuilder::set16(f, end + 10, uint16_t(n));
    CHECK(failure(f) == "the zip file is damaged");
  }
  std::vector<uint8_t> f = two;
  f[end - 51 + 28]--;  // the last name is one byte shorter, which leaves a byte
  CHECK(failure(f) == "the zip file is damaged");
  f = two;
  f[end - 51 + 32] = 1;  // a comment that reaches into the end record
  CHECK(failure(f) == "the zip file is damaged");
  // a signature may follow, and nothing else
  for (const std::string& behind : {std::string("PK\5\5\3\0abc", 9), std::string("PK\5\7\3\0abc", 9)}) {
    f = two;
    f.insert(f.begin() + ptrdiff_t(end), behind.begin(), behind.end());
    PeBuilder::set32(f, end + 9 + 12, uint32_t(2 * 51 + 9));
    CHECK(failure(f) == (behind[3] == 5 ? "" : "the zip file is damaged"));
  }

  // what begins like a program is one, also when its name is that of an installer
  z.entries = {{"vc_redist.x64.exe", program(), {}}};
  CHECK(readZip(z.build()).runtimeInstallers.size() == 1 && readZip(z.build()).unread.empty());
  z.entries = {{"a.exe", program(), {}}, {"b.exe", program(), {}}};

  for (int flags : {0, 8}) {
    z.entries[1].flags = flags;
    const std::vector<uint8_t> good = z.build();
    CHECK(readZip(good).files.size() == 2);
    const size_t local = (good.size() - 22 - 2 * 51) / 2;
    for (size_t at : {size_t(8), size_t(9), size_t(14), size_t(17), size_t(18), size_t(21), size_t(22), size_t(25)}) {
      f = good;
      f[local + at] ^= 1;
      const Package p = readZip(f);
      const bool counts = at < 14 || !flags;  // with this flag the numbers may be anything
      CHECK(p.files.size() == (counts ? 1 : 2) && p.unread.size() == (counts ? 1 : 0));
      if (counts && p.unread.size() == 1) CHECK(p.unread[0].path == "b.exe" && p.unread[0].why == "the zip file is damaged there");
    }
    f = good;  // sizes that stand in a zip64 field
    PeBuilder::set32(f, local + 18, 0xFFFFFFFF), PeBuilder::set32(f, local + 22, 0xFFFFFFFF);
    CHECK(readZip(f).files.size() == 2);
    PeBuilder::set32(f, local + 14, 0xFFFFFFFF);  // but a checksum never does
    CHECK(readZip(f).files.size() == (flags ? 2 : 1));
  }

  // more than 65,535 files, written by a program that knows only 16 bits for the count
  z.entries.assign(65537, {"", {}, {}});
  for (size_t i = 0; i < z.entries.size(); i++) z.entries[i].name = std::to_string(i);
  z.entries.back() = {"last.exe", program(), {}};
  CHECK(readZip(z.build()).files.size() == 1);
}

static void damagedInOnePlace() {
  ZipBuilder z;
  z.entries = {{"a.exe", program(), {}}, {"b.exe", program(), {}}};
  const std::vector<uint8_t> good = z.build();
  const size_t end = good.size() - 22, list = end - 2 * (46 + 5), second = list / 2;
  const auto with = [&](size_t at, uint8_t v) {
    std::vector<uint8_t> f = good;
    CHECK(f[at] != v);
    f[at] = v;
    return f;
  };
  CHECK(failure(with(end + 4, 1)) == "this is one part of a split zip file" && failure(with(end + 5, 1)) == "this is one part of a split zip file");
  for (size_t at : {end + 10, end + 15, end + 19, list, list + 3, list + 51}) CHECK(failure(with(at, 0x70)) == "the zip file is damaged");
  // the other file can still be read
  const size_t entry = list + 51;
  for (auto [at, v] : {std::pair{second, 0x51}, {second + 3, 5}, {second + 27, 0x7F}, {second + 29, 0x7F}, {entry + 23, 0x7F}, {entry + 24, int(good[entry + 24]) + 1}, {entry + 45, 0x7F}}) {
    const Package p = readZip(with(at, uint8_t(v)));
    CHECK(p.files.size() == 1 && p.unread.size() == 1 && p.unread[0].path == "b.exe" && p.unread[0].why == "the zip file is damaged there");
  }
  // The checksum of a program matters, also when it has only two bytes or does not begin like one, and that of a text does not.
  for (int method : {0, 8})
    for (const char* name : {"a.txt", "a.EXE", "a.dll"})
      for (const char* text : {"MZ", "MA", "AZ", "hi"}) {
        const std::vector<uint8_t> b(text, text + 2);
        z.entries = {{name, b, method ? ZipBuilder::copyBlock(b) : b, method}};
        std::vector<uint8_t> f = z.build();
        f[f.size() - 22 - 51 + 16] ^= 1, f[14] ^= 1;
        const std::vector<UnreadFile> unread = readZip(f).unread;
        const bool any = text == std::string("MZ") || name != std::string("a.txt");
        CHECK(unread.size() == (any ? 1 : 0) && (!any || unread[0].why == "the zip file is damaged there"));
      }
  z.entries = {{"a.exe", program(), {}, 264}};
  CHECK(why(z).find("method 264") != std::string::npos);
  // the end of a large zip, whose place is wrong
  z.entries = {{"a.exe", program(), {}}};
  z.wideEnd = true;
  std::vector<uint8_t> f = z.build();
  const size_t place = f.size() - 22 - 12;
  f[place]++;
  CHECK(failure(f) == "the zip file is damaged");
  f[place + 7] = 0x7F;
  CHECK(failure(f) == "the zip file is damaged");
  f = z.build();
  f[f.size() - 22 - 20 - 56 + 16] = 1;
  CHECK(failure(f) == "this is one part of a split zip file");
}

static void notAZip() {
  CHECK(!failure({}).empty() && !failure(program()).empty());
  ZipBuilder z;
  z.entries = {{"a.exe", program(), {}}, {"b.exe", program(), {}}};
  const std::vector<uint8_t> good = z.build();
  CHECK(failure(good).empty());
  for (size_t cut = 1; cut < 200; cut++) CHECK(!failure({good.begin(), good.end() - ptrdiff_t(cut)}).empty());
}

// Zips made in China or Japan can have the names in an old code page, and next to them in UTF-8.
static void namesInUnicode() {
  const std::string chinese = "\xB9\xA4\xBE\xDF/a.exe", japanese = "\x95\x5C/a.exe";  // the second byte of the Japanese one is a backslash
  const std::string tool = "\xE5\xB7\xA5\xE5\x85\xB7", table = "\xE8\xA1\xA8";                    // the same in UTF-8
  const auto field = [](const std::string& of, const std::string& name, char version = 1) {
    const uint32_t sum = ZipBuilder::crc({of.begin(), of.end()});
    std::string s = {'\x75', '\x70', char(name.size() + 5), 0, version};
    for (int i = 0; i < 4; i++) s += char(sum >> (8 * i));
    return s + name;
  };
  const auto read = [](const std::string& name, const std::string& extra) {
    ZipBuilder z;
    z.entries = {{name, program(), {}}};
    z.entries[0].extra = extra;
    const Package p = readZip(z.build());
    CHECK(p.files.size() == 1 && p.unread.empty());
    return p.files.at(0).path;
  };
  CHECK(read(chinese, "") == std::string(4, '?') + "/a.exe");
  CHECK(read(chinese, field(chinese, tool + "/a.exe")) == tool + "/a.exe");
  CHECK(read(japanese, field(japanese, ".\\" + table + "\\a.exe")) == table + "/a.exe");
  // other fields before and after it do not matter, and the first one counts
  CHECK(read(chinese, std::string("\x0A\x00\x01\x00x", 5) + field(chinese, tool + "/a.exe") + field(chinese, "b.exe")) == tool + "/a.exe");
  CHECK(read(chinese, field(chinese, "b")) == "b");
  CHECK(read("a.exe", "v" + field("a.exe", "c.exe").substr(1)) == "a.exe");  // a field with another number
  CHECK(read("a.exe", field("b.exe", "") + field("a.exe", "c.exe").substr(0, 13)) == "a.exe");
  // it says which name it belongs to, so it does not count after somebody has changed that
  CHECK(read("b.exe", field("a.exe", "c.exe")) == "b.exe");
  CHECK(read("a.exe", field("a.exe", "c.exe", 2)) == "a.exe");
  CHECK(read("a.exe", field("a.exe", "")) == "a.exe");
  CHECK(read("a.exe", field("a.exe", "c.exe").substr(0, 13)) == "a.exe" && read("a.exe", field("a.exe", "c.exe").substr(0, 6)) == "a.exe");
}

static void namesCannotAddLines() {
  ZipBuilder z;
  z.entries = {{"a\n::error::b.exe", program(), {}}, {"c\x1b[2J.exe", program(), {}, 0, 1}};
  const Package p = readZip(z.build());
  CHECK(p.files.size() == 1 && p.files[0].path == "a?::error::b.exe");
  CHECK(p.unread.size() == 1 && p.unread[0].path == "c?[2J.exe");
}

// The same files give the same report, whether they are in a folder or in a zip, also when they are very short or have the wrong name.
static void theSameAsAFolder() {
  const std::filesystem::path folder = std::filesystem::temp_directory_path() / "rscleanpc-test-same";
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder);
  std::vector<std::vector<uint8_t>> contents{program()};
  for (const std::string& s : {std::string(), std::string(1, '\0'), std::string("M"), std::string("P"), std::string("{"), std::string("MZ"), std::string("PK"), std::string("{}"), std::string("<a/>"), std::string(4, '\0'), std::string("text")})
    contents.emplace_back(s.begin(), s.end());
  for (const char* name : {"a.exe", "a.dll", "a.scr", "a.zip", "a.7z", "a.tar", "a.msi", "a.pkg", "a.txt", "vc_redist.x64.exe", "vc_redist.x64.msi", "vcruntime140.dll", "app.exe.config", "app.exe.manifest", "app.deps.json", "app.runtimeconfig.json"})
    for (const std::vector<uint8_t>& content : contents) {
      std::ofstream(folder / name, std::ios::binary).write(reinterpret_cast<const char*>(content.data()), std::streamsize(content.size()));
      ZipBuilder z;
      z.entries = {{name, content, {}}};
      const std::string one = textReport(check(readFolder(folder)), {}, false), two = textReport(check(readZip(z.build())), {}, false);
      std::filesystem::remove(folder / name);
      if (one == two) continue;
      failures++;
      fprintf(stderr, "%s with %zu bytes in a folder:\n%s\nand in a zip:\n%s\n", name, content.size(), one.c_str(), two.c_str());
    }
  std::filesystem::remove_all(folder);
}

int main() {
  theZipContradictsItself();
  inflating();
  everyCode();
  codesThatCannotBe();
  inflating64();
  everyWayToStoreAFile();
  whatCannotBeReadIsNamed();
  aSmallFileCannotClaimToBeHuge();
  unusualButFine();
  damagedInOnePlace();
  notAZip();
  namesInUnicode();
  namesCannotAddLines();
  theSameAsAFolder();
  return failures != 0;
}
