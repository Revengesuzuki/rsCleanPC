// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/dotnet.hpp"
#include "../src/report.hpp"
#include "../src/runtime_names.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <tuple>

using namespace cleanpc;
using Dll = PeBuilder::Dll;

static std::vector<uint8_t> exe(std::vector<Dll> dlls, int linkerMinor = 44) {
  PeBuilder b;
  b.dlls = std::move(dlls);
  b.linkerMinor = linkerMinor;
  return b.build();
}

static std::vector<uint8_t> dll(std::vector<PeBuilder::Exported> exports, std::vector<Dll> dlls = {}, bool is64 = true) {
  PeBuilder b;
  b.is64 = is64;
  b.isDll = true;
  b.exports = std::move(exports);
  b.dlls = std::move(dlls);
  return b.build();
}

static std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

struct Pack : Package {
  Pack& with(const std::string& path, const std::vector<uint8_t>& bytes) {
    add(path, bytes);
    return *this;
  }
};

static bool has(const std::string& s, const std::string& part) {
  if (s.find(part) != std::string::npos) return true;
  fprintf(stderr, "not in the report: %s\n%s\n", part.c_str(), s.c_str());
  return false;
}

static Finding only(const Report& r) {
  if (r.findings.size() == 1) return r.findings[0];
  fprintf(stderr, "expected one finding, got %zu\n", r.findings.size());
  failures++;
  return {};
}

// A DLL in the top folder that lacks a function which it imports from itself. Its path looks like the name at the end of the way.
static void needsItself() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"gone"}}})).with("own.dll", dll({{"run", ""}}, {{"own.dll", {"gone"}}}));
  CHECK(has(textReport(check(p), {}, false), "same for: own.dll"));
}

static void cleanPackage() {
  Pack p;
  p.with("app.exe", exe({{"KERNEL32.dll", {"Sleep"}}, {"api-ms-win-crt-heap-l1-1-0.dll", {"malloc"}}, {"own.dll", {"run", "#2"}}}));
  p.with("own.dll", dll({{"run", ""}, {"stop", ""}}));
  const Report r = check(p);
  CHECK(r.findings.empty() && r.checked == 2 && r.programs == 1);
  CHECK(r.exitCode(false) == 0 && r.exitCode(true) == 0);
}

static void missingRuntime() {
  Pack p;
  p.with("bin/App.exe", exe({{"lib.dll", {"run"}}}));
  p.with("bin/lib.dll", dll({{"run", ""}}, {{"VCRUNTIME140.dll", {"memcpy"}}, {"MSVCP140.dll", {"x"}}}));
  const Report r = check(p);
  const Finding f = only(r);
  CHECK(f.rule == Rule::missingRuntime && f.error);
  CHECK((f.dlls == std::vector<std::string>{"msvcp140.dll", "vcruntime140.dll"}));
  CHECK((f.chain == std::vector<std::string>{"bin/App.exe", "bin/lib.dll", "vcruntime140.dll"}));
  CHECK(r.exitCode(false) == 1);

  Options allow;
  allow.allowed = {"vcruntime140.dll", "msvcp140.dll", "never-needed.dll"};
  const Report a = check(p, allow);
  CHECK(a.findings.empty() && a.allowed.size() == 2 && a.exitCode(false) == 0);
  // a name with a typing mistake must not go unnoticed
  CHECK(textReport(a, allow, false).find("allowed: msvcp140.dll, vcruntime140.dll\nallowed: never-needed.dll (had no effect)\n") != std::string::npos);

  // an installer in the package may or may not run
  p.with("VC_redist.x64.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  const Report i = check(p);
  CHECK(!only(i).error && only(i).detail == "VC_redist.x64.exe");
  CHECK(i.exitCode(false) == 0 && i.exitCode(true) == 1);

  // but only one for this runtime and processor counts
  PeBuilder installer;
  installer.version = {12, 0, 40664, 0};
  for (const char* name : {"vcredist_x64.exe", "vc_redist.x86.exe"}) {
    Pack q;
    q.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}})).with(name, installer.build());
    CHECK(only(check(q)).error);
    installer.version = {14, 44, 1, 0};
  }
  CHECK(!only(check(Pack().with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}})).with("vc_redist.x64.exe", installer.build()))).error);
}

// The end of a group's name says that nothing needs it at start, but it can also be the name of a function or of a folder.
static void namedLater() {
  Pack p;
  p.with("app.exe", exe({{"a.dll", {"later"}}})).with("a.dll", dll({{"run", ""}})).with("plugins/b.dll", dll({{"run", ""}}, {{"a.dll", {"later"}}}));
  CHECK(only(check(p)).error && only(check(p)).neededBy.size() == 2);
}

// The program needs one DLL and a plugin needs another one. The error must not blame the program for both.
static void runtimeOfAPlugin() {
  Pack p;
  p.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}}));
  p.with("plugins/a.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}, {"msvcp140.dll", {"x"}}}));
  const Report r = check(p);
  CHECK(only(r).error && (only(r).dlls == std::vector<std::string>{"vcruntime140.dll"}));
  const std::string s = textReport(r, {}, false);
  CHECK(s.starts_with("error: app.exe will not start: vcruntime140.dll is missing\n"));
  CHECK(s.find("\n  also: msvcp140.dll is missing too. It is not needed at the start, but plugins/a.dll needs it.\n") != std::string::npos);
}

static void missingDll() {
  Pack p;
  p.with("app.exe", exe({{"gone.dll", {"x"}}, {"later.dll", {"x"}, true}}));
  const Report r = check(p);
  CHECK(r.findings.size() == 2);
  if (r.findings.size() == 2) {
    CHECK(r.findings[0].rule == Rule::missingDll && r.findings[0].error && r.findings[0].dlls[0] == "gone.dll");
    CHECK(r.findings[1].rule == Rule::missingDll && !r.findings[1].error && r.findings[1].dlls[0] == "later.dll");
  }
}

// A plugin without its program lacks every DLL of that program. That is one warning and not fifteen errors.
static void manyMissingDlls() {
  std::vector<Dll> needs;
  for (char c = 'a'; c < 'a' + 15; c++) needs.push_back({std::string("host_") + c + ".dll", {"x"}});
  Pack p;
  p.with("plugin.dll", dll({{"run", ""}}, needs));
  const Report r = check(p);
  CHECK(!only(r).error && r.exitCode(false) == 0 && r.exitCode(true) == 1 && only(r).dlls.size() == 15 && only(r).dlls.front() == "host_a.dll" && only(r).dlls.back() == "host_o.dll");
  const std::string s = textReport(r, {}, false);
  CHECK(s.starts_with("warning: plugin.dll may not load: host_a.dll, host_b.dll, "));
  CHECK(s.find(" and 5 more are missing\n  why: They are not in the package and not part of Windows 10 22H2. The program that loads this DLL may bring them.\n  fix: Put them next to plugin.dll, unless that program brings them. Then use --allow host_a.dll ") != std::string::npos);
  CHECK(s.find(" --allow host_n.dll --allow host_o.dll\n") != std::string::npos);  // no name gets lost
  CHECK(s.find("0 errors, 1 warning\n") != std::string::npos && std::count(s.begin(), s.end(), '\n') == 7);

  // what a plugin loads only later is in the other list, and a runtime is still an error
  Pack more;
  more.with("a.dll", dll({{"run", ""}}, {{"host.dll", {"x"}}, {"rare.dll", {"x"}, true}, {"rarer.dll", {"x"}, true}, {"vcruntime140.dll", {"memcpy"}}})).with("b.dll", dll({{"run", ""}}, {{"host.dll", {"x"}}, {"libstdc++-6.dll", {"x"}}}));
  const std::string m = textReport(check(more), {}, false);
  CHECK(check(more).errors() == 2 && m.find("error: a.dll will not load: vcruntime140.dll is missing\n") != std::string::npos && m.find("error: b.dll will not load: libstdc++-6.dll is missing\n") != std::string::npos);
  CHECK(m.find("Put it next to a.dll. Or link the runtime into a.dll, if you build it yourself (/MT in Visual C++, crt-static in Rust). If the program that loads this DLL brings it, use --allow vcruntime140.dll\n") != std::string::npos);
  CHECK(m.find("warning: a.dll and 1 more DLL may not load: host.dll is missing\n") != std::string::npos && m.find("The program that loads these DLLs may bring it.\n") != std::string::npos);
  CHECK(m.find("warning: 2 DLLs are missing, but no program needs them to start\n  rare.dll, needed by a.dll\n  rarer.dll, needed by a.dll\n") != std::string::npos);
  CHECK(githubReport(check(more), {}, false, "t").starts_with("::error title=rsCleanPC::"));

  // Nobody can tell whether the program brings what a library of the plugin lacks. The names of imports need no ending.
  Pack helped;
  helped.with("plugin.dll", dll({{"run", ""}}, {{"libcurl", {"get"}}})).with("libcurl.dll", dll({{"get", ""}}, {{"z", {"x"}}}));
  const Report h = check(helped);
  CHECK(!only(h).error && only(h).programs.size() == 2 && only(h).chain == (std::vector<std::string>{"libcurl.dll", "z.dll"}));

  // GitHub shows each of these, and only the number of those that are needed later
  const std::string g = githubReport(check(more), {}, false, "t");
  CHECK(g.find("::warning title=rsCleanPC::a.dll and 1 more DLL may not load: host.dll is missing%0A") != std::string::npos);
  CHECK(g.find("::warning title=rsCleanPC::2 DLLs that are needed later are missing") != std::string::npos);
  // a program has nobody else who could bring its runtime
  Pack program;
  program.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(textReport(check(program), {}, false).find("or put it next to app.exe.\n") != std::string::npos);

  // those with another advice, another way or other programs stay on their own
  Pack q;
  q.with("app.exe", exe({{"one.dll", {"x"}}, {"two.dll", {"x"}}, {"libstdc++-6.dll", {"x"}}, {"libgcc_s_seh-1.dll", {"x"}}, {"nvcuda.dll", {"x"}}, {"own.dll", {"run"}}, {"both.dll", {"x"}}}));
  q.with("own.dll", dll({{"run", ""}}, {{"three.dll", {"x"}}})).with("tool.exe", exe({{"both.dll", {"x"}}}));
  std::vector<std::vector<std::string>> groups;
  for (const Finding& f : check(q).findings) groups.push_back(f.dlls);
  std::sort(groups.begin(), groups.end());
  CHECK((groups == std::vector<std::vector<std::string>>{{"both.dll"}, {"libgcc_s_seh-1.dll", "libstdc++-6.dll"}, {"nvcuda.dll"}, {"one.dll", "two.dll"}, {"three.dll"}}));
  const std::string t = textReport(check(q), {}, false);
  CHECK(t.find("libgcc_s_seh-1.dll and libstdc++-6.dll are missing\n") != std::string::npos && t.find("\n  fix: Link with -static, or put them next to app.exe, together with libwinpthread-1.dll, which libgcc_s_seh-1.dll needs in MSYS2.\n") != std::string::npos);
  CHECK(t.find("\n  how: app.exe -> own.dll -> three.dll\n") != std::string::npos);
}

// The shortest way to a DLL, with every file that leads there.
static void theWayToAMissingDll() {
  using Names = std::vector<std::string>;
  Pack p;
  p.with("a.exe", exe({{"x.dll", {"f"}}})).with("x.dll", dll({{"f", ""}}, {{"y.dll", {"f"}}})).with("y.dll", dll({{"f", ""}}, {{"gone", {"g"}}}));
  p.with("b.exe", exe({{"z.dll", {"f"}}})).with("z.dll", dll({{"f", ""}}, {{"gone.dll", {"g"}}}));
  CHECK((only(check(p)).chain == Names{"b.exe", "z.dll", "gone.dll"}));

  // of two that are as long the first one stays, also when a function is passed on to the missing DLL
  Pack same;
  same.with("a.exe", exe({{"x.dll", {"f"}}})).with("x.dll", dll({{"f", ""}}, {{"gone.dll", {"g"}}}));
  same.with("b.exe", exe({{"y.dll", {"f"}}})).with("y.dll", dll({{"f", "gone.g"}}));
  CHECK((only(check(same)).chain == Names{"a.exe", "x.dll", "gone.dll"}));

  // first.dll passes f on to Second.dll, so the program only loads the second one because of the first
  Pack passed;
  passed.with("bin/app.exe", exe({{"first.dll", {"f"}}})).with("bin/First.dll", dll({{"f", "second.f"}}));
  passed.with("bin/Second.dll", dll({{"f", "third.f"}}, {{"gone.dll", {"g"}}}));
  const std::vector<Finding> f = check(passed).findings;
  CHECK(f.size() == 1 && (f[0].dlls == Names{"gone.dll", "third.dll"}) && (f[0].chain == Names{"bin/app.exe", "bin/First.dll", "bin/Second.dll", "gone.dll"}));

  // a function that is passed on has to be there as well, and all that are not are one error
  Pack lacks;
  lacks.with("app.exe", exe({{"first.dll", {"f", "g", "#3", "i", "j", "k"}}})).with("first.dll", dll({{"f", "second.f"}, {"g", "second.none"}, {"h", "second.#9"}, {"i", "second.#1"}, {"j", "second.none"}, {"k", "second.#8"}}));
  lacks.with("second.dll", dll({{"f", ""}}));
  const Finding l = only(check(lacks));
  CHECK(l.rule == Rule::missingFunction && l.error && l.detail == "number 8, number 9, none" && (l.chain == Names{"app.exe", "first.dll", "second.dll"}));
  Pack numbered;
  std::vector<PeBuilder::Exported> twelve;
  for (char c = 'a'; c < 'a' + 12; c++) twelve.push_back({std::string(1, c), ""});
  numbered.with("app.exe", exe({{"first.dll", {"f"}}})).with("first.dll", dll({{"f", "second.#12"}})).with("second.dll", dll(twelve));
  CHECK(check(numbered).findings.empty());
  twelve.pop_back();
  numbered.files.pop_back();
  numbered.with("second.dll", dll(twelve));
  CHECK(only(check(numbered)).detail == "number 12");
  // Windows only adds .dll to a name without a dot, so it does not find last.part.dll here. It was tried, see windows.yml.
  Pack dots;
  dots.with("app.exe", exe({{"a.dll", {"f", "g", "h"}}})).with("last.part.dll", dll({{"f", ""}})).with("some.ocx", dll({{"f", ""}}));
  dots.with("a.dll", dll({{"f", "last.part.f"}, {"g", "winspool.drv.f"}, {"h", "some.ocx.f"}}));
  CHECK(only(check(dots)).error && only(check(dots)).dlls == Names{"last.part"});

  // it can be passed on more often than anybody would do it
  Pack often;
  often.with("app.exe", exe({{"0.dll", {"f"}}}));
  for (int i = 0; i < 9; i++) often.with(std::to_string(i) + ".dll", dll({{"f", std::to_string(i + 1) + ".f"}}));
  CHECK(only(check(often)).dlls == Names{"9.dll"} && only(check(often)).chain.size() == 11);
  // two DLLs that pass a function to each other without an end
  Pack circle;
  circle.with("app.exe", exe({{"a.dll", {"f"}}})).with("a.dll", dll({{"f", "b.f"}})).with("b.dll", dll({{"f", "a.f"}}));
  CHECK(check(circle).findings.empty());

  // what is needed later starts at the file that needs it, without a program
  Pack late;
  late.with("app.exe", exe({{"own.dll", {"f"}}})).with("own.dll", dll({{"f", ""}}, {{"rare", {"g"}, true}}));
  late.with("plugins/a.dll", dll({{"f", ""}}, {{"gone", {"g"}}, {"node.exe", {"g"}, true}})).with("plugins/b.dll", dll({{"f", ""}}, {{"gone.dll", {"g"}}}));
  const Report r = check(late);
  CHECK(r.findings.size() == 2 && (r.findings[0].chain == Names{"plugins/a.dll", "gone.dll"}) && (r.findings[1].chain == Names{"own.dll", "rare.dll"}));
  CHECK(r.notChecked.empty());  // Node.js modules delay-load their program, which is no news
  // the list has all of them
  const std::string s = textReport(r, {}, false);
  CHECK(s.starts_with("warning: 2 DLLs are missing, but no program needs them to start\n  gone.dll, needed by plugins/a.dll and 1 more\n  rare.dll, needed by own.dll\n"));

  // so has the list for a program that may only be data
  Pack data;
  data.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("tool.bin", exe({{"one.dll", {"x"}}, {"two.dll", {"x"}}}));
  CHECK(textReport(check(data), {}, false).starts_with("warning: 2 DLLs are missing, but no program needs them to start\n  one.dll, needed by tool.bin\n  two.dll, needed by tool.bin\n"));
  CHECK(githubReport(check(data), {}, false, "t").starts_with("::warning title=rsCleanPC::2 DLLs that are needed later are missing"));
}

