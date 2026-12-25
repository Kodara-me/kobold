// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

namespace Kobold::Checksum
{

// In hexadecimal.
std::string sha1(std::string_view data);
// PBKDF2 with HMAC-SHA-256: size raw bytes.
std::string pbkdf2Sha256(std::string_view password, std::string_view salt, int iterations, std::size_t size);
// size raw bytes from the system's secure generator; empty when it fails.
std::string randomBytes(std::size_t size);

} // namespace Kobold::Checksum
