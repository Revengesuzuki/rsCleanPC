// SPDX-License-Identifier: GPL-3.0-or-later
#include "report.hpp"

#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>

using namespace cleanpc;

namespace {

constexpr const char* kUsage =
    "usage: rscleanpc [options] FOLDER-OR-ZIP\n"
    "\n"
    "Checks whether the Windows programs of a release will start on a PC that has\n"
    "no developer tools. It reads the files and never runs them.\n"
    "\n"
    "  --windows VERSION    oldest Windows to support, such as 1809, 22H2 (default),\n"
    "                       11-24H2 or a build number\n"
    "  --allow DLL          accept that users install this DLL themselves, repeatable\n"
    "  --fail-on-warnings   exit with 1 for warnings too\n"
    "  --github             also print annotations for GitHub Actions\n"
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

std::vector<uint8_t> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
  if (size < 0) throw std::runtime_error("the file cannot be opened");
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(bytes.data()), size);
  if (!in) throw std::runtime_error("the file cannot be read");
  return bytes;
}

std::string token() {
  std::random_device random;
  return "rscleanpc-" + std::to_string(random()) + std::to_string(random());
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  bool warningsFail = false, github = false;
  std::string input;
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
    } else if (a == "--github") {
      github = true;
    } else if (a == "--windows") {
      if (!more) return wrong("--windows needs a version");
      options.oldestBuild = buildOf(argv[++i]);
      if (!options.oldestBuild) return wrong(std::string("unknown Windows version ") + argv[i]);
    } else if (a == "--allow") {
      if (!more) return wrong("--allow needs a DLL name");
      options.allowed.insert(lower(argv[++i]));
    } else if (a.starts_with("-")) {
      return wrong("unknown option " + a);
    } else if (!input.empty()) {
      return wrong("only one folder or zip file can be checked at a time");
    } else {
      input = a;
    }
  }
  if (input.empty()) return wrong("no folder or zip file given");
  try {
    if (!std::filesystem::exists(input)) return wrong(input + " does not exist");
    const Package package = std::filesystem::is_directory(input) ? readFolder(input) : readZip(readFile(input));
    const Report report = check(package, options);
    fputs((github ? githubReport(report, options, warningsFail, token()) : textReport(report, options, warningsFail)).c_str(), stdout);
    return report.exitCode(warningsFail);
  } catch (const std::exception& e) {
    return wrong(input + ": " + e.what());
  }
}