// One report for several DLLs is only right when all of it is true for each of them.
static void whatIsReportedTogether() {
  const auto groups = [](const Package& p) {
    std::vector<std::vector<std::string>> all;
    for (const Finding& f : check(p).findings) all.push_back(f.dlls);
    std::sort(all.begin(), all.end());
    return all;
  };
  using Groups = std::vector<std::vector<std::string>>;
  const auto text = [](const Package& p) { return textReport(check(p), {}, false); };
  const auto x86 = dll({{"x", ""}}, {}, false);

  // the package has one of them for x86
  Pack p;
  p.with("app.exe", exe({{"one.dll", {"x"}}, {"two.dll", {"x"}}})).with("x86/one.dll", x86);
  CHECK((groups(p) == Groups{{"one.dll"}, {"two.dll"}}));
  p.with("x86/two.dll", x86);
  CHECK((groups(p) == Groups{{"one.dll", "two.dll"}}));
  CHECK(text(p).find("  why: The package has them only for x86, and they are not part of Windows 10 22H2.\n") != std::string::npos);

  // another file needs one of them
  Pack q;
  q.with("app.exe", exe({{"one.dll", {"x"}}, {"two.dll", {"x"}}, {"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"one.dll", {"x"}}}));
  CHECK((groups(q) == Groups{{"one.dll"}, {"two.dll"}}));

  // the same file needs both, but only a.dll makes it need the second one
  Pack ways;
  ways.with("app.exe", exe({{"own.dll", {"run"}}, {"a.dll", {"f"}}})).with("a.dll", dll({{"f", "own.g"}})).with("own.dll", dll({{"run", ""}, {"g", "two.g"}}, {{"one.dll", {"x"}}}));
  CHECK((groups(ways) == Groups{{"one.dll"}, {"two.dll"}}));
  CHECK(text(ways).find("  how: app.exe -> a.dll -> own.dll -> two.dll\n") != std::string::npos);

  // the same setup brings both
  Pack directX;
  directX.with("app.exe", exe({{"d3dx9_42.dll", {"x"}}, {"d3dx9_43.dll", {"x"}}, {"d3dx11_43.dll", {"x"}}, {"xinput1_3.dll", {"x"}}}));
  CHECK((groups(directX) == Groups{{"d3dx11_43.dll", "d3dx9_43.dll"}, {"d3dx9_42.dll", "xinput1_3.dll"}}));  // two of them may be shipped
  CHECK(text(directX).find("The DirectX End-User Runtime (June 2010) installs them.\n") != std::string::npos);

  // two folders are two problems, and one folder names everybody who looks for it
  const auto own = dll({{"x", ""}});
  Pack folders;
  folders.with("app.exe", exe({{"a.dll", {"x"}}, {"b.dll", {"x"}}})).with("lib/a.dll", own).with("other/b.dll", own);
  CHECK((groups(folders) == Groups{{"a.dll"}, {"b.dll"}}));
  Pack folder;
  folder.with("app.exe", exe({{"a.dll", {"x"}}, {"own.dll", {"x"}}})).with("own.dll", dll({{"x", ""}}, {{"b.dll", {"x"}}})).with("lib/a.dll", own).with("lib/b.dll", own);
  CHECK((only(check(folder)).neededBy == std::set<std::string>{"app.exe", "own.dll"}));
}

static void pluginProblemsAreWarnings() {
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  p.with("plugins/a.dll", dll({{"run", ""}}, {{"gone.dll", {"x"}}, {"b.dll", {"run"}}}));
  p.with("plugins/b.dll", dll({{"run", ""}}));
  Report r = check(p);
  CHECK(only(r).rule == Rule::missingDll && !only(r).error);
  CHECK(r.exitCode(false) == 0);

  // where a plugin gets this from depends on the program
  p.with("lib/gone.dll", dll({{"x", ""}}));
  r = check(p);
  CHECK(r.findings.empty() && r.notChecked.size() == 1);
}

static void aLibraryHasNoProgram() {
  Pack p;
  p.with("effect.vst3", dll({{"run", ""}}, {{"MSVCP140.dll", {"x"}}}));
  const Report r = check(p);
  CHECK(only(r).rule == Rule::missingRuntime && only(r).error);

  // a driver is not a program that could load the library
  PeBuilder driver;
  driver.subsystem = 1;
  driver.dlls = {{"ntoskrnl.exe", {"x"}}};
  p.with("driver.sys", driver.build());
  CHECK(only(check(p)).rule == Rule::missingRuntime && only(check(p)).error);
}

static void aPluginMayUseItsProgram() {
  Pack p;
  p.with("plugin.dll", dll({{"run", ""}}, {{"host.exe", {"f"}}}));
  CHECK(check(p).findings.empty() && check(p).notChecked.size() == 1);
}

// UPX packs the exports of an exe as well and leaves their old address behind.
static void exportsOfAProgramMayBeUnreadable() {
  PeBuilder b;
  b.dlls = {{"kernel32.dll", {"Sleep"}}};
  b.exports = {{"f", ""}};
  std::vector<uint8_t> broken = b.build();
  const size_t directory = 0x80 + 24 + 112;
  const size_t table = (broken[directory] | size_t(broken[directory + 1]) << 8) - PeBuilder::kBase + PeBuilder::kRaw;
  PeBuilder::set32(broken, table + 20, 0x7FFFFFFF);
  Pack p;
  p.with("app.exe", broken).with("plugin.dll", dll({{"run", ""}}, {{"app.exe", {"g"}}}));
  const Report r = check(p);
  CHECK(r.unread.empty() && r.findings.empty() && r.exitCode(false) == 0);

  // a DLL is there for its exports
  b.isDll = true;
  broken = b.build();
  PeBuilder::set32(broken, table + 20, 0x7FFFFFFF);
  Pack q;
  q.with("app.exe", exe({{"own.dll", {"g"}}})).with("own.dll", broken);
  CHECK(check(q).unread.size() == 1 && check(q).exitCode(false) == 2);
}

static void debugBuild() {
  Pack p;
  p.with("app.exe", exe({{"VCRUNTIME140D.dll", {"x"}}, {"ucrtbased.dll", {"x"}}}));
  p.with("ucrtbased.dll", dll({{"x", ""}}));
  const Report r = check(p);
  CHECK(only(r).rule == Rule::debugRuntime && only(r).error && (only(r).dlls == std::vector<std::string>{"vcruntime140d.dll"}));

  // with all of them the program starts, but nobody may ship them
  p.with("vcruntime140d.dll", dll({{"x", ""}}));
  CHECK(only(check(p)).rule == Rule::debugRuntime && !only(check(p)).error);

  // what such a DLL needs itself is loaded at start as well
  Pack part;
  part.with("app.exe", exe({{"vcruntime140d.dll", {"x"}}})).with("vcruntime140d.dll", dll({{"x", ""}}, {{"ucrtbased.dll", {"x"}}}));
  CHECK(only(check(part)).rule == Rule::debugRuntime && only(check(part)).error && only(check(part)).dlls == std::vector<std::string>{"ucrtbased.dll"} && only(check(part)).chain.size() == 3);
  CHECK(has(textReport(check(part), {}, false), "\n  fix: Build the Release configuration and ship that.\n"));
  Pack other;
  other.with("app.exe", exe({{"vcruntime140d.dll", {"x"}}})).with("vcruntime140d.dll", dll({{"x", ""}}, {{"gone.dll", {"x"}}}));
  CHECK(check(other).errors() == 1 && check(other).findings[0].rule == Rule::missingDll);
  Pack old;
  old.with("app.exe", exe({{"vcruntime140d.dll", {"x", "y"}}})).with("vcruntime140d.dll", dll({{"x", ""}}));
  CHECK(check(old).errors() == 1 && check(old).findings[0].rule == Rule::missingFunction);
  // but nothing is said about its version, because nobody may ship a newer one either
  PeBuilder version;
  version.isDll = true, version.exports = {{"x", ""}}, version.version = {14, 30, 1, 0};
  CHECK(only(check(Pack().with("app.exe", exe({{"vcruntime140d.dll", {"x"}}})).with("vcruntime140d.dll", version.build()))).rule == Rule::debugRuntime);
}

static void missingFunction() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run", "new1", "new2", "new3", "new4", "#9"}}}));
  p.with("own.dll", dll({{"run", ""}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::missingFunction && f.error);
  CHECK(f.detail == "new1, new2, new3 and 2 more");
  for (auto [missing, detail] : {std::pair{3, "new1, new2, new3"}, {4, "new1, new2, new3 and 1 more"}}) {
    std::vector<std::string> functions{"run"};
    for (int i = 1; i <= missing; i++) functions.push_back("new" + std::to_string(i));
    Pack some;
    some.with("app.exe", exe({{"own.dll", functions}})).with("own.dll", dll({{"run", ""}}));
    CHECK(only(check(some)).detail == detail);
  }

  // Windows may use its own dbghelp.dll instead
  Pack w;
  w.with("app.exe", exe({{"dbghelp.dll", {"NewFunction"}}}));
  w.with("dbghelp.dll", dll({{"run", ""}}));
  CHECK(only(check(w)).rule == Rule::missingFunction && !only(check(w)).error);
  CHECK(textReport(check(w), {}, false).find("Windows has its own copy") != std::string::npos);

  // Windows has no copy of this one, it is only not needed at the start
  Pack later;
  later.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("gio.dll", dll({{"x", ""}}, {{"glib.dll", {"new"}}})).with("glib.dll", dll({{"old", ""}}));
  const std::string s = textReport(check(later), {}, false);
  CHECK(!only(check(later)).error && s.find("warning: gio.dll will not work: glib.dll does not have new\n") != std::string::npos && s.find("own copy") == std::string::npos);
}

static void forwardedFunction() {
  Pack p;
  p.with("app.exe", exe({{"front.dll", {"run"}}}));
  p.with("front.dll", dll({{"run", "BACK.run"}, {"unused", "NOTHERE.x"}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::missingDll && f.error && f.dlls[0] == "back.dll");
  CHECK((f.chain == std::vector<std::string>{"app.exe", "front.dll", "back.dll"}));
}

static void notWhereWindowsLooks() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}}));
  p.with("lib/own.dll", dll({{"run", ""}}));
  CHECK(only(check(p)).rule == Rule::otherFolder && only(check(p)).error && only(check(p)).detail == "lib/own.dll");

  // the program next to it may start app.exe with its own folder as the current one
  p.with("tools/own.dll", dll({{"run", ""}})).with("tools/main.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  CHECK(only(check(p)).rule == Rule::otherFolder && !only(check(p)).error && only(check(p)).detail == "tools/own.dll");

  // PyInstaller tells the programs it starts to look in _internal, but its own program does not wait for that
  Pack frozen;
  frozen.with("app/main.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  frozen.with("app/_internal/0/own.dll", dll({{"run", ""}})).with("app/_internal/own.dll", dll({{"run", ""}}));
  frozen.with("app/_internal/tool/helper.exe", exe({{"own.dll", {"run"}}}));
  CHECK(only(check(frozen)).rule == Rule::otherFolder && !only(check(frozen)).error);
  frozen.with("app/_internal/a/own.dll", dll({{"run", ""}}));  // this copy does not matter
  CHECK(!only(check(frozen)).error);
  frozen.with("app/main.exe", exe({{"own.dll", {"run"}}}));
  CHECK(check(frozen).errors() == 1);

  CHECK(check(frozen).notChecked.empty());
  // without the program in front of it such a folder says nothing, and neither does one with a longer name
  for (const char* folder : {"app/_internal", "_internal", "app/my_internal", "app/_internal2", "app/libraries"})
    for (const char* main : {"app/main.exe", "main.exe", "app/m/main.exe"}) {
      Pack q;
      q.with(main, exe({{"kernel32.dll", {"Sleep"}}})).with(std::string(folder) + "/own.dll", dll({{"run", ""}})).with(std::string(folder) + "/tool/helper.exe", exe({{"own.dll", {"run"}}}));
      const bool may = (folder == std::string("app/_internal") && main == std::string("app/main.exe")) || (folder == std::string("_internal") && main == std::string("main.exe"));
      CHECK(only(check(q)).rule == Rule::otherFolder && only(check(q)).error != may);
    }

  // another program without that help is no reason to say that the helper will not start either
  Pack both;
  both.with("app/main.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("app/_internal/own.dll", dll({{"run", ""}})).with("app/_internal/tool/helper.exe", exe({{"own.dll", {"run"}}}));
  both.with("other.exe", exe({{"own.dll", {"run"}}}));
  const std::string s = textReport(check(both), {}, false);
  CHECK(s.starts_with("error: other.exe will not start: own.dll is in another folder\n") && has(s, "\nwarning: app/_internal/tool/helper.exe may not start: own.dll is in another folder\n"));
  CHECK(check(both).findings.size() == 2 && s.find("same for") == std::string::npos);

  // what a DLL of the program needs is looked at once
  Pack once;
  once.with("app.exe", exe({{"a.dll", {"run"}}})).with("a.dll", dll({{"run", ""}}, {{"b.dll", {"run"}}})).with("lib/b.dll", dll({{"run", ""}}));
  CHECK(only(check(once)).error && check(once).notChecked.empty());

  // and only the program that loads a plugin knows where it looks
  Pack plugin;
  plugin.with("plugin.dll", dll({{"start", ""}}, {{"own.dll", {"run"}}})).with("lib/own.dll", dll({{"run", ""}}));
  CHECK(only(check(plugin)).rule == Rule::otherFolder && !only(check(plugin)).error);
}

static void wrongProcessor() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}}));
  p.with("own.dll", dll({{"run", ""}}, {}, false));
  CHECK(only(check(p)).rule == Rule::wrongProcessor && only(check(p)).error && only(check(p)).wants == "x64" && only(check(p)).has == "x86");
  p.with("x64/own.dll", dll({{"run", ""}}));
  CHECK(only(check(p)).rule == Rule::otherFolder && only(check(p)).error);

  // programs for both processors, each with its own DLL elsewhere: nobody is sent to the wrong one
  PeBuilder x86;
  x86.is64 = false;
  x86.dlls = {{"own.dll", {"run"}}};
  Pack both;
  both.with("a/app.exe", x86.build()).with("b/app.exe", exe({{"own.dll", {"run"}}}));
  both.with("lib32/own.dll", dll({{"run", ""}}, {}, false)).with("lib64/own.dll", dll({{"run", ""}}));
  const Report r = check(both);
  CHECK(r.findings.size() == 2);
  for (const Finding& f : r.findings) CHECK(f.detail == (f.chain.front() == "a/app.exe" ? "lib32/own.dll" : "lib64/own.dll") && f.programs.size() == 1);
}

// The DLL with the data of ICU for x64 was built for x86 for years. Windows loads one like that, see advice.ps1.
static void dataForAnyProcessor() {
  PeBuilder data;
  data.is64 = false, data.sizeOfCode = data.startCode = 0, data.isDll = true, data.exports = {{"value", ""}};
  const auto rule = [](const PeBuilder& b, uint16_t machine = 0) {
    PeBuilder app;
    app.machine = machine, app.dlls = {{"data.dll", {"value"}}};
    const Report r = check(Pack().with("app.exe", app.build()).with("data.dll", PeBuilder(b).build()));
    return r.findings.empty() ? "none" : r.findings[0].rule == Rule::wrongProcessor ? "wrong" : "other";
  };
  CHECK(rule(data) == std::string("none"));
  CHECK(rule(data, 0xAA64) == std::string("none"));  // see the job arm64 in windows.yml
  PeBuilder data64 = data, code64 = data;
  data64.is64 = code64.is64 = true, code64.sizeOfCode = 512;
  CHECK(rule(data64, 0xAA64) == std::string("none"));
  CHECK(rule(code64, 0xAA64) == std::string("wrong"));
  PeBuilder code = data, imports = data, program = data, arm = data, lacks = data;
  imports.dlls = {{"kernel32.dll", {"Sleep"}}}, program.isDll = false, arm.machine = 0x1C4, lacks.exports = {{"other", ""}};
  for (uint32_t n : {1u, 0x80000000u}) {
    code.startCode = 0x1001, code.sizeOfCode = 0;
    CHECK(rule(code) == std::string("wrong"));
    code.startCode = 0, code.sizeOfCode = n;
    CHECK(rule(code) == std::string("wrong"));
  }
  CHECK( rule(imports) == std::string("wrong") && rule(program) == std::string("wrong") && rule(arm) == std::string("wrong") && rule(lacks) == std::string("other"));
  PeBuilder app;
  app.is64 = false, app.dlls = {{"data.dll", {"value"}}}, data.is64 = true;
  CHECK(only(check(Pack().with("app.exe", app.build()).with("data.dll", data.build()))).rule == Rule::wrongProcessor);
}

