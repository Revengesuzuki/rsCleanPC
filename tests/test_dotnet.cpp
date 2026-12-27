// The table that says which other files a .NET file uses sits behind up to 35 tables whose rows have no fixed size.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/dotnet.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <algorithm>
#include <map>

using namespace cleanpc;

namespace {

std::vector<uint8_t> bytesOf(const std::string& s) { return {s.begin(), s.end()}; }

constexpr int kAssemblyRef = 0x23, kLast = 0x28;

// Bytes of one row while everything is small, and how many of its columns point into the names, the GUIDs and the blobs.
// The numbers and the list below were worked out with dnfile 0.18 for Python from files with these tables. It cannot read four of them:
// 0x21 and 0x22 are from ECMA-335, and 0x13 and 0x16 are like 0x03. Table 0x2B in the first line is from ECMA-335 as well.
struct Shape {
  size_t size, names, guids, blobs;
};
constexpr Shape kShapes[kLast + 1] = {
    {10, 1, 3, 0}, {6, 2, 0, 0},  {14, 2, 0, 0}, {2, 0, 0, 0}, {6, 1, 0, 1}, {2, 0, 0, 0}, {14, 1, 0, 1}, {2, 0, 0, 0}, {6, 1, 0, 0}, {4, 0, 0, 0},  {6, 1, 0, 1},  // 0A
    {6, 0, 0, 1},  {6, 0, 0, 1},  {4, 0, 0, 1},  {6, 0, 0, 1}, {8, 0, 0, 0}, {6, 0, 0, 0}, {2, 0, 0, 1},  {4, 0, 0, 0}, {2, 0, 0, 0}, {6, 1, 0, 0},  {4, 0, 0, 0},  // 15
    {2, 0, 0, 0},  {6, 1, 0, 1},  {6, 0, 0, 0},  {6, 0, 0, 0}, {2, 1, 0, 0}, {2, 0, 0, 1}, {8, 1, 0, 0},  {6, 0, 0, 0}, {8, 0, 0, 0}, {4, 0, 0, 0},  {22, 2, 0, 1},  // 20
    {4, 0, 0, 0},  {12, 0, 0, 0}, {20, 2, 0, 2}, {6, 0, 0, 0}, {14, 0, 0, 0}, {8, 1, 0, 1}, {14, 2, 0, 0}, {12, 1, 0, 0},
};

// When one of the first tables has this many rows, a column in each of the second ones becomes 4 bytes wide.
struct Wider {
  uint32_t rows;
  std::vector<int> any, columns;
};
const std::vector<Wider> kWider = {
    {2048, {1, 2, 4, 6, 8, 9, 0xA, 0xE, 0x11, 0x14, 0x17, 0x1A, 0x1B, 0x20, 0x23, 0x26, 0x27, 0x28, 0x2A, 0x2B, 0x2C}, {0xC}},
    {8192, {6, 0xA}, {0xC}},
    {8192, {1, 2, 6, 0x1A, 0x1B}, {0xA}},
    {16384, {0x23, 0x26, 0x27}, {0x27, 0x28}},
    {16384, {4, 8, 0x17}, {0xB}},
    {16384, {2, 6, 0x20}, {0xE}},
    {16384, {1, 2, 0x1B}, {2, 9, 0x14}},
    {16384, {1, 0x1A, 0x23}, {1}},
    {32768, {0x14, 0x17}, {0x18}},
    {32768, {6, 0xA}, {0x19, 0x19}},
    {32768, {4, 8}, {0xD}},
    {32768, {4, 6}, {0x1C}},
    {65536, {0x23}, {0x24, 0x25}},
    {65536, {0x1A}, {0x1C}},
    {65536, {8}, {6, 7}},
    {65536, {6}, {5, 0x18}},
    {65536, {4}, {2, 3, 0x10, 0x1D}},
    {65536, {6}, {2}},
    {65536, {2, 0x17}, {0x15}},
    {65536, {0x17}, {0x16}},
    {65536, {2, 0x14}, {0x12}},
    {65536, {0x14}, {0x13}},
    {65536, {2}, {9, 0xF, 0x19}},
};

using Rows = std::map<int, uint32_t>;

struct Metadata {
  Rows rows;
  unsigned wide = 0;  // 1 names, 2 GUIDs, 4 blobs, 0x40 for four more bytes behind the numbers of rows
  std::string tablesName = "#~";
  uint32_t flags = 0;  // of the first .NET DLL
  size_t missing = 0;  // bytes cut off from the end of the tables
  std::string lib = "Lib";  // three characters

