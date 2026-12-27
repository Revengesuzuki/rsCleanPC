// Which files count, what is read from them, and how their names are cleaned.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/package.hpp"
#include "check.hpp"
#include "pe_builder.hpp"
#include "zip_builder.hpp"

#include <algorithm>
#include <fstream>

using namespace cleanpc;

namespace {

using Names = std::vector<std::string>;

std::vector<uint8_t> bytesOf(const std::string& s) { return {s.begin(), s.end()}; }

std::vector<uint8_t> program(const std::string& inside = "") {
  std::vector<uint8_t> f = PeBuilder().build();
  f.insert(f.end(), inside.begin(), inside.end());
  return f;
}

Names why(const Package& p) {
  Names s;
  for (const UnreadFile& u : p.unread) s.push_back(u.path + ": " + u.why);
  std::sort(s.begin(), s.end());
  return s;
}

// The installers of the runtime that a program names in its text.
Names installers(const std::string& text, bool wide) {
  std::string s;
  for (char c : text) s += wide ? std::string{c, '\0'} : std::string(1, c);
  Package p;
  p.add("app.exe", program(s));
  return p.files.at(0).runtimeInstallers;
}

void installersInTheText() {
  for (bool wide : {false, true}) {
    const auto is = [&](const std::string& text, const Names& expected) {
      if (installers(text, wide) == expected) return;
      fprintf(stderr, "wrong names in %s\n", text.c_str()), failures++;
    };
    const std::string name = "vc_redist.x64.exe", end(1, '\0');
    is(name, {name});  // at the very end of the file
    is("VC_Redist.X64.EXE" + end, {name});
    is("Redist\\en-us/" + name + end + "other" + end + name + end + name + end, {"redist/en-us/" + name, name});
    is("AZ@[`az{ ~\\" + name + end, {" ~/" + name});
    is("AZ@[`az ~\\" + name + end, {"az@[`az ~/" + name});
    for (char c : std::string("\"'<>|*?%$={},;\x1F\x7F\x80") + '\0') is(std::string("dir") + c + "sub\\" + name + end, {"sub/" + name});
    is("vcredist.msi" + end, {"vcredist.msi"});
    is("start /wait " + name + end, {name});  // the slash is no folder here
    for (const char* no : {"https://host/vc_redist.x64.exe", "vc_redist.x64.exf", "vc_redist.x64.ex", "vc_redist.x64.mse", "vc_redist.x64_exe", "setup.exe", ".exe", "vc_redist.x64.zip"}) is(no + end, {});
    is(std::string("vc_redist.x64.e\x80") + "e" + end, {});
  }
  // two bytes for each character, and the second one is not zero
  Package p;
  std::string s;
  for (char c : std::string("dqr\\vc_redist.x64.exe")) s += c, s += c == 'q' ? '\1' : '\0';
  p.add("app.exe", program(s));
  CHECK(p.files.at(0).runtimeInstallers == Names{"r/vc_redist.x64.exe"});
}

void characters() {
  for (const char* good : {"", " ~\x7F", "\xC2\xA0", "\xC3\xBF", "\xDF\xBF", "\xE0\xA0\x80", "\xE2\x82\xAC", "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"}) CHECK(utf8Only(good) == good);
  for (const char* bad : {"\x80", "\xBF", "\xC0\x80", "\xC1\xBF", "\xC2", "\xE0\x9F\xBF", "\xED\xA0\x80", "\xED\xBF\xBF", "\xE2\x82", "\xF0\x8F\xBF\xBF", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF"})
    CHECK(utf8Only(bad) == std::string(std::string_view(bad).size(), '?') && utf8Only(bad + std::string("a")) == std::string(std::string_view(bad).size(), '?') + "a");
  // some terminals take these for commands
  CHECK(utf8Only("a\xC2\x80z") == "a?z" && utf8Only("\xC2\x9F") == "?" && utf8Only("\xC3\x41") == "?A" && utf8Only("\xC3\xC3\xA9") == "?\xC3\xA9");
  CHECK(printable("a\n\x1F ~\x7F\xC3\xA9") == "a?? ~?\xC3\xA9" && printable(std::string("\0\1", 2)) == "??");
}

void kinds() {
  Package p;
  PeBuilder version;
  version.version = {14, 44, 1, 2};
  p.add("Setup/VC_redist.x64.exe", version.build());
  p.add("Setup/vc_redist.arm64.exe", version.build());
  p.add("vcredist_x86.exe", program());
  p.add("vcredist.exe", program());
  version.version = {1, 0, 0, 0};
  p.add("UE4PrereqSetup_x64.exe", version.build());
  CHECK(p.runtimeInstallers.size() == 5);
  if (p.runtimeInstallers.size() == 5) {
    CHECK(p.runtimeInstallers[0].path == "Setup/VC_redist.x64.exe" && p.runtimeInstallers[0].version == 140 && p.runtimeInstallers[0].machine == 0x8664);
    CHECK(p.runtimeInstallers[1].machine == 0xAA64 && p.runtimeInstallers[2].machine == 0x14C && p.runtimeInstallers[2].version == 0 && p.runtimeInstallers[3].machine == 0);
    CHECK(p.runtimeInstallers[4].version == 0 && p.runtimeInstallers[4].machine == 0);
  }
  CHECK(p.containers.empty() && p.notPrograms.empty() && p.dotNetSettings.empty() && p.manifests.empty());

  p = {};
  p.add("Bin/App.exe.Config", bytesOf("<a/>"));
  p.add("Bin/App.exe.Manifest", bytesOf("<b/>"));
  p.add("Data.ZIP", bytesOf("PK"));
  p.add("Old.exe", bytesOf("hello"));
  p.add("notes.txt", bytesOf("hello"));
  CHECK(p.files.empty() && p.unread.size() == 1 && p.unread[0].path == "Old.exe" && p.unread[0].why == "it is not a program for Windows");
  CHECK(p.dotNetSettings.size() == 1 && p.dotNetSettings["bin/app.exe.config"] == std::pair(std::string("Bin/App.exe.Config"), std::string("<a/>")));
  CHECK(p.manifests.size() == 1 && p.manifests["bin/app.exe"] == "<b/>");
  CHECK(p.containers == Names{"Data.ZIP"} && p.notPrograms.empty());

  std::vector<uint8_t> damaged = program();
  damaged[0x80 + 24] = 0x77;
  p = {};
  p.add("Bad.exe", damaged);
  CHECK(p.files.empty() && p.unread.size() == 1 && p.unread[0].path == "Bad.exe" && p.unread[0].why == "the file is damaged");
}

// What is left of a file when a download went wrong.
void brokenDownloads() {
  const auto only = [](const char* name, const std::string& text) {
    Package p;
    p.add(name, bytesOf(text), bytesOf(text.substr(0, 2)));
    CHECK(p.files.empty() && p.unread.size() <= 1);
    return p.unread.empty() ? "" : p.unread[0].why;
  };
  const std::string zeros(600, '\0'), page = "<!DOCTYPE html>";
  for (const char* name : {"a.exe", "a.dll", "a.zip", "a.msi", "vc_redist.x64.exe", "vc_runtimeMinimum_x64.msi"}) CHECK(only(name, zeros) == "it is empty or begins with zeros");
  for (const char* name : {"a.tar", "a.bin"}) CHECK(only(name, zeros).empty());  // an empty tar file has only zeros
  for (const char* name : {"a.exe", "vc_redist.x64.exe"}) CHECK(only(name, page) == "it is not a program for Windows");
  CHECK(only("vc_runtimeMinimum_x64.msi", page) == "it is not an installer" && only("vc_runtimeMinimum_x64.msi", "\xD0\xCF").empty());
  for (const char* name : {"a.dll", "a.zip"}) CHECK(only(name, page).empty());  // some packages have texts with such a name
  CHECK(only("a.msi", page).empty() && only("a.dll", std::string("\0x", 2)).empty() && only("a.dll", std::string("x\0", 2)).empty());
  for (const char* name : {"._a.exe", "._a.deps.json"}) CHECK(only(name, std::string("\0\5\x16\7", 4)).empty());

  // programs for DOS are whole, but nothing for this check
  std::vector<uint8_t> dos(600);
  dos[0] = 'M', dos[1] = 'Z', dos[4] = 1;
  Package p;
  p.add("old.exe", dos);
  p.add("old.com", dos);
  CHECK(p.unread.empty() && p.notPrograms == Names{"old.exe"});

  // an installer that does not work installs nothing
  p = {};
  for (const char* name : {"vc_redist.x64.exe", "vc_redist.x86.exe"}) p.add(name, {}, bytesOf(name[11] == '6' ? zeros : page));
  CHECK(p.runtimeInstallers.empty() && p.unread.size() == 2 && p.notPrograms.empty());
  // signed, and the end with the signature is missing
  std::vector<uint8_t> cut = program();
  PeBuilder::set32(cut, 0x80 + 24 + 112 + 4 * 8, uint32_t(cut.size())), PeBuilder::set32(cut, 0x80 + 24 + 112 + 4 * 8 + 4, 100);
  p = {};
  p.add("vc_redist.x64.exe", cut);
  p.add("vcruntime140.dll", cut);
  p.add("app.exe", cut);  // some tools leave the entry of an old signature behind
  CHECK(p.runtimeInstallers.empty() && p.files.size() == 2);
  CHECK((why(p) == Names{"vc_redist.x64.exe: it was cut off, damaged or changed after it was signed", "vcruntime140.dll: it was cut off, damaged or changed after it was signed"}));

  PeBuilder dll;
  dll.isDll = true;
  p = {};
  p.add("app.exe", dll.build());
  p.add("app.scr", dll.build());
  CHECK(p.files.size() == 2 && why(p) == Names{"app.exe: it is marked as a DLL, and Windows does not start it"});
}

// Both kinds write down how large they are.
void cutInstallers() {
  const auto number = [](uint64_t v, int bytes) {
    std::string s;
    for (int i = 0; i < bytes; i++) s += char(v >> (8 * i));
    return s;
  };
  const auto whole = [&](const char* manifest, const std::string& behind) {
    PeBuilder b;
    b.manifest = manifest;
    std::vector<uint8_t> f = b.build();
    f.resize((f.size() + 511) / 512 * 512);
    f.insert(f.end(), behind.begin(), behind.end());
    Package p;
    p.add("setup.exe", f);
    CHECK(p.containers.size() == 1 && p.files.size() == 1);
    if (!p.unread.empty()) CHECK(why(p) == Names{"setup.exe: it is an installer, and a part of it is missing or damaged"});
    return p.unread.empty();
  };
  const char* nsis = "Nullsoft.NSIS.exehead";
  // flags, a mark, the size of the first part, the size of everything
  const auto header = [&](uint64_t size, uint64_t flags) { return number(flags, 4) + "\xEF\xBE\xAD\xDENullsoftInst" + number(10, 4) + number(size, 4); };
  const auto withChecksum = [&](const std::string& behind) {
    PeBuilder b;
    b.manifest = nsis;
    std::vector<uint8_t> f = b.build();
    f.resize((f.size() + 511) / 512 * 512);
    f.insert(f.end(), behind.begin(), behind.end());
    return behind + number(ZipBuilder::crc({f.begin() + 512, f.end()}), 4);
  };
  const std::string x(68, 'x');
  for (const std::string& good : {withChecksum(header(100, 0) + x), withChecksum(header(32, 0)), withChecksum(header(100, 0) + x) + "more", withChecksum(std::string(1024, 'y') + header(100, 0) + x), header(100, 4) + x + "none"}) {
    CHECK(whole(nsis, good));
    if (!good.ends_with("more")) CHECK(!whole(nsis, good.substr(0, good.size() - 1)));
  }
  std::string bad = withChecksum(header(100, 0) + x);
  bad[50] = 0;
  CHECK(!whole(nsis, bad) && !whole(nsis, "") && !whole(nsis, header(28, 4)) && !whole(nsis, header(100, 4).substr(0, 27)) && !whole(nsis, "y" + withChecksum(header(100, 0) + x)));

  // NSIS itself has these programs without the rest, and their names have no ending
  PeBuilder stub;
  stub.manifest = nsis;
  Package tool;
  tool.add("nsis/Stubs/lzma-x86-unicode", stub.build());
  CHECK(tool.unread.empty() && tool.files.size() == 1);

  const char* inno = "JR.Inno.Setup";
  const std::string mark = "rDlPtS\xCD\xE6\xD7\x7B\x0B\x2A";
  const size_t before = 0x600;  // the program and its manifest
  for (auto [version, bytes] : {std::pair{1, 4}, {2, 8}}) {
    const size_t all = before + mark.size() + 4 + size_t(bytes) + 50;
    for (size_t says : {all - 1, all, all + 1}) CHECK(whole(inno, mark + number(uint64_t(version), 4) + number(says, bytes) + std::string(50, '\xFF')) == (says <= all));
  }
  CHECK(!whole(inno, mark + number(2, 4) + number(uint64_t(1) << 32, 8)) && whole(inno, "") && !whole(inno, mark + number(1, 4) + number(0xFFFFFFFF, 4)));
}

// PyInstaller and "dotnet publish" can put everything else behind the program.
void cutPrograms() {
  const std::string mark = "\x8b\x12\x02\xb9\x6a\x61\x20\x38\x72\x7b\x93\x02\x14\xd7\xa0\x32\x13\xf5\xb9\xe6\xef\xae\x33\x18\xee\x3b\x2d\xce\x24\xb3\x6a\xae";
  const size_t size = program().size();
  const auto lacks = [&](uint64_t place, const std::string& behind) {
    std::string s;
    for (int i = 0; i < 8; i++) s += char(place >> (8 * i));
    Package p;
    p.add("app.exe", program(s + mark + behind));
    if (!p.unread.empty()) CHECK(why(p) == Names{"app.exe: the end of the file is missing"});
    return !p.unread.empty();
  };
  const std::string version("\6\0\0\0", 4);
  CHECK(!lacks(size + 40, version) && !lacks(0, ""));  // the second one has nothing packed into it
  CHECK(lacks(size + 40, "") && lacks(size + 40, std::string(4, '\0')) && lacks(size + 41, version) && lacks(0x7FFFFFFF, ""));
  CHECK(!lacks(0x80000000, "") && !lacks(~uint64_t(0), ""));  // our own program has this mark as well

  const auto archive = [&](const std::string& behind) {
    Package p;
    p.add("app.exe", program(behind));
    return p.files.at(0).lacksArchive;
  };
  for (const char* says : {"Could not load PyInstaller's embedded PKG archive from", "Cannot open PyInstaller archive from"}) CHECK(archive(says) && !archive(says + std::string(" MEI\x0C\x0B\x0A\x0B\x0E")));
  CHECK(archive("Could not load PyInstaller's embedded PKG archive") && !archive("embedded PKG archive ... MEI\x0C\x0B\x0A\x0B\x0E") && !archive("PyInstaller"));
  Package p;
  PeBuilder dll;
  dll.isDll = true;
  std::vector<uint8_t> f = dll.build();
  for (const std::string& s : {std::string("embedded PKG archive"), std::string("\1\0\0\1\0\0\0\0", 8) + mark}) f.insert(f.end(), s.begin(), s.end());
  p.add("tool.dll", f);  // one that works with such programs
  CHECK(p.unread.empty() && !p.files.at(0).lacksArchive);
  p.add("App.zip", {});
  p.add("Bin/App.PKG", {});
  CHECK(p.pythonArchives == std::set<std::string>{"bin/app.pkg"});
}

void folders() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "rscleanpc-test-package";
  fs::remove_all(dir);
  fs::create_directories(dir / "sub.exe");
  const auto write = [&](const char* name, const std::vector<uint8_t>& b) { std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); };
  write("sub.exe/App.exe", program());
  write("sub.exe/App.exe.config", bytesOf("<a/>"));
  write("short.exe.config", bytesOf("x"));
  write("one.exe", bytesOf("M"));
  write("two.exe", bytesOf("MZ"));
  write("MA.dll", bytesOf("MA"));
  write("Zip.exe", bytesOf("PZ"));
  write("none.dll", {});
  write("zeros.dll", std::vector<uint8_t>(600));
  // some packages have small texts with the name of an archive
  for (const auto& [name, start] : std::map<std::string, std::string>{{"a.zip", "PK"}, {"b.7z", "7z"}, {"c.rar", "Ra"}, {"d.msi", "\xD0\xCF"}, {"e.cab", "MS"}, {"f.cab", "IS"}, {"g.tgz", "\x1F\x8B"}, {"h.tar.xz", "\xFD\x37"}, {"i.tar.bz2", "BZ"}, {"j.tar.zst", "\x28\xB5"}, {"k.tar", "ab"}, {"l.zip", "7z"}}) write(name.c_str(), bytesOf(start + "x"));
  for (const auto& [name, start] : std::map<std::string, std::string>{{"no1.zip", "A8"}, {"no2.zip", "Px"}, {"no3.zip", "xK"}, {"no4.zip", ""}, {"no5.zip", "P"}, {"no6.tar.gz", "ab"}, {"no7.txt", "PK"}}) write(name.c_str(), bytesOf(start));
  Package p = readFolder(dir);
  CHECK((why(p) == Names{"Zip.exe: it is not a program for Windows", "no4.zip: it is empty or begins with zeros", "none.dll: it is empty or begins with zeros", "one.exe: it is not a program for Windows",
                         "short.exe.config: its text is damaged or incomplete", "two.exe: the file is damaged", "zeros.dll: it is empty or begins with zeros"}));
  CHECK(p.files.size() == 1 && p.files[0].path == "sub.exe/App.exe" && p.files[0].folder == "sub.exe" && p.files[0].name == "app.exe");
  CHECK(p.dotNetSettings.size() == 2 && p.dotNetSettings["sub.exe/app.exe.config"].second == "<a/>");
  CHECK(p.notPrograms == Names{"MA.dll"});
  CHECK((p.containers == Names{"a.zip", "b.7z", "c.rar", "d.msi", "e.cab", "f.cab", "g.tgz", "h.tar.xz", "i.tar.bz2", "j.tar.zst", "k.tar", "l.zip"}));
#ifndef _WIN32
  // Takes no space here. Windows would write all of it.
  fs::resize_file(dir / "two.exe", kMaxFile + 1);
  p = readFolder(dir);
  CHECK(p.unread.size() == 7 && p.unread[5].path == "two.exe" && p.unread[5].why == kTooLarge && p.files.size() == 1);
#endif
  fs::remove_all(dir);
}

}  // namespace

int main() {
  installersInTheText();
  characters();
  kinds();
  brokenDownloads();
  cutInstallers();
  cutPrograms();
  folders();
  return failures != 0;
}
