// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/compare.hpp"
#include "../src/report.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

using namespace cleanpc;

namespace {

using Files = std::vector<std::pair<std::string, PeBuilder>>;

PeBuilder program(std::vector<PeBuilder::Dll> dlls, uint16_t machine = 0) {
  PeBuilder b;
  b.dlls = std::move(dlls);
  b.machine = machine;
  b.is64 = machine != 0x14C;
  return b;
}

PeBuilder library(std::vector<PeBuilder::Dll> dlls = {}) {
  PeBuilder b = program(std::move(dlls));
  b.isDll = true;
  b.exports = {{"run", ""}};
  return b;
}

Package package(const Files& files) {
  Package p;
  for (auto [name, b] : files) p.add(name, b.build());
  return p;
}

Comparison difference(const Files& before, const Files& now, const Options& o = {}) {
  const Package a = package(before), b = package(now);
  return compare(a, check(a, o), b, check(b, o), "last.zip");
}

using Lines = std::vector<std::string>;
const PeBuilder::Dll kSleep{"KERNEL32.dll", {"Sleep"}}, kRuntime{"VCRUNTIME140.dll", {"memcpy"}}, kNewer{"VCRUNTIME140_1.dll", {"__CxxFrameHandler4"}}, kOwn{"own.dll", {"run"}};

}  // namespace

