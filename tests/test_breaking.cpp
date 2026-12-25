// Makes random packages that start, breaks one file of each, and compares the report with what
// has to happen. The expected answer comes from the plan of the package, not from the checker.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <random>

using namespace cleanpc;

namespace {

struct Use {
  size_t dll;
  int function;
  bool delayed;
};

struct Planned {
  bool isDll;
  std::vector<Use> uses;
};

const char* const kBreaks[] = {"nothing", "left out", "in another folder", "for x86", "a text file", "cut off", "without a function"};

std::mt19937 dice(20261225);
size_t roll(size_t n) { return dice() % n; }

std::string nameOf(const std::vector<Planned>& plan, size_t i) { return (plan[i].isDll ? "part" : "app") + std::to_string(i) + (plan[i].isDll ? ".dll" : ".exe"); }

std::vector<Planned> makePlan() {
  const size_t programs = 1 + roll(3), dlls = 1 + roll(9);
  std::vector<Planned> plan;
  for (size_t i = 0; i < programs + dlls; i++) {
    Planned p{i >= programs, {}};
    for (size_t n = roll(4); n; n--) p.uses.push_back({programs + roll(dlls), int(roll(4)), roll(4) == 0});
    plan.push_back(p);
  }
  return plan;
}

// Everything that Windows loads before a program runs. DLLs may need each other in circles.
std::vector<bool> loadedAtStart(const std::vector<Planned>& plan) {
  std::vector<bool> loaded(plan.size());
  std::vector<size_t> next;
  for (size_t i = 0; i < plan.size(); i++)
    if (!plan[i].isDll) loaded[i] = true, next.push_back(i);
  while (!next.empty()) {
    const size_t i = next.back();
    next.pop_back();
    for (const Use& u : plan[i].uses)
      if (!u.delayed && !loaded[u.dll]) loaded[u.dll] = true, next.push_back(u.dll);
  }
  return loaded;
}

std::vector<uint8_t> build(const std::vector<Planned>& plan, size_t i, bool x86, int withoutFunction) {
  PeBuilder b;
  b.is64 = !x86;
  b.isDll = plan[i].isDll;
  b.code = 0x1000;
  if (b.isDll)
    for (int f = 0; f < 4; f++)
      if (f != withoutFunction) b.exports.push_back({"f" + std::to_string(f), ""});
  b.dlls = {{"KERNEL32.dll", {"Sleep"}}};
  for (const Use& u : plan[i].uses) b.dlls.push_back({nameOf(plan, u.dll), {"f" + std::to_string(u.function)}, u.delayed});
  return b.build();
}

void round(int number) {
  const std::vector<Planned> plan = makePlan();
  const std::vector<bool> loaded = loadedAtStart(plan);
  size_t target;
  do target = roll(plan.size()); while (!plan[target].isDll);
  const size_t how = roll(std::size(kBreaks));
  const int function = how == 6 ? int(roll(4)) : -1;

  Package p;
  for (size_t i = 0; i < plan.size(); i++) {
    const bool broken = i == target;
    std::vector<uint8_t> bytes = build(plan, i, broken && how == 3, broken ? function : -1);
    if (broken && how == 1) continue;
    if (broken && how == 4) bytes = {'v', 'e', 'r', 's', 'i', 'o', 'n'};
    if (broken && how == 5) bytes.resize(bytes.size() - 0x200 - roll(bytes.size() - 0x400));
    p.add((broken && how == 2 ? "lib/" : "") + nameOf(plan, i), bytes);
  }

  bool fails = how != 0 && loaded[target];
  if (how == 6) {
    fails = false;
    for (size_t i = 0; i < plan.size(); i++)
      for (const Use& u : plan[i].uses) fails = fails || (loaded[i] && !u.delayed && u.dll == target && u.function == function);
  }
  const Report r = check(p);
  // a file that is cut off anywhere in the package is worth stopping for
  const bool good = how == 5 ? r.exitCode(false) != 0 : fails ? r.errors() > 0 : r.exitCode(false) == 0;
  if (!good || (how == 0 && !r.findings.empty())) {
    failures++;
    fprintf(stderr, "round %d: %s is %s, the package %s, but the report says\n%s\n", number, nameOf(plan, target).c_str(), kBreaks[how], fails ? "fails" : "works", textReport(r, {}, false).c_str());
  }
}

}  // namespace

int main() {
  for (int i = 0; i < 4000 && failures < 5; i++) round(i);
  return failures != 0;
}
