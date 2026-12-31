// The rules: what would stop this package on a PC without developer tools.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "package.hpp"
#include "windows_list.hpp"

#include <set>
#include <string>
#include <vector>

namespace cleanpc {

struct Options {
  int oldestBuild = kDefaultBuild;
  std::set<std::string> allowed;  // lower-case DLL names with their extension, which users install in some other way
  size_t maxSteps = 200'000'000;  // about half a minute. No real package comes near it, only one that is made for it.
  std::vector<std::string> skipped;  // paths in the package of files that do not have to work, * stands for anything
};

enum class Rule {
  missingRuntime,
  missingDll,
  debugRuntime,
  missingFunction,
  wrongProcessor,
  otherFolder,
  someWindows,
  newerWindows,
  olderRuntime,
  mutexCrash,
  qtPlugin,
  sideBySide,
  dotNet,
  dotNetFile,
  dotNetReference,
};

struct Finding {
  Rule rule;
  bool error = false;  // otherwise a warning
  std::vector<std::string> dlls;
  std::vector<std::string> notKnown;  // for newerWindows: versions between the two in wants and has for which nothing is known
  std::string detail;              // depends on the rule
  // For newerWindows, detail has the functions and is empty when the whole API set is missing, wants is the first Windows without them, and has the one from which on they are there.
  // It is empty when no version after lastWithout is known to have them.
  // For dotNet, detail is the runtime, and has is the version that Windows comes with when it is a .NET Framework.
  std::string wants, has;          // processors, for wrongProcessor. For dotNet, wants is that of the first program, and for olderRuntime and mutexCrash the version that is new enough. For a missing DLL, has is set when the package has it for that one only, for a missing function when Windows has the DLL too.
  std::string lastWithout;
  std::vector<std::string> chain;  // from the program to the DLL
  std::set<std::string> neededBy;  // every packaged file that has this problem
  std::vector<std::pair<std::string, std::string>> later;  // more DLLs of the same kind that are not needed at start, each with a file that needs it
  std::set<std::string> needLater;  // those of neededBy that lack only DLLs from later, and none from dlls
  std::set<std::string> onlyAsDll;  // why /MT is no way out for a runtime: DLLs without a static version, and files that are C++/CLI
  std::map<std::string, std::string> together;  // DLLs that the missing ones need themselves, each with the one that needs it
  std::set<std::string> dllUsers;  // those of neededBy that are DLLs, which may come finished from somebody else
  bool twoFolders = false;         // Windows may look for the DLLs of chain.front() next to it or next to the program
  std::set<std::string> programs;  // what does not start because of it, empty when the DLL is only needed later

  // Missing DLLs that no program needs to start. There can be dozens, so the report has one list for all of them.
  bool isOnlyListed(bool library) const { return rule == Rule::missingDll && !error && (!library || programs.empty()); }
};

// The oldest Windows that has everything that the programs load at start, as far as the lists show.
struct OldestWindows {
  std::string name;                      // empty when no Windows is known to have it all
  bool looked = false;                   // or else there was no x86 or x64 program, or something that it needs could not be read
  std::string lacks;                     // the newest Windows that is too old, empty when none is
  std::string program, needs, dll;       // what is missing there: a function in this DLL, or the DLL itself when needs is empty
  std::vector<std::string> notKnown;     // versions for which nothing is known
};

struct Report {
  std::vector<Finding> findings;  // errors first
  std::vector<UnreadFile> unread;
  std::vector<std::string> notChecked;
  std::set<std::string> allowed;  // the allowed names that were really needed
  std::vector<std::pair<std::string, size_t>> skipped;  // every such path, and how many files it matched
  OldestWindows oldest;
  size_t programs = 0, checked = 0;
  bool onlyDotNetDlls = false;  // the package has nothing else, and that is why nothing was checked

  size_t errors() const;
  // 0 nothing found, 1 problems found, 2 the check is incomplete
  int exitCode(bool warningsFail) const;
};

// Whether a path fits one where * stands for any text, also with slashes. Upper and lower case are the same.
bool matches(std::string_view path, std::string_view pattern);

Report check(const Package& package, const Options& options = {});

}  // namespace cleanpc
