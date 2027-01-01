// Unpacks cabinet files, in which an .msi keeps its files. Nothing is written to disk.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace cleanpc {

// Called for each file with its name in the cabinet and its bytes, or with the reason why it cannot be read.
using CabFile = std::function<void(const std::string& name, std::span<const uint8_t> bytes, const char* why)>;

// Throws std::runtime_error when the list of files is damaged. effort is what may still be unpacked beyond twenty times the size of the cabinet.
void readCab(std::span<const uint8_t> cab, size_t& effort, const CabFile& found);

// LZX as cabinets use it. window is 15 to 21, and out has the size that everything has when it is unpacked. False when the data is damaged.
bool unpackLzx(std::span<const uint8_t> in, std::span<uint8_t> out, unsigned window);

}  // namespace cleanpc