  std::vector<uint8_t> build() const {
    const std::string names = '\0' + std::string(299, 'x') + '\0' + lib + std::string("\0data.dll\0native\0AssemblyResolve\0", 34);
    std::vector<uint8_t> tables(24), out;
    const auto put = [](std::vector<uint8_t>& to, uint64_t v, int bytes) {
      for (int i = 0; i < bytes; i++) to.push_back(uint8_t(v >> 8 * i));
    };
    uint64_t present = 0;
    for (const auto& [t, n] : rows) present |= uint64_t(1) << t, put(tables, n, 4);
    tables[6] = uint8_t(wide);
    PeBuilder::set32(tables, 8, uint32_t(present)), PeBuilder::set32(tables, 12, uint32_t(present >> 32));
    if (wide & 0x40) put(tables, 0x01020304, 4);
    const auto grown = [&](int t) {
      size_t columns = 0;
      for (const Wider& w : kWider)
        for (int column : w.columns)
          if (column == t && std::any_of(w.any.begin(), w.any.end(), [&](int a) { return rows.contains(a) && rows.at(a) >= w.rows; })) columns++;
      return columns;
    };
    for (const auto& [t, n] : rows) {
      if (t > kLast) continue;
      const Shape& s = kShapes[t];
      const size_t size = s.size + 2 * ((wide & 1 ? s.names : 0) + (wide & 2 ? s.guids : 0) + (wide & 4 ? s.blobs : 0) + grown(t)), at = tables.size();
      tables.resize(at + size * n, 0xEE);
      for (uint32_t i = 0; i < n; i++) {
        const size_t row = at + size * i, name = row + (t == kAssemblyRef ? (wide & 4 ? 16 : 14) : t == kLast ? 8 : 0);
        if (t == kAssemblyRef) PeBuilder::set32(tables, row + 8, i ? 0 : flags);
        if (t != kAssemblyRef && t != kLast && t != 0x1A) continue;
        const uint16_t text = t == kAssemblyRef ? 301 : t == kLast ? 305 : 314;
        PeBuilder::set16(tables, name, text);
        if (wide & 1) PeBuilder::set16(tables, name + 2, 0);
      }
    }
    tables.resize(tables.size() - missing);
    // two streams with these names count, and the ones after them do not
    const std::vector<std::pair<std::string, std::vector<uint8_t>>> streams = {
        {"#US", {}}, {tablesName, tables}, {"#GUID", {}}, {"#Strings", {names.begin(), names.end()}}, {"#Blobs", {}}, {"#~", {1, 2, 3}}, {"#Strings", {'x'}}};
    const std::string runtime("v4.0.30319\0\0", 12);
    put(out, 0x424A5342, 4), put(out, 0x00010001, 4), put(out, 0, 4), put(out, runtime.size(), 4);
    out.insert(out.end(), runtime.begin(), runtime.end());
    put(out, 0, 2), put(out, streams.size(), 2);
    size_t start = out.size();
    for (const auto& [name, content] : streams) start += 8 + (name.size() + 4) / 4 * 4;
    for (const auto& [name, content] : streams) {
      put(out, start, 4), put(out, content.size(), 4);
      std::string padded = name;
      padded.resize((name.size() + 4) / 4 * 4);
      out.insert(out.end(), padded.begin(), padded.end());
      start += content.size();
    }
    for (const auto& [name, content] : streams) out.insert(out.end(), content.begin(), content.end());
    return out;
  }
};

using Names = std::vector<std::string>;

bool finds(const Metadata& m) {
  const DotNetNames n = dotNetNames(m.build());
  const auto all = [&](int t, const std::string& name) { return Names(m.rows.contains(t) ? m.rows.at(t) : 0, name); };
  return n.references == all(kAssemblyRef, "Lib") && n.resources == all(kLast, "data.dll") && n.calls == all(0x1A, "native") && n.resolvesDlls;
}

void everyTable() {
  Rows few;
  for (int t = 0; t <= 0x2C; t++) few[t] = 2;
  for (unsigned wide : {0u, 1u, 2u, 4u, 7u, 0x40u, 0x47u}) {
    CHECK(finds({few, wide}));
    for (int t = 0; t <= kLast; t++)
      if (!finds({{{2, 2}, {t, 3}, {kAssemblyRef, 2}, {kLast, 1}}, wide})) fprintf(stderr, "table %x with %x\n", unsigned(t), wide), failures++;
  }
  for (int t = 0; t <= 0x2C; t++)
    for (uint32_t rows : {2048u, 8192u, 16384u, 32768u, 65536u})
      for (uint32_t n : {rows - 1, rows}) {
        // The first table never has more than one row, and the pointer tables do not exist in finished files.
        if (t == 0) continue;
        Rows many = few;
        many[t] = n;
        if (!finds({many})) fprintf(stderr, "table %x with %u rows\n", unsigned(t), n), failures++;
      }
}

void whichFilesCount() {
  const Rows some = {{0, 1}, {2, 2}, {kAssemblyRef, 3}};
  CHECK(finds({some}));
  CHECK(finds({some, 0, "#-"}));  // the name in files that were edited
  CHECK(!finds({some, 0, "#x"}));
  CHECK(finds({some, 0, "#~", 0x100}));
  CHECK(dotNetNames(Metadata{some, 0, "#~", 0x200}.build()).references.size() == 2);  // part of Windows, not a DLL of .NET
  // without a type of its own a file only says where types are
  CHECK(dotNetNames(Metadata{{{0, 1}, {2, 1}, {kAssemblyRef, 3}}}.build()).references.empty());
  // nothing is claimed when a table has fewer rows than it says
  const Metadata full{{{0, 1}, {2, 2}, {kAssemblyRef, 3}, {kLast, 1}}};
  for (size_t n : {1u, 12u, 13u, 72u, 80u}) {
    Metadata cut = full;
    cut.missing = n;
    const DotNetNames names = dotNetNames(cut.build());
    CHECK(names.references.empty() && names.resources.empty());
  }
  CHECK(dotNetNames(Metadata{{{2, 2}, {kAssemblyRef, 100000}}}.build()).references.size() == 100000);
  CHECK(dotNetNames(Metadata{{{2, 2}, {kAssemblyRef, 100001}}}.build()).references.empty());
  // a name may end up in the report
  Metadata odd = full;
  odd.lib = "\x1F ~";
  CHECK(dotNetNames(odd.build()).references[0] == "? ~");
  odd.lib = "\x7F\x80z";
  CHECK(dotNetNames(odd.build()).references[0] == "?\x80z");
  std::vector<uint8_t> other = full.build();
  other[0]++;
  CHECK(dotNetNames(other).references.empty());
  // a part that is said to be behind the end
  other = full.build();
  const size_t part = 16 + 12 + 4;
  PeBuilder::set32(other, part, uint32_t(other.size() + 1));
  CHECK(dotNetNames(other).references.empty());
  PeBuilder::set32(other, part, uint32_t(other.size()));
  CHECK(dotNetNames(other).references.size() == 3);
}

std::set<std::string> listed(const std::string& files, const std::string& before = "") {
  return filesInDeps("{" + before + R"("runtimeTarget": {"name": "t"}, "targets": {"t": {"x/1": {"runtime": {)" + files + "}}}}}", "win-x64");
}

void json() {
  using Set = std::set<std::string>;
  // Not with CHECK, because Visual C++ cannot turn a raw string with a backslash into the text of a message.
  const auto is = [](const std::string& files, const Set& expected, const std::string& before = "") {
    if (listed(files, before) == expected) return;
    fprintf(stderr, "wrong files for %s%s\n", before.c_str(), files.c_str()), failures++;
  };
  is(R"("a.dll": {}, "lib/b.dll" : {"x": 1.5e3}, "lib\/c.dll": {})", {"a.dll", "b.dll", "c.dll"});
  // every way to write a character
  is(R"("1\"\\\n\r\t\b\f.dll": {}, "2\u0041\u005a\u007E.dll": {}, "3\u00e9\u07FF.dll": {}, "4\u0800\u20AC\uFFFD.dll": {})",
     {"1\"\\     .dll", "2az~.dll", "3\xC3\xA9\xDF\xBF.dll", "4\xE0\xA0\x80\xE2\x82\xAC\xEF\xBF\xBD.dll"});
  is(R"("5\u0080\u009f\u00a0.dll": {})", {"5??\xC2\xA0.dll"});
  is(R"("a\u00g0.dll": {}, "b.dll": {})", {});
  is(R"("a": {)", {});
  // what comes before does not matter, unless it is no JSON
  const std::string a = R"("a.dll": {})";
  is(a, {"a.dll"}, R"("list": [], "more": [1, [2, "\u0041"], {"a": []}, "b"], "no": null, "yes" : true , )");
  for (const char* wrong : {R"("list": [,], )", R"("list": [1}, )", R"("list": 5 6, )", R"("list" 5, )", R"("list": , )", "list: 5, "}) is(a, {}, wrong);
  // no real file is as deep, and none of the calls may go on for ever
  is(a, {"a.dll"}, "\"x\": " + std::string(30, '[') + std::string(30, ']') + ", ");
  is(a, {}, "\"x\": " + std::string(40, '[') + std::string(40, ']') + ", ");
  // DLLs for another processor and other parts of the file
  const std::string rest = R"({"runtimeTarget": {"name": "t"}, "targets": {"u": {"x": {"runtime": {"a.dll": {}}}}, "t": {"x": {"resources": {"b.dll": {}}, "runtime": {"c.txt": {}, "d.dll": {"rid": "win-x64"}},
    "runtimeTargets": {"e.dll": {"rid": "win-x86"}, "f.dll": {"rid": "win-x64"}, "g.dll": {"assetType": "win-x64"}}}}}, "other": {"t": {"x": {"runtime": {"h.dll": {}}}}}})";
  CHECK((filesInDeps(rest, "win-x64") == Set{"d.dll", "f.dll"}));
}

