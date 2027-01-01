// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare.hpp"
#include "report.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/time.h>
#include <unistd.h>
#endif

using namespace cleanpc;

namespace {

constexpr const char* kUsage =
    "usage: rscleanpc [options] FOLDER-ZIP-OR-MSI\n"
    "\n"
    "Checks whether the Windows programs of a release will start on a PC that has\n"
    "no developer tools. It reads the files and never runs them.\n"
    "\n"
    "  --windows VERSION    oldest Windows to support, such as 1809, 22H2 (default),\n"
    "                       11, 11-24H2 or a build number\n"
    "  --allow DLL          accept that users install this DLL themselves, or that the program\n"
    "                       which loads your plugin brings it, repeatable.\n"
    "                       dotnet stands for every .NET runtime\n"
    "  --skip PATH          leave out a program or DLL that does not have to work, as named\n"
    "                       in the report, repeatable. * stands for any text\n"
    "  --since EARLIER      also say what is different for users since this earlier release\n"
    "  --fail-on-warnings   exit with 1 for warnings too\n"
    "  --github             also print annotations for GitHub Actions\n"
    "  --version\n"
    "  --help\n"
    "\n"
    "exit code: 0 no errors, 1 errors, 2 a file could not be read, there was nothing to\n"
    "check, or the command was wrong\n";

int wrong(const std::string& what) {
  fprintf(stderr, "rscleanpc: %s\ntry rscleanpc --help\n", what.c_str());
  return 2;
}

// Returns 0 for a version that is not in the list.
int buildOf(const std::string& version) {
  std::string v = lower(version);
  if (v == "10") v = "1507";
  if (v == "11") v = "11-21h2";
  for (const WindowsBuild& b : kWindowsBuilds)
    if (v == lower(b.dataName) || v == std::to_string(b.build) || v == "10-" + lower(b.dataName)) return b.build;
  return 0;
}

// Winbindex gets the data of a new Windows only some time after its release.
bool isAfterTheList(const std::string& version) {
  const auto isNumber = [](const std::string& s) { return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); };
  const std::string v = lower(version), half = v.starts_with("11-") ? v.substr(3) : v;
  if (v.size() == 5 && isNumber(v)) return std::stoi(v) > kWindowsBuilds.back().build;
  return half.size() == 4 && isNumber(half.substr(0, 2)) && half[2] == 'h' && (half[3] == '1' || half[3] == '2') && "11-" + half > lower(kWindowsBuilds.back().dataName);
}

// A mistake in the command, whose text says everything.
struct Wrong : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::vector<uint8_t> readFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
  if (size < 0) throw std::runtime_error("the file cannot be opened");
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(bytes.data()), size);
  if (!in) throw std::runtime_error("the file cannot be read");
  return bytes;
}

// Windows finds nothing behind a path of 260 characters or more, unless it starts with these signs.
std::filesystem::path longPath(const std::filesystem::path& path) {
#ifdef _WIN32
  const std::wstring full = std::filesystem::absolute(path).wstring();
  if (full.starts_with(L"\\\\?\\") || full.starts_with(L"\\\\.\\")) return full;
  return full.starts_with(L"\\\\") ? L"\\\\?\\UNC" + full.substr(1) : L"\\\\?\\" + full;
#else
  return path;
#endif
}

std::string token() {
  std::random_device random;
  return "rscleanpc-" + std::to_string(random()) + std::to_string(random());
}

