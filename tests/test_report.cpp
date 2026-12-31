// Compares whole reports with reports.txt, so that a change of any sentence is seen.
// "test_report write" makes that file again. Read the difference before you keep it.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/report.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace cleanpc;
using Dll = PeBuilder::Dll;

namespace {

using Names = std::vector<std::string>;

std::string all_;

void add(const std::string& title, const std::string& text) { all_ += "=== " + title + "\n" + text + "\n"; }

Names dlls(size_t n, const std::string& first = "x.dll") {
  Names r{first};
  while (r.size() < n) r.push_back(std::string(1, char('a' + r.size() - 1)) + ".dll");
  return r;
}

// One finding of every kind and with every detail that changes a sentence.
Report everyKind(size_t count, bool library, size_t programs, bool all = true) {
  Report r;
  r.checked = 2, r.programs = library ? 0 : programs;
  const auto finding = [&](Rule rule, bool error, const std::string& detail = "", const std::string& has = "", const std::string& first = "x.dll") {
    Finding f;
    f.rule = rule, f.error = error, f.detail = detail, f.has = has, f.wants = rule == Rule::olderRuntime || rule == Rule::mutexCrash ? "14.44" : "x64", f.dlls = dlls(count, first);
    f.chain = library ? Names{"own.dll", first} : Names{"app.exe", first};
    f.programs = f.neededBy = {f.chain[0]};
    if (library) f.dllUsers = f.neededBy;
    if (programs > 1) f.programs.insert("tool.exe");
    if (programs > 2) {
      f.chain.insert(f.chain.begin() + 1, "lib/between.dll");
      f.programs.insert({"b.exe", "c.exe"});
    }
    r.findings.push_back(f);
  };
  for (bool error : {true, false}) finding(Rule::missingDll, error), finding(Rule::missingDll, error, "", "x86");
  for (const char* dll : {"libstdc++-6.dll", "nvcuda.dll", "python3.dll"}) finding(Rule::missingDll, true, "", "", dll);
  finding(Rule::missingDll, false, "", "", "jvm.dll");
  finding(Rule::missingRuntime, true), finding(Rule::missingRuntime, true, "", "x86"), finding(Rule::missingRuntime, false, "vc_redist.x64.exe");
  finding(Rule::missingFunction, true, "f, g"), finding(Rule::missingFunction, false, "f", "Windows");
  finding(Rule::wrongProcessor, true, "lib/x.dll", "x86");
  for (const char* where : {"lib/x.dll", "x.dll"}) finding(Rule::otherFolder, true, where), finding(Rule::otherFolder, false, where);
  // the same when DLLs need them, and in a folder of their own
  for (bool two : {false, true})
    for (const char* dll : {"vcruntime140.dll", "msvcr120.dll", "libgcc_s_seh-1.dll"})
      for (bool installer : {false, true}) {
        const bool visual = dll[0] != 'l';
        if (installer && !visual) continue;
        finding(visual ? Rule::missingRuntime : Rule::missingDll, visual ? !installer : true, installer ? "vc_redist.x64.exe" : "", "", dll);
        Finding& f = r.findings.back();
        f.dllUsers = {"lib/own.dll"}, f.twoFolders = two;
        if (two) f.programs.clear();
        if (count > 1) f.neededBy.insert("lib/own.dll"), f.together = {{"n1.dll", f.dlls[0]}, {"n2.dll", two ? f.dlls[1] : f.dlls[0]}};
      }
  finding(Rule::someWindows, false, "Windows 11 25H2"), finding(Rule::someWindows, false, "Windows 11 25H2", "", "vulkan-1.dll"), finding(Rule::someWindows, false, "Windows 11 25H2", "", "python3.dll");
  for (const char* functions : {"", "GetNew", "GetNew, GetNewer"})
    for (const char* since : {"Windows 11 24H2", ""}) {
      finding(Rule::newerWindows, false, functions, since, *functions ? "kernel32.dll" : "api-ms-win-core-new-l1-1-0.dll");
      Finding& f = r.findings.back();
      f.wants = "Windows 10 22H2";
      if (!*since) f.lastWithout = "Windows 11 24H2";
      if (count > 1) f.dllUsers = {programs > 2 ? "lib/between.dll" : "lib/own.dll"}, f.notKnown = {"Windows 11 21H2", "Windows 11 22H2"};
    }
  if (!all) return r;
  finding(Rule::debugRuntime, true), finding(Rule::debugRuntime, false), finding(Rule::debugRuntime, false, "shipped");
  finding(Rule::olderRuntime, false, "14.36 but 14.44"), finding(Rule::mutexCrash, true, "14.34"), finding(Rule::mutexCrash, false, "14.34");
  finding(Rule::qtPlugin, false), finding(Rule::sideBySide, false, "", "", "msvcr90.dll");
  finding(Rule::dotNetReference, false);
  for (const char* dll : {"msvcr90.dll", "vcruntime140d.dll"}) {
    finding(dll[0] == 'm' ? Rule::sideBySide : Rule::debugRuntime, false, "", "", dll);
    r.findings.back().dllUsers = {"lib/own.dll"};
    if (count > 1) r.findings.back().dllUsers.insert("lib/more.dll"), r.findings.back().twoFolders = true;
  }
  for (const char* why : {"program", "settings", "runtime"}) finding(Rule::dotNetFile, true, why);
  finding(Rule::dotNetFile, false, "app.deps.json");
  finding(Rule::dotNet, false, ".NET 8.0 Runtime"), finding(Rule::dotNet, false, ".NET Framework 4.8.1", "4.8"), finding(Rule::dotNet, false, ".NET Framework 3.5", "4.8");
  return r;
}

void everySentence() {
  add("one DLL and one program", textReport(everyKind(1, false, 1), {}, false));
  add("two DLLs and two programs", textReport(everyKind(2, false, 2), {}, false));
  add("a longer way and four programs, for GitHub", githubReport(everyKind(2, false, 4, false), {}, true, "token"));
  add("a library", textReport(everyKind(1, true, 1, false), {}, false));
  add("two libraries", textReport(everyKind(2, true, 2, false), {}, true));
}

void longLists() {
  Report r;
  r.programs = r.checked = 1;
  for (size_t n : {3u, 12u, 13u})
    for (Rule rule : {Rule::missingDll, Rule::dotNetFile, Rule::dotNetReference}) {
      Finding f;
      f.rule = rule, f.detail = "app.deps.json", f.error = rule == Rule::missingDll, f.dlls = dlls(n), f.chain = {"app.exe", "x.dll"}, f.programs = {"app.exe"};
      for (size_t i = 0; i < (n == 12 ? 4 : n / 3 + 1); i++) f.neededBy.insert(std::to_string(i) + ".dll");
      f.neededBy.insert("app.exe");
      if (n == 3) f.later = {{"later.dll", "a/plugin.dll"}, {"more.dll", "b/plugin.dll"}};
      r.findings.push_back(f);
    }
  add("long lists", textReport(r, {}, false));
}

// DLLs that no program needs to start share one list.
void neededLater() {
  Report r;
  r.programs = r.checked = 1;
  Finding f;
  f.rule = Rule::missingDll, f.dlls = {"own.dll"}, f.chain = {"a.dll", "own.dll"}, f.neededBy = {"a.dll"};
  r.findings = {f};
  add("one that is needed later", textReport(r, {}, false) + githubReport(r, {}, false, "token"));
  f.dlls = {"jvm.dll"}, f.neededBy = {"a.dll", "b.dll", "c.dll"};
  r.findings.push_back(f);
  add("two that are needed later", textReport(r, {}, false) + githubReport(r, {}, false, "token"));
}

void theEnd() {
  Options o;
  o.oldestBuild = 22000, o.allowed = {"a.dll", "b.dll", "c.dll", "d\n.dll"};
  Report r;
  r.checked = 1, r.allowed = {"a.dll", "b.dll"}, r.skipped = {{"one", 1}, {"two\x1b", 2}, {"none", 0}};
  add("nothing found", textReport(r, o, false));
  o.oldestBuild = 99999;
  for (size_t n : {1u, 2u, 20u, 21u}) {
    r.unread.clear();
    for (size_t i = 0; i < n; i++) r.unread.push_back({std::to_string(i) + ".exe", "it is encrypted"});
    add(std::to_string(n) + " that could not be read", textReport(r, {}, false) + (n < 3 ? githubReport(r, o, false, "token") : ""));
  }
  r = {};
  add("nothing to check", textReport(r, {}, false) + githubReport(r, {}, false, "token"));
  r.onlyDotNetDlls = true;
  add("only .NET DLLs", textReport(r, {}, false) + githubReport(r, {}, false, "token"));
  r = {};
  r.checked = 2;
  Finding f;
  f.rule = Rule::qtPlugin, f.dlls = {"qwindows.dll"}, f.chain = {"app.exe", "qwindows.dll"}, f.programs = {"app.exe"};
  r.findings = {f};
  r.unread = {{"b.exe", "it is encrypted"}};
  add("a warning in an incomplete check", textReport(r, {}, false));
  add("the same when warnings fail", textReport(r, {}, true));
}

void oldestWindows() {
  Report r;
  r.programs = r.checked = 1;
  r.oldest.looked = true, r.oldest.name = "Windows 10 1607";
  std::string all = textReport(r, {}, false);
  r.oldest = {"Windows 10 1809", true, "Windows 10 1803", "app.exe", "CreatePseudoConsole", "kernel32.dll", {}};
  all += textReport(r, {}, false) + githubReport(r, {}, false, "token");
  r.oldest = {"Windows 10 1903", true, "Windows 10 1809", "app.exe", "", "icu.dll", {"Windows 10 2004", "Windows 10 20H2"}};
  all += textReport(r, {}, false);
  r.oldest.name.clear();
  all += textReport(r, {}, false);
  r.oldest = {"", true, "", "", "", "", {"Windows 11 25H2"}};
  add("the oldest Windows", all + textReport(r, {}, false));
}

struct Pack : Package {
  Pack& with(const std::string& path, const PeBuilder& b) {
    add(path, PeBuilder(b).build());
    return *this;
  }
  Pack& with(const std::string& path, const std::string& text = "") {
    add(path, std::vector<uint8_t>(text.begin(), text.end()));
    return *this;
  }
};

// Everything that the check only mentions, once and twice.
void notes() {
  PeBuilder app, icons, other, driver, managed, plugin, elsewhere;
  app.dlls = {{"kernel32.dll", {"Sleep"}}, {"api-ms-win-made-up-l1-1-0.dll", {"x"}}};
  icons.isDll = plugin.isDll = elsewhere.isDll = managed.isDll = true;
  icons.dlls = {{"vcruntime140.dll", {"memset"}}};
  other.machine = 0x1C4;
  driver.subsystem = 1;
  managed.dotNet = true;
  managed.references = {"mscorlib", "Optional"};
  plugin.dlls = {{"host.exe", {"f"}}, {"elsewhere.dll", {"f"}}};
  elsewhere.exports = {{"f", ""}};
  PeBuilder framework = managed;
  framework.isDll = false, framework.references = {"mscorlib", "Lib"};
  const std::string config = R"({"runtimeOptions": {"framework": {"name": "Microsoft.NETCore.App", "version": "8.0.0"}}})";
  Pack p;
  p.with("app.exe", app).with("icons.dll", icons).with("arm.exe", other).with("a.sys", driver).with("lib/elsewhere.dll", elsewhere).with("plugins/a.dll", plugin);
  p.with("App.Main.exe", framework).with("Lib.dll", managed).with("a.zip").with("text.dll", "hello").with("tool.runtimeconfig.json", config);
  add("one of each note", textReport(check(p), {}, false));
  other.isDll = true;
  managed.references = {"mscorlib", "Optional", "Another"};
  app.dlls.push_back({"ext-ms-made-up-l1-1-0.dll", {"x"}});
  plugin.dlls[0].name = "second.exe";
  p.with("icons2.dll", icons).with("arm.dll", other).with("b.sys", driver).with("plugins/b.dll", plugin).with("lib/Lib.dll", managed).with("b.7z").with("text2.dll", "hello").with("second.runtimeconfig.json", config).with("again.exe", app);
  add("two of each note", textReport(check(p), {}, false));

  // a published .NET program whose list names more than there is
  std::string host = "App.dll" + std::string(1, '\0');
  for (char c : std::string("hostfxr.dll")) host += c, host += '\0';
  std::vector<uint8_t> exe = PeBuilder().build();
  exe.insert(exe.end(), host.begin(), host.end());
  managed.references = {"System.Runtime"};
  for (const char* unused : {"\"one.dll\": {}", "\"one.dll\": {}, \"two.dll\": {}"}) {
    Pack published;
    published.add("App.exe", exe);
    published.with("App.dll", managed).with("App.runtimeconfig.json", config).with("App.deps.json", R"({"runtimeTarget": {"name": "t"}, "targets": {"t": {"App/1.0": {"runtime": {"App.dll": {}, )" + std::string(unused) + "}}}}}");
    add("a list of files with " + std::string(unused), textReport(check(published), {}, false));
  }
}

}  // namespace

int main(int argc, char** argv) {
  everySentence();
  longLists();
  neededLater();
  theEnd();
  oldestWindows();
  notes();
  const std::filesystem::path path = std::filesystem::path(__FILE__).parent_path() / "reports.txt";
  if (argc > 1 && argv[1] == std::string("write")) return std::ofstream(path, std::ios::binary) << all_ ? 0 : 1;
  std::stringstream expected;
  expected << std::ifstream(path).rdbuf();
  std::istringstream before(expected.str()), now(all_);
  std::string a, b;
  for (int line = 1; failures < 10; line++) {
    const bool more = bool(std::getline(before, a)), here = bool(std::getline(now, b));
    if (!more && !here) break;
    if (more == here && a == b) continue;
    fprintf(stderr, "reports.txt:%d:\n  %s\n  %s\n", line, more ? a.c_str() : "(the end)", here ? b.c_str() : "(the end)");
    failures++;
  }
  return failures != 0;
}