void frameworks() {
  for (const auto& [build, version] : std::map<int, std::string>{{10240, "4.6"}, {10586, "4.6.1"}, {14393, "4.6.2"}, {15063, "4.7"}, {16299, "4.7.1"}, {17134, "4.7.2"}, {17763, "4.7.2"}, {18362, "4.8"}, {19045, "4.8"}, {22000, "4.8"}, {22621, "4.8.1"}, {26200, "4.8.1"}})
    CHECK(frameworkInWindows(build) == version);
  const auto needs = [](const std::string& version, const std::string& sku) { return missingFramework("v4.0.30319", "<supportedRuntime version = \"" + version + "\"  sku= '" + sku + "' />", 17134); };
  const std::string f = ".NETFramework,Version=";
  CHECK(needs("v4.0", f + "v4.7.2").empty() && needs("v4.0", f + "v4.8") == "4.8" && needs("v4.0", f + "v4.7.3") == "4.7.3" && needs("v4.0", f + "v4.6.9").empty() && needs("v4.0", f + "v5") == "5");
  CHECK(needs("v4.0", f + "v4.7.2.5").empty() && needs("v4.0", f + "v4.10,Profile=Full") == "4.10" && needs("v4.0", f + "v4.7-8").empty() && needs("v4.0", "4.8").empty());
  CHECK(needs("v2.0.50727", f + "v4.8") == "3.5" && needs("", f + "v4.8").empty());
  // the first one that Windows has is enough, and comments do not count
  const std::string newer = "<supportedRuntime version=\"v4.0\" sku=\"" + f + "v4.8\"/>", newest = "<supportedRuntime version=\"v4.0\" sku=\"" + f + "v4.8.1\"/>", any = "<supportedRuntime version=\"v4.0\"/>";
  CHECK(missingFramework("v4", newer + newest, 17134) == "4.8" && missingFramework("v4", newer + any, 17134).empty());
  CHECK(missingFramework("v4", "<!--" + any + "-->" + newer + "<!-- > -- " + any + "-->", 17134) == "4.8" && missingFramework("v4", newer + "<!--" + any, 17134) == "4.8");
  CHECK(missingFramework("v4", "<!-- -->" + any, 17134).empty());
  CHECK(missingFramework("v2.0.50727", "<supportedRuntime version=v4.0/>", 17134).empty() && missingFramework("v2.0.50727", "<supportedRuntime/>", 17134).empty());
  CHECK(missingFramework("v3", "", 17134).empty());
  CHECK(missingFramework("v2.0.50727", "<supportedRuntime versions='v2' version=v2 version='v4.0'/>", 17134).empty());
}

