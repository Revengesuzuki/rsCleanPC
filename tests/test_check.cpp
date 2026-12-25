// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/report.hpp"
#include "../src/runtime_names.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <cstdlib>
#include <fstream>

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

struct Pack : Package {
  Pack& with(const std::string& path, const std::vector<uint8_t>& bytes) {
    add(path, bytes);
    return *this;
  }
};

static Finding only(const Report& r) {
  if (r.findings.size() == 1) return r.findings[0];
  fprintf(stderr, "expected one finding, got %zu\n", r.findings.size());
  failures++;
  return {};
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
}

static void aPluginMayUseItsProgram() {
  Pack p;
  p.with("plugin.dll", dll({{"run", ""}}, {{"host.exe", {"f"}}}));
  CHECK(check(p).findings.empty() && check(p).notChecked.size() == 1);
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
}

static void missingFunction() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run", "new1", "new2", "new3", "new4", "#9"}}}));
  p.with("own.dll", dll({{"run", ""}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::missingFunction && f.error);
  CHECK(f.detail == "new1, new2, new3 and 2 more");

  // Windows may use its own dbghelp.dll instead
  Pack w;
  w.with("app.exe", exe({{"dbghelp.dll", {"NewFunction"}}}));
  w.with("dbghelp.dll", dll({{"run", ""}}));
  CHECK(only(check(w)).rule == Rule::missingFunction && !only(check(w)).error);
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

static void onlySomeWindows() {
  Pack p;
  p.with("app.exe", exe({{"vulkan-1.dll", {"x"}}}));
  CHECK(only(check(p)).rule == Rule::someWindows && !only(check(p)).error);
  Options newer;
  newer.oldestBuild = 26100;
  CHECK(check(p, newer).findings.empty());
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
  CHECK(finding(34, 44, {"_Mtx_lock", "_Mtx_init_in_situ"}).rule == Rule::olderRuntime);  // asked for the old kind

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
  Pack mfc;  // but not of MFC
  PeBuilder m = b;
  m.dlls = {{"mfc90u.dll", {"x"}}};
  mfc.with("app.exe", m.build());
  CHECK(only(check(mfc)).rule == Rule::missingRuntime && only(check(mfc)).error);
  p.with("Microsoft.VC90.CRT/msvcr90.dll", dll({{"x", ""}}));
  CHECK(check(p).findings.empty());

  Pack lines;  // the same manifest with a line for each attribute
  b.manifest = "<assembly><dependency><dependentAssembly><assemblyIdentity\n\ttype='win32'\n\tname='Microsoft.VC90.CRT'/></dependentAssembly></dependency></assembly>";
  lines.with("app.exe", b.build()).with("Microsoft.VC90.CRT/msvcr90.dll", dll({{"x", ""}}));
  CHECK(check(lines).findings.empty());
}

// Some packages carry API set files for old Windows versions. Windows 10 does not load them.
static void apiSetFilesAreIgnored() {
  Pack p;
  p.with("app.exe", exe({{"api-ms-win-core-synch-l1-1-0.dll", {"OpenProcess"}}, {"api-ms-win-made-up-l1-1-0.dll", {"x"}}}));
  p.with("api-ms-win-core-synch-l1-1-0.dll", dll({{"Sleep", ""}}));
  const Report r = check(p);
  CHECK(r.findings.empty());
  CHECK(r.notChecked.size() == 1 && r.notChecked[0].find("made-up") != std::string::npos);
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
  CHECK(check(Package{}).exitCode(false) == 2);  // nothing to check
}

static void otherKindsAreNamed() {
  PeBuilder arm, driver, net;
  arm.machine = 0xAA64;
  driver.subsystem = 1;
  driver.dlls = {{"ntoskrnl.exe", {"x"}}};
  net.dotNet = true;
  Pack p;
  p.with("arm.exe", arm.build()).with("a.sys", driver.build()).with("net.exe", net.build());
  const Report r = check(p);
  CHECK(r.findings.empty() && r.checked == 0 && r.notChecked.size() == 3 && r.exitCode(false) == 2);
}

static void normalDelayLoads() {
  Pack p;
  p.with("addon.node", dll({{"run", ""}}, {{"node.exe", {"napi_create"}, true}}));
  CHECK(check(p).findings.empty());

  Pack r;
  r.with("app.exe", exe({{"msvcp140.dll", {"x"}}})).with("msvcp140.dll", dll({{"x", ""}}, {{"concrt140.dll", {"y"}, true}}));
  CHECK(check(r).findings.empty());
}

static void installersAreNotRead() {
  PeBuilder setup;
  setup.manifest = "<assembly><assemblyIdentity name='JR.Inno.Setup'/></assembly>";
  Pack p;
  p.with("setup.exe", setup.build()).with("app.MSI", {}).with("notes.txt", {});
  const Report r = check(p);
  CHECK(r.findings.empty() && r.notChecked.size() == 1 && r.notChecked[0].starts_with("2 installers or archives"));
}

static void qtNeedsItsPlatformPlugin() {
  Pack p;
  p.with("app.exe", exe({{"Qt6Widgets.dll", {"w"}}})).with("Qt6Widgets.dll", dll({{"w", ""}}, {{"Qt6Gui.dll", {"g"}}})).with("Qt6Gui.dll", dll({{"g", ""}}));
  const Finding f = only(check(p));
  CHECK(f.rule == Rule::qtPlugin && !f.error && f.chain.size() == 3 && f.dlls[0] == "qwindows.dll");
  Options o;
  o.allowed = {"qwindows.dll"};
  CHECK(check(p, o).findings.empty());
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
  CHECK(r.notChecked.size() == 1 && r.notChecked[0].starts_with("2 files are named like programs"));
}

static void separateDotNetRuntime() {
  Pack p;
  p.with("app.exe", exe({{"kernel32.dll", {"Sleep"}}})).with("app.runtimeconfig.json", {});
  CHECK(check(p).notChecked.size() == 1 && check(p).notChecked[0].starts_with("the .NET runtime"));
  p.with("hostfxr.dll", dll({}));
  CHECK(check(p).notChecked.empty());
}

static void namesCannotAddLines() {
  Pack p;
  p.with("app.exe", exe({{"x\n::error::y\x1b[2J.dll", {"f"}}, {"own.dll", {"a\nb"}}})).with("own.dll", dll({{"run", ""}}));
  const std::string s = textReport(check(p), {}, false);
  CHECK(s.find("\n::error") == std::string::npos && s.find('\x1b') == std::string::npos && s.find("a?b") != std::string::npos);
}

// A new user has to learn which file is missing, why the program does not start and what to do.
static void everyFindingExplainsItself() {
  Pack p;
  p.with("app.exe", exe({{"own.dll", {"run"}}})).with("tool.exe", exe({{"own.dll", {"run"}}})).with("own.dll", dll({{"run", ""}}, {{"msvcp140.dll", {"x"}}, {"vcruntime140.dll", {"x"}}}));
  std::string s = textReport(check(p), {}, false);
  CHECK(s.starts_with("error: app.exe and 1 more program will not start: msvcp140.dll and vcruntime140.dll are missing\n  why: They belong to the Visual C++ runtime. "));
  CHECK(s.find("\n  how: app.exe -> own.dll -> ") != std::string::npos && s.find("\n  fix: Either link the runtime") != std::string::npos && s.find("\n  same for: tool.exe\n") != std::string::npos);

  for (int rule = 0; rule <= int(Rule::sideBySide); rule++)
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
  CHECK(s.find("\n::warning title=rsCleanPC::1 DLL that is needed later is not") != std::string::npos);
  CHECK(s.find("\n::stop-commands::secret\nerror: 100%/app.exe") != std::string::npos && s.ends_with("\n::secret::\n"));
  CHECK(githubReport(check(Package{}), {}, false, "secret").starts_with("::error title=rsCleanPC::nothing was checked"));
}

static void names() {
  for (const char* n : {"vcruntime140d.dll", "vcruntime140_1d.dll", "msvcp140d.dll", "msvcp140_1d.dll", "msvcp140d_atomic_wait.dll", "ucrtbased.dll", "msvcr120d.dll", "mfc140ud.dll", "concrt140d.dll"}) CHECK(isDebugRuntime(n));
  for (const char* n : {"vcruntime140.dll", "vcruntime140_1.dll", "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll", "mfc140u.dll", "msvcr100.dll", "ucrtbase.dll", "atl100.dll", "mfc140enu.dll"}) CHECK(!isDebugRuntime(n));
  CHECK(visualCppRuntime("msvcp140_1.dll") == 140 && visualCppRuntime("msvcr90.dll") == 90 && visualCppRuntime("vcomp140.dll") == 140);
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

int main() {
  cleanPackage();
  missingRuntime();
  runtimeOfAPlugin();
  missingDll();
  pluginProblemsAreWarnings();
  aLibraryHasNoProgram();
  aPluginMayUseItsProgram();
  debugBuild();
  missingFunction();
  forwardedFunction();
  notWhereWindowsLooks();
  wrongProcessor();
  onlySomeWindows();
  olderRuntime();
  privateAssembly();
  apiSetFilesAreIgnored();
  unreadableIsNotClean();
  otherKindsAreNamed();
  normalDelayLoads();
  mutexNeedsANewerRuntime();
  qtNeedsItsPlatformPlugin();
  filesThatOnlyLookLikePrograms();
  separateDotNetRuntime();
  namesCannotAddLines();
  everyFindingExplainsItself();
  installersAreNotRead();
  annotations();
  names();
  realFolder();
  return failures != 0;
}
