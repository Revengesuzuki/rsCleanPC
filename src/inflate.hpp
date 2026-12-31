// Unpacks deflate, the compression used in nearly every zip file (RFC 1951), and Deflate64, its variant with longer repeats.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace cleanpc {

struct Inflated {
  size_t written = 0;
  bool complete = false;  // the data ended exactly where the output did
};

// Stops when out is full, so a small out reads only the start of a file. The first bytes of out can be there already, for data that repeats
// what stands in front of it.
Inflated inflate(std::span<const uint8_t> in, std::span<uint8_t> out, bool deflate64 = false, size_t before = 0);

// The checksum of zip files, which other formats use as well.
uint32_t crc32(std::span<const uint8_t> bytes);

}  // namespace cleanpc