const std::vector<uint8_t> kMark = {0x8b, 0x12, 0x02, 0xb9, 0x6a, 0x61, 0x20, 0x38, 0x72, 0x7b, 0x93, 0x02, 0x14, 0xd7, 0xa0, 0x32,
                                    0x13, 0xf5, 0xb9, 0xe6, 0xef, 0xae, 0x33, 0x18, 0xee, 0x3b, 0x2d, 0xce, 0x24, 0xb3, 0x6a, 0xae};

// A program with everything packed into it: the place of the list, the mark, the settings and the list.
std::vector<uint8_t> singleFile(const std::string& settings, uint32_t version, size_t nameLength) {
  std::vector<uint8_t> f(5);
  const auto put = [&](uint64_t v, int bytes) {
    for (int i = 0; i < bytes; i++) f.push_back(uint8_t(v >> 8 * i));
  };
  const size_t place = f.size();
  put(0, 8), f.insert(f.end(), kMark.begin(), kMark.end());
  f.resize(700, ' ');
  const size_t at = f.size();
  f.insert(f.end(), settings.begin(), settings.end());
  f.resize(f.size() + 300, ' ');
  PeBuilder::set32(f, place, uint32_t(f.size()));
  put(version, 4), put(0, 4), put(3, 4), put(nameLength, 1);
  f.resize(f.size() + nameLength, 'n');
  put(0x1111, 8), put(0x2222, 8), put(at, 8), put(settings.size(), 8), put(0, 8);
  return f;
}