// An x64 plugin is not loaded by an x86 program, so the DLLs next to that program say nothing.
static void pluginForAnotherProgram() {
  PeBuilder x86;
  x86.is64 = false;
  x86.dlls = {{"vcruntime140.dll", {"memcpy"}}};
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("tools/update.exe", x86.build()).with("tools/vcruntime140.dll", dll({{"memcpy", ""}}, {}, false));
  p.with("plugins/a.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::missingRuntime && !f.error && f.chain.front() == "plugins/a.dll");

  // a .NET program can run as either
  PeBuilder net;
  net.is64 = false, net.dotNet = true;
  Pack q;
  q.with("app.exe", net.build()).with("vcruntime140.dll", dll({{"memcpy", ""}})).with("plugins/a.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(check(q).findings.empty() && check(q).notChecked.size() == 1);  // only that it is a .NET file
  // and so can a normal one that has the right processor
  Pack same;
  same.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("own.dll", dll({{"f", ""}})).with("plugins/a.dll", dll({{"run", ""}}, {{"own.dll", {"f"}}}));
  CHECK(check(same).findings.empty() && check(same).notChecked.empty());
  same.with("plugins/b.dll", dll({{"run", ""}}, {{"own.dll", {"g"}}}));
  CHECK(only(check(same)).rule == Rule::missingFunction && !only(check(same)).error);
}

// A DLL that only carries icons or texts still imports what the compiler adds to every DLL.
static void dllWithoutCode() {
  const std::vector<Dll> startup = {{"VCRUNTIME140.dll", {"__std_type_info_destroy_list", "memset", "_except_handler4_common"}},
                                    {"api-ms-win-crt-runtime-l1-1-0.dll", {"_initterm", "_initterm_e", "_cexit"}},
                                    {"KERNEL32.dll", {"GetCurrentProcessId", "TerminateProcess"}}};
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("icons.dll", dll({}, startup));
  Report r = check(p);
  CHECK(r.findings.empty() && r.notChecked.size() == 1 && r.notChecked[0].find("icons.dll") != std::string::npos && r.notChecked[0].find("vcruntime140.dll") != std::string::npos);
  Options o;
  o.allowed = {"vcruntime140.dll"};
  CHECK(check(p, o).notChecked.empty() && check(p, o).allowed == o.allowed);
  p.with("vcruntime140.dll", dll({{"__std_type_info_destroy_list", ""}, {"memset", ""}, {"_except_handler4_common", ""}}));
  CHECK(check(p).findings.empty() && check(p).notChecked.empty());

  Pack library;
  library.with("icons.dll", dll({}, startup));
  CHECK(check(library).findings.empty() && check(library).notChecked.size() == 1);

  // the names that Visual Studio 2022 leaves in an empty x64 DLL
  for (const char* n : {"DisableThreadLibraryCalls", "GetCurrentProcess", "GetCurrentProcessId", "GetCurrentThreadId", "GetSystemTimeAsFileTime", "InitializeSListHead", "IsDebuggerPresent",
                        "IsProcessorFeaturePresent", "QueryPerformanceCounter", "RtlCaptureContext", "RtlLookupFunctionEntry", "RtlVirtualUnwind", "SetUnhandledExceptionFilter", "TerminateProcess",
                        "UnhandledExceptionFilter", "__C_specific_handler", "__std_type_info_destroy_list", "memcpy", "memset", "_cexit", "_configure_narrow_argv", "_execute_onexit_table",
                        "_initialize_narrow_environment", "_initialize_onexit_table", "_initterm", "_initterm_e", "_seh_filter_dll", "_except_handler4_common"})
    CHECK(isStartupFunction(n));
  CHECK(!isStartupFunction("CreateThread") && !isStartupFunction(""));

  // each of these can do something
  std::vector<Dll> hook = startup;
  hook[2].functions.push_back("CreateThread");
  PeBuilder net;
  net.isDll = net.dotNet = net.mixed = true;
  net.dlls = startup;
  for (const auto& code : {dll({{"run", ""}}, startup), dll({}, hook), net.build()}) {
    Pack q;
    q.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("a.dll", code);
    CHECK(only(check(q)).rule == Rule::missingRuntime);
  }
}

// The advice to ship a DLL is wrong when it belongs to a driver or to another program.
static void installedBySomethingElse() {
  Pack p;
  p.with("app.exe", exe({{"nvcuda.dll", {"x"}}, {"vulkan-1.dll", {"x"}}, {"python312.dll", {"x"}}, {"wpcap.dll", {"x"}, true}}));
  const std::string s = textReport(check(p), {}, false);
  CHECK(s.find("nvcuda.dll is missing\n  why: It is not in the package and not part of Windows 10 22H2. An NVIDIA graphics driver installs it.\n  fix: Say in your README that users need an NVIDIA graphics driver, and use --allow nvcuda.dll\n") != std::string::npos);
  CHECK(s.find("Windows 11 25H2. On other versions a graphics driver installs it.\n  fix: Say in your README that users need a graphics driver, and use --allow vulkan-1.dll\n") != std::string::npos);
  CHECK(s.find("Python installs it.\n  fix: Put it next to app.exe. ") != std::string::npos);  // may be shipped
  CHECK(s.find("\n  wpcap.dll, needed by app.exe (Npcap installs it)\n") != std::string::npos);
  CHECK(installedBy("d3dx9_43.dll").who == installedBy("xinput1_3.dll").who && !installedBy("d3dx9_43.dll").who.empty());
  for (const char* n : {"xinput1_1.dll", "xinput1_2.dll", "xaudio2_0.dll", "xaudio2_7.dll", "d3dx10.dll", "d3dx10_43.dll", "d3dx11_43.dll", "x3daudio1_7.dll"}) CHECK(installedBy(n).who == installedBy("xinput1_3.dll").who);
  CHECK(installedBy("amdhip64_6.dll").who == "an AMD graphics driver" && installedBy("jvm.dll").who == "Java" && installedBy("packet.dll").who == "Npcap");
  CHECK(installedBy("opencl.dll").who == "a graphics driver" && installedBy("nvencodeapi64.dll").who == "an NVIDIA graphics driver" && installedBy("nvencodeapi.dll").who == "an NVIDIA graphics driver");
  CHECK(installedBy("microsoft.windowsappruntime.dll").mayShip && installedBy("python3.dll").mayShip && !installedBy("jvm.dll").mayShip);
  for (const char* n : {"own.dll", "jvm.exe", "xinput1_4.dll", "xaudio2_8.dll", "xaudio2_10.dll", "xaudio2_9.dll", "python.dll", "python3_helper.dll", "jvm2.dll"}) CHECK(installedBy(n).who.empty());
}

// What the makers of these DLLs say about them, see PLAN.md.
static void adviceFollowsTheMakers() {
  const auto report = [](std::vector<Dll> dlls, int oldest = kDefaultBuild) {
    Options o;
    o.oldestBuild = oldest;
    return textReport(check(Pack().with("app.exe", exe(std::move(dlls))), o), o, false);
  };

  // OpenMP, C++ AMP and C++/CLI only work with the DLLs of the runtime
  CHECK(has(report({{"vcomp140.dll", {"x"}}}), "\n  fix: Put it next to app.exe. There is no static version of vcomp140.dll.\n"));
  CHECK(has(report({{"vcamp140.dll", {"x"}}, {"vcomp140.dll", {"x"}}, {"vcruntime140.dll", {"x"}}}), " There is no static version of vcamp140.dll and vcomp140.dll.\n"));
  CHECK(has(report({{"vcruntime140.dll", {"x"}}}), "\n  fix: Either link the runtime into your program (/MT in Visual C++, crt-static in Rust), or put it next to app.exe.\n"));
  PeBuilder cli;
  cli.isDll = cli.dotNet = cli.mixed = true;
  cli.exports = {{"x", ""}};
  cli.dlls = {{"vcruntime140.dll", {"x"}}};
  Pack p;
  p.with("app.exe", exe({{"wrapper.dll", {"x"}}})).with("wrapper.dll", cli.build());
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Put it next to app.exe. C++/CLI does not allow /MT, and wrapper.dll is built with it.\n"));
  Pack later;
  later.with("app.exe", exe({{"vcruntime140.dll", {"x"}}})).with("wrapper.dll", cli.build());
  CHECK(has(textReport(check(later), {}, false), "\n  fix: Put it next to app.exe. C++/CLI does not allow /MT, and wrapper.dll is built with it.\n"));
  p.with("other.dll", cli.build());
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Put it next to app.exe. C++/CLI does not allow /MT, and other.dll and 1 more are built with it.\n"));
  p.with("third.dll", cli.build());
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Put it next to app.exe. C++/CLI does not allow /MT, and other.dll and 2 more are built with it.\n"));
  p.with("vc_redist.x64.exe", exe({}));
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Tell users to run it first, or put it next to app.exe. C++/CLI does not allow /MT"));
  CHECK(has(report({{"msvcm90.dll", {"x"}}}), "\n  fix: Put the folder Microsoft.VC90.CRT that comes with your compiler next to app.exe. A manifest in the program has to name it. There is no static version of msvcm90.dll.\n"));

  PeBuilder old = cli;
  old.manifest = "<assemblyIdentity name=\"Microsoft.VC90.CRT\"/>";
  old.dlls = {{"msvcr90.dll", {"x"}}};
  const std::string side = textReport(check(Pack().with("old.dll", old.build())), {}, false);
  CHECK(has(side, "\n  fix: Put the folder Microsoft.VC90.CRT that comes with your compiler next to old.dll. C++/CLI does not allow /MT, and old.dll is built with it.\n"));
  old.dotNet = old.mixed = false;
  CHECK(has(textReport(check(Pack().with("old.dll", old.build())), {}, false), "\n  fix: Put the folder Microsoft.VC90.CRT that comes with your compiler next to old.dll. Or link the runtime into old.dll, if you build it yourself (/MT).\n"));

  // Next to the program these DLLs do not work, and without a manifest not at all. Tried in windows.yml as nomanifest, beside90 and folder90.
  CHECK(has(report({{"msvcr90.dll", {"x"}}}), "\n  fix: Either link the runtime into your program (/MT), or put the folder Microsoft.VC90.CRT that comes with your compiler next to app.exe. A manifest in the program has to name it.\n"));
  CHECK(has(report({{"atl80.dll", {"x"}}, {"mfc80u.dll", {"x"}}, {"mfc80.dll", {"x"}}, {"mfc80deu.dll", {"x"}}}),
            "\n  fix: Either link the runtime into your program (/MT), or put the folders Microsoft.VC80.ATL, Microsoft.VC80.MFC and Microsoft.VC80.MFCLOC that come with your compiler next to app.exe. A manifest in the program has to name them.\n"));
  CHECK(has(report({{"mfc90u.dll", {"x"}}, {"msvcr90.dll", {"x"}}}), ", or put the folders Microsoft.VC90.CRT and Microsoft.VC90.MFC that come with your compiler next to app.exe. A manifest in the program has to name them.\n"));
  CHECK(has(report({{"vcomp90.dll", {"x"}}}), "\n  fix: Put the folder Microsoft.VC90.OpenMP that comes with your compiler next to app.exe. A manifest in the program has to name it. There is no static version of vcomp90.dll.\n"));
  CHECK(has(report({{"msvcr100.dll", {"x"}}}), ", or put it next to app.exe.\n") && has(report({{"msvcr71.dll", {"x"}}}), ", or put it next to app.exe.\n"));
  CHECK(has(textReport(check(Pack().with("app.exe", exe({{"msvcr90.dll", {"x"}}})).with("vcredist_x64.exe", exe({}))), {}, false),
            "\n  fix: Tell users to run it first, or link the runtime into your program (/MT). A manifest in the program has to name Microsoft.VC90.CRT.\n"));
  CHECK(sideBySideAssembly("msvcm90.dll") == "Microsoft.VC90.CRT" && sideBySideAssembly("mfcm80u.dll") == "Microsoft.VC80.MFC" && sideBySideAssembly("msvcr100.dll").empty() && sideBySideAssembly("app.dll").empty());

  // the compiler refuses /MT with /ZW, see advice.ps1
  CHECK(has(report({{"vccorlib140.dll", {"x"}}, {"vcruntime140.dll", {"x"}}}), "\n  fix: Put them next to app.exe, together with msvcp140.dll and vcruntime140_1.dll, which vccorlib140.dll needs. There is no static version of vccorlib140.dll.\n"));

  CHECK(hasNoStaticVersion("mfcm140u.dll") && !hasNoStaticVersion("mfc140u.dll") && !hasNoStaticVersion("vcompany.dll"));

  // Microsoft does not let anybody ship the OpenMP runtime of LLVM
  const std::string omp = report({{"libomp140.x86_64.dll", {"x"}}});
  CHECK(has(omp, " Visual Studio installs it, and Microsoft does not allow giving it to users.\n  fix: Build with /openmp instead of /openmp:llvm, and ship vcomp140.dll.\n"));
  CHECK(isDebugRuntime("libomp140d.x86_64.dll") && !isDebugRuntime("libomp140.x86_64.dll"));

  // Java does not put its folders into PATH, and jvm.dll needs a DLL from bin. Tried in advice.ps1.
  CHECK(has(report({{"jvm.dll", {"x"}}}), "\n  fix: Say in your README that users need Java and have to add its folders bin and bin\\server to PATH, and use --allow jvm.dll\n"));

  // the last D3DX may be shipped, the rest of the old DirectX may not
  CHECK(has(report({{"d3dx9_43.dll", {"x"}}}), "\n  fix: Put the copy from the NuGet package Microsoft.DXSDK.D3DX next to app.exe. Or say in your README that users need the DirectX End-User Runtime (June 2010), and use --allow d3dx9_43.dll\n"));
  for (const char* n : {"d3dx9_42.dll", "d3dx10_42.dll", "d3dx11_42.dll", "d3dcompiler_33.dll", "d3dcompiler_42.dll", "d3dcsx_43.dll", "xapofx1_5.dll", "xinput1_3.dll"})
    CHECK(has(report({{n, {"x"}}}), "\n  fix: Say in your README that users need the DirectX End-User Runtime (June 2010), and use --allow " + std::string(n) + "\n"));
  for (const char* n : {"d3dx9d_43.dll", "d3dx10d_43.dll", "d3dx11d_43.dll", "d3dcompiler_32.dll", "d3dcompiler_44.dll", "d3dcompiler_46.dll", "d3dcompiler_5.dll", "d3dcompiler_430.dll", "videodecoder40.dll"}) CHECK(installedBy(n).who.empty());
  for (const char* n : {"d3dx9_43.dll", "d3dx10_43.dll", "d3dx11_43.dll"}) CHECK(installedBy(n).package == "Microsoft.DXSDK.D3DX" && installedBy(n).mayShip);
  for (const char* n : {"nvcuvid.dll", "nvml.dll", "nvofapi.dll", "nvofapi64.dll"}) CHECK(installedBy(n).who == "an NVIDIA graphics driver");
  for (const char* n : {"libgfortran-5.dll", "libquadmath-0.dll", "libssp-0.dll", "libatomic-1.dll"}) CHECK(has(report({{n, {"x"}}}), "\n  fix: Link with -static, or put it next to app.exe"));

  // a DLL of Windows is not for shipping, and a newer Windows does not always have it
  CHECK(has(report({{"directsr.dll", {"x"}}}), "\n  fix: Load it only where Windows has it (/DELAYLOAD in Visual C++), or raise the oldest Windows you support (--windows).\n"));
  CHECK(has(report({{"p2p.dll", {"x"}}}), "\n  fix: Load it only where Windows has it (/DELAYLOAD in Visual C++), or do without it. Windows 11 25H2 does not have it.\n"));
  CHECK(has(report({{"directsr.dll", {"x"}, true}}), "\n  fix: If the program works without it, use --allow directsr.dll. If not, raise the oldest Windows you support (--windows).\n"));
  CHECK(has(report({{"p2p.dll", {"x"}, true}}), "\n  fix: If the program works without it, use --allow p2p.dll. Windows 11 25H2 does not have it.\n"));
  CHECK(has(report({{"directml.dll", {"x"}}}, 17134), " 25H2.\n  fix: Ship the copy from the NuGet package Microsoft.AI.DirectML, or raise the oldest Windows you support (--windows).\n"));
}

// Following each "fix:" to the letter on 205 releases showed that these did not help.
static void adviceThatWorks() {
  const auto text = [](const Package& p) { return textReport(check(p), {}, false); };
  const std::string msvc = " (/MT in Visual C++, crt-static in Rust)";

  // Microsoft's msvcp140.dll for x64 needs vcruntime140_1.dll, and a program that uses the first need not ask for the second
  const std::vector<Dll> cpp{{"msvcp140.dll", {"x"}}, {"vcruntime140.dll", {"x"}}};
  Pack p;
  p.with("app.exe", exe(cpp));
  CHECK(has(text(p), "\n  fix: Either link the runtime into your program" + msvc + ", or put them next to app.exe, together with vcruntime140_1.dll, which msvcp140.dll needs.\n"));
  p.with("vc_redist.x86.exe", exe({}));
  CHECK(has(text(p), ", which msvcp140.dll needs.\n"));
  // a copy that Windows would not find is no help
  p.with("lib/vcruntime140_1.dll", dll({}));
  CHECK(has(text(p), ", which msvcp140.dll needs.\n"));
  Options one;
  one.allowed = {"vcruntime140_1.dll"};
  CHECK(has(textReport(check(p, one), one, false), ", or put them next to app.exe.\n\nallowed: vcruntime140_1.dll\n"));
  p.with("vcruntime140_1.dll", dll({}));
  CHECK(has(text(p), ", or put them next to app.exe.\n"));
  std::vector<Dll> all = cpp;
  all.push_back({"vcruntime140_1.dll", {"x"}});
  CHECK(has(text(Pack().with("app.exe", exe(all))), ", or put them next to app.exe.\n"));
  PeBuilder x86;
  x86.is64 = false, x86.dlls = cpp;
  CHECK(has(text(Pack().with("app.exe", x86.build())), ", or put them next to app.exe.\n"));
  x86.is64 = true, x86.machine = 0xAA64;
  CHECK(has(text(Pack().with("app.exe", x86.build())), ", or put them next to app.exe.\n"));
  CHECK(has(text(Pack().with("app.exe", exe({{"mfc120u.dll", {"x"}}}))), " (/MT), or put it next to app.exe, together with msvcr120.dll, which mfc120u.dll needs.\n"));
  CHECK(has(text(Pack().with("app.exe", exe({{"vcamp140.dll", {"x"}}}))),
            "\n  fix: Put it next to app.exe, together with concrt140.dll, msvcp140.dll, vcruntime140.dll and vcruntime140_1.dll, which vcamp140.dll needs. There is no static version of vcamp140.dll.\n"));

  using Names = std::vector<std::string>;
  CHECK((runtimeNeeds("mfc140deu.dll", 0x8664).empty() && runtimeNeeds("msvcr120.dll", 0x8664).empty() && runtimeNeeds("vcomp140.dll", 0x8664).empty() && runtimeNeeds("vcruntime140.dll", 0x8664).empty()));
  CHECK((runtimeNeeds("atl110.dll", 0x14C).empty() && runtimeNeeds("msvcp90.dll", 0x14C).empty() && runtimeNeeds("vcomp120.dll", 0x14C).empty() && runtimeNeeds("own.dll", 0x14C).empty()));
  CHECK((runtimeNeeds("vccorlib120.dll", 0x14C) == Names{"msvcr120.dll", "msvcp120.dll"} && runtimeNeeds("mfcm100u.dll", 0x14C) == Names{"msvcr100.dll", "mfc100u.dll"} && runtimeNeeds("msvcp110.dll", 0x8664) == Names{"msvcr110.dll"}));
  CHECK((runtimeNeeds("msvcp140_1.dll", 0x8664) == Names{"vcruntime140.dll", "msvcp140.dll"} && runtimeNeeds("msvcp140_2.dll", 0x8664) == Names{"vcruntime140.dll", "msvcp140.dll", "vcruntime140_1.dll"}));
  CHECK((runtimeNeeds("msvcp140_codecvt_ids.dll", 0x8664) == Names{"vcruntime140.dll"} && runtimeNeeds("vcruntime140_threads.dll", 0x8664) == Names{"vcruntime140.dll"}));
  CHECK((runtimeNeeds("concrt140.dll", 0x14C) == Names{"vcruntime140.dll", "msvcp140.dll"} && runtimeNeeds("mfcm140u.dll", 0x8664) == Names{"vcruntime140.dll", "vcruntime140_1.dll", "mfc140u.dll"}));
  CHECK((runtimeNeeds("libwinpthread-1.dll", 0x8664).empty() && runtimeNeeds("libssp-0.dll", 0x8664).empty() && runtimeNeeds("libc++.dll", 0x8664).empty() && runtimeNeeds("libunwind.dll", 0x8664).empty()));
  CHECK((runtimeNeeds("msvcp140.dll", 0x8664) == Names{"vcruntime140.dll", "vcruntime140_1.dll"} && runtimeNeeds("libquadmath-0.dll", 0x8664) == Names{"libgcc_s_seh-1.dll", "libwinpthread-1.dll"}));
  CHECK((runtimeNeeds("libgomp-1.dll", 0x8664) == Names{"libwinpthread-1.dll"} && runtimeNeeds("libgfortran-5.dll", 0x14C) == Names{"libgcc_s_dw2-1.dll", "libquadmath-0.dll", "libwinpthread-1.dll"}));

  // the same for MinGW, as MSYS2 builds these DLLs
  const std::vector<Dll> gcc{{"libstdc++-6.dll", {"x"}}, {"libgcc_s_seh-1.dll", {"x"}}};
  CHECK(has(text(Pack().with("app.exe", exe(gcc))), "\n  fix: Link with -static, or put them next to app.exe, together with libwinpthread-1.dll, which libgcc_s_seh-1.dll needs in MSYS2.\n"));
  x86.is64 = false, x86.machine = 0, x86.dlls = {{"libstdc++-6.dll", {"x"}}};
  CHECK(has(text(Pack().with("app.exe", x86.build())), ", together with libgcc_s_dw2-1.dll and libwinpthread-1.dll, which libstdc++-6.dll needs in MSYS2.\n"));
  CHECK(has(text(Pack().with("app.exe", exe({{"libatomic-1.dll", {"x"}}, {"libstdc++-6.dll", {"x"}}}))), "\n  fix: Link with -static, or put them next to app.exe, together with libgcc_s_seh-1.dll and libwinpthread-1.dll, which these need in MSYS2.\n"));
  // another error already names it
  Pack threads;
  threads.with("app.exe", exe({gcc[0], gcc[1], {"libwinpthread-1.dll", {"x"}}, {"own.dll", {"x"}}})).with("own.dll", dll({{"x", ""}}, gcc));
  CHECK(text(threads).find("together") == std::string::npos && has(text(threads), "\n  fix: Put them next to app.exe. Or link with -static, if you build every file that needs them yourself.\n"));

  // /MT for the program is no use for a DLL that comes finished, such as one of Qt
  Pack qt;
  qt.with("app.exe", exe({{"own.dll", {"x"}}})).with("own.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"x"}}}));
  CHECK(has(text(qt), "\n  fix: Put it next to app.exe. Or link the runtime into own.dll, if you build it yourself" + msvc + ".\n"));
  qt.with("app.exe", exe({{"own.dll", {"x"}}, {"other.dll", {"x"}}, {"vcruntime140.dll", {"x"}}})).with("other.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"x"}}}));
  CHECK(has(text(qt), "\n  fix: Put it next to app.exe. Or link the runtime into every file that needs it, if you build them all yourself" + msvc + ".\n"));
  qt.with("vc_redist.x64.exe", exe({}));
  CHECK(has(text(qt), "\n  fix: Tell users to run it first, or put it next to app.exe.\n"));
  // what a plugin lacks is part of the same error
  Pack later;
  later.with("app.exe", exe({{"vcruntime140.dll", {"x"}}})).with("plugins/a.dll", dll({{"x", ""}}, cpp));
  CHECK(has(text(later), "\n  fix: Put it next to app.exe, together with vcruntime140_1.dll, which msvcp140.dll needs. Or link the runtime into every file that needs it, if you build them all yourself" + msvc +
                             ".\n  also: msvcp140.dll is missing too. It is not needed at the start, but plugins/a.dll needs it.\n"));
  PeBuilder old;
  old.isDll = true, old.exports = {{"x", ""}}, old.dlls = {{"msvcr90.dll", {"x"}}};
  CHECK(has(text(Pack().with("app.exe", exe({{"own.dll", {"x"}}})).with("own.dll", old.build())),
            "\n  fix: Put the folder Microsoft.VC90.CRT that comes with your compiler next to app.exe. A manifest in the program has to name it. Or link the runtime into own.dll, if you build it yourself (/MT).\n"));

  // Windows looks in the folder of the program, and the other one is only used when the program asks for that. Tried in advice.ps1.
  const std::string where = " next to the program and next to plugins/a.dll. How the program loads that file decides in which of the two Windows looks";
  Pack plugin;
  plugin.with("app.exe", exe({})).with("plugins/a.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"x"}}}));
  CHECK(has(text(plugin), "\n  fix: Put it" + where + ". Or link the runtime into plugins/a.dll, if you build it yourself" + msvc + ".\n"));
  // no program here can load this one, and a runtime for x86 next to an x64 program could even be the wrong one for it
  PeBuilder other;
  other.isDll = true, other.is64 = false, other.exports = {{"x", ""}}, other.dlls = {{"vcruntime140.dll", {"x"}}};
  CHECK(has(text(Pack().with("app.exe", exe({})).with("plugins/a.dll", other.build())), "\n  fix: Put it next to plugins/a.dll. Or link"));
  CHECK(has(text(Pack().with("app.exe", exe({})).with("x86/app.exe", PeBuilder(x86).build()).with("plugins/a.dll", other.build())), "\n  fix: Put it next to the program and next to plugins/a.dll. "));
  PeBuilder any;
  any.dotNet = true;
  CHECK(has(text(Pack().with("app.exe", any.build()).with("plugins/a.dll", other.build())), "\n  fix: Put it next to the program and next to plugins/a.dll. "));
  Pack beside;
  beside.with("app.exe", exe({})).with("a.dll", dll({{"x", ""}}, cpp));
  CHECK(has(text(beside), "\n  fix: Put them next to a.dll, together with vcruntime140_1.dll, which msvcp140.dll needs. Or link"));

  // of two copies of a plugin the one that a program here can load is the example
  PeBuilder arm;
  arm.isDll = true, arm.machine = 0xAA64, arm.exports = {{"x", ""}}, arm.dlls = {{"vcruntime140.dll", {"x"}}};
  Pack both;
  both.with("app.exe", exe({})).with("data/arm64/a.dll", arm.build()).with("data/x86_64/a.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"x"}}}));
  CHECK(text(both).starts_with("warning: data/x86_64/a.dll will not work: ") && has(text(both), "\n  same for: data/arm64/a.dll\n"));

  // a finished debug DLL
  Pack debug;
  debug.with("app.exe", exe({})).with("SDL2d.dll", dll({{"x", ""}}, {{"vcruntime140d.dll", {"x"}}}));
  CHECK(has(text(debug), "\n  fix: Ship the Release build of SDL2d.dll, or leave the file out if nothing needs it.\n"));
  debug.with("app.exe", exe({{"SDL2d.dll", {"x"}}}));
  CHECK(has(text(debug), "\n  how: app.exe -> SDL2d.dll -> vcruntime140d.dll\n  fix: Ship the Release build of SDL2d.dll, or leave"));
  debug.with("app.exe", exe({{"SDL2d.dll", {"x"}}, {"vcruntime140d.dll", {"x"}}}));
  CHECK(has(text(debug), "\n  fix: Build the Release configuration and ship that.\n"));

  // the runtime of the compiler can still be too old for a DLL that comes finished
  PeBuilder runtime;
  runtime.isDll = true, runtime.exports = {{"x", ""}}, runtime.version = {14, 29, 30139, 0};
  Pack python;
  python.with("app.exe", exe({{"vcruntime140.dll", {"x"}}}, 41)).with("vcruntime140.dll", runtime.build());
  CHECK(has(text(python), "\n  fix: Replace the runtime DLLs in the package with version 14.40 or later. It is in the folder VC\\Redist of Visual Studio and in the newest Visual C++ Redistributable.\n"));

  runtime.exports = {{"_Mtx_lock", ""}};
  for (const char* n : {"app.exe", "a.dll"}) {
    PeBuilder user;
    user.isDll = n[0] == 'a' && n[1] == '.', user.linkerMinor = 41, user.dlls = {{"msvcp140.dll", {"_Mtx_lock"}}};
    Pack crash;
    crash.with("msvcp140.dll", runtime.build()).with("app.exe", exe({})).with(n, user.build());
    CHECK(only(check(crash)).rule == Rule::mutexCrash && has(text(crash), " will crash: ") && has(text(crash), " in the package with version 14.40 or later. "));
  }

  // the package with the D3DX DLLs has this one as well, and its license names all four
  CHECK(installedBy("d3dcompiler_43.dll").package == "Microsoft.DXSDK.D3DX" && installedBy("d3dcompiler_43.dll").mayShip && installedBy("d3dcompiler_42.dll").package.empty());
}

// Python's setuptools copies these when it installs something. Nobody starts them where they are.
static void launcherTemplates() {
  const auto template_ = exe({{"vcruntime140.dll", {"x"}}});
  Pack p;
  p.with("app.exe", exe({}));
  for (const char* n : {"cli.exe", "cli-32.exe", "cli-64.exe", "cli-arm64.exe", "gui.exe", "gui-32.exe", "gui-64.exe", "gui-arm64.exe"}) p.with("lib/site-packages/setuptools/" + std::string(n), template_);
  const Report r = check(p);
  CHECK(r.findings.empty() && r.exitCode(false) == 0 && r.checked == 1);
  CHECK(has(textReport(r, {}, false), "\n  8 launcher templates of Python's setuptools, which nobody starts from here\n"));
  CHECK(check(Pack().with("app.exe", exe({})).with("setuptools/gui.exe", template_)).notChecked == std::vector<std::string>{"1 launcher template of Python's setuptools, which nobody starts from here"});
  for (const char* n : {"setuptools/clip.exe", "setuptools/sub/cli.exe", "mysetuptools/cli.exe", "setuptools/cli-65.exe", "setuptools/cli.dll"}) CHECK(check(Pack().with("app.exe", exe({})).with(n, template_)).findings.size() == 1);

  // Python up to 3.9 has programs that "setup.py bdist_wininst" puts in front of an installer, one for each compiler
  Pack q;
  q.with("app.exe", exe({}));
  for (const char* n : {"wininst-6.0.exe", "wininst-7.1.exe", "wininst-9.0-amd64.exe"}) q.with("lib/distutils/command/" + std::string(n), exe({{"msvcr71.dll", {"x"}}}));
  CHECK(check(q).findings.empty() && check(q).checked == 1 && check(q).exitCode(true) == 0);
  CHECK(has(textReport(check(q), {}, false), "\n  3 installer templates of Python's distutils, which nobody starts from here\n"));
  for (const char* n : {"setuptools/_distutils/command/WININST-7.1.exe", "Lib/DistUtils/Command/wininst-7.1.exe", "distutils/command/wininst-7.1.exe", "_distutils/command/wininst-7.1.exe"})
    CHECK(check(Pack().with("app.exe", exe({})).with(n, template_)).notChecked == std::vector<std::string>{"1 installer template of Python's distutils, which nobody starts from here"});
  for (const char* n : {"distutils/wininst-7.1.exe", "distutils/command/x/wininst-7.1.exe", "mydistutils/command/wininst-7.1.exe", "distutils/command/wininst.exe", "distutils/command/wininst-7.1.dll"})
    CHECK(check(Pack().with("app.exe", exe({})).with(n, template_)).findings.size() == 1);

  // Visual Studio up to 2015 put this next to a .NET program for its debugger
  PeBuilder host;
  host.dotNet = true, host.dotNetVersion = "v2.0.50727", host.references = {"mscorlib", "Microsoft.VisualStudio.HostingProcess.Utilities.Sync"};
  Pack left;
  left.with("app.exe", exe({})).with("bin/App.VSHOST.exe", host.build());
  CHECK(check(left).findings.empty() && check(left).notChecked == std::vector<std::string>{"1 file of the debugger of Visual Studio, which nobody starts from here"});
  CHECK(!check(Pack().with("app.exe", exe({})).with("App.exe", host.build())).findings.empty());  // the name alone does not settle it, and neither does the reference
  host.references = {"mscorlib", "Other"};
  CHECK(!check(Pack().with("app.exe", exe({})).with("tool.vshost.exe", host.build())).findings.empty());
}

// One folder that a program does not look into is one problem, however many DLLs are in it.
static void otherFolderIsReportedOnce() {
  Pack p;
  p.with("bin/main.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("bin/a.dll", dll({{"x", ""}})).with("bin/b.dll", dll({{"x", ""}})).with("lib/c.dll", dll({{"x", ""}}));
  p.with("tool/tool.exe", exe({{"a.dll", {"x"}}, {"b.dll", {"x"}}, {"c.dll", {"x"}}}));
  const Report r = check(p);
  CHECK(r.findings.size() == 2 && r.errors() == 1);
  const std::string s = textReport(r, {}, false);
  CHECK(s.find("warning: tool/tool.exe may not start: a.dll and b.dll are in another folder\n  why: They are in the package in the folder bin, but Windows does not look there.") != std::string::npos);
  CHECK(s.find("\n  fix: Put copies next to tool/tool.exe, or use --allow a.dll --allow b.dll\n") != std::string::npos);
  CHECK(githubReport(r, {}, false, "x").find("or add a.dll b.dll to allow") != std::string::npos);

  p.with("tool/second.exe", exe({{"a.dll", {"x"}}}));  // and has only one of the two problems
  CHECK(check(p).findings.size() == 3);
}

static void onlyForAnotherProcessor() {
  Pack p;
  p.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}, {"own.dll", {"x"}}}));
  p.with("x86/vcruntime140.dll", dll({{"memcpy", ""}}, {}, false)).with("x86/own.dll", dll({{"x", ""}}, {}, false));
  const std::string s = textReport(check(p), {}, false);
  CHECK(s.find("It belongs to the Visual C++ runtime. The package has it only for x86, and a new Windows does not have it.") != std::string::npos);
  CHECK(s.find("The package has it only for x86, and it is not part of Windows 10 22H2.") != std::string::npos);

  // of two DLLs this has to be true for both
  Pack two;
  two.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}, {"msvcp140.dll", {"x"}}})).with("x86/msvcp140.dll", dll({{"x", ""}}, {}, false));
  CHECK(only(check(two)).has.empty());
  two.with("x86/vcruntime140.dll", dll({{"memcpy", ""}}, {}, false));
  CHECK(only(check(two)).has == "x86");

  // Windows does not have the same DLLs for every processor
  for (auto [machine, name, there] : {std::tuple{0x14C, "msvbvm60.dll", true}, {0x8664, "msvbvm60.dll", false}, {0x8664, "ntvdm64.dll", true}, {0xAA64, "ntvdm64.dll", false}}) {
    PeBuilder b;
    b.is64 = machine != 0x14C, b.machine = uint16_t(machine);
    b.dlls = {{name, {"x"}}};
    CHECK(check(Pack().with("app.exe", b.build())).findings.empty() == there);
  }
}

