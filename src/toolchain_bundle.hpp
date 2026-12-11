// SPDX-License-Identifier: MIT
// Embedded C11 toolchain payload reader & cache extractor for standalone octc binaries.
#pragma once

#include <filesystem>
#include <string>

namespace octc {

// Fast check: returns true if this octc executable carries an embedded C11 toolchain payload.
bool hasEmbeddedToolchain();

// Ensures the embedded C11 toolchain is extracted under `cacheRoot` (or temp dir if empty)
// and returns the path to the bundled `zig` / `zig.exe` executable. Returns empty string
// if no embedded payload is present; throws std::runtime_error on extraction failure.
std::string ensureEmbeddedToolchain(const std::filesystem::path &cacheRoot, bool quiet, bool verbose);

}  // namespace octc