void singleFiles() {
  const std::string settings = "{\"a\": " + std::string(300, '1') + "}";
  for (uint32_t version : {2u, 6u})
    for (size_t name : {0u, 12u, 127u}) CHECK(bundledRuntimeConfig(singleFile(settings, version, name)) == settings);
  const std::vector<uint8_t> good = singleFile(settings, 6, 12);
  const size_t list = good.size() - 40 - 12 - 13, numbers = good.size() - 40;
  CHECK(bundledRuntimeConfig(singleFile(settings, 1, 12)).empty() && bundledRuntimeConfig(singleFile(settings, 6, 128)).empty() && bundledRuntimeConfig(singleFile("[1]", 6, 12)).empty());
  const auto with = [&](size_t at, uint32_t v) {
    std::vector<uint8_t> f = good;
    PeBuilder::set32(f, at, v);
    return bundledRuntimeConfig(f);
  };
  CHECK(with(numbers + 16, 0).empty() && with(numbers + 16, uint32_t(good.size())).empty() && with(numbers + 24, uint32_t(good.size() - 699)).empty() && with(numbers + 24, uint32_t(good.size() - 700)).size() == good.size() - 700);
  CHECK(with(5, 0).empty() && with(5, uint32_t(good.size())).empty() && with(5, uint32_t(list + 1)).empty());
  // the mark can be in there twice, because the program that looks for it has it too
  std::vector<uint8_t> twice(40);
  twice.insert(twice.end(), kMark.begin(), kMark.end());
  const size_t moved = twice.size();
  twice.insert(twice.end(), good.begin(), good.end());
  PeBuilder::set32(twice, moved + 5, uint32_t(list + moved)), PeBuilder::set32(twice, moved + numbers + 16, uint32_t(700 + moved));
  CHECK(bundledRuntimeConfig(twice) == settings);

  // the small exe of a published program is not such a file
  const auto host = [](const std::string& looksFor, const std::string& starts) {
    std::string wide;
    for (char c : looksFor) wide += c, wide += '\0';
    return bytesOf("MZ" + wide + "\1\1" + starts + '\0');
  };
  CHECK(isDotNetHost(host("hostfxr.dll", "AppZ.dll"), "appz.dll") && isDotNetHost(host("hostfxr.dll", "app.dll"), "app.dll"));
  CHECK(!isDotNetHost(host("hostfxr.dlx", "app.dll"), "app.dll") && !isDotNetHost(host("hostfxr.dll", "app.dll.config"), "app.dll") && !isDotNetHost(host("hostfxr.dll", "ap"), "app.dll"));
  std::vector<uint8_t> packed = host("hostfxr.dll", "app.dll");
  packed.insert(packed.end(), good.begin(), good.end());
  CHECK(!isDotNetHost(packed, "app.dll"));
}