// The last resort for a package that is made to take hours in a way that nothing else notices. Real ones take seconds. Only the time
// of the processor counts, so a slow disk cannot use it up, and it no longer runs when the report is written.
class TimeLimit {
  static constexpr int kSeconds = 600;
  static constexpr char kMessage[] = "rscleanpc: stopped after ten minutes, this package takes too long to check\n";
#ifdef _WIN32
  // The thread belongs to the program and ends with it.
  static DWORD WINAPI watch(void* done) {
    while (WaitForSingleObject(done, 1000) == WAIT_TIMEOUT) {
      FILETIME start, end, kernel, user;
      if (!GetProcessTimes(GetCurrentProcess(), &start, &end, &kernel, &user)) continue;
      const auto seconds = [](const FILETIME& t) { return (uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10'000'000; };
      if (seconds(kernel) + seconds(user) < kSeconds) continue;
      DWORD written;
      WriteFile(GetStdHandle(STD_ERROR_HANDLE), kMessage, sizeof kMessage - 1, &written, nullptr);
      TerminateProcess(GetCurrentProcess(), 2);
    }
    return 0;
  }
  HANDLE done_ = CreateEventW(nullptr, TRUE, FALSE, nullptr), thread_ = done_ ? CreateThread(nullptr, 0, watch, done_, 0, nullptr) : nullptr;

 public:
  void stop() {
    if (!thread_) return;
    SetEvent(done_);
    WaitForSingleObject(thread_, INFINITE);
    CloseHandle(thread_);
    thread_ = nullptr;
  }
#else
  static void set(int seconds) {
    itimerval t{};
    t.it_value.tv_sec = seconds;
    setitimer(ITIMER_PROF, &t, nullptr);
  }

 public:
  TimeLimit() {
    signal(SIGPROF, [](int) {
      [[maybe_unused]] const auto written = write(2, kMessage, sizeof kMessage - 1);
      _exit(2);
    });
    set(kSeconds);
  }
  void stop() { set(0); }
#endif
  ~TimeLimit() { stop(); }
};

// A folder, a zip or an .msi. Throws when it is none of them.
Package readPackage(const std::string& input) {
  const std::filesystem::path path = longPath(std::u8string(input.begin(), input.end()));
  const std::filesystem::file_status status = std::filesystem::status(path);
  if (!std::filesystem::exists(status)) throw Wrong(input + " does not exist");
  if (std::filesystem::is_directory(status)) return readFolder(path);
  // a pipe could keep the program waiting forever
  if (!std::filesystem::is_regular_file(status)) throw Wrong(input + " is neither a folder nor a file");
  const std::vector<uint8_t> file = readFile(path);
  return isMsi(file) ? readMsi(file) : readZip(file);
}

// The arguments are UTF-8 on every system.
int run(const std::vector<std::string>& args) {
  Options options;
  bool warningsFail = false, github = false;
  std::string input, earlier;
  for (size_t i = 0; i < args.size(); i++) {
    const std::string a = args[i];
    const bool more = i + 1 < args.size();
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
      options.oldestBuild = buildOf(args[++i]);
      if (!options.oldestBuild) {
        const std::string newest(kWindowsBuilds.back().dataName);
        if (isAfterTheList(args[i])) return wrong("Windows " + printable(args[i]) + " is newer than the list of its DLLs, which ends with " + newest + ". Use --windows " + newest);
        std::string known;
        for (const WindowsBuild& b : kWindowsBuilds) known += " " + std::string(b.dataName);
        return wrong("unknown Windows version " + printable(args[i]) + "\nknown:" + known);
      }
    } else if (a == "--since") {
      if (!more || args[i + 1].empty()) return wrong("--since needs a folder, zip file or .msi");
      earlier = args[++i];
    } else if (a == "--allow") {
      if (!more) return wrong("--allow needs a DLL name");
      const std::string dll = lower(args[++i]);
      options.allowed.insert(dll.find('.') == std::string::npos && dll != "dotnet" ? dll + ".dll" : dll);
    } else if (a == "--skip") {
      if (!more) return wrong("--skip needs a path");
      std::string path = args[++i];
      std::replace(path.begin(), path.end(), '\\', '/');
      options.skipped.push_back(path);
    } else if (a.starts_with("-")) {
      return wrong("unknown option " + printable(a));
    } else if (!input.empty()) {
      return wrong("only one folder, zip file or .msi can be checked at a time");
    } else {
      input = a;
    }
  }
  if (input.empty()) return wrong("no folder, zip file or .msi given");
  TimeLimit limit;
  std::string reading = input;
  try {
    const Package package = readPackage(input);
    const Report report = check(package, options);
    std::optional<Comparison> comparison;
    if (!earlier.empty()) {
      reading = earlier;
      const Package before = readPackage(earlier);
      comparison = compare(before, check(before, options), package, report, earlier);
    }
    const Comparison* c = comparison ? &*comparison : nullptr;
    const std::string text = github ? githubReport(report, options, warningsFail, token(), c) : textReport(report, options, warningsFail, c);
    limit.stop();
    fputs(text.c_str(), stdout);
    if (fflush(stdout) || ferror(stdout)) return wrong("the report cannot be written");
    return c && c->nothingChecked && !report.exitCode(warningsFail) ? 2 : report.exitCode(warningsFail);
  } catch (const Wrong& e) {
    return wrong(printable(e.what()));
  } catch (const std::exception& e) {
    return wrong(printable(reading + ": " + e.what()));
  }
}

}  // namespace

#ifdef _WIN32
// The plain main() would lose every character that is not in the system's old code page.
int wmain(int argc, wchar_t** argv) {
  const UINT before = GetConsoleOutputCP();
  SetConsoleOutputCP(CP_UTF8);
  int result = 2;
  try {
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) {
      const std::u8string a = std::filesystem::path(argv[i]).u8string();
      args.emplace_back(a.begin(), a.end());
    }
    result = run(args);
  } catch (const std::exception&) {
    result = wrong("an argument is not valid text");
  }
  fflush(stdout);
  SetConsoleOutputCP(before);
  return result;
}
#else
int main(int argc, char** argv) { return run({argv + 1, argv + argc}); }
#endif
