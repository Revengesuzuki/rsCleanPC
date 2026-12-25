// SPDX-License-Identifier: GPL-3.0-or-later
#include "report.hpp"

#include "runtime_names.hpp"

namespace cleanpc {
namespace {

template <class List>
std::string join(const List& items, const char* between) {
  std::string s;
  for (const std::string& i : items) s += (s.empty() ? "" : between) + i;
  return s;
}

// Names come out of files, so they must not be able to control the terminal.
std::string safe(std::string s) {
  for (char& c : s)
    if ((c >= 0 && c < 32 && c != '\n') || c == 127) c = '?';
  return s;
}

std::string count(size_t n, const std::string& one, const std::string& many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

std::string headline(const Finding& f) {
  const std::string dlls = join(f.dlls, ", ");
  switch (f.rule) {
    case Rule::missingRuntime:
      if (!f.detail.empty()) return "the Visual C++ runtime is only there after " + f.detail + " has run: " + dlls;
      return "the Visual C++ runtime is not in the package: " + dlls;
    case Rule::missingDll: return dlls + " is not in the package and not part of Windows";
    case Rule::debugRuntime: return "debug build: " + dlls + (f.dlls.size() > 1 ? " are" : " is") + " only installed with Visual Studio";
    case Rule::missingFunction: return "the packaged " + dlls + " does not have " + f.detail;
    case Rule::wrongProcessor: return f.detail + " is built for a different processor than the file that needs it";
    case Rule::otherFolder: return dlls + " is in the package, but not where Windows looks: " + f.detail;
    case Rule::someWindows: return dlls + " is only part of " + f.detail;
    case Rule::olderRuntime: return "the packaged runtime is version " + f.detail + " was used to build a file that needs it: " + dlls;
  }
  return {};
}

std::string fix(const Finding& f) {
  switch (f.rule) {
    case Rule::missingRuntime:
      if (!f.detail.empty()) return "Make sure users run it, or link the runtime into the program (/MT, or crt-static in Rust).";
      return "Link it into the program (/MT, or crt-static in Rust), or ship these DLLs next to the exe.";
    case Rule::missingDll:
      if (isMinGwRuntime(f.dlls.front())) return "Link with -static, or ship the DLL next to the exe.";
      return "Ship it next to the exe. If users have to install it themselves, say so in the README and pass --allow " + f.dlls.front() + ".";
    case Rule::debugRuntime: return "Ship a release build.";
    case Rule::missingFunction: return "Ship the version of the DLL that the program was built with.";
    case Rule::wrongProcessor: return "Ship the DLL for the same processor.";
    case Rule::otherFolder: return "Move it next to the exe, unless the program sets the search path itself.";
    case Rule::someWindows: return "Ship it, or make sure the program also works without it.";
    case Rule::olderRuntime: return "Ship the runtime that comes with the newer compiler. Microsoft does not support an older one.";
  }
  return {};
}

}  // namespace

std::string textReport(const Report& r, const Options& o, bool warningsFail) {
  std::string s, later;
  for (const Finding& f : r.findings) {
    if (f.rule == Rule::missingDll && !f.error) {  // plugins can have dozens of these
      later += "  " + f.dlls.front() + ", needed by " + f.chain.front();
      if (f.neededBy.size() > 1) later += " and " + std::to_string(f.neededBy.size() - 1) + " more";
      later += "\n";
      continue;
    }
    s += (f.error ? "error: " : "warning: ") + headline(f) + "\n  " + join(f.chain, " -> ") + "\n";
    if (f.neededBy.size() > 1) s += "  " + count(f.neededBy.size(), "file", "files") + " in the package are affected\n";
    s += "  " + fix(f) + "\n\n";
  }
  if (!later.empty()) {
    s += "warning: these DLLs are not in the package and not part of Windows. The program starts without\n"
         "them, but whatever needs them will not work:\n" + later + "\n";
  }
  if (!r.unread.empty()) {
    s += "could not be read, so nothing is known about:\n";
    for (const UnreadFile& u : r.unread) s += "  " + u.path + ": " + u.why + "\n";
    s += "\n";
  }
  if (!r.notChecked.empty()) {
    s += "not checked:\n";
    for (const std::string& n : r.notChecked) s += "  " + n + "\n";
    s += "\n";
  }
  if (!r.allowed.empty()) s += "allowed: " + join(r.allowed, ", ") + "\n";

  std::string windows;
  for (const WindowsBuild& b : kWindowsBuilds)
    if (b.build >= o.oldestBuild && windows.empty()) windows = b.name;
  const size_t errors = r.errors(), warnings = r.findings.size() - errors;
  if (!r.checked) {
    s += "nothing was checked: no x86 or x64 program or DLL could be read\n";
    return safe(s);
  }
  s += count(r.checked, "file", "files") + " checked for " + windows + " and later: " + count(errors, "error", "errors") + ", " + count(warnings, "warning", "warnings");
  if (r.exitCode(warningsFail) == 2) s += ", incomplete";
  s += "\nDLLs that a program loads by name while running cannot be seen here.\n";
  return safe(s);
}

}  // namespace cleanpc
