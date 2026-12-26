// Feeds damaged files to the zip reader, like fuzz_pe.cpp does for programs.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/report.hpp"

#include <cstddef>
#include <stdexcept>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  const std::vector<uint8_t> exact(data, data + size);
  try {
    const cleanpc::Report r = cleanpc::check(cleanpc::readZip(exact));
    return cleanpc::textReport(r, {}, false).empty() && cleanpc::githubReport(r, {}, true, "token").empty();
  } catch (const std::runtime_error&) {
    return 0;
  }
}

#ifndef RSCLEANPC_FUZZ
#include "zip_builder.hpp"

#include <random>

int main() {
  PeBuilder b;
  b.dlls = {{"kernel32.dll", {"Sleep"}}};
  ZipBuilder z;
  z.entries = {{"text.exe", plainText(), kDeflatedText, 8}, {"a.exe", b.build(), ZipBuilder::copyBlock(b.build()), 8, 0, true}, {"b.txt", {'h', 'i'}, {}}};
  std::mt19937 random(20261225);
  for (bool wide : {false, true}) {
    z.wideEnd = wide;
    z.entries[0].method = wide ? 9 : 8;
    const std::vector<uint8_t> good = z.build();
    // the program in the middle is what fuzz_pe is for
    const size_t front = 30 + 8 + kDeflatedText.size() + 40, back = good.size() - 400;
    for (int round = 0; round < 15000; round++) {
      std::vector<uint8_t> f = good;
      for (unsigned n = unsigned(random() % 3 + 1); n; n--) {
        const size_t at = random() % 2 ? random() % front : back + random() % (good.size() - back);
        static constexpr uint8_t kEdges[] = {0, 1, 0x7F, 0x80, 0xFF};
        f[at] = random() % 2 ? uint8_t(random()) : kEdges[random() % 5];
      }
      if (random() % 8 == 0) f.erase(f.begin(), f.begin() + ptrdiff_t(random() % f.size()));
      LLVMFuzzerTestOneInput(f.data(), f.size());
    }
  }
}
#endif