int main() {
  // the version in the name of the top folder is no difference, and neither is another program with the same problem
  Comparison c = difference({{"app-1.1/app.exe", program({kRuntime})}}, {{"app-1.2/app.exe", program({kRuntime})}, {"app-1.2/tool.exe", program({kRuntime})}});
  CHECK(c.worse.empty() && c.better.empty() && !c.nothingChecked && !c.incomplete);

  c = difference({{"app.exe", program({kSleep})}}, {{"app.exe", program({kRuntime})}});
  CHECK(c.worse == Lines{"new: app.exe will not start: vcruntime140.dll is missing"} && c.better.empty());
  c = difference({{"app.exe", program({kRuntime})}}, {{"app.exe", program({kSleep})}});
  CHECK(c.better == Lines{"no longer: app.exe will not start: vcruntime140.dll is missing"} && c.worse.empty());

  // one installer brings the whole runtime, but an old one lacks some DLLs, and the one for x86 is another one
  c = difference({{"app.exe", program({kRuntime})}}, {{"app.exe", program({kRuntime, {"MSVCP140.dll", {"x"}}})}});
  CHECK(c.worse.empty());
  c = difference({{"app.exe", program({kRuntime})}}, {{"app.exe", program({kRuntime, kNewer})}});
  CHECK(c.worse == Lines{"new: app.exe needs vcruntime140_1.dll too, which older versions of the Visual C++ runtime do not have"});
  c = difference({{"app.exe", program({kRuntime})}}, {{"app.exe", program({kRuntime})}, {"small.exe", program({kRuntime}, 0x14C)}});
  CHECK(c.worse == Lines{"new: the Visual C++ runtime is missing for x86 as well"});

  // a DLL that got lost
  c = difference({{"v1/app.exe", program({kOwn})}, {"v1/own.dll", library()}}, {{"v2/app.exe", program({kOwn})}});
  CHECK(c.worse == Lines{"new: v2/app.exe will not start: own.dll is missing. The earlier release has it as v1/own.dll"});
  c = difference({{"app.exe", program({{"libown-3.dll", {"run"}}})}}, {{"app.exe", program({{"libown-4.1.dll", {"run"}}})}});
  CHECK(c.worse.empty() && c.better.empty());
  // one problem can be about several DLLs, and only some of them are new or gone
  c = difference({{"app.exe", program({{"a.dll", {"x"}}})}}, {{"app.exe", program({{"a.dll", {"x"}}, {"b.dll", {"x"}}})}});
  CHECK(c.worse == Lines{"new: app.exe will not start: b.dll is missing"} && c.better.empty());
  c = difference({{"app.exe", program({{"a.dll", {"x"}}, {"b.dll", {"x"}}})}}, {{"app.exe", program({{"a.dll", {"x"}}})}});
  CHECK(c.better == Lines{"no longer: app.exe will not start: b.dll is missing"} && c.worse.empty());
  Options o;
  o.allowed = {"own.dll"};
  CHECK(difference({{"app.exe", program({kOwn})}, {"own.dll", library()}}, {{"app.exe", program({kOwn})}}, o).worse.empty());

  // the oldest Windows, in both directions
  PeBuilder newer = program({{"KERNEL32.dll", {"CreatePseudoConsole"}}});
  c = difference({{"app.exe", program({kSleep})}}, {{"app.exe", newer}});
  CHECK(c.worse == Lines{"oldest Windows: Windows 10 1809, and Windows 10 1607 for the earlier release"});
  c = difference({{"app.exe", newer}}, {{"app.exe", program({kSleep})}});
  CHECK(c.worse.empty() && c.better.size() == 1);

  // processors: Windows for x64 runs x86 programs as well
  c = difference({{"app.exe", program({kSleep}, 0x14C)}}, {{"app.exe", program({kSleep})}});
  CHECK(c.worse == Lines{"app.exe does not run on x86 any more, only on x64"});
  CHECK(difference({{"app.exe", program({kSleep})}}, {{"app.exe", program({kSleep}, 0x14C)}}).worse.empty());
  CHECK(difference({{"x86/app.exe", program({kSleep}, 0x14C)}, {"x64/app.exe", program({kSleep})}}, {{"x86/app.exe", program({kSleep}, 0x14C)}}).worse.empty());

  c = difference({{"x86/app.exe", program({kSleep}, 0x14C)}}, {{"x64/app.exe", program({kSleep})}, {"arm/app.exe", program({kSleep}, 0xAA64)}});
  CHECK(c.worse == Lines{"app.exe does not run on x86 any more, only on x64 and arm64"});
  // a .NET program can run on all of them
  PeBuilder net = program({});
  net.dotNet = true;
  CHECK(difference({{"app.exe", net}}, {{"app.exe", program({kSleep})}}).worse == Lines{"app.exe does not run on x86 any more, only on x64"});
  CHECK(difference({{"app.exe", program({kSleep})}}, {{"app.exe", net}}).worse.empty());
  // what is left out does not count
  Options skip;
  skip.skipped = {"*.exe"};
  CHECK(difference({{"app.exe", program({kSleep}, 0x14C)}, {"own.dll", library()}}, {{"app.exe", program({kSleep})}, {"own.dll", library()}}, skip).worse.empty());

  // nothing is claimed about a release that cannot be checked
  c = difference({}, {{"app.exe", program({kRuntime})}});
  CHECK(c.nothingChecked && c.worse.empty());
  Package damaged = package({{"app.exe", program({kSleep})}}), good = damaged;
  const std::vector<uint8_t> broken{'M', 'Z', 1};
  damaged.add("other.exe", broken);
  c = compare(damaged, check(damaged), good, check(good), "last.zip");
  CHECK(c.incomplete && c.worse.empty());

  // in the report
  const Package now = package({{"app.exe", newer}}), before = package({{"app.exe", program({kSleep})}});
  const Report r = check(now);
  c = compare(before, check(before), now, r, "last\n::error::x.zip");
  const std::string text = textReport(r, {}, false, &c), log = githubReport(r, {}, false, "token", &c);
  CHECK(text.find("compared with last?::error::x.zip:\n  oldest Windows: Windows 10 1809, and Windows 10 1607 for the earlier release\n") != std::string::npos);
  CHECK(log.starts_with("::notice title=rsCleanPC::compared with last?::error::x.zip:%0A  oldest Windows"));
  c = compare(now, r, now, r, "last.zip");
  CHECK(textReport(r, {}, false, &c).find("compared with last.zip:\n  no difference") != std::string::npos);
  CHECK(githubReport(r, {}, false, "token", &c).find("::notice") == std::string::npos);
  CHECK(textReport(r, {}, false).find("compared") == std::string::npos);
  return failures != 0;
}
