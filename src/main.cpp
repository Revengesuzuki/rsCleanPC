// SPDX-License-Identifier: GPL-3.0-or-later
#include "report.hpp"

#include <cstdio>
#include <exception>

using namespace cleanpc;

namespace {

constexpr const char* kUsage =
    "usage: rscleanpc [options] FOLDER\n"
    "\n"
    "Checks whether the Windows programs in FOLDER will start on a PC that has\n"
    "no developer tools. It reads the files and never runs them.\n"
    "\n"
    "  --windows VERSION    oldest Windows to support, such as 1809, 22H2 (default),\n"
    "                       11-24H2 or a build number\n"
    "  --allow DLL          accept that users install this DLL themselves, repeatable\n"
    "  --fail-on-warnings   exit with 1 for warnings too\n"
    "  --version\n"
    "  --help\n"
    "\n"
    "exit code: 0 no errors, 1 errors, 2 something could not be checked\n";

int wrong(const std::string& what) {
  fprintf(stderr, "rscleanpc: %s\ntry rscleanpc --help\n", what.c_str());
  return 2;
}

// Returns 0 for a version that is not in the list.
int buildOf(const std::string& version) {
  const std::string v = lower(version);
  for (const WindowsBuild& b : kWindowsBuilds)
    if (v == lower(b.dataName) || v == std::to_string(b.build) || v == "10-" + lower(b.dataName)) return b.build;
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  bool warningsFail = false;
  std::string folder;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--help" || a == "-h") {
      fputs(kUsage, stdout);
      return 0;
    }
    if (a == "--version") {
      puts("rscleanpc " RSCLEANPC_VERSION);
      return 0;
    }
    if (a == "--fail-on-warnings") {
      warningsFail = true;
    } else if (a == "--windows") {
      if (!more) return wrong("--windows needs a version");
      options.oldestBuild = buildOf(argv[++i]);
      if (!options.oldestBuild) return wrong(std::string("unknown Windows version ") + argv[i]);
    } else if (a == "--allow") {
      if (!more) return wrong("--allow needs a DLL name");
      options.allowed.insert(lower(argv[++i]));
    } else if (a.starts_with("-")) {
      return wrong("unknown option " + a);
    } else if (!folder.empty()) {
      return wrong("only one folder can be checked at a time");
    } else {
      folder = a;
    }
  }
  if (folder.empty()) return wrong("no folder given");
  try {
    if (!std::filesystem::is_directory(folder)) return wrong(folder + " is not a folder");
    const Report report = check(readFolder(folder), options);
    fputs(textReport(report, options, warningsFail).c_str(), stdout);
    return report.exitCode(warningsFail);
  } catch (const std::exception& e) {
    return wrong(e.what());
  }
}