static void onlySomeWindows() {
  Pack p;
  p.with("app.exe", exe({{"vulkan-1.dll", {"x"}}}));
  CHECK(only(check(p)).rule == Rule::someWindows && !only(check(p)).error);
  Options newer;
  newer.oldestBuild = 26100;
  CHECK(check(p, newer).findings.empty());
}

// "The procedure entry point CreatePseudoConsole could not be located in the dynamic link library KERNEL32.dll"
static void newerFunctions() {
  Options o;
  o.oldestBuild = 17134;
  Pack p;
  p.with("app.exe", exe({{"KERNEL32.dll", {"Sleep", "ResizePseudoConsole", "CreatePseudoConsole"}}}));
  const Finding f = only(check(p, o));
  CHECK(f.rule == Rule::newerWindows && !f.error && f.detail == "CreatePseudoConsole, ResizePseudoConsole" && f.wants == "Windows 10 1803" && f.has == "Windows 10 1809" && f.notKnown.empty());
  // the default is newer, but the oldest Windows is found all the same
  const Report r = check(p);
  CHECK(r.findings.empty() && r.oldest.looked && r.oldest.name == "Windows 10 1809" && r.oldest.lacks == "Windows 10 1803" && r.oldest.dll == "kernel32.dll" && r.oldest.program == "app.exe" && r.oldest.notKnown.empty());

  // nothing is said about a Windows without an image when its neighbours differ
  Pack name;
  name.with("bin/app.exe", exe({{"own.dll", {"run"}}})).with("bin/own.dll", dll({{"run", ""}}, {{"api-ms-win-core-processthreads-l1-1-3.dll", {"SetThreadDescription"}}}));
  o.oldestBuild = 15063;
  CHECK(check(name, o).findings.empty());
  o.oldestBuild = 14393;
  const Finding n = only(check(name, o));
  CHECK(n.wants == "Windows 10 1607" && n.has == "Windows 10 1803" && n.dllUsers.contains("bin/own.dll") && n.chain.size() == 3 && (n.notKnown == std::vector<std::string>{"Windows 10 1703", "Windows 10 1709"}));
  CHECK(check(name, o).oldest.name == "Windows 10 1803" && check(name, o).oldest.notKnown.size() == 2);

  // a whole API set, unless the package has it, because an older Windows looks for that file. Those with ext- may be missing.
  Pack set;
  set.with("app.exe", exe({{"api-ms-win-core-console-l1-2-0.dll", {"GetConsoleTitleW"}}, {"ext-ms-win-ntuser-window-l1-1-0.dll", {"x"}}}));
  CHECK(only(check(set, o)).detail.empty() && only(check(set, o)).dlls[0] == "api-ms-win-core-console-l1-2-0.dll");
  set.with("api-ms-win-core-console-l1-2-0.dll", dll({{"GetConsoleTitleW", ""}}));
  CHECK(check(set, o).findings.empty());

  // a Windows that knows the API set takes its own DLL, and not the copy in the package
  Pack copy;
  copy.with("app.exe", exe({{"api-ms-win-core-processthreads-l1-1-3.dll", {"SetThreadDescription"}}})).with("api-ms-win-core-processthreads-l1-1-3.dll", dll({{"SetThreadDescription", ""}}));
  CHECK(only(check(copy, o)).detail == "SetThreadDescription" && only(check(copy, o)).has == "Windows 10 1803" && check(copy, o).oldest.name == "Windows 10 1803");

  // a DLL that only older versions have than those that are supported
  Options eleven;
  eleven.oldestBuild = 22000;
  const Report gone = check(Pack().with("app.exe", exe({{"idndl.dll", {"x"}}})), eleven);
  CHECK(only(gone).rule == Rule::missingDll && only(gone).error && gone.oldest.looked && gone.oldest.name.empty() && gone.oldest.dll == "idndl.dll");
  CHECK(has(textReport(gone, eleven, false), "oldest Windows: not known. Windows 11 25H2 does not have idndl.dll, which app.exe needs."));

  // a program that asks for it while it runs, a plugin, a copy in the package, and what the user allows
  Pack fine;
  Dll later{"kernel32.dll", {"CreatePseudoConsole"}};
  later.delayed = true;
  fine.with("app.exe", exe({later, {"icu.dll", {"u_init"}}})).with("icu.dll", dll({{"u_init", ""}})).with("plugins/a.dll", dll({{"run", ""}}, {{"kernel32.dll", {"CreatePseudoConsole"}}}));
  CHECK(check(fine, o).findings.empty() && check(fine, o).oldest.name == "Windows 10 1607" && check(fine, o).oldest.lacks.empty());
  o.allowed = {"kernel32.dll"};
  CHECK(check(p, o).findings.empty());

  // no Qt program opens a window without this plugin, which it loads by name
  Pack qt;
  qt.with("a/app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("a/Qt6Gui.dll", dll({{"run", ""}})).with("a/platforms/qwindows.dll", dll({{"plugin", ""}}, {{"uiautomationcore.dll", {"UiaRaiseNotificationEvent"}}, {"own.dll", {"x"}}})).with("a/own.dll", dll({{"x", ""}}));
  qt.with("b/app.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  // another program below has its own, and more than one DLL needs Qt
  Pack two = qt;
  two.with("app.exe", exe({{"Qt6Gui.dll", {"run"}}, {"ui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("ui.dll", dll({{"run", ""}}, {{"Qt6Gui.dll", {"run"}}})).with("plugins/platforms/qwindows.dll", dll({{"plugin", ""}}));
  o.oldestBuild = 14393, o.allowed = {};
  const Finding q = only(check(qt, o));
  CHECK(q.rule == Rule::newerWindows && (q.chain == std::vector<std::string>{"a/app.exe", "a/Qt6Gui.dll", "a/platforms/qwindows.dll", "uiautomationcore.dll"}) && q.programs.size() == 1 && check(qt, o).oldest.name == "Windows 10 1803");
  CHECK(only(check(two, o)).programs == std::set<std::string>{"a/app.exe"});

  // a DLL that came later, but not one that something else installs
  CHECK(check(Pack().with("app.exe", exe({{"icu.dll", {"u_init"}}}))).oldest.name == "Windows 10 1903");
  CHECK(check(Pack().with("app.exe", exe({{"opencl.dll", {"x"}}}))).oldest.lacks.empty());

  // The function came later than its DLL. The line is the same for every --windows, and there is a warning for each of them.
  Pack cameLater;
  cameLater.with("app.exe", exe({{"webauthn.dll", {"WebAuthNCancelCurrentOperation"}}}));
  for (int build : {14393, 17134, 17763, 18362, kDefaultBuild}) {
    o = {}, o.oldestBuild = build;
    const Report w = check(cameLater, o);
    CHECK(w.oldest.name == "Windows 10 1903" && w.oldest.lacks == "Windows 10 1809" && w.oldest.needs == "WebAuthNCancelCurrentOperation");
    CHECK(w.findings.size() == (build == 14393 ? 2u : build < 18362 ? 1u : 0u));
    for (const Finding& one : w.findings) CHECK(one.rule == Rule::someWindows || (one.rule == Rule::newerWindows && one.wants == "Windows 10 1809" && one.has == "Windows 10 1903"));
  }

  // an API set and its function that came together are one problem
  o = {}, o.oldestBuild = 14393;
  CHECK(only(check(Pack().with("app.exe", exe({{"api-ms-win-core-console-l3-2-0.dll", {"GetConsoleWindow"}}})), o)).detail.empty());

  // x64 has this function since 2004, and x86 never got it
  PeBuilder x86;
  x86.is64 = false, x86.dlls = {{"combase.dll", {"WdtpInterfacePointer_UserFree64"}}};
  o = {}, o.oldestBuild = 14393;
  const Report both = check(Pack().with("a.exe", exe({{"combase.dll", {"WdtpInterfacePointer_UserFree64"}}})).with("b.exe", x86.build()), o);
  CHECK(both.findings.size() == 2);
  for (const Finding& one : both.findings) CHECK(one.programs.size() == 1 && one.has == (one.programs.contains("a.exe") ? "Windows 10 2004" : ""));

  // 20H2 lacks this one, and nothing is known about any later version, so it need not be gone
  x86.dlls = {{"wcmapi.dll", {"WcmDeleteAppBasedRoutePolicy"}}};
  o.oldestBuild = 17763;
  const Finding never = only(check(Pack().with("app.exe", x86.build()), o));
  CHECK(never.wants == "Windows 10 1809" && never.has.empty() && never.lastWithout == "Windows 10 20H2");

  // what a file needs that could not be read is not known
  Pack part;
  part.with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", bytes("MZ, cut off"));
  CHECK(part.unread.size() == 1 && !check(part).oldest.looked);
  // nor with --skip, when a program needs the file at start
  o = {}, o.skipped = {"own.dll", "platforms/*"};
  CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);
  CHECK(check(Pack().with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("own.dll", bytes("MZ, cut off")), o).oldest.looked);
  o.skipped.push_back("version.dll");
  CHECK(!check(Pack().with("app.exe", exe({{"version.dll", {"x"}}})).with("version.dll", bytes("MZ, cut off")), o).oldest.looked);
  std::vector<uint8_t> shorter = dll({{"run", ""}}, {{"kernel32.dll", {"Sleep"}}});
  shorter.resize(shorter.size() - 1);
  part = Pack().with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", shorter);
  CHECK(!part.files[1].pe.problems.empty() && check(part, o).unread.empty() && !check(part, o).oldest.looked);
  part = Pack().with("app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("platforms/qwindows.dll", bytes("MZ, cut off"));
  CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);
  part = Pack().with("app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("platforms/qwindows.dll", shorter);
  CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);
  part = Pack().with("app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("own.dll", bytes("MZ, cut off"));
  CHECK(check(part, o).oldest.looked);
  part.with("platforms/qwindows.dll", dll({{"plugin", ""}}, {{"own.dll", {"run"}}}));
  CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);

  // the plugin brings a DLL, and that one needs the file or a newer Windows
  const std::vector<uint8_t> console = dll({{"run", ""}}, {{"kernel32.dll", {"CreatePseudoConsole"}}});
  part = Pack().with("app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("platforms/qwindows.dll", dll({{"plugin", ""}}, {{"font.dll", {"run"}}})).with("font.dll", console);
  CHECK(check(part, o).oldest.name == "Windows 10 1809" && check(part, o).oldest.needs == "CreatePseudoConsole");
  o.oldestBuild = 17134;
  CHECK((only(check(part, o)).chain == std::vector<std::string>{"app.exe", "Qt6Gui.dll", "platforms/qwindows.dll", "font.dll", "kernel32.dll"}));
  o.oldestBuild = kDefaultBuild;
  part = Pack().with("app.exe", exe({{"Qt6Gui.dll", {"run"}}})).with("Qt6Gui.dll", dll({{"run", ""}})).with("platforms/qwindows.dll", dll({{"plugin", ""}}, {{"font.dll", {"run"}}})).with("font.dll", dll({{"run", ""}}, {{"own.dll", {"run"}}})).with("own.dll", bytes("MZ, cut off"));
  CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);

  // Windows has its own copy of a DLL that lies in a folder where the plugin does not look, and a DLL can pass a function on to one of Windows.
  // The program below that imports from the plugin itself shows what is right.
  for (bool imports : {false, true}) {
    std::vector<Dll> uses{{"Qt6Gui.dll", {"run"}}};
    if (imports) uses.push_back({"qwindows.dll", {"run"}});
    part = Pack().with("app.exe", exe(uses)).with("Qt6Gui.dll", dll({{"run", ""}})).with("qwindows.dll", dll({{"run", ""}}, {{"kernel32.dll", {"CreatePseudoConsole"}}})).with("tools/kernel32.dll", dll({{"x", ""}}));
    CHECK(check(part, o).oldest.name == "Windows 10 1809" && check(part, o).oldest.needs == "CreatePseudoConsole");
    part = Pack().with("app.exe", exe(uses)).with("Qt6Gui.dll", dll({{"run", ""}})).with("qwindows.dll", dll({{"run", ""}}, {{"font.dll", {"run"}}})).with("font.dll", dll({{"run", "next.run"}})).with("next.dll", dll({{"run", "kernel32.CreatePseudoConsole"}}));
    CHECK(check(part, o).oldest.name == "Windows 10 1809" && check(part, o).oldest.needs == "CreatePseudoConsole");
    part = Pack().with("app.exe", exe(uses)).with("Qt6Gui.dll", dll({{"run", ""}})).with("qwindows.dll", dll({{"run", ""}}, {{"font.dll", {"run"}}})).with("font.dll", dll({{"run", "own.run"}})).with("own.dll", bytes("MZ, cut off"));
    CHECK(check(part, o).unread.empty() && !check(part, o).oldest.looked);
  }

  // A program can also import from its plugin, or from a DLL that the plugin needs. The order must not matter.
  for (const char* second : {"qwindows.dll", "font.dll"})
    for (bool qtFirst : {true, false}) {
      std::vector<Dll> uses{{"Qt6Gui.dll", {"run"}}, {second, {"run"}}};
      if (!qtFirst) std::swap(uses[0], uses[1]);
      Pack direct;
      direct.with("app.exe", exe(uses)).with("Qt6Gui.dll", dll({{"run", ""}})).with("qwindows.dll", dll({{"run", ""}}, {{"font.dll", {"run"}}})).with("font.dll", dll({{"run", ""}}, {{"gone.dll", {"x"}}}));
      const Finding lacks = only(check(direct));
      CHECK(lacks.error && lacks.rule == Rule::missingDll && lacks.dlls == std::vector<std::string>{"gone.dll"});
    }

  // nor when the check stops later, at the .NET files
  PeBuilder net;
  net.dotNet = true, net.references = {"mscorlib"};
  for (int i = 0; i < 50; i++) net.references.push_back("lib" + std::to_string(i));
  part = Pack().with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("net.exe", net.build());
  CHECK(check(part).oldest.looked);
  for (o = {}, o.maxSteps = 0; o.maxSteps < 1000; o.maxSteps += 10) {
    const Report stopped = check(part, o);
    CHECK(!stopped.oldest.looked || stopped.unread.empty());
  }

  // nor when an API set is needed that the list does not have. The ones that begin with ext- can be missing by design.
  for (const std::string unknown : {"api-ms-win-made-up-l1-1-0.dll", "ext-ms-win-made-up-l1-1-0.dll"}) {
    const bool optional = unknown[0] == 'e';
    const auto needs = exe({{unknown, {"x"}}}), plugin = dll({{"x", ""}}, {{unknown, {"x"}}});
    CHECK(check(Pack().with("app.exe", needs)).oldest.looked == optional);
    CHECK(check(Pack().with("app.exe", needs).with(unknown, dll({{"x", ""}}))).oldest.looked);
    CHECK(check(Pack().with("app.exe", exe({{unknown, {"x"}, true}}))).oldest.looked);
    CHECK(check(Pack().with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("own.dll", plugin)).oldest.looked);
    CHECK(check(Pack().with("app.exe", exe({{"qt6gui.dll", {"x"}}})).with("qt6gui.dll", dll({{"x", ""}})).with("platforms/qwindows.dll", plugin)).oldest.looked == optional);
    o = {}, o.allowed = {unknown};
    CHECK(check(Pack().with("app.exe", needs), o).oldest.looked);
  }

  // no list for arm64, and data with another ending is not a program that has to start
  PeBuilder arm;
  arm.machine = 0xAA64, arm.dlls = {{"kernel32.dll", {"CreatePseudoConsole"}}};
  o = {}, o.oldestBuild = 14393;
  CHECK(check(Pack().with("app.exe", arm.build()), o).findings.empty() && !check(Pack().with("app.exe", arm.build())).oldest.looked);
  CHECK(!check(Pack().with("370.bin", exe({{"kernel32.dll", {"CreatePseudoConsole"}}, {"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}))).oldest.looked);
}

static void olderRuntime() {
  PeBuilder runtime;
  runtime.isDll = true;
  runtime.exports = {{"memcpy", ""}};
  runtime.version = {14, 36, 32532, 0};
  Pack p;
  p.with("vcruntime140.dll", runtime.build());
  p.with("old.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, 36));
  p.with("lld.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, 0));
  CHECK(check(p).findings.empty());
  p.with("new.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, 44));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::olderRuntime && !f.error && f.detail == "14.36 but 14.44" && f.neededBy.size() == 1);

  // the newest of several counts, and the first that is as new is the example
  for (auto [a, b, c, example] : {std::tuple{40, 44, 42, "b.exe"}, {44, 44, 40, "a.exe"}, {38, 40, 44, "c.exe"}}) {
    Pack several;
    several.with("vcruntime140.dll", runtime.build()).with("msvcp140.dll", runtime.build());
    for (auto [name, minor] : {std::pair{"a.exe", a}, {"b.exe", b}, {"c.exe", c}}) several.with(name, exe({{"vcruntime140.dll", {"memcpy"}}, {"msvcp140.dll", {"memcpy"}}}, minor));
    const Finding n = only(check(several));
    CHECK(n.detail == "14.36 but 14.44" && (n.chain == std::vector<std::string>{example, "vcruntime140.dll"}) && n.dlls.size() == 2 && n.neededBy.size() == 3);
  }
  PeBuilder unknown = runtime;  // nothing is said about a version that does not exist yet
  unknown.version = {15, 0, 1, 0};
  Pack future;
  future.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, 44)).with("vcruntime140.dll", unknown.build());
  CHECK(check(future).findings.empty());

  // Visual Studio does not renew the runtime every time. 17.7 brings toolset 14.37 and runtime 14.36.
  for (auto [version, toolset, old] : {std::tuple{36, 37, false}, {38, 39, false}, {40, 41, false}, {42, 43, false}, {38, 41, true}, {40, 42, true}, {42, 44, true}, {50, 51, true}}) {
    PeBuilder shipped = runtime;
    shipped.version = {14, uint16_t(version), 1, 0};
    Pack s;
    s.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, toolset)).with("vcruntime140.dll", shipped.build());
    CHECK(check(s).findings.size() == (old ? 1 : 0));
  }

  // the version of any other DLL says nothing
  Pack other;
  other.with("app.exe", exe({{"own.dll", {"memcpy"}}}, 44)).with("own.dll", runtime.build());
  CHECK(check(other).findings.empty());

  // a plugin elsewhere need not be loaded by the program next to this runtime
  Pack q;
  q.with("tool/tool.exe", exe({{"vcruntime140.dll", {"memcpy"}}}, 36)).with("tool/vcruntime140.dll", runtime.build());
  q.with("plugin.dll", dll({}, {{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(check(q).findings.empty());
}

// Built with toolset 14.40 or later, a std::mutex cannot be locked by runtimes up to 14.37.
static void mutexNeedsANewerRuntime() {
  auto runtime = [](uint16_t minor) {
    PeBuilder b;
    b.isDll = true;
    b.exports = {{"_Mtx_lock", ""}, {"_Mtx_init_in_situ", ""}};
    b.version = {14, minor, 1, 0};
    return b.build();
  };
  auto finding = [&](uint16_t minor, int linker, std::vector<std::string> functions) {
    Pack p;
    p.with("app.exe", exe({{"msvcp140.dll", std::move(functions)}}, linker)).with("msvcp140.dll", runtime(minor));
    return only(check(p));
  };
  const Finding crash = finding(34, 40, {"_Mtx_lock"});
  CHECK(crash.rule == Rule::mutexCrash && crash.error && crash.detail == "14.34");
  CHECK(finding(37, 40, {"_Mtx_lock"}).rule == Rule::mutexCrash);
  CHECK(finding(38, 40, {"_Mtx_lock"}).rule == Rule::olderRuntime);
  CHECK(finding(34, 38, {"_Mtx_lock"}).rule == Rule::olderRuntime);                       // old kind of mutex
  CHECK(finding(34, 39, {"_Mtx_lock"}).rule == Rule::olderRuntime);
  CHECK(finding(34, 44, {}).rule == Rule::olderRuntime);                                  // no mutex
  CHECK(finding(34, 44, {"_Mtx_lock", "_Mtx_init_in_situ"}).rule == Rule::olderRuntime);  // asked for the old kind

  // the first of several is the example
  Pack several;
  for (const char* name : {"a.exe", "b.exe"}) several.with(name, exe({{"msvcp140.dll", {"_Mtx_lock"}}}, 44));
  several.with("msvcp140.dll", runtime(34));
  CHECK((only(check(several)).chain == std::vector<std::string>{"a.exe", "msvcp140.dll"}) && only(check(several)).neededBy.size() == 2);

  // a plugin takes the runtime down too, but not at start
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("plugin.dll", dll({}, {{"msvcp140.dll", {"_Mtx_lock"}}})).with("msvcp140.dll", runtime(34));
  CHECK(only(check(p)).rule == Rule::mutexCrash && !only(check(p)).error);
}

static void privateAssembly() {
  PeBuilder b;
  b.dlls = {{"msvcr90.dll", {"x"}}};
  b.manifest = "<assembly><dependency><dependentAssembly><assemblyIdentity type='win32' name='Microsoft.VC90.CRT' version='9.0.21022.8'/></dependentAssembly></dependency></assembly>";
  Pack p;
  p.with("app.exe", b.build());
  // Windows may have its own copy of this one, for programs with such a manifest
  CHECK(only(check(p)).rule == Rule::sideBySide && !only(check(p)).error);
  Pack without;
  without.with("app.exe", exe({{"msvcr90.dll", {"x"}}}));
  CHECK(only(check(without)).rule == Rule::missingRuntime && only(check(without)).error);
  Pack mixed;  // the part of the same assembly that C++ programs with .NET need
  PeBuilder n = b;
  n.dlls = {{"msvcm90.dll", {"x"}}, {"msvcr90.dll", {"x"}}};
  mixed.with("app.exe", n.build());
  CHECK(only(check(mixed)).rule == Rule::sideBySide && !only(check(mixed)).error);
  Pack mfc;  // but not of MFC
  PeBuilder m = b;
  m.dlls = {{"mfc90u.dll", {"x"}}};
  mfc.with("app.exe", m.build());
  CHECK(only(check(mfc)).rule == Rule::missingRuntime && only(check(mfc)).error);
  p.with("Microsoft.VC90.CRT/msvcr90.dll", dll({{"x", ""}}));
  CHECK(check(p).findings.empty());

  // the manifest of the program counts for its DLLs, and a DLL can have one of its own
  for (bool program : {true, false}) {
    PeBuilder one, own;
    one.dlls = {{"own.dll", {"run"}}};
    own.isDll = true, own.exports = {{"run", ""}}, own.dlls = b.dlls;
    (program ? one : own).manifest = b.manifest;
    Pack q;
    q.with("app.exe", one.build()).with("own.dll", own.build());
    CHECK(only(check(q)).rule == Rule::sideBySide && !only(check(q)).error);
  }

  // the name can stand anywhere, and what is damaged before it does not matter
  const std::string start = "<dependentAssembly><assemblyIdentity type='win32'", end = "/></dependentAssembly>";
  for (const std::string name : {" name='My.Files'", "\tname=\"My.Files\"", "\nname='My.Files'", "\rname='My.Files'"})
    for (const std::string& before : {std::string(), start + end, start + " name=''" + end, start + " name=My.Files" + end, start + " name='My.Files" + end, std::string("<dependentAssembly name=</dependentAssembly>")}) {
      PeBuilder app;
      app.dlls = {{"own.dll", {"run"}}};
      app.manifest = "<assembly>" + before + start + name + end + "</assembly>";
      for (const char* folder : {"", "bin/"}) {
        Pack q;
        q.with(folder + std::string("app.exe"), app.build()).with(folder + std::string("my.files/own.dll"), dll({{"run", ""}}));
        CHECK(check(q).findings.empty());
      }
      app.manifest = "<assembly>" + before + "</assembly>";
      Pack alone;
      alone.with("app.exe", app.build()).with("my.files/own.dll", dll({{"run", ""}}));
      CHECK(only(check(alone)).rule == Rule::otherFolder);
    }

  Pack lines;  // the same manifest with a line for each attribute
  b.manifest = "<assembly><dependency><dependentAssembly><assemblyIdentity\n\ttype='win32'\n\tname='Microsoft.VC90.CRT'/></dependentAssembly></dependency></assembly>";
  lines.with("app.exe", b.build()).with("Microsoft.VC90.CRT/msvcr90.dll", dll({{"x", ""}}));
  CHECK(check(lines).findings.empty());
}

// Windows reads app.exe.manifest when the exe has no manifest of its own.
static void manifestNextToTheProgram() {
  const std::vector<uint8_t> manifest = bytes("<assembly><dependency><dependentAssembly><assemblyIdentity type='win32' name='Microsoft.VC90.CRT'/></dependentAssembly></dependency></assembly>");
  Pack p;
  p.with("bin/App.exe", exe({{"msvcr90.dll", {"x"}}})).with("bin/App.exe.Manifest", manifest);
  CHECK(only(check(p)).rule == Rule::sideBySide && !only(check(p)).error);
  p.with("bin/microsoft.vc90.crt/msvcr90.dll", dll({{"x", ""}}));
  CHECK(check(p).findings.empty());

  PeBuilder own;
  own.dlls = {{"msvcr90.dll", {"x"}}};
  own.manifest = "<assembly/>";
  Pack q;
  q.with("app.exe", own.build()).with("app.exe.manifest", manifest).with("other.exe.manifest", manifest);
  CHECK(only(check(q)).rule == Rule::missingRuntime && only(check(q)).error);
}

// The small exe at the top of an Unreal package looks for the runtime and offers to run this installer.
static void aProgramThatRunsTheInstaller() {
  const std::string path = "Engine\\Extras\\Redist\\en-us\\";
  auto launcher = [](const std::string& text, bool wide) {
    std::vector<uint8_t> f = exe({{"kernel32.dll", {"Sleep"}}});
    for (char c : text + '\0') {
      f.push_back(uint8_t(c));
      if (wide) f.push_back(0);
    }
    return f;
  };
  const std::vector<uint8_t> game = exe({{"vcruntime140.dll", {"memcpy"}}});
  PeBuilder setup;  // Epic's own installer has a version number that says nothing about the runtime
  setup.version = {1, 0, 14, 0};
  for (const char* name : {"vc_redist.x64.exe", "UEPrereqSetup_x64.exe", "UE4PrereqSetup_x64.exe"}) {
    const std::vector<uint8_t> installer = name[0] == 'v' ? exe({}) : setup.build();
    Pack p;
    p.with("Game/Game/Binaries/Win64/Game-Win64-Shipping.exe", game).with("Game/Engine/Extras/Redist/en-us/" + std::string(name), installer);
    CHECK(only(check(p)).rule == Rule::missingRuntime && !only(check(p)).error);
    p.with("Game/Game.exe", launcher(path + name, true));
    const Report r = check(p);
    CHECK(r.findings.empty() && r.exitCode(true) == 0 && r.notChecked.size() == 1);
    CHECK(!r.notChecked.empty() && r.notChecked[0].find("Game/Game.exe") != std::string::npos && r.notChecked[0].find(name) != std::string::npos);
  }

  // Unreal Engine has an installer that brings parts of the old DirectX as well, and Visual C++ for x86
  // Unreal Engine 5.6 can put two installers there. What counts is the one that the small exe at the top names.
  for (const std::string named : {"", "UEPrereqSetup_x64.exe", "vc_redist.x64.exe", "vc_redist.arm64.exe"}) {
    Pack two;
    two.with("Game.exe", launcher(named, true)).with("Game/Binaries/Win64/Game.exe", exe({{"vcruntime140.dll", {"memcpy"}}}));
    for (const char* name : {"UEPrereqSetup_x64.exe", "vc_redist.arm64.exe", "vc_redist.x64.exe"}) two.with("Engine/Extras/Redist/en-us/" + std::string(name), exe({{"kernel32.dll", {"Sleep"}}}));
    const Report r = check(two);
    if (named.ends_with("x64.exe"))
      CHECK(r.findings.empty() && has(textReport(r, {}, false), "/" + named));
    else
      CHECK(!only(r).error && only(r).detail == "Engine/Extras/Redist/en-us/UEPrereqSetup_x64.exe");
  }
  for (const std::string setupName : {"UE4PrereqSetup_x64.exe", "UEPrereqSetup_x64.exe"}) {
    const std::string at = "Game/Engine/Extras/Redist/en-us/";
    const char* const dlls[] = {"D3DCOMPILER_43.dll", "XINPUT1_3.dll", "X3DAudio1_7.dll", "XAPOFX1_5.dll", "XAudio2_7.dll", "d3dx9_43.dll", "d3dx10_43.dll", "d3dx11_43.dll", "d3dcsx_43.dll"};
    for (const char* dll : dlls) {
      Pack p;
      p.with("Game/Game/Binaries/Win64/Game.exe", exe({{dll, {"x"}}})).with(at + setupName, setup.build());
      CHECK(only(check(p)).rule == Rule::missingDll && only(check(p)).error);  // nothing starts it
      p.with("Game/Game.exe", launcher(path + setupName, true));
      const Report r = check(p);
      CHECK(r.findings.empty() && r.notChecked.size() == 1 && r.notChecked[0] == "whether users get the old DirectX. The package only has its installer, " + at + setupName + ", and Game/Game.exe names that file and probably runs it");
      Pack other;
      other.with("Game/Game/Binaries/Win64/Game.exe", exe({{dll, {"x"}}})).with(at + "vc_redist.x64.exe", exe({})).with("Game/Game.exe", launcher(path + "vc_redist.x64.exe", true));
      CHECK(only(check(other)).rule == Rule::missingDll);
    }
    Pack p;
    PeBuilder x86;
    x86.is64 = false, x86.dlls = {{"vcruntime140.dll", {"memcpy"}}, {"xinput1_3.dll", {"x"}}, {"xinput1_2.dll", {"x"}}};
    p.with("Game/Game/Binaries/Win32/Game.exe", x86.build()).with(at + setupName, setup.build()).with("Game/Game.exe", launcher(path + setupName, true));
    const Report r = check(p);
    CHECK(only(r).dlls == std::vector<std::string>{"xinput1_2.dll"} && r.notChecked.size() == 1 && r.notChecked[0].starts_with("whether users get the Visual C++ runtime and the old DirectX. The package only has their installer, "));
  }

  // the name alone, as in a .NET launcher that puts the path together, or in a script language
  for (bool wide : {true, false}) {
    Pack p;
    p.with("app.exe", game).with("setup/VC_redist.x64.exe", exe({})).with("start.exe", launcher("vc_redist.x64.exe", wide));
    CHECK(check(p).findings.empty());
  }

  // none of these runs the installer that is in the package
  for (const std::string& text : {path + "vc_redist.x64.exe", std::string("https://aka.ms/vs/17/release/vc_redist.x64.exe"), std::string("vc_redist.x86.exe"), std::string("vc_redist.x64")}) {
    Pack p;
    p.with("app.exe", game).with("setup/vc_redist.x64.exe", exe({})).with("start.exe", launcher(text, true));
    CHECK(only(check(p)).rule == Rule::missingRuntime);
  }
  Pack late;  // this one needs the runtime itself, so it never gets to run the installer
  std::vector<uint8_t> needs = game;
  for (char c : std::string("vc_redist.x64.exe") + '\0') needs.push_back(uint8_t(c));
  late.with("app.exe", needs).with("vc_redist.x64.exe", exe({}));
  CHECK(only(check(late)).rule == Rule::missingRuntime);
  Pack itself;  // Microsoft's installers know their own name
  itself.with("app.exe", game).with("vc_redist.x64.exe", launcher("vc_redist.x64.exe", true)).with("vc_redist.x86.exe", launcher("vc_redist.x64.exe", true));
  CHECK(only(check(itself)).rule == Rule::missingRuntime);
  // and the installer has to be there
  Pack gone;
  gone.with("app.exe", game).with("start.exe", launcher(path + "vc_redist.x64.exe", true));
  CHECK(only(check(gone)).error);
}

// The program needs one DLL that the installer brings, and a plugin needs another one.
static void installerForAPlugin() {
  Pack p;
  p.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}})).with("vc_redist.x64.exe", exe({}));
  p.with("plugins/a.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}, {"msvcp140.dll", {"x"}}}));
  const std::string s = textReport(check(p), {}, false);
  CHECK(s.starts_with("warning: app.exe may not start: vcruntime140.dll is only there after vc_redist.x64.exe has run\n"));
  CHECK(only(check(p)).later.size() == 1 && s.find("\n  also: msvcp140.dll ") != std::string::npos && s.find("plugins/a.dll needs it") != std::string::npos);
}

// Some packages carry API set files for old Windows versions. Windows 10 does not load them.
static void apiSetFilesAreIgnored() {
  Pack p;
  p.with("app.exe", exe({{"api-ms-win-core-synch-l1-1-0.dll", {"OpenProcess"}}, {"api-ms-win-made-up-l1-1-0.dll", {"x"}}}));
  p.with("api-ms-win-core-synch-l1-1-0.dll", dll({{"Sleep", ""}}));
  const Report r = check(p);
  CHECK(r.findings.empty());
  CHECK(r.notChecked.size() == 1 && r.notChecked[0].find("made-up") != std::string::npos);

  // two sets do not begin with api-ms-win-
  Pack print;
  print.with("app.exe", exe({{"api-ms-onecoreuap-print-render-l1-1-0.dll", {"x"}}}));
  CHECK(check(print).findings.empty() && check(print).notChecked.empty());
}

static void unreadableIsNotClean() {
  std::vector<uint8_t> cut = exe({{"kernel32.dll", {"Sleep"}}, {"user32.dll", {"MessageBoxA"}}});
  cut.resize(cut.size() - 24);
  Pack p;
  p.with("good.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  p.with("cut.exe", cut);
  const Report r = check(p);
  CHECK(r.errors() == 0 && !r.unread.empty() && r.exitCode(false) == 2);
  CHECK(textReport(r, {}, false).find("cut.exe") != std::string::npos);
  CHECK(check(Package{}).exitCode(false) == 2 && !check(Package{}).onlyDotNetDlls);  // nothing to check

  // a file that cannot be read is in the package all the same, so nobody says that it is missing
  const std::string damaged = "the zip file is damaged there";
  Pack q;
  q.with("bin/app.exe", exe({{"Qt6Core.dll", {"x"}}, {"Qt6Gui.dll", {"x"}}}));
  CHECK(only(check(q)).dlls.size() == 2);
  q.unread = {{"bin/Qt6Core.dll", damaged}, {"bin/Qt6Gui.dll", damaged}};
  CHECK(check(q).findings.empty() && check(q).unread.size() == 2 && check(q).exitCode(false) == 2);
  Options leave;
  leave.skipped = {"*/Qt6*"};
  CHECK(check(q, leave).findings.empty() && check(q, leave).exitCode(false) == 0);

  Pack plugin;
  plugin.with("bin/app.exe", exe({{"Qt6Gui.dll", {"x"}}})).with("bin/Qt6Gui.dll", dll({{"x", ""}}));
  CHECK(only(check(plugin)).rule == Rule::qtPlugin);
  plugin.unread = {{"bin/platforms/qwindows.dll", damaged}};
  CHECK(check(plugin).findings.empty());

  // with its only program damaged this is still no library
  Pack program;
  program.with("bin/own.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(only(check(program)).error);
  program.unread = {{"bin/app.exe", damaged}};
  CHECK(!only(check(program)).error);
  program.unread = {{"bin/vc_redist.x64.exe", damaged}, {"bin/other.dll", damaged}};  // but these are no programs of it
  CHECK(only(check(program)).error);

  // a damaged file next to the program, and a good one where Windows does not look
  for (const bool x86 : {false, true}) {
    Pack two;
    two.with("bin/app.exe", exe({{"own.dll", {"x"}}})).with(x86 ? "bin/x86/own.dll" : "old/own.dll", dll({{"x", ""}}, {}, !x86));
    CHECK(check(two).findings.size() == 1);
    two.unread = {{"bin/own.dll", damaged}};
    CHECK(check(two).findings.empty());
  }
  // the other way round the good one counts as before
  Pack good;
  good.with("bin/app.exe", exe({{"own.dll", {"x"}}})).with("bin/own.dll", dll({{"x", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  good.unread = {{"old/own.dll", damaged}};
  CHECK(only(check(good)).rule == Rule::missingRuntime && only(check(good)).error);
  // with only a part of a file unread, the rest is known
  good.unread = {{"bin/own.dll", "its export table cannot be read"}};
  CHECK(only(check(good)).rule == Rule::missingRuntime && only(check(good)).error);
  Pack part;
  part.with("app.exe", exe({{"own.dll", {"x"}}})).with("lib/own.dll", dll({{"x", ""}})).unread = {{"lib/own.dll", "its export table cannot be read"}};
  CHECK(only(check(part)).rule == Rule::otherFolder);

  // what a runtime DLL needs is not named when it is there, and data can be read without it
  Pack together;
  together.with("app.exe", exe({{"msvcp140.dll", {"x"}}}));
  CHECK(only(check(together)).together.contains("vcruntime140_1.dll"));
  together.unread = {{"vcruntime140_1.dll", damaged}};
  CHECK(!only(check(together)).together.contains("vcruntime140_1.dll"));
  Pack icons;
  icons.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("icons.dll", dll({}, {{"vcruntime140.dll", {"memset"}}}));
  CHECK(check(icons).notChecked.size() == 1);
  icons.unread = {{"vcruntime140.dll", damaged}};
  CHECK(check(icons).notChecked.empty());

  PeBuilder framework, library;
  framework.dotNet = library.dotNet = library.isDll = true;
  framework.references = {"mscorlib", "Own"}, library.references = {"mscorlib", "Far"};
  Pack net;
  net.with("App.exe", framework.build());
  CHECK(only(check(net)).rule == Rule::dotNetReference);
  net.unread = {{"Own.dll", damaged}};
  CHECK(check(net).findings.empty());
  net.unread = {{"Own.exe", damaged}};
  CHECK(check(net).findings.empty());
  net.with("Own.dll", library.build()).unread = {{"Far.dll", damaged}};
  CHECK(check(net).notChecked.size() == 1);
}

static void otherKindsAreNamed() {
  PeBuilder arm, driver, net;
  arm.machine = 0x1C4;  // 32-bit, no Windows starts these any more
  driver.subsystem = 1;
  driver.dlls = {{"ntoskrnl.exe", {"x"}}};
  net.dotNet = true;
  net.isDll = true;
  for (int subsystem : {2, 3, 9, 14}) {  // 9 and 14 are for other Windows systems
    PeBuilder normal;
    normal.subsystem = uint16_t(subsystem);
    CHECK(check(Pack().with("a.exe", normal.build())).checked == 1);
  }
  for (int subsystem : {1, 10, 11, 12, 13}) {
    driver.subsystem = uint16_t(subsystem);
    CHECK(check(Pack().with("a.efi", driver.build())).checked == 0);
  }
  Pack p;
  p.with("arm.exe", arm.build()).with("a.sys", driver.build()).with("net.dll", net.build());
  const Report r = check(p);
  CHECK(r.findings.empty() && r.checked == 0 && r.notChecked.size() == 3 && r.exitCode(false) == 2);

  // C++/CLI and code that was compiled in advance call native DLLs as well
  PeBuilder early = net;
  early.mixed = true;
  Pack both;
  both.with("net.dll", net.build()).with("early.dll", early.build());
  CHECK(check(both).checked == 1 && check(both).notChecked == std::vector<std::string>{"2 .NET files: rscleanpc does not look at the native DLLs they call"});

  // plugins for a .NET program that is not here
  Pack plugins;
  plugins.with("net.dll", net.build());
  const std::string s = textReport(check(plugins), {}, false);
  CHECK(check(plugins).exitCode(false) == 2 && s.ends_with("nothing was checked: what a .NET DLL needs depends on the program that loads it, and there is no program here\n"));
  CHECK(textReport(r, {}, false).ends_with("nothing was checked: no x86, x64 or arm64 program or DLL could be read\n"));
}

static void arm64Programs() {
  auto arm = [](std::vector<Dll> dlls, std::vector<PeBuilder::Exported> exports = {}) {
    PeBuilder b;
    b.machine = 0xAA64;
    b.isDll = !exports.empty();
    b.exports = std::move(exports);
    b.dlls = std::move(dlls);
    return b.build();
  };
  Pack p;
  p.with("app.exe", arm({{"KERNEL32.dll", {"Sleep"}}, {"d3d12.dll", {"#101"}}, {"VCRUNTIME140.dll", {"memcpy"}}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::missingRuntime && f.error && f.dlls[0] == "vcruntime140.dll");
  CHECK(check(p).checked == 1 && check(p).notChecked.empty());

  // the installer for the right processor
  p.with("vc_redist.x64.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  CHECK(only(check(p)).error);
  p.with("vc_redist.arm64.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  CHECK(!only(check(p)).error);

  Pack wrong;
  wrong.with("app.exe", arm({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}));
  CHECK(only(check(wrong)).rule == Rule::wrongProcessor && only(check(wrong)).error && only(check(wrong)).wants == "arm64");
  Pack right;
  right.with("app.exe", arm({{"own.dll", {"run"}}})).with("own.dll", arm({}, {{"run", ""}}));
  CHECK(check(right).findings.empty() && check(right).exitCode(false) == 0);

  // Microsoft's runtime for arm64 has such a pair. The first one looks like x64, and the second is for both.
  for (int hybrid = 0; hybrid < 4; hybrid++) {
    PeBuilder one, both;
    one.isDll = both.isDll = true;
    one.hybrid = hybrid & 1, both.hybrid = hybrid & 2;
    one.dlls = {{"VCRUNTIME140.dll", {"memcpy"}}};
    one.exports = {{"__CxxFrameHandler4", ""}};
    both.machine = 0xAA64;
    both.exports = {{"memcpy", ""}};
    Pack runtime;
    runtime.with("app.exe", arm({{"VCRUNTIME140.dll", {"memcpy"}}})).with("vcruntime140.dll", both.build()).with("vcruntime140_1.dll", one.build());
    CHECK(check(runtime).findings.empty() == (hybrid == 3));
  }
}

// Tools that add exports to a .NET DLL can leave a wrong place for the version block. Windows loads the DLL all the same.
static void damagedVersionBlock() {
  PeBuilder b;
  b.isDll = true;
  b.version = {14, 44, 1, 2};
  b.exports = {{"run", ""}};
  std::vector<uint8_t> f = b.build();
  const std::vector<uint8_t> signature = {0xBD, 0x04, 0xEF, 0xFE};
  *std::search(f.begin(), f.end(), signature.begin(), signature.end()) = 0;
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("loader.dll", f);
  CHECK(check(p).unread.empty() && check(p).exitCode(false) == 0);
  p.with("vcruntime140.dll", f);  // here the version matters
  CHECK(check(p).unread.size() == 1 && check(p).unread[0].path == "vcruntime140.dll");
}

static void normalDelayLoads() {
  Pack p;
  p.with("addon.node", dll({{"run", ""}}, {{"node.exe", {"napi_create"}, true}}));
  CHECK(check(p).findings.empty());

  Pack r;
  r.with("app.exe", exe({{"msvcp140.dll", {"x"}}})).with("msvcp140.dll", dll({{"x", ""}}, {{"concrt140.dll", {"y"}, true}}));
  CHECK(check(r).findings.empty());

  // any other DLL that is loaded later is worth a warning, also when it belongs to the runtime or is needed by it
  Pack both;
  both.with("app.exe", exe({{"msvcp140.dll", {"x"}}, {"own.dll", {"x"}}})).with("msvcp140.dll", dll({{"x", ""}}, {{"gone.dll", {"y"}, true}})).with("own.dll", dll({{"x", ""}}, {{"concrt140.dll", {"y"}, true}}));
  CHECK(check(both).findings.size() == 2 && !check(both).errors());

  // Windows always takes its own copy of this one
  Pack own;
  own.with("app.exe", exe({{"ucrtbase.dll", {"new"}}})).with("ucrtbase.dll", dll({{"old", ""}}));
  CHECK(check(own).findings.empty());
}

// The files of an old game in the data folder of a web version, for example. Nobody starts those by a double click.
static void aProgramWithAnotherName() {
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("data/370.bin", exe({{"gone.dll", {"x"}}, {"vcruntime140.dll", {"memcpy"}}}));
  Report r = check(p);
  CHECK(r.findings.size() == 2 && r.errors() == 0 && r.exitCode(false) == 0 && r.exitCode(true) == 1);
  p.with("saver.scr", exe({{"gone.dll", {"x"}}}));
  r = check(p);
  CHECK(r.errors() == 1 && r.findings[0].dlls[0] == "gone.dll" && r.findings[0].chain[0] == "saver.scr");
}

// Users may have the DLL, but Windows takes the copy in the package, with everything that it needs itself.
static void allowedAndInThePackage() {
  // a program that cannot be read is still one, whatever its ending
  for (const std::string name : {"b/tool.exe", "b/tool.scr", "b/tool.com"}) {
    Pack beside;
    beside.with("a/app.exe", exe({{"own.dll", {"run"}}})).with("b/own.dll", dll({{"run", ""}}));
    std::vector<uint8_t> cut = exe({});
    cut.resize(300);
    beside.with(name, cut);
    CHECK(!only(check(beside)).error && check(beside).exitCode(false) == 2);
  }

  Options o;
  o.allowed = {"own.dll"};
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}, {"kernel32.dll", {"CreatePseudoConsole"}}}));
  Report r = check(p, o);
  CHECK(only(r).rule == Rule::missingRuntime && only(r).error && r.exitCode(false) == 1 && r.oldest.name == "Windows 10 1809");
  CHECK(has(textReport(r, o, false), "allowed: own.dll (had no effect)\n"));

  // a function that the copy passes on, and one that it lacks. Only the second one is about the DLL itself.
  Pack passed;
  passed.with("app.exe", exe({{"own.dll", {"run", "gone"}}})).with("own.dll", dll({{"run", "more.run"}}));
  r = check(passed, o);
  CHECK(only(r).dlls == std::vector<std::string>{"more.dll"} && only(r).error && r.allowed == o.allowed);

  // in another folder it can be the one of the users, and the program that has it next to it still needs all of it
  Pack two = p;
  two.with("tools/tool.exe", exe({{"own.dll", {"run"}}}));
  CHECK(check(two).findings.size() == 2);
  r = check(two, o);
  CHECK(only(r).rule == Rule::missingRuntime && only(r).error && only(r).programs == std::set<std::string>{"app.exe"} && r.allowed == o.allowed);

  // a debug DLL and an old runtime are allowed as before, but not what they lack
  o.allowed = {"vcruntime140d.dll"};
  Pack debug;
  debug.with("app.exe", exe({{"vcruntime140d.dll", {"x"}}})).with("vcruntime140d.dll", dll({{"x", ""}}, {{"ucrtbased.dll", {"x"}}}));
  r = check(debug, o);
  CHECK(only(r).dlls == std::vector<std::string>{"ucrtbased.dll"} && only(r).error && r.allowed == o.allowed);
  PeBuilder runtime;
  runtime.isDll = true, runtime.exports = {{"_Mtx_lock", ""}}, runtime.version = {14, 34, 1, 0};
  o.allowed = {"msvcp140.dll"};
  Pack old;
  old.with("app.exe", exe({{"msvcp140.dll", {"_Mtx_lock"}}})).with("msvcp140.dll", runtime.build());
  CHECK(only(check(old)).rule == Rule::mutexCrash);
  CHECK(check(old, o).findings.empty() && check(old, o).allowed == o.allowed);

  // the plugin of a Qt program
  o.allowed = {"qt6core.dll"};
  Pack qt;
  qt.with("app.exe", exe({{"qt6gui.dll", {"x"}}})).with("qt6gui.dll", dll({{"x", ""}})).with("platforms/qwindows.dll", dll({{"x", ""}}, {{"qt6core.dll", {"x"}}})).with("qt6core.dll", dll({{"x", ""}}, {{"kernel32.dll", {"CreatePseudoConsole"}}}));
  CHECK(check(qt, o).oldest.name == "Windows 10 1809" && check(qt, o).findings.empty());
}

static void skippedFiles() {
  for (const char* yes : {"lib/setuptools/cli-32.exe", "*cli-32.exe", "LIB/*", "*", "lib/*/cli*.exe", "*lib*32*"}) CHECK(matches("Lib/setuptools/cli-32.exe", yes));
  for (const char* no : {"", "cli-32.exe", "lib", "lib/*/gui*.exe", "*cli-32.ex", "lib/setuptools/cli-32.exe.", "**x"}) CHECK(!matches("Lib/setuptools/cli-32.exe", no));

  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}));
  p.with("python/cli-32.exe", exe({{"vcruntime140.dll", {"memcpy"}}})).with("python/more.dll", dll({{"x", ""}}, {{"gone.dll", {"x"}}}));
  CHECK(check(p).errors() == 1);
  Options o;
  o.skipped = {"python/*", "nothing.exe"};
  Report r = check(p, o);
  CHECK(r.findings.empty() && r.checked == 2 && r.exitCode(true) == 0);
  CHECK(textReport(r, o, false).find("skipped: python/* (2 files)\nskipped: nothing.exe (no such file)\n") != std::string::npos);

  // what the report names under "not checked" can be left out as well
  Pack others = p;
  others.with("old.exe", bytes("MZ, for DOS")).with("data.zip", bytes("PK")).with("old.exe", bytes("MZ, for DOS"));
  o.skipped = {"python/*", "old.exe", "data.zip", "app.exe.zip"};
  r = check(others, o);
  CHECK(r.notChecked.empty() && textReport(r, o, false).find("skipped: old.exe (1 file)\nskipped: data.zip (1 file)\nskipped: app.exe.zip (no such file)\n") != std::string::npos);

  // a program that needs a skipped DLL still has to start
  o.skipped = {"own.dll"};
  Pack needed;
  needed.with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"gone.dll", {"x"}}}));
  CHECK(only(check(needed, o)).error);

  // damaged files can be left out too, and the others still count
  std::vector<uint8_t> cut = exe({{"kernel32.dll", {"Sleep"}}});
  cut.resize(cut.size() - 20);
  Pack broken;
  broken.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("test/cut.exe", cut);
  CHECK(check(broken).exitCode(false) == 2);
  o.skipped = {"test/*"};
  r = check(broken, o);
  CHECK(r.exitCode(false) == 0 && r.unread.empty() && r.skipped[0].second == 1);
}

static void installersAreNotRead() {
  PeBuilder setup;
  setup.manifest = "<assembly><assemblyIdentity name='JR.Inno.Setup'/></assembly>";
  Pack p;
  p.with("setup.exe", setup.build()).with("app.MSI", {}).with("notes.txt", {});
  const Report r = check(p);
  CHECK(r.findings.empty() && r.notChecked.size() == 1 && r.notChecked[0].starts_with("2 installers or archives"));

  Pack tar;
  tar.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("extra.tar.gz", {}).with("more.tgz", {}).with("log.gz", {});
  CHECK(check(tar).notChecked.size() == 1 && check(tar).notChecked[0].starts_with("2 installers or archives"));
}

// The exe that "dotnet publish" makes. It has the name of the DLL to start and looks for hostfxr.dll.
static std::vector<uint8_t> dotNetHost(const std::string& starts) {
  std::vector<uint8_t> f = exe({{"kernel32.dll", {"Sleep"}}});
  f.insert(f.end(), starts.begin(), starts.end());
  f.push_back(0);
  for (char c : std::string("hostfxr.dll")) f.push_back(uint8_t(c)), f.push_back(0);
  return f;
}

static std::vector<uint8_t> managed(const std::vector<std::string>& references = {"Lib"}, const std::vector<std::string>& calls = {"native", "more.dll"}, bool onlyForwards = false) {
  PeBuilder b;
  b.dotNet = b.isDll = true;
  b.references = references, b.calls = calls, b.onlyForwards = onlyForwards;
  return b.build();
}

static void dotNetFilesOfTheProgram() {
  const std::string own = R"({"runtimeOptions": {"includedFrameworks": [{"name": "Microsoft.NETCore.App", "version": "8.0.1"}]}})";
  const std::string separate = R"({"runtimeOptions": {"framework": {"name": "Microsoft.NETCore.App", "version": "8.0.0"}}})";
  const std::string deps = R"({"runtimeTarget": {"name": ".NETCoreApp,Version=v8.0/win-x64", "signature": ""}, "compilationOptions": {}, "targets": {".NETCoreApp,Version=v8.0": {},
    ".NETCoreApp,Version=v8.0/win-x64": {"App/1.0": {"dependencies": {"Lib": "2.0"}, "runtime": {"App.dll": {}}},
      "Lib/2.0": {"runtime": {"lib/net6.0/Lib.dll": {"assemblyVersion": "2.0"}, "lib/net6.0/_._": {}}, "native": {"runtimes/win-x64/native/nat\u0069ve.dll": {"fileVersion": "0.0"}},
        "resources": {"lib/net6.0/de/Lib.resources.dll": {"locale": "de"}},
        "runtimeTargets": {"runtimes/linux-x64/native/lib.so": {"rid": "linux-x64", "assetType": "native"}, "runtimes/win-x86/native/old.dll": {"rid": "win-x86", "assetType": "native"},
          "runtimes/win-x64/native/more.dll": {"rid": "win-x64", "assetType": "native"}}}}}, "libraries": {"Lib/2.0": {"type": "package", "runtime": {"no.dll": {}}}}})";
  const std::vector<std::pair<std::string, std::vector<uint8_t>>> all = {
      {"App.exe", dotNetHost("App.dll")}, {"App.dll", managed()}, {"App.runtimeconfig.json", bytes(own)}, {"App.deps.json", bytes(deps)}, {"hostfxr.dll", dll({{"x", ""}})}, {"hostpolicy.dll", dll({{"x", ""}})},
      {"coreclr.dll", dll({{"x", ""}})}, {"clrjit.dll", dll({{"x", ""}})}, {"System.Private.CoreLib.dll", managed()}, {"Lib.dll", managed()}, {"native.dll", dll({{"x", ""}})},
      {"runtimes/win-x64/native/more.dll", dll({{"x", ""}})}};
  auto without = [&](const std::string& name, const std::string& config) {
    Pack p;
    for (const auto& [path, content] : all)
      if (path != name) p.with("bin/" + path, path == "App.runtimeconfig.json" ? bytes(config) : content);
    return p;
  };
  CHECK(check(without("", own)).findings.empty() && check(without("", own)).exitCode(true) == 0);
  for (const char* name : {"App.dll", "hostfxr.dll", "hostpolicy.dll", "coreclr.dll", "clrjit.dll", "System.Private.CoreLib.dll"}) {
    const Report r = check(without(name, own));
    CHECK(only(r).rule == Rule::dotNetFile && only(r).error && only(r).dlls == std::vector<std::string>{lower(name)});
    CHECK(textReport(r, {}, false).starts_with("error: bin/App.exe will not start: " + lower(name) + " is missing\n"));
  }
  for (const char* name : {"Lib.dll", "native.dll", "runtimes/win-x64/native/more.dll"}) {
    const Report r = check(without(name, own));
    CHECK(textReport(r, {}, false).starts_with("warning: bin/App.exe may not work: "));
    CHECK(only(r).rule == Rule::dotNetFile && !only(r).error && only(r).dlls.size() == 1 && std::string(name).ends_with(only(r).dlls[0] == "lib.dll" ? "Lib.dll" : only(r).dlls[0]));
    Options o;
    o.allowed = {lower(folderOf(name).empty() ? name : "more.dll")};
    CHECK(check(without(name, own), o).findings.empty());
  }

  // Two programs with a folder each. What the second one lacks is an error whatever happens to the first one.
  for (const bool damaged : {false, true}) {
    Pack two = without("hostfxr.dll", own);
    for (const auto& [path, content] : all) {
      std::vector<uint8_t> b = path == "App.runtimeconfig.json" ? bytes(own) : content;
      if (damaged && path == "hostfxr.dll") b.resize(300);
      two.with("other/" + path, b);
    }
    Options o;
    if (!damaged) o.skipped = {"other/*"};
    const Report r = check(two, o);
    CHECK(only(r).rule == Rule::dotNetFile && only(r).error && only(r).dlls[0] == "hostfxr.dll" && only(r).programs == std::set<std::string>{"bin/App.exe"} && r.exitCode(false) == 1);
  }

  // The exe of the other program is damaged. Its .NET still belongs to that one alone.
  Pack beside;
  for (const auto& [path, content] : all)
    if (path.starts_with("App.")) beside.with("bin/" + path, path == "App.runtimeconfig.json" ? bytes(separate) : content);
  for (const auto& [path, content] : all)
    if (path != "hostfxr.dll") beside.with("other/" + path, path == "App.exe" ? bytes("MZ") : path == "App.runtimeconfig.json" ? bytes(own) : content);
  CHECK(beside.unread.size() == 1);
  for (const Finding& f : check(beside).findings) CHECK(!f.error);

  // Settings in UTF-16 or with a mark in front
  Pack marked = without("Lib.dll", own);
  const auto plain = marked.dotNetSettings;
  for (const bool wide : {false, true}) {
    Pack p = marked;
    for (const auto& [low, setting] : plain) {
      std::string s = wide ? "\xFF\xFE" : "\xEF\xBB\xBF";
      for (char c : setting.second) s += c, s += wide ? std::string(1, '\0') : "";
      p.with(setting.first, bytes(s));
    }
    CHECK(p.unread.empty() && only(check(p)).dlls == std::vector<std::string>{"lib.dll"});
  }

  // Publishing can leave out what nothing uses, and the list still names it. netstandard.dll names everything and uses nothing.
  Pack trimmed = without("Lib.dll", own);
  for (PackagedFile& f : trimmed.files)
    if (f.name == "app.dll" || f.name == "system.private.corelib.dll") f.pe.dotNetReferences.clear();
  trimmed.with("bin/netstandard.dll", managed({"Lib"}, {}, true));
  CHECK(check(trimmed).findings.empty() && check(trimmed).notChecked.front().starts_with("whether lib.dll is needed. bin/App.deps.json lists it, "));

  std::vector<std::string> numbers;
  for (int i = 0; i < 40; i++) numbers.push_back(std::to_string(100 + i));
  Pack few;
  few.with("App.exe", dotNetHost("App.dll")).with("App.dll", managed(numbers)).with("App.runtimeconfig.json", bytes(separate));
  std::string many = R"({"runtimeTarget": {"name": "t"}, "targets": {"t": {"x": {"runtime": {)";
  for (int i = 0; i < 40; i++) many += (i ? ", \"" : "\"") + std::to_string(100 + i) + ".dll\": {}";
  few.with("App.deps.json", bytes(many + "}}}}}"));
  const std::string s = textReport(check(few), {}, false);
  CHECK(s.find("108.dll, 109.dll and 30 more are missing\n  why: App.deps.json lists them, and files in the package refer to them.") != std::string::npos && s.find("110.dll") == std::string::npos);

  // a program that uses the .NET of the PC has to say which one
  Options dotnet;
  dotnet.allowed = {"dotnet"};
  Pack shared;
  shared.with("App.exe", dotNetHost("App.dll")).with("App.dll", managed());
  CHECK(only(check(shared, dotnet)).error && only(check(shared, dotnet)).dlls[0] == "app.runtimeconfig.json");
  Pack settings = shared;
  settings.unread = {{"App.runtimeconfig.json", "the zip file is damaged there"}};
  CHECK(check(settings, dotnet).findings.empty());
  shared.with("App.runtimeconfig.json", bytes(separate));
  CHECK(check(shared, dotnet).findings.empty() && !check(shared).findings.empty());
  shared.unread = {{"hostfxr.dll", "the zip file is damaged there"}};  // so it brings its own .NET
  CHECK(check(shared).findings.empty());

  // Costura packs DLLs into the program as resources, and .deps.json still lists them
  std::vector<uint8_t> packed = managed();
  for (char c : std::string("x\0costura.lib.dll.compressed\0costura_win_x64.native.dll\0costura64.other.dll", 72)) packed.push_back(uint8_t(c));
  packed.push_back(0);
  Pack costura = without("App.dll", own);
  costura.files.erase(std::find_if(costura.files.begin(), costura.files.end(), [](const PackagedFile& f) { return f.name == "lib.dll"; }));
  costura.files.erase(std::find_if(costura.files.begin(), costura.files.end(), [](const PackagedFile& f) { return f.name == "native.dll"; }));
  costura.with("bin/App.dll", packed);
  CHECK(check(costura).findings.empty());

  // an update without the runtime: .deps.json still says that the program has its own
  Pack update;
  std::string listed = deps;
  listed.replace(listed.find("\"App.dll\": {}"), 13, "\"App.dll\": {}, \"coreclr.dll\": {}, \"hostpolicy.dll\": {}");
  update.with("App.exe", dotNetHost("App.dll")).with("App.dll", managed()).with("App.deps.json", bytes(listed)).with("Lib.dll", managed()).with("native.dll", dll({})).with("more.dll", dll({}));
  CHECK(only(check(update)).error && only(check(update)).detail == "runtime" && only(check(update)).dlls.size() == 5);

  // a damaged file is there, even if nobody knows what is in it
  for (const char* name : {"App.dll", "hostfxr.dll", "coreclr.dll", "Lib.dll", "native.dll"}) {
    Pack hurt = without(name, own);
    hurt.unread = {{std::string("bin/") + name, "the zip file is damaged there"}};
    CHECK(check(hurt).findings.empty() && check(hurt).exitCode(false) == 2);
  }

  // one that was moved to a folder is there, and only a changed program can know that
  Pack moved = without("Lib.dll", own);
  moved.with("bin/libs/Lib.dll", managed());
  CHECK(check(moved).findings.empty());
  moved.with("bin/libs/tool.exe", exe({{"kernel32.dll", {"Sleep"}}}));  // no .NET program
  CHECK(check(moved).findings.empty());

  // but the files of another .NET program do not help this one
  for (const char* name : {"coreclr.dll", "Lib.dll"}) {
    Pack two = without(name, own);
    for (const auto& [path, content] : all) two.with("bin/worker/" + path, content);
    CHECK(only(check(two)).rule == Rule::dotNetFile && only(check(two)).chain[0] == "bin/App.exe" && only(check(two)).dlls[0] == lower(name));
  }

  // a renamed exe, and one that is not from .NET
  Pack renamed;
  renamed.with("Other.exe", dotNetHost("App.dll")).with("App.dll", managed()).with("App.runtimeconfig.json", bytes(separate));
  CHECK(check(renamed, dotnet).findings.empty());
  Pack native;
  native.with("App.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("App.runtimeconfig.json", bytes(own));
  CHECK(check(native).findings.empty());

  for (size_t n = 0; n < deps.size(); n++) filesInDeps(std::string_view(deps).substr(0, n), "win-x64");  // cut short
  CHECK(filesInDeps(std::string(100000, '['), "win-x64").empty() && filesInDeps("{\"targets\": 5}", "win-x64").empty());
  // a name in there must not send a command to a terminal or start a line of its own
  const std::string harmful = R"({"runtimeTarget":{"name":"t"},"targets":{"t":{"x/1":{"runtime":{"\u001b[31m\u000a::error::x.dll":{},"y\u007f\u009b)" "\x1b" R"(.dll":{}}}}}})";
  CHECK((filesInDeps(harmful, "win-x64") == std::set<std::string>{"?[31m?::error::x.dll", "y???.dll"}));
}

// Microsoft's installer is no program of the package, so the DLLs next to it are still a library.
static void anInstallerIsNoProgram() {
  Pack p;
  p.with("effect.dll", dll({{"run", ""}}, {{"gone.dll", {"x"}}})).with("vc_redist.x64.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  const Report r = check(p);
  CHECK(only(r).rule == Rule::missingDll && !only(r).programs.empty() && r.programs == 0 && r.checked == 1);

  // and Windows does not look for a program's DLLs in the folder of the installer
  Pack app;
  app.with("app.exe", exe({{"own.dll", {"run"}}})).with("redist/own.dll", dll({{"run", ""}})).with("redist/vc_redist.x64.exe", exe({{"kernel32.dll", {"Sleep"}}}));
  CHECK(only(check(app)).rule == Rule::otherFolder && only(check(app)).error);
}

static void qtNeedsItsPlatformPlugin() {
  Pack p;
  p.with("app.exe", exe({{"Qt6Widgets.dll", {"w"}}})).with("Qt6Widgets.dll", dll({{"w", ""}}, {{"Qt6Gui.dll", {"g"}}})).with("Qt6Gui.dll", dll({{"g", ""}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::qtPlugin && !f.error && f.chain.size() == 3 && f.dlls[0] == "qwindows.dll");
  Options o;
  o.allowed = {"qwindows.dll"};
  CHECK(check(p, o).findings.empty() && check(p, o).allowed == o.allowed);
  p.with("plugins/platforms/qwindows.dll", dll({}));
  CHECK(check(p).findings.empty());

  Pack library;  // its program brings the plugin
  library.with("Qt6Widgets.dll", dll({{"w", ""}}, {{"Qt6Gui.dll", {"g"}}})).with("Qt6Gui.dll", dll({{"g", ""}}));
  CHECK(check(library).findings.empty());
}

static void filesThatOnlyLookLikePrograms() {
  std::vector<uint8_t> cut = exe({{"gone.dll", {"x"}}});
  cut.resize(0x70);
  Pack p;
  p.with("ok.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("text.exe", {'v', 'e', 'r'}).with("cut.DLL", cut).with("empty.bin", {});
  const Report r = check(p);
  CHECK(r.notChecked.empty() && r.unread.size() == 2 && r.unread[0].path == "text.exe" && r.unread[1].path == "cut.DLL" && r.exitCode(false) == 2);
  // empty or full of zeros, a DLL is as good as missing
  for (const char* start : {"", "MZ"}) {
    Pack broken;
    broken.with("app.exe", exe({{"own.dll", {"run"}}}));
    broken.add("own.dll", bytes(start), bytes(std::string(2, '\0')));
    CHECK(check(broken).exitCode(false) == (*start ? 2 : 1) && check(broken).unread.size() == 1);
  }
}

// PyInstaller can also leave the archive with the Python files in a file next to the program.
static void theArchiveOfPyInstaller() {
  std::vector<uint8_t> f = exe({{"kernel32.dll", {"Sleep"}}});
  const std::string says = "embedded PKG archive";
  f.insert(f.end(), says.begin(), says.end());
  Pack p;
  p.with("Bin/App.exe", f).with("App.pkg", {}).with("Bin/App2.pkg", {});
  const Report r = check(p);
  CHECK(r.exitCode(false) == 2 && r.unread.size() == 1 && r.unread[0].path == "Bin/App.exe" && r.unread[0].why == "the end of the file is missing" && r.checked == 1);
  Options o;
  o.skipped = {"bin/app.exe"};
  CHECK(check(p, o).unread.empty() && check(p, o).skipped[0].second == 1);
  p.with("bin/app.PKG", {});
  CHECK(check(p).exitCode(false) == 0);
  // PyInstaller itself, which has this program without an archive for every new one
  Pack tool;
  tool.with(".venv/Lib/site-packages/PyInstaller/bootloader/Windows-64bit-intel/run.exe", f);
  CHECK(check(tool).exitCode(false) == 0);
}

static void separateDotNetRuntime() {
  const std::string desktop = R"({"runtimeOptions": {"tfm": "net8.0", "frameworks": [{"name": "Microsoft.NETCore.App", "version": "8.0.0"}, {"name": "Microsoft.WindowsDesktop.App", "version": "8.0.0"}]}})";
  Pack p;
  p.with("App.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("App.runtimeconfig.json", bytes(desktop));
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Publish with -r win-x64 --self-contained, or say in your README what users have to install and use --allow dotnet\n"));
  PeBuilder x86;
  x86.is64 = false;
  Pack two = p;
  two.with("Old.exe", x86.build()).with("Old.runtimeconfig.json", bytes(desktop));
  CHECK(only(check(two)).chain[0] == "App.exe" && has(textReport(check(two), {}, false), "\n  fix: Publish with -r win-x64 "));
  const Report r = check(p);
  CHECK(only(r).rule == Rule::dotNet && !only(r).error && only(r).detail == ".NET 8.0 Desktop Runtime" && r.notChecked.empty() && r.exitCode(false) == 0);
  CHECK(textReport(r, {}, false).starts_with("warning: App.exe needs the .NET 8.0 Desktop Runtime, which is not in the package\n"));
  Options o;
  o.allowed = {"dotnet"};
  CHECK(check(p, o).findings.empty() && check(p, o).allowed.contains("dotnet"));
  p.with("hostfxr.dll", dll({}));
  CHECK(check(p).findings.empty() && check(p).notChecked.empty());

  // started with "dotnet tool.dll", so there is no program to blame
  Pack tool;
  tool.with("other.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("tool.runtimeconfig.json", bytes(R"({"runtimeOptions":{"framework":{"name":"Microsoft.NETCore.App","version":"9.0.0"}}})"));
  CHECK(check(tool).findings.empty() && check(tool).notChecked.size() == 1 && check(tool).notChecked[0].starts_with("tool.runtimeconfig.json asks for the .NET 9.0 Runtime"));
  CHECK(check(tool, o).notChecked.empty() && check(tool, o).allowed.contains("dotnet"));

  CHECK(separateRuntime(R"({"runtimeOptions": {"includedFrameworks": [{"name": "Microsoft.NETCore.App", "version": "8.0.1"}]}})").empty());
  CHECK(separateRuntime(R"({"framework": {"name": "Microsoft.AspNetCore.App", "version": "10.0.1"}})") == "ASP.NET Core 10.0 Runtime");
  CHECK(separateRuntime(R"({"framework": {"name": "Microsoft.NETCore.App")") == ".NET Runtime");
  CHECK(separateRuntime("{}").empty() && separateRuntime("").empty());
  // learn.microsoft.com/dotnet/core/versions/selection: with these two a newer major version will do
  CHECK(separateRuntime(R"({"rollForward": "Major", "framework": {"name": "Microsoft.NETCore.App", "version": "6.0.0"}})") == ".NET 6.0 Runtime or a newer one");
  CHECK(separateRuntime(R"({"rollForward":"latestMajor", "framework": {"name": "Microsoft.WindowsDesktop.App", "version": "8.0.0"}})") == ".NET 8.0 Desktop Runtime or a newer one");
  for (const char* other : {"LatestMinor", "Minor", "Disable", ""})
    CHECK(separateRuntime(std::string(R"({"rollForward": ")") + other + R"(", "framework": {"name": "Microsoft.NETCore.App", "version": "6.0.0"}})") == ".NET 6.0 Runtime");

  // the same settings inside a program that was packed into a single file
  auto packed = [&](const std::string& config, uint32_t major) {
    std::vector<uint8_t> f = exe({{"kernel32.dll", {"Sleep"}}});
    auto number = [&](uint64_t v, int n) {
      for (int i = 0; i < n; i++) f.push_back(uint8_t(v >> 8 * i));
    };
    const size_t place = f.size();
    number(0, 8);
    for (int b : {0x8b, 0x12, 0x02, 0xb9, 0x6a, 0x61, 0x20, 0x38, 0x72, 0x7b, 0x93, 0x02, 0x14, 0xd7, 0xa0, 0x32, 0x13, 0xf5, 0xb9, 0xe6, 0xef, 0xae, 0x33, 0x18, 0xee, 0x3b, 0x2d, 0xce, 0x24, 0xb3, 0x6a, 0xae}) f.push_back(uint8_t(b));
    const size_t at = f.size();
    f.insert(f.end(), config.begin(), config.end());
    PeBuilder::set32(f, place, uint32_t(f.size()));
    number(major, 4), number(0, 4), number(1, 4), number(3, 1);
    for (char c : {'a', 'b', 'c'}) f.push_back(uint8_t(c));
    number(0, 8), number(0, 8), number(at, 8), number(config.size(), 8), number(0, 8);
    return f;
  };
  Pack single;
  single.with("app.exe", packed(desktop, 6));
  single.with("app.runtimeconfig.json", bytes(desktop));
  CHECK(check(single).notChecked.empty());
  CHECK(only(check(single)).rule == Rule::dotNet && only(check(single)).detail == ".NET 8.0 Desktop Runtime");
  Pack both;  // what is inside counts
  both.with("app.exe", packed(desktop, 6)).with("app.runtimeconfig.json", bytes(R"({"framework": {"name": "Microsoft.NETCore.App", "version": "9.0.0"}})"));
  CHECK(only(check(both)).detail == ".NET 8.0 Desktop Runtime" && check(both).notChecked.empty());
  Pack old;  // .NET Core 3 did not write down where the settings are
  old.with("app.exe", packed(desktop, 1));
  CHECK(check(old).findings.empty());
  const std::vector<uint8_t> whole = packed(desktop, 6);
  for (size_t n = whole.size() - 90; n < whole.size(); n++) bundledRuntimeConfig(std::span(whole).first(n));  // cut short, and nothing outside is read
}

// A program for .NET Framework has no list of its files, only a table of the DLLs that it refers to.
static void dllsOfFrameworkPrograms() {
  PeBuilder b;
  b.dotNet = true;
  b.references = {"mscorlib", "System.Windows.Forms", "Newtonsoft.Json", "Windows", "System.Runtime.WindowsRuntime", "Tool"};
  auto library = [](const std::vector<std::string>& references) {
    PeBuilder l;
    l.dotNet = l.isDll = true;
    l.references = references;
    return l.build();
  };
  Pack good;
  good.with("App.exe", b.build()).with("lib/Newtonsoft.Json.dll", library({"mscorlib", "System.Xml"})).with("tool.exe", b.build()).with("other.dll", library({"Unused"}));
  CHECK(check(good).findings.empty() && check(good).notChecked.size() == 1);

  // libraries often refer to DLLs for things that the program does not use
  Pack optional;
  optional.with("App.exe", b.build()).with("tool.exe", b.build()).with("Newtonsoft.Json.dll", library({"mscorlib", "Deeper"})).with("Deeper.dll", library({"Optional", "More"}));
  CHECK(check(optional).findings.empty() &&
        check(optional).notChecked[0] == "whether 2 DLLs are needed, for example more.dll. Deeper.dll refers to it. They are neither in the package nor part of .NET Framework");
  // the same program for two versions of .NET: only the libraries next to this one count
  Pack twice;
  twice.with("net48/App.exe", b.build()).with("net48/tool.exe", b.build()).with("net48/lib/Newtonsoft.Json.dll", library({"mscorlib"})).with("net8/Newtonsoft.Json.dll", library({"System.Runtime", "Optional"}));
  CHECK(check(twice).findings.empty() && check(twice).notChecked.size() == 1);
  for (const char* other : {"net48x/Newtonsoft.Json.dll", "net8/Newtonsoft.Json.dll"}) {
    Pack beside;
    beside.with("net48/App.exe", b.build()).with("net48/tool.exe", b.build()).with("net48/Newtonsoft.Json.dll", library({"mscorlib"})).with(other, library({"System.Runtime", "Optional"}));
    CHECK(check(beside).notChecked.size() == 1);
  }
  Pack top;  // everything is below the top folder
  top.with("App.exe", b.build()).with("tool.exe", b.build()).with("Newtonsoft.Json.dll", library({"mscorlib"})).with("lib/Newtonsoft.Json.dll", library({"mscorlib", "Optional"}));
  CHECK(check(top).notChecked.size() == 2);
  Pack above;  // with none next to it, every one may be the right one
  above.with("bin/App.exe", b.build()).with("bin/tool.exe", b.build()).with("lib/Newtonsoft.Json.dll", library({"mscorlib", "Optional"}));
  CHECK(check(above).findings.empty() && check(above).notChecked.size() == 2);
  Options both;
  both.allowed = {"more.dll", "optional.dll"};
  CHECK(check(optional, both).notChecked.size() == 1 && check(optional, both).allowed == both.allowed);

  Pack p;
  p.with("bin/App.exe", b.build()).with("bin/tool.exe", library({}));
  Report r = check(p);
  CHECK(only(r).rule == Rule::dotNetReference && !only(r).error && only(r).dlls == std::vector<std::string>{"newtonsoft.json.dll"} && r.errors() == 0);
  const std::string s = textReport(r, {}, false);
  CHECK(s.starts_with("warning: bin/App.exe may not work: newtonsoft.json.dll is missing\n  why: bin/App.exe refers to it, and it is neither in the package nor part of .NET Framework. "));
  Options o;
  o.allowed = {"newtonsoft.json.dll"};
  CHECK(check(p, o).findings.empty() && check(p, o).allowed == o.allowed);

  // a program can have the DLLs inside, and then it handles this event to find them
  auto with = [&](const std::string& event, const std::vector<std::string>& resources, const std::string& inside = "") {
    PeBuilder c = b;
    c.event = event, c.packedFiles = resources;
    std::vector<uint8_t> f = c.build();
    f.insert(f.end(), inside.begin(), inside.end());
    Pack one;
    one.with("app.exe", f).with("tool.dll", library({}));
    return check(one).findings.empty();
  };
  const std::string stub = "MZ This program cannot be run in DOS mode.";
  CHECK(with("AssemblyResolve", {"costura.newtonsoft.json.dll.compressed"}) && with("AssemblyResolve", {"App.Json.ZIP"}) && with("AssemblyResolve", {}, stub + stub));
  CHECK(!with("AssemblyResolve", {"App.Form.resources", "App.icon.png"}) && !with("AssemblyResolve", {}, stub) && !with("", {"App.manual.zip"}) && !with("Click", {}, stub + stub));

  // or in a zip whose name does not say so, as in a release of December 2026
  const auto zipped = [](const std::string& name) { return "PK\x03\x04" + std::string(22, 'x') + char(name.size() % 256) + char(name.size() / 256) + std::string(2, '\0') + name; };
  CHECK(with("AssemblyResolve", {"Bundle"}, zipped("readme.txt") + zipped("lib/Newtonsoft.Json.DLL") + zipped("page.html")) && with("AssemblyResolve", {"Bundle"}, zipped("a.exe")));
  CHECK(!with("AssemblyResolve", {"Bundle"}, zipped("readme.txt") + "a.dll" + zipped("page.html")) && !with("Click", {"Bundle"}, zipped("a.dll")));
  const std::string cut = zipped("abc.dll");
  CHECK(with("AssemblyResolve", {"Bundle"}, zipped(std::string(300, 'a') + ".dll")) && !with("AssemblyResolve", {"Bundle"}, zipped(std::string(300, 'a') + ".dll").substr(0, 100)));
  CHECK(!with("AssemblyResolve", {"Bundle"}, zipped("abc.dll.txt").substr(0, 37)));  // the name goes on behind the end
  for (size_t size : {size_t(4), size_t(27), cut.size() - 1}) CHECK(!with("AssemblyResolve", {"Bundle"}, cut.substr(0, size)));

  // .NET 8 and the like have their own rule
  PeBuilder c = b;
  c.references = {"System.Runtime", "Newtonsoft.Json"};
  Pack core;
  core.with("app.exe", c.build());
  CHECK(check(core).findings.empty());

  // a library that was built as a program by mistake, seen in a real release for .NET 8
  Pack mistake;
  mistake.with("Library.dll", b.build());
  CHECK(check(mistake).findings.empty());
}

static void dotNetFramework() {
  auto program = [](const char* version) {
    PeBuilder b;
    b.dotNet = true;
    b.dotNetVersion = version;
    return b.build();
  };
  const std::string newest = R"(<configuration><startup><supportedRuntime version="v4.0" sku=".NETFramework,Version=v4.8.1" /></startup></configuration>)";
  Pack p;
  p.with("app.exe", program("v4.0.30319"));
  CHECK(check(p).findings.empty() && check(p).programs == 1 && check(p).checked == 1 && check(p).exitCode(false) == 0);
  p.with("App.exe.Config", bytes(newest));
  CHECK(only(check(p)).rule == Rule::dotNet && !only(check(p)).error && only(check(p)).detail == ".NET Framework 4.8.1" && only(check(p)).has == "4.8");
  Options o;
  o.oldestBuild = 22621;
  CHECK(check(p, o).findings.empty());

  Pack old;
  old.with("app.exe", program("v2.0.50727"));
  // nobody starts a file with this name, and a program with version 4 can use it
  CHECK(check(Pack().with("app.exe", program("v4.0.30319")).with("hooks.dll", program("v2.0.50727"))).findings.empty());
  CHECK(only(check(old)).detail == ".NET Framework 3.5");
  CHECK(textReport(check(old), {}, false).find("\n  why: Windows 10 22H2 comes with .NET Framework 4.8. ") != std::string::npos);
  // no new build is needed for this: learn.microsoft.com/dotnet/framework/migration-guide/how-to-configure-an-app-to-support-net-framework-4-or-4-5
  CHECK(has(textReport(check(old), {}, false), "\n  fix: Build it for .NET Framework 4.8, add <supportedRuntime version=\"v4.0\"/> to app.exe.config, or say in your README what users have to install and use --allow dotnet\n"));
  CHECK(has(textReport(check(p), {}, false), "\n  fix: Build it for .NET Framework 4.8, or say in your README what users have to install and use --allow dotnet\n"));
  old.with("app.exe.config", bytes("<supportedRuntime version='v2.0.50727'/><supportedRuntime version='v4.0'/>"));
  CHECK(check(old).findings.empty());

  const int w = kDefaultBuild;
  CHECK(missingFramework("v4.0.30319", "", w).empty() && missingFramework("v1.1.4322", "", w) == "3.5");
  CHECK(missingFramework("v2.0.50727", "<!-- <supportedRuntime version=\"v4.0\"/> -->", w) == "3.5");
  CHECK(missingFramework("v4.0.30319", "<supportedRuntime version=\"v4.0\" sku=\".NETFramework,Version=v4.0,Profile=Client\"/>", w).empty());
  CHECK(missingFramework("v4.0.30319", "<supportedRuntime version=\"v4.0\" sku=\".NETFramework,Version=v4.7.2\"/>", 16299) == "4.7.2");
  CHECK(missingFramework("v4.0.30319", "<supportedRuntime", w).empty() && missingFramework("v4.0.30319", "<supportedRuntime version=\"v4.0", w).empty());
}

static void namesCannotAddLines() {
  Pack p;
  p.with("app.exe", exe({{"x\n::error::y\x1b[2J.dll", {"f"}}, {"own.dll", {"a\nb"}}})).with("own.dll", dll({{"run", ""}}));
  const std::string s = textReport(check(p), {}, false);
  CHECK(s.find("\n::error") == std::string::npos && s.find('\x1b') == std::string::npos && s.find("a?b") != std::string::npos);

  // U+009B starts a command for some terminals, like the escape character
  Pack c1;
  c1.with("\xC2\x9B" "2Japp\xC3\xB6.exe", exe({{"y\xC2\x9B" "2J.dll", {"f"}}}));
  for (const std::string& out : {textReport(check(c1), {}, false), githubReport(check(c1), {}, false, "word")})
    CHECK(out.find("\xC2\x9B") == std::string::npos && out.find("?2Japp\xC3\xB6.exe") != std::string::npos);

  // the version in a settings file goes into the report as well
  PeBuilder framework;
  framework.dotNet = true;
  Pack settings;
  settings.with("app.exe", framework.build()).with("app.exe.config", bytes("<supportedRuntime version=\"v4.0\" sku=\".NETFramework,Version=v4.9\n::error::y\x1b[2J\"/>"));
  const std::string named = textReport(check(settings), {}, false);
  CHECK(named.find("needs .NET Framework 4.9") != std::string::npos && named.find("\n::error") == std::string::npos && named.find('\x1b') == std::string::npos);

  // Zip files can have names in an old code page, and half of such a character would garble the log. --skip takes the name from the report.
  Pack old;
  old.with("\xA4\xA4x/\xE4\xBD\xA0" "app\xF0\x9F\x8E.exe", exe({{"\xE0\x80\x80own.dll", {"f"}}}));
  CHECK(textReport(check(old), {}, false).starts_with("error: ??x/\xE4\xBD\xA0" "app???.exe will not start: ???own.dll is missing\n"));
  Options o;
  o.skipped = {"??x/\xE4\xBD\xA0" "app???.exe"};
  CHECK(check(old, o).findings.empty());
}

// A new user has to learn which file is missing, why the program does not start and what to do.
static void everyFindingExplainsItself() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}})).with("tool.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"msvcp140.dll", {"x"}}, {"vcruntime140.dll", {"x"}}}));
  std::string s = textReport(check(p), {}, false);
  CHECK(s.starts_with("error: app.exe and 1 more program will not start: msvcp140.dll and vcruntime140.dll are missing\n  why: They belong to the Visual C++ runtime. "));
  CHECK(s.find("\n  how: app.exe -> own.dll -> ") != std::string::npos && s.find("\n  fix: Put them next to each of these programs, together with vcruntime140_1.dll, which msvcp140.dll needs. Or link the runtime into own.dll, if") != std::string::npos && s.find("\n  same for: tool.exe\n") != std::string::npos);

  for (int rule = 0; rule <= int(Rule::dotNetReference); rule++)
    for (bool error : {true, false})
      for (const char* detail : {"", "detail"}) {
        Report r;
        r.programs = r.checked = 1;
        Finding f;
        f.rule = Rule(rule), f.error = error, f.dlls = {"x.dll"}, f.detail = detail, f.chain = {"app.exe", "x.dll"}, f.wants = "x64", f.has = "x86";
        r.findings = {f};
        s = textReport(r, {}, false);
        CHECK(s.find("x.dll") != std::string::npos && s.find("\n  why: ") != std::string::npos && s.find("\n  fix: ") != std::string::npos);
      }
}

static void annotations() {
  Pack p;
  p.with("100%/app.exe", exe({{"gone.dll", {"x"}}, {"later.dll", {"x"}, true}}));
  const std::string s = githubReport(check(p), {}, false, "secret");
  CHECK(s.starts_with("::error title=rsCleanPC::100%25/app.exe will not start: gone.dll is missing%0Awhy: It is not in the package and not part of Windows 10 22H2.%0Afix: Put it next to"));
  CHECK(s.find("add gone.dll to allow") != std::string::npos && s.find("--allow") == std::string::npos);
  CHECK(s.find("\n::warning title=rsCleanPC::1 DLL that is needed later is missing") != std::string::npos);
  CHECK(s.find("\n::stop-commands::secret\nerror: 100%/app.exe") != std::string::npos && s.ends_with("\n::secret::\n"));
  CHECK(githubReport(check(Package{}), {}, false, "secret").starts_with("::error title=rsCleanPC::nothing was checked"));
}

static void names() {
  for (const char* n : {"vcruntime140d.dll", "vcruntime140_1d.dll", "msvcp140d.dll", "msvcp140_1d.dll", "msvcp140d_atomic_wait.dll", "ucrtbased.dll", "msvcr120d.dll", "mfc140ud.dll", "concrt140d.dll", "msvcm90d.dll"}) CHECK(isDebugRuntime(n));
  for (const char* n : {"vcruntime140.dll", "vcruntime140_1.dll", "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll", "mfc140u.dll", "msvcr100.dll", "ucrtbase.dll", "atl100.dll", "mfc140enu.dll"}) CHECK(!isDebugRuntime(n));
  CHECK(visualCppRuntime("msvcp140_1.dll") == 140 && visualCppRuntime("msvcr90.dll") == 90 && visualCppRuntime("msvcm90.dll") == 90 && visualCppRuntime("vcomp140.dll") == 140);
  for (const char* n : {"msvcr70.dll", "msvcp71.dll", "vcruntime199.dll"}) CHECK(visualCppRuntime(n));
  for (const char* n : {"msvcr69.dll", "vcruntime200.dll", "mfc1400.dll", "mfc14000.dll", "msvcr90.exe", "msvcr90"}) CHECK(!visualCppRuntime(n));
  for (const char* n : {"msvcp60d.dll", "msvcrtd.dll"}) CHECK(isDebugRuntime(n));
  for (int minor = 0; minor < 60; minor++) CHECK(runtimeForToolset(minor) == (minor == 33 || minor == 35 || minor == 37 || minor == 39 || minor == 41 || minor == 43 ? minor - 1 : minor));
  for (const char* n : {"libgcc_s_seh-1.dll", "libgcc_s_dw2-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll", "libc++.dll", "libunwind.dll", "libgomp-1.dll"}) CHECK(isMinGwRuntime(n));
  CHECK(!isMinGwRuntime("libpng16.dll"));
  for (const char* n : {"vc_redist.x64.exe", "vcredist_x86.exe", "vc_runtimeminimum_x64.msi"}) CHECK(isRuntimeInstaller(n));
  for (const char* n : {"vc_redist.x64.zip", "my vc_redist.x64.exe", "setup.exe", ""}) CHECK(!isRuntimeInstaller(n));
  CHECK(!visualCppRuntime("msvcrt.dll") && !visualCppRuntime("msvcp60.dll") && !visualCppRuntime("mfc42.dll") && !visualCppRuntime("atlas.dll") && !visualCppRuntime("vcruntime140_1_clr0400.dll"));
}

static void realFolder() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "rscleanpc-test";
  fs::remove_all(dir);
  fs::create_directories(dir / "sub");
  auto write = [&](const char* name, const std::vector<uint8_t>& b) { std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); };
  write("App.exe", exe({{"kernel32.dll", {"Sleep"}}, {"Own.dll", {"run"}}}));
  write("OWN.DLL", dll({{"run", ""}}));
  write("sub/readme.txt", {'M', 'a', 'd', 'e'});
  write("empty", {});
  const Package p = readFolder(dir);
  CHECK(p.files.size() == 2 && p.unread.empty());
  CHECK(check(p).findings.empty());
  fs::remove_all(dir);
}

// Two programs bring their own build of a DLL, and a plugin in a folder below one of them belongs to that one.
static void pluginOfTheNearestProgram() {
  const auto lib = [](const char* function) { return dll({{function, ""}}, {}); };
  for (const char* folder : {"a/", "m/", "z/", ""}) {
    Pack p;
    p.with(std::string(folder) + "first.exe", exe({{"kernel32.dll", {"Sleep"}}})).with(std::string(folder) + "lib.dll", lib("old"));
    p.with("m/bin/second.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("m/bin/lib.dll", lib("fresh"));
    p.with("m/bin/plugins/x/plugin.dll", dll({{"run", ""}}, {{"lib.dll", {"fresh"}}}));
    CHECK(check(p).findings.empty());
  }
  // the top folder is nearer than one that only starts with the same letters
  Pack p;
  p.with("tool.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("lib.dll", lib("fresh"));
  p.with("bi/first.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("bi/lib.dll", lib("old")).with("bin/plugin.dll", dll({{"run", ""}}, {{"lib.dll", {"fresh"}}}));
  CHECK(check(p).findings.empty());
}

// A DLL that no program needs at start can be there for another processor.
static void listedForAnotherProcessor() {
  PeBuilder x86;
  x86.is64 = false, x86.isDll = true, x86.exports = {{"run", ""}}, x86.dlls = {{"core.dll", {"x"}}};
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("core.dll", dll({{"x", ""}}, {})).with("plugins/old.dll", x86.build());
  CHECK(textReport(check(p), {}, false).starts_with("warning: 1 DLL is missing, but no program needs it to start\n  core.dll, needed by plugins/old.dll (only there for x64)\n  why: Not in the package, or only for another processor, and not part of Windows 10 22H2."));
}

// cx_Freeze puts its lib folder into PATH, and the programs it starts inherit that. Its library.zip is there too.
static void programsOfCxFreeze() {
  for (const char* top : {"app/", "a/b/", ""})
    for (const char* library : {"lib/library.zip", "lib/Library.zip", "lib/other.zip", "library.zip", "lib/x/library.zip"})
      for (const char* main : {"main.exe", "x/main.exe"})
        for (const char* helper : {"lib/Qt/helper.exe", "helper.exe"}) {
          Pack p;
          p.with(std::string(top) + main, exe({{"kernel32.dll", {"Sleep"}}})).with(std::string(top) + "lib/own.dll", dll({{"run", ""}}));
          p.with(std::string(top) + library, bytes("PK\x03\x04")).with(std::string(top) + helper, exe({{"own.dll", {"run"}}}));
          // helper.exe itself can be the program on top, and nothing below lib starts that one
          const bool may = lower(library) == "lib/library.zip" && std::string(helper) == "lib/Qt/helper.exe" && std::string(main) == "main.exe";
          CHECK(only(check(p)).rule == Rule::otherFolder && only(check(p)).error != may);
        }
  // the package may have other archives as well, and a library.zip in some other folder means nothing
  for (const std::string folder : {"lib", "bin"}) {
    Pack p;
    p.with("main.exe", exe({{"kernel32.dll", {"Sleep"}}})).with(folder + "/own.dll", dll({{"run", ""}})).with(folder + "/Qt/helper.exe", exe({{"own.dll", {"run"}}}));
    for (const char* archive : {"/a.zip", "/library.zip", "/z.zip"}) p.with(folder + archive, bytes("PK\x03\x04"));
    CHECK(only(check(p)).rule == Rule::otherFolder && only(check(p)).error == (folder == "bin"));
  }
}

// Unreal packages have this library though nothing in them uses it.
static void unusedBoostPython() {
  const auto boost = [] { return dll({{"init", ""}}, {{"python311.dll", {"Py_Initialize"}}, {"kernel32.dll", {"Sleep"}}}); };
  Pack p;
  p.with("Game/Game.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("Game/boost_python311-mt-x64.dll", boost());
  const Report r = check(p);
  CHECK(r.findings.empty() && r.exitCode(true) == 0);
  CHECK(has(textReport(r, {}, false), "\n  whether Game/boost_python311-mt-x64.dll is needed. No file in the package uses it, and it lacks python311.dll\n"));
  Options allow;
  allow.allowed = {"python311.dll"};
  CHECK(check(p, allow).notChecked.empty() && check(p, allow).allowed == allow.allowed);
  // a missing runtime is still reported
  Pack runtime = p;
  runtime.with("Game/boost_python312.dll", dll({{"init", ""}}, {{"python312.dll", {"Py_Initialize"}}, {"vcruntime140.dll", {"memcpy"}}}));
  CHECK(only(check(runtime)).rule == Rule::missingRuntime && check(runtime).notChecked.size() >= 2);

  // a file that uses it, at once or later, makes it a DLL like any other
  Pack used = p, late = p;
  used.with("Game/module.dll", dll({{"x", ""}}, {{"BOOST_python311-mt-x64.dll", {"init"}}}));
  CHECK(check(used).findings.size() == 1 && check(used).notChecked.empty());
  late.with("Game/module.dll", dll({{"x", ""}}, {{"boost_python311-mt-x64.dll", {"init"}, true}}));
  CHECK(check(late).findings.size() == 1 && check(late).notChecked.empty());

  // also when it uses other DLLs first or leaves out ".dll"
  for (const char* name : {"boost_python311-mt-x64.dll", "boost_python311-mt-x64"}) {
    Pack q = p;
    q.with("Game/module.dll", dll({{"x", ""}}, {{"kernel32.dll", {"Sleep"}}, {name, {"init"}}}));
    CHECK(check(q).findings.size() == 1 && check(q).notChecked.empty());
  }

  // a Python that is there is not missing, wherever it is and even if it is damaged
  Pack next = p, elsewhere = p, damaged = p;
  next.with("Game/python311.dll", dll({{"Py_Initialize", ""}}));
  CHECK(check(next).findings.empty() && check(next).notChecked.empty());
  elsewhere.with("Python/python311.dll", dll({{"Py_Initialize", ""}}));
  CHECK(check(elsewhere).findings.empty() && has(textReport(check(elsewhere), {}, false), "\n  1 DLL: it uses DLLs from other folders") && textReport(check(elsewhere), {}, false).find("it lacks") == std::string::npos);
  damaged.unread = {{"Game/python311.dll", "the zip file is damaged there"}};
  CHECK(check(damaged).findings.empty() && textReport(check(damaged), {}, false).find("it lacks") == std::string::npos);

  // so does a program that needs it, and in a package without a program somebody else may
  CHECK(check(Pack().with("app.exe", exe({{"boost_python311-mt-x64.dll", {"init"}}})).with("boost_python311-mt-x64.dll", boost())).errors() == 1);
  CHECK(only(check(Pack().with("boost_python311-mt-x64.dll", boost()))).rule == Rule::missingDll);
  // nothing is said when it has everything, and other names are not known
  CHECK(check(Pack().with("Game.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("boost_python.dll", dll({{"init", ""}}, {{"kernel32.dll", {"Sleep"}}}))).notChecked.empty());
  CHECK(check(Pack().with("Game.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("boost_log.dll", boost())).findings.size() == 1);
}

// "same for" is about the DLLs in the first line. A file that only needs one of those under "also" is named there.
static void sameForTheSameDlls() {
  Pack p;
  p.with("app.exe", exe({{"vcruntime140.dll", {"memcpy"}}}));
  p.with("plugins/a.dll", dll({{"x", ""}}, {{"msvcp140.dll", {"y"}}}));
  CHECK(has(textReport(check(p), {}, false), " plugins/a.dll needs it.\n\n"));
  // it still has to be built again
  CHECK(has(textReport(check(p), {}, false), "link the runtime into every file that needs it"));
  p.with("plugins/b.dll", dll({{"x", ""}}, {{"msvcp140.dll", {"y"}}, {"VCRUNTIME140.dll", {"memcpy"}}}));
  CHECK(has(textReport(check(p), {}, false), " plugins/a.dll needs it.\n  same for: plugins/b.dll\n"));
  // it needs vcruntime140.dll too, written without ".dll" or because it passes a function on to it
  p.with("plugins/c.dll", dll({{"x", ""}}, {{"msvcp140.dll", {"y"}}, {"vcruntime140", {"memcpy"}}}));
  p.with("plugins/d.dll", dll({{"copy", "vcruntime140.memcpy"}, {"own", ""}}, {{"msvcp140.dll", {"y"}}}));
  p.with("plugins/e.dll", dll({{"x", ""}}, {{"d.dll", {"copy"}}}));
  CHECK(has(textReport(check(p), {}, false), " plugins/a.dll needs it.\n  same for: plugins/b.dll, plugins/c.dll and plugins/d.dll\n"));
  p.with("plugins/f.dll", dll({{"wait", "kernel32.Sleep"}}, {{"msvcp140.dll", {"y"}}}));
  CHECK(has(textReport(check(p), {}, false), "\n  same for: plugins/b.dll, plugins/c.dll and plugins/d.dll\n"));
}

// "how:" names the DLLs between the program and the missing one, so "same for" does not.
static void sameForLeavesOutTheWay() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(has(textReport(check(p), {}, false), "\n  how: app.exe -> own.dll -> vcruntime140.dll\n") && textReport(check(p), {}, false).find("same for") == std::string::npos);
  p.with("own2.dll", dll({{"run", ""}}, {{"vcruntime140.dll", {"memcpy"}}}));
  CHECK(has(textReport(check(p), {}, false), "\n  same for: own2.dll\n"));
}

int main() {
  theArchiveOfPyInstaller();
  programsOfCxFreeze();
  unusedBoostPython();
  sameForTheSameDlls();
  sameForLeavesOutTheWay();
  pluginOfTheNearestProgram();
  listedForAnotherProcessor();
  cleanPackage();
  needsItself();
  missingRuntime();
  runtimeOfAPlugin();
  missingDll();
  manyMissingDlls();
  theWayToAMissingDll();
  whatIsReportedTogether();
  pluginProblemsAreWarnings();
  aLibraryHasNoProgram();
  aPluginMayUseItsProgram();
  exportsOfAProgramMayBeUnreadable();
  debugBuild();
  missingFunction();
  namedLater();
  forwardedFunction();
  notWhereWindowsLooks();
  wrongProcessor();
  dataForAnyProcessor();
  pluginForAnotherProgram();
  dllWithoutCode();
  installedBySomethingElse();
  adviceFollowsTheMakers();
  adviceThatWorks();
  launcherTemplates();
  otherFolderIsReportedOnce();
  onlyForAnotherProcessor();
  onlySomeWindows();
  newerFunctions();
  olderRuntime();
  privateAssembly();
  manifestNextToTheProgram();
  aProgramThatRunsTheInstaller();
  installerForAPlugin();
  apiSetFilesAreIgnored();
  unreadableIsNotClean();
  otherKindsAreNamed();
  arm64Programs();
  damagedVersionBlock();
  normalDelayLoads();
  mutexNeedsANewerRuntime();
  qtNeedsItsPlatformPlugin();
  filesThatOnlyLookLikePrograms();
  separateDotNetRuntime();
  dllsOfFrameworkPrograms();
  dotNetFramework();
  namesCannotAddLines();
  everyFindingExplainsItself();
  aProgramWithAnotherName();
  allowedAndInThePackage();
  skippedFiles();
  installersAreNotRead();
  dotNetFilesOfTheProgram();
  anInstallerIsNoProgram();
  annotations();
  names();
  realFolder();
  return failures != 0;
}