void packedByCostura() {
  using Set = std::set<std::string>;
  const auto in = [](std::string s) {
    std::replace(s.begin(), s.end(), '|', '\0');
    return dllsPackedByCostura(bytesOf(s));
  };
  CHECK((in("costura.A.dll|costura.b.c.dll.compressed|x costura64.d.dll|") == Set{"a.dll", "b.c.dll", "d.dll"}));
  CHECK(in("costura.dll|costura|a.dll|costura.x.exe|costura.x|.dll|").empty());
  CHECK(in("costura." + std::string(300, 'a') + ".dll").empty() && in("costura.last.dll") == Set{"last.dll"});
}

void runtimes() {
  const auto needs = [](const std::string& kind, const std::string& version) { return separateRuntime("{\"framework\": {\"name\": \"" + kind + "\", \"version\" : \"" + version + "\"}, \"version\": \"1.2.3\"}"); };
  CHECK(needs("Microsoft.WindowsDesktop.App", "6.0.36") == ".NET 6.0 Desktop Runtime" && needs("Microsoft.NETCore.App", "3.1.0") == ".NET 3.1 Runtime" && needs("Microsoft.AspNetCore.App", "8.0.0-preview.1") == "ASP.NET Core 8.0 Runtime");
  CHECK(needs("Microsoft.NETCore.App", "") == ".NET Runtime" && needs("Microsoft.NETCore.App.Ref", "8.0.0").empty());
  CHECK(separateRuntime("{\"name\": \"Microsoft.NETCore.App\"}, {\"version\": \"8.0.0\"}") == ".NET Runtime");
}

// A program does not start when one of these is cut off (tried in windows.yml).
void completeTexts() {
  const std::string json = "{\"a\": [1, {\"b\": \"https://c\"}], \"d\": {}}", xml = "<?xml version=\"1.0\"?>\n<!DOCTYPE a>\n<a:b c=\"d\">\n <e/>\n</a:b>";
  CHECK(isCompleteJson(json) && isCompleteXml(xml));
  for (size_t cut = 0; cut < json.size(); cut++) CHECK(!isCompleteJson(json.substr(0, cut)) && !isCompleteJson(json.substr(0, cut) + std::string(json.size() - cut, '\0')));
  for (size_t cut = 0; cut < xml.size() - 1; cut++) CHECK(!isCompleteXml(xml.substr(0, cut)) && !isCompleteXml(xml.substr(0, cut) + std::string(xml.size() - cut, '\0')));
  // .NET reads all of these
  for (const std::string good : {"\xEF\xBB\xBF{}", "// a\n{}", "/* { */ {} /* } */", "{ // \"\n \"a\" /* * */ : /**/ 1 }", "{} x"}) CHECK(isCompleteJson(good));
  for (const char* bad : {"/* {}", "// {}", "/{}", "<html/>", "[]", "a"}) CHECK(!isCompleteJson(bad));
  CHECK(filesInDeps("/**/{\"runtimeTarget\": {\"name\": \"n\"}, // x\n \"targets\": {\"n\": {\"l\": {\"runtime\": {\"lib/a.dll\": {}}}}}}", "win-x64") == std::set<std::string>{"a.dll"});

  for (const char* good : {"<a/>", "<a />", "<a b='c'/>", "<a></a>", "<!-- <x> --><a\n></a >", "\xEF\xBB\xBF<a></a>"}) CHECK(isCompleteXml(good));
  for (const char* bad : {"", "a", "<", "<!-- <a/> -->", "<a>", "<a></b>", "<a><!-- </a> -->", "<?xml?>"}) CHECK(!isCompleteXml(bad));
  std::string wide = "\xFF\xFE", other = "\xFE\xFF";
  for (char c : std::string("<a></a>")) wide += c, wide += '\0', other += '\0', other += c;
  CHECK(isCompleteXml(wide) && isCompleteXml(other) && !isCompleteXml(wide.substr(2)) && !isCompleteXml(wide.substr(0, 8)));
}

}  // namespace

int main() {
  completeTexts();
  everyTable();
  whichFilesCount();
  json();
  frameworks();
  singleFiles();
  packedByCostura();
  runtimes();
  return failures != 0;
}
