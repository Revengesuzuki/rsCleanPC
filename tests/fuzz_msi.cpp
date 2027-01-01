// Feeds damaged files to the readers of .msi files and cabinets, like fuzz_pe.cpp does for programs.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/cab.hpp"
#include "../src/check.hpp"
#include "../src/report.hpp"

#include <cstddef>
#include <stdexcept>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  const std::vector<uint8_t> exact(data, data + size);
  try {
    if (size > 4 && data[0] == 'M' && data[1] == 'S') {
      size_t effort = size_t(1) << 24, sum = 0;
      cleanpc::readCab(exact, effort, [&](const std::string& name, std::span<const uint8_t> b, const char*) { sum += name.size() + (b.empty() ? 0 : b.front() + b.back()); });
      return sum == 1 && effort == 1 ? 1 : 0;
    }
    const cleanpc::Report r = cleanpc::check(cleanpc::readMsi(exact));
    return cleanpc::textReport(r, {}, false).empty() && cleanpc::githubReport(r, {}, true, "token").empty();
  } catch (const std::runtime_error&) {
    return 0;
  }
}

#ifndef RSCLEANPC_FUZZ
#include "msi_builder.hpp"

#include <filesystem>
#include <fstream>
#include <random>

// With a folder as the argument, the good files are written there for libFuzzer to start from.
int main(int argc, char** argv) {
  PeBuilder b;
  b.dlls = {{"kernel32.dll", {"Sleep"}}, {"vcruntime140.dll", {"memcpy"}}};
  MsiBuilder m;
  m.add("app", "APP~1.EXE|program.exe", b.build());
  m.add("system", "readme.txt", bytesOf("hello"));
  LzxWriter w;
  w.bits(0, 1);
  w.begin(2, 40);
  for (char c : std::string("abcdefghijklmnopqrst")) w.letter(uint8_t(c));
  w.repeat(8, 5), w.bits(1, 3);
  w.repeat(5, 3), w.bits(1, 1);
  w.repeat(1, 2), w.repeat(0, 10);
  w.align();
  CabBuilder c;
  c.reserved = 2;
  c.add("a", bytesOf("stored"), 0);
  c.add("b", bytesOf("in a block of deflate"), 1);
  c.folders.push_back({{{w.out, 40}}, 0x0F03});
  c.files.push_back({"c", 40, 0, 2});
  const std::vector<std::vector<uint8_t>> seeds{m.build(), c.build()};
  if (argc > 1) {
    for (size_t i = 0; i < seeds.size(); i++) std::ofstream(std::filesystem::path(argv[1]) / std::to_string(i), std::ios::binary).write(reinterpret_cast<const char*>(seeds[i].data()), std::streamsize(seeds[i].size()));
    return 0;
  }
  std::mt19937 random(20270101);
  for (const std::vector<uint8_t>& good : seeds)
    for (int round = 0; round < 15000; round++) {
      std::vector<uint8_t> f = good;
      for (unsigned n = unsigned(random() % 3 + 1); n; n--) {
        static constexpr uint8_t kEdges[] = {0, 1, 0x7F, 0x80, 0xFF};
        // half of the changes go to the first and the last part, where the lists are
        const size_t part = std::min<size_t>(600, f.size()), at = random() % 4 == 0 ? random() % part : random() % 3 == 0 ? f.size() - 1 - random() % part : random() % f.size();
        f[at] = random() % 2 ? uint8_t(random()) : kEdges[random() % 5];
      }
      if (random() % 8 == 0) f.resize(random() % f.size());
      LLVMFuzzerTestOneInput(f.data(), f.size());
    }
}
#endif
