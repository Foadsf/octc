// pe_resources.hpp - Windows resources (manifest, icon, version information) as a COFF object.
// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace octc {

struct PeResources {
  std::string manifest;  // XML text; empty: defaultManifest()
  std::string icon;      // contents of an .ico file; empty: none
  std::vector<std::pair<std::string, std::string>> version;  // version strings, e.g. ProductName; empty: none
};

// What every Windows executable gets unless --manifest replaces it: runs as the invoking user, long
// paths, and UTF-8 as the process code page, so that file names, arguments and environment variables
// hold the same bytes as in Octave.
const std::string &defaultManifest();

// COFF object with one .rsrc section, accepted by LLD, GNU ld and MSVC link.
// `machine` is an IMAGE_FILE_MACHINE_* number. Throws std::runtime_error on a malformed icon.
std::string resourceObject(uint16_t machine, const PeResources &r);

// IMAGE_FILE_MACHINE_* number of a COFF object file's contents, 0 if it is not one.
uint16_t coffMachine(const std::string &obj);

}  // namespace octc
