// SPDX-License-Identifier: GPL-3.0-or-later
#include "report.hpp"

#include "runtime_names.hpp"

#include <algorithm>
#include <set>

namespace cleanpc {
namespace {

template <class List>
std::string join(const List& items, const char* between) {
  std::string s;
  for (const std::string& i : items) s += (s.empty() ? "" : between) + i;
  return s;
}

std::string count(size_t n, const std::string& one, const std::string& many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

std::string listed(const std::vector<std::string>& names) {
  std::string s;
  const size_t shown = names.size() > 12 ? 10 : names.size();  // a .NET program can lack hundreds of files
  for (size_t i = 0; i < shown; i++) s += (i ? i + 1 == names.size() ? " and " : ", " : "") + names[i];
  return shown < names.size() ? s + " and " + std::to_string(names.size() - shown) + " more" : s;
}

std::string notKnown(const std::vector<std::string>& versions) { return versions.empty() ? "" : " Nothing is known about " + listed(versions) + "."; }

std::string capital(std::string s) {
  if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = char(s[0] - 'a' + 'A');
  return s;
}

// in a package without a program
std::string theDll(const Finding& f) { return f.programs.size() > 1 ? "these DLLs" : "this DLL"; }

std::string reason(const Finding& f, const std::string& windows) {
  const bool many = f.dlls.size() > 1;
  const std::string them = many ? "them" : "it", source(installedBy(f.dlls.front()).who);
  switch (f.rule) {
    case Rule::missingRuntime:
      if (!f.detail.empty()) return std::string(many ? "They belong" : "It belongs") + " to the Visual C++ runtime. The installer is in the package, but no program there seems to run it.";
      if (!f.has.empty()) return std::string(many ? "They belong" : "It belongs") + " to the Visual C++ runtime. The package has " + them + " only for " + f.has + ", and a new Windows does not have " + them + ".";
      return std::string(many ? "They belong" : "It belongs") + " to the Visual C++ runtime. The package does not have " + them + ", and neither does a new Windows.";
    case Rule::missingDll: {
      const std::string they = many ? "they are" : "it is";
      const std::string s = f.has.empty() ? capital(they) + " not in the package and not part of " : "The package has " + them + " only for " + f.has + ", and " + they + " not part of ";
      return s + windows + "." + (!source.empty() ? " " + capital(source) + " installs " + them + (isLlvmOpenMp(f.dlls.front()) ? ", and Microsoft does not allow giving " + them + " to users." : ".") : f.error ? "" : " The program that loads " + theDll(f) + " may bring " + them + ".");
    }
    case Rule::debugRuntime:
      if (!f.error && !f.detail.empty()) return std::string(many ? "They are" : "It is") + " for developers, and Microsoft does not allow giving " + (many ? "them" : "it") + " to users.";
      return std::string(many ? "They come" : "It comes") + " with Visual Studio or the Windows SDK. Users have neither.";
    case Rule::missingFunction: {
      const std::string s = f.chain[f.chain.size() - 2] + " was built with another copy of this DLL.";
      return f.has.empty() ? s : s + " Windows has its own copy, and it may use that one.";
    }
    case Rule::wrongProcessor: return "The one in the package is " + f.detail + ", and an " + f.wants + " program cannot load it.";
    case Rule::otherFolder: {
      const std::string folder = folderOf(f.detail);
      const std::string where = many ? "They are in the package " + (folder.empty() ? "in its top folder" : "in the folder " + folder) : "It is in the package as " + f.detail;
      const std::string s = where + ", but Windows does not look there.";
      return f.error ? s : s + " It works only if the program that starts or loads " + f.chain.front() + " takes care of that.";
    }
    case Rule::someWindows: return "It is only part of " + f.detail + "." + (source.empty() ? "" : " On other versions " + source + " installs it.");
    case Rule::newerWindows: {
      const std::string it = f.detail.find(' ') == std::string::npos ? "It is" : "They are";
      return f.has.empty() ? "No version since " + f.lastWithout + " is known to have " + (it == "It is" ? "it." : "them.") : it + " in " + f.has + " and later." + notKnown(f.notKnown);
    }
    case Rule::olderRuntime: return listed(f.dlls) + (many ? " are" : " is") + " version " + f.detail + " was used to build " + f.chain.front() + ". Microsoft supports only a runtime that is at least as new.";
    case Rule::qtPlugin: return "A Qt program cannot open a window without it. Qt loads it by name, so it is not in the list of DLLs that a program needs.";
    case Rule::mutexCrash: return "The runtime is version " + f.detail + ". A std::mutex built with toolset 14.40 or later makes it crash at the first lock.";
    case Rule::sideBySide: return std::string(many ? "They belong" : "It belongs") + " to Visual C++ 2005 or 2008. Windows Server 2022 has its own copy for programs like this one. Other versions probably have it too, but that was not tried.";
    case Rule::dotNetReference:
      return f.chain.front() + " refers to " + them + ", and " + (many ? "they are" : "it is") + " neither in the package nor part of .NET Framework. The program fails when it first needs " + (many ? "one of them" : "it") + ", which can be right at the start.";
    case Rule::dotNetFile:
      if (!f.error) return f.detail + " lists " + them + ", and files in the package refer to " + them + ". The program can start without " + them + ", and fails if it comes to need " + (many ? "one of them." : "it.");
      if (f.detail == "program") return f.chain.front() + " only starts .NET. The program itself is in this DLL.";
      if (f.detail == "settings") return "It says which .NET the program needs, and " + f.chain.front() + " does not start without it.";
      return std::string(many ? "They are" : "It is") + " part of .NET, and the package brings its own .NET for this program.";
    case Rule::dotNet:
      if (f.has.empty()) return "Windows does not have it. Without it, users get a message and a download link instead of the program.";
      return windows + " comes with .NET Framework " + f.has + ". For another version, users get a message that asks them to install it first.";
  }
  return {};
}

// Why the runtime cannot be linked into the program, or nothing when it can.
std::string onlyAsDll(const Finding& f) {
  std::vector<std::string> dlls, files;
  for (const std::string& n : f.onlyAsDll) (hasNoStaticVersion(n) ? dlls : files).push_back(n);
  std::string s;
  if (!dlls.empty()) s += " There is no static version of " + listed(dlls) + ".";
  if (!files.empty()) s += " C++/CLI does not allow /MT, and " + files.front() + (files.size() > 1 ? " and " + std::to_string(files.size() - 1) + " more are" : " is") + " built with it.";
  return s;
}

// The rest of the runtime that has to go with it, which the program itself does not ask for.
std::string with(const Finding& f) {
  if (f.together.empty()) return {};
  std::vector<std::string> names;
  std::set<std::string> users;
  for (const auto& [name, user] : f.together) names.push_back(name), users.insert(user);
  return ", together with " + listed(names) + ", which " + (users.size() > 1 ? "these need" : *users.begin() + " needs") + (isMinGwRuntime(names[0]) ? " in MSYS2" : "");
}

std::string fix(const Finding& f, bool library, bool action) {
  const std::string it = f.dlls.size() > 1 ? "them" : "it", dll = f.dlls.front();
  const std::string beside = f.programs.size() > 1 ? std::string(library ? "next to each of these DLLs" : "next to each of these programs") : "next to " + f.chain.front();
  const std::string allow = action ? "add " + join(f.dlls, " ") + " to allow" : "use --allow " + join(f.dlls, " --allow ");
  const std::string how = visualCppRuntime(dll) && visualCppRuntime(dll) < 140 ? " (/MT)" : " (/MT in Visual C++, crt-static in Rust)";
  // a DLL can come finished from somebody else, and then only its maker can build it in another way
  const std::string link = "link the runtime into " + std::string(f.dllUsers.empty() ? "your program" : f.neededBy.size() > 1 ? "every file that needs it, if you build them all yourself" : *f.dllUsers.begin() + ", if you build it yourself") + how;
  // these are installed for the whole PC, so a copy in the package is the wrong advice
  const Installer installer = installedBy(dll);
  const std::string tell = installer.who.empty() || installer.mayShip ? "" : "Say in your README that users need " + std::string(installer.who) + ", and " + allow;
  // next to the program these work only together with their manifest, and the folder that comes with the compiler has both
  std::set<std::string> assemblies;
  for (const std::string& n : f.dlls)
    if (const std::string a = sideBySideAssembly(n); !a.empty()) assemblies.insert(a);
  const bool folders = assemblies.size() > 1;
  const std::string named = listed({assemblies.begin(), assemblies.end()});
  const std::string runtime = assemblies.empty() ? it : (folders ? "the folders " : "the folder ") + named + (folders ? " that come" : " that comes") + " with your compiler";
  const std::string shared = onlyAsDll(f), copy = "the copy from the NuGet package " + std::string(installer.package);
  const std::string place = (f.twoFolders ? "next to the program and " : "") + beside + with(f);
  const std::string manifest = assemblies.empty() ? "" : " A manifest in the program has to name " + (f.detail.empty() ? folders ? "them" : "it" : named) + ".";
  const std::string where = f.twoFolders ? " How the program loads that file decides in which of the two Windows looks." : "";
  const bool own = f.dllUsers.empty();
  switch (f.rule) {
    case Rule::missingRuntime: {
      const std::string bring = library ? " If the program that loads " + theDll(f) + " brings " + it + ", " + allow : "";
      if (!f.detail.empty()) return "Tell users to run it first, or " + (own && shared.empty() ? link : "put " + runtime + " " + place) + "." + manifest + shared;
      if (!shared.empty()) return "Put " + runtime + " " + place + "." + where + manifest + shared + bring;
      if (own) return "Either " + link + ", or put " + runtime + " " + place + "." + manifest;
      return "Put " + runtime + " " + place + "." + where + manifest + " Or " + link + "." + bring;
    }
    case Rule::missingDll:
      if (isLlvmOpenMp(dll)) return "Build with /openmp instead of /openmp:llvm, and ship vcomp140.dll.";
      // Windows looks into PATH, and Java does not put its folders there. jvm.dll is in bin\server and needs a DLL from bin: www.oracle.com/java/technologies/jni-j2sdk-faq.html
      if (dll == "jvm.dll" && f.error) return "Say in your README that users need Java and have to add its folders bin and bin\\server to PATH, and " + allow;
      if (!installer.package.empty() && !installer.who.empty()) return "Put " + copy + " " + beside + ". Or say in your README that users need " + std::string(installer.who) + ", and " + allow;
      if (!tell.empty()) return tell;
      if (isMinGwRuntime(dll) && own) return "Link with -static, or put " + it + " " + place + ".";
      if (isMinGwRuntime(dll)) return "Put " + it + " " + place + ". Or link with -static, if you build every file that needs " + it + " yourself.";
      if (!f.error) return "Put " + it + " " + beside + ", unless that program brings " + it + ". Then " + allow;
      return "Put " + it + " " + beside + ". If users have to install " + it + " themselves, say so in your README and " + allow;
    case Rule::debugRuntime: {
      const std::string& user = f.chain[f.chain.size() - 2];
      // the DLLs of the debug runtime need each other
      if (f.programs.contains(user) || isDebugRuntime(lower(user.substr(user.rfind('/') + 1)))) return "Build the Release configuration and ship that.";
      return "Ship the Release build of " + user + ", or leave the file out if nothing needs it.";
    }
    case Rule::missingFunction: return "Ship the " + dll + " that " + f.chain[f.chain.size() - 2] + " was built with.";
    case Rule::wrongProcessor: return "Put the " + f.wants + " version of " + dll + " " + beside + ".";
    case Rule::otherFolder:
      if (f.error) return "Put " + it + " " + beside + ". If a script sets PATH before it starts the program, " + allow;
      return (f.dlls.size() > 1 ? "Put copies " : "Put a copy ") + beside + ", or " + allow;
    case Rule::someWindows: {
      if (!tell.empty()) return tell;
      const std::string raise = std::string("raise the oldest Windows you support ") + (action ? "(windows)." : "(--windows).");
      if (!installer.package.empty()) return "Ship " + copy + ", or " + raise;
      // a DLL of Windows is not for shipping, and some are gone from newer versions
      const std::string newest(kWindowsBuilds.back().name), without = ". " + newest + " does not have it.";
      const bool gone = !f.detail.ends_with(newest);
      if (f.programs.empty()) return "If the program works without " + it + ", " + allow + (gone ? without : ". If not, " + raise);
      return "Load it only where Windows has it (/DELAYLOAD in Visual C++), or " + (gone ? "do without it" + without : raise);
    }
    case Rule::newerWindows: {
      const bool many = f.detail.find(' ') != std::string::npos;
      const std::string raise = f.has.empty() ? "" : std::string(", or raise the oldest Windows you support ") + (action ? "(windows)" : "(--windows)");
      const std::string& user = f.chain[f.chain.size() - 2];
      if (f.dllUsers.contains(user)) return "Ship a version of " + user + " that does not need " + (many ? "them" : "it") + raise + ".";
      if (f.has.empty()) return "Do without " + std::string(many ? "them." : "it.");
      return (f.detail.empty() ? "Load it only where Windows has it (/DELAYLOAD in Visual C++)" : "Ask for " + std::string(many ? "them" : "it") + " with GetProcAddress while the program runs") + raise + ".";
    }
    case Rule::qtPlugin: return "Run windeployqt, or put it into a folder named platforms " + beside + ". If the program has no windows, " + allow;
    case Rule::olderRuntime:
    case Rule::mutexCrash: return "Replace the runtime DLLs in the package with version " + f.wants + " or later. It is in the folder VC\\Redist of Visual Studio and in the newest Visual C++ Redistributable.";
    case Rule::sideBySide:
      if (own && shared.empty()) return capital(link) + ", or put " + runtime + " " + place + ".";
      return "Put " + runtime + " " + place + "." + where + shared + (shared.empty() ? " Or " + link + "." : "");
    case Rule::dotNetFile: return f.error || f.dlls.size() > 12 ? "Ship every file that dotnet publish writes." : "Ship every file that dotnet publish writes, or " + allow;
    case Rule::dotNetReference: return "Ship every DLL that the build puts next to the program. If users have to install " + it + " themselves, say so in your README and " + (f.dlls.size() > 12 ? "allow them." : allow);
    case Rule::dotNet: {
      const std::string say = ", or say in your README what users have to install and " + allow;
      if (f.has.empty()) return "Publish with -r win-" + f.wants + " --self-contained" + say;
      // learn.microsoft.com/dotnet/framework/migration-guide/how-to-configure-an-app-to-support-net-framework-4-or-4-5
      const bool old = f.detail == ".NET Framework 3.5";
      return "Build it for .NET Framework " + f.has + (old ? ", add <supportedRuntime version=\"v4.0\"/> to " + (f.programs.size() > 1 ? "the .exe.config of each program" : f.chain.front() + ".config") : "") + say;
    }
  }
  return {};
}

std::string details(const Finding& f, const std::string& indent, const std::string& windows, bool library, bool action) {
  std::string s = indent + "why: " + reason(f, windows) + "\n";
  if (f.chain.size() > 2) s += indent + "how: " + join(f.chain, " -> ") + "\n";
  s += indent + "fix: " + fix(f, library, action) + "\n";
  for (const auto& [dll, user] : f.later) s += indent + "also: " + dll + " is missing too. It is not needed at the start, but " + user + " needs it.\n";
  const std::set<std::string>& all = f.programs.size() > 1 ? f.programs : f.neededBy;
  std::set<std::string_view> chain(f.chain.begin(), f.chain.end());
  // The last one is the name of a DLL and no path. In the top folder both look the same, and a DLL can need itself.
  if (f.chain.size() > 1 && f.rule != Rule::olderRuntime && f.rule != Rule::mutexCrash) chain = {f.chain.begin(), f.chain.end() - 1};
  std::vector<std::string> others;
  for (const std::string& n : all)
    if (!f.needLater.contains(n) && !chain.contains(n)) others.push_back(n);
  if (!others.empty()) {
    const size_t more = others.size() > 4 ? others.size() - 3 : 0;
    if (more) others.resize(3), others.push_back(std::to_string(more) + " more");
    s += indent + "same for: " + listed(others) + "\n";
  }
  return s;
}

std::string oldestWindows(const Options& o) {
  for (const WindowsBuild& b : kWindowsBuilds)
    if (b.build >= o.oldestBuild) return std::string(b.name);
  return "Windows";
}

// Authors have to say this in their README, and otherwise find it out by trying.
std::string oldestLine(const OldestWindows& o) {
  if (!o.looked) return {};
  const auto missing = [&] { return o.lacks + " does not have " + (o.needs.empty() ? "" : o.needs + " in ") + o.dll + ", which " + o.program + " needs"; };
  const std::string unsure = notKnown(o.notKnown);
  if (o.name.empty()) return "oldest Windows: not known." + (o.lacks.empty() ? "" : " " + missing() + ".") + unsure + "\n";
  return "oldest Windows: " + o.name + " with its updates" + (o.lacks.empty() ? ", or an older one that was not looked at." : ". " + missing() + " at start.") + unsure + "\n";
}

std::string nothingChecked(const Report& r) {
  return r.onlyDotNetDlls ? "nothing was checked: what a .NET DLL needs depends on the program that loads it, and there is no program here"
                          : "nothing was checked: no x86, x64 or arm64 program or DLL could be read";
}

constexpr size_t kMaxUnread = 20;

std::string comparisonText(const Comparison& c) {
  std::string s = "compared with " + printable(c.with) + ":\n";
  if (c.nothingChecked) return s + "  nothing could be checked there\n";
  if (c.incomplete) s += "  a file could not be read, so this can be incomplete\n";
  constexpr size_t kMost = 20;
  size_t n = 0;
  for (const auto* list : {&c.worse, &c.better})
    for (const std::string& line : *list)
      if (++n <= kMost) s += "  " + line + "\n";
  if (n > kMost) s += "  and " + std::to_string(n - kMost) + " more\n";
  return n ? s : s + "  no difference in the errors, the warnings above and the oldest Windows\n";
}

// The same escapes as in GitHub's own toolkit.
std::string annotation(const std::string& kind, const std::string& text) {
  std::string s = "::" + kind + " title=rsCleanPC::";
  for (char c : text) s += c == '%' ? "%25" : c == '\r' ? "%0D" : c == '\n' ? "%0A" : std::string(1, c);
  return s + "\n";
}

}  // namespace

// What the user asked about goes first: which program does not start, and because of which file.
std::string headline(const Finding& f, bool library) {
  const std::string dlls = listed(f.dlls), are = f.dlls.size() > 1 ? " are" : " is";
  std::string who = f.chain.front();
  if (f.programs.size() > 1) who += " and " + count(f.programs.size() - 1, library ? "more DLL" : "more program", library ? "more DLLs" : "more programs");
  const std::string does = f.programs.empty() ? "work: " : library ? "load: " : "start: ";
  const std::string fails = who + " will not " + does, may = who + " may not " + does;
  switch (f.rule) {
    case Rule::missingRuntime:
      if (!f.detail.empty()) return may + dlls + are + " only there after " + f.detail + " has run";
      return fails + dlls + are + " missing";
    case Rule::missingDll: return (f.error ? fails : may) + dlls + are + " missing";
    case Rule::debugRuntime:
      if (!f.error && !f.detail.empty()) return "debug files in the package: " + dlls;
      return fails + "debug build, and " + dlls + are + " missing";
    case Rule::missingFunction: return (f.has.empty() ? fails : may) + dlls + " does not have " + f.detail;
    case Rule::wrongProcessor: return fails + dlls + " is for " + f.has + ", not for " + f.wants;
    case Rule::otherFolder: return (f.error ? fails : may) + dlls + are + " in another folder";
    case Rule::someWindows: return may + "some versions of Windows do not have " + dlls;
    case Rule::newerWindows: return who + (library ? " will not load on " : " will not start on ") + f.wants + ", which does not have " + (f.detail.empty() ? dlls : f.detail + " in " + dlls);
    case Rule::olderRuntime: return "the Visual C++ runtime in the package is too old for " + f.chain.front();
    case Rule::qtPlugin: return may + "the Qt plugin " + dlls + " is missing";
    case Rule::mutexCrash: return f.chain.front() + " will crash: the packaged " + dlls + " is too old";
    case Rule::sideBySide: return may + dlls + are + " not in the package";
    case Rule::dotNetReference: return who + " may not work: " + dlls + are + " missing";
    case Rule::dotNetFile: return (f.error ? fails : who + " may not work: ") + dlls + are + " missing";
    case Rule::dotNet: return who + (f.programs.size() > 1 ? " need " : " needs ") + (f.has.empty() ? "the " + f.detail + ", which is not in the package" : f.detail);
  }
  return {};
}

static std::string text(const Report& r, const Options& o, bool warningsFail, bool action, const Comparison* c) {
  std::string s, later;
  size_t laterCount = 0;
  bool elsewhere = false;  // one of them is there for another processor
  const std::string windows = oldestWindows(o);
  const bool library = !r.programs;
  for (const Finding& f : r.findings) {
    if (f.isOnlyListed(library)) {
      later += "  " + f.dlls.front() + ", needed by " + f.chain.front();
      if (f.neededBy.size() > 1) later += " and " + std::to_string(f.neededBy.size() - 1) + " more";
      if (!f.has.empty()) later += " (only there for " + f.has + ")", elsewhere = true;
      if (const Installer i = installedBy(f.dlls.front()); !i.who.empty()) later += " (" + std::string(i.who) + " installs it)";
      later += "\n";
      laterCount++;
      continue;
    }
    s += (f.error ? "error: " : "warning: ") + headline(f, library) + "\n" + details(f, "  ", windows, library, action) + "\n";
  }
  if (!later.empty()) {
    const bool many = laterCount > 1;
    s += "warning: " + count(laterCount, "DLL is", "DLLs are") + " missing, but no program needs " + (many ? "them" : "it") + " to start\n" + later;
    s += "  why: Not in the package" + std::string(elsewhere ? ", or only for another processor," : "") + " and not part of " + windows + ". What needs " + (many ? "them" : "it") + " does not load, or fails when it first uses " + (many ? "them" : "it") + ".\n";
    s += "  fix: Ship " + std::string(many ? "them" : "it") + ", or leave out the files that need " + (many ? "them" : "it") + ". What users install themselves can go into " + (action ? "allow" : "--allow") + ".\n\n";
  }
  if (!r.unread.empty()) {
    s += "could not be read, so nothing is known about:\n";
    for (size_t i = 0; i < r.unread.size() && i < kMaxUnread; i++) s += "  " + r.unread[i].path + ": " + r.unread[i].why + "\n";
    if (r.unread.size() > kMaxUnread) s += "  and " + std::to_string(r.unread.size() - kMaxUnread) + " more\n";
    s += "\n";
  }
  if (!r.notChecked.empty()) {
    s += "not checked:\n";
    for (const std::string& n : r.notChecked) s += "  " + n + "\n";
    s += "\n";
  }
  if (!r.allowed.empty()) s += "allowed: " + join(r.allowed, ", ") + "\n";
  for (const std::string& dll : o.allowed)
    if (!r.allowed.contains(dll)) s += "allowed: " + printable(dll) + " (had no effect)\n";
  for (const auto& [path, n] : r.skipped) s += "skipped: " + printable(path) + " (" + (n ? count(n, "file", "files") : "no such file") + ")\n";

  const size_t errors = r.errors(), warnings = r.findings.size() - errors;
  if (!r.checked) {
    s += nothingChecked(r) + "\n";
    return s;
  }
  s += count(r.checked, "file", "files") + " checked for " + windows + " and later: " + count(errors, "error", "errors") + ", " + count(warnings, "warning", "warnings");
  if (r.exitCode(warningsFail) == 2) s += ", incomplete";
  s += "\n" + oldestLine(r.oldest);
  if (c) s += comparisonText(*c);
  s += "DLLs that a program loads by name while running cannot be seen here.\n";
  return s;
}

std::string textReport(const Report& r, const Options& o, bool warningsFail, const Comparison* c) { return utf8Only(text(r, o, warningsFail, false, c)); }

std::string githubReport(const Report& r, const Options& o, bool warningsFail, const std::string& token, const Comparison* c) {
  std::string s;
  size_t unusable = 0;  // DLLs that no program needs at start
  for (const Finding& f : r.findings) {
    if (f.isOnlyListed(!r.programs)) {
      unusable++;
      continue;
    }
    std::string message = headline(f, !r.programs) + "\n" + details(f, "", oldestWindows(o), !r.programs, true);
    message.pop_back();
    s += annotation(f.error ? "error" : "warning", message);
  }
  if (unusable) s += annotation("warning", count(unusable, "DLL that is needed later is", "DLLs that are needed later are") + " missing. The log has the names.");
  if (!r.unread.empty()) s += annotation("error", count(r.unread.size(), "file", "files") + " could not be read, so nothing is known about " + (r.unread.size() > 1 ? "them" : "it") + ": " + r.unread[0].path + ": " + r.unread[0].why);
  if (!r.checked) s += annotation("error", nothingChecked(r));
  if (c && c->nothingChecked) s += annotation("warning", "nothing could be checked in " + printable(c->with));
  if (c && !c->worse.empty()) s += annotation("notice", comparisonText(*c));
  return utf8Only(s + "::stop-commands::" + token + "\n" + text(r, o, warningsFail, true, c) + "::" + token + "::\n");
}

}  // namespace cleanpc
