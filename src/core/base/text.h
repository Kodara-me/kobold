// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Kobold
{

using StringList = std::vector<std::string>;

// UTF-8 text. Lengths and positions are in characters where the name says so, in bytes otherwise.
namespace Text
{

// Without the white space around it, no-break spaces included.
std::string trimmed(std::string_view text);
// Trimmed, with each run of white space inside replaced by one space.
std::string simplified(std::string_view text);

std::string toLower(std::string_view text);
std::string toUpper(std::string_view text);
// For comparisons that ignore case.
std::string caseFolded(std::string_view text);
bool equalsIgnoringCase(std::string_view a, std::string_view b);
// Negative, zero or positive, by case-folded text.
int compareIgnoringCase(std::string_view a, std::string_view b);
bool containsIgnoringCase(std::string_view text, std::string_view part);
bool endsWithIgnoringCase(std::string_view text, std::string_view end);
// In the order of the user's language.
int compareInLocale(const std::string &a, const std::string &b);
// The same, with the numbers in the order of their values: "Tome 2" before "Tome 10"; ignores
// case.
int compareNaturally(std::string_view a, std::string_view b);
// Compatibility decomposition (NFKD): "é" becomes "e" and a combining accent.
std::string decomposed(std::string_view text);

bool contains(std::string_view text, std::string_view part);
// Every part, empty ones included.
StringList split(std::string_view text, char separator);
// Without the empty parts.
StringList splitNonEmpty(std::string_view text, char separator);
std::string join(const StringList &parts, std::string_view separator);
std::string replaced(std::string text, std::string_view before, std::string_view after);

std::size_t length(std::string_view text);
// The first count characters.
std::string left(std::string_view text, std::size_t count);
// Filled with spaces up to width characters; longer text is left as it is.
std::string padded(std::string_view text, std::size_t width);
std::u32string toCharacters(std::string_view text);
std::string fromCharacters(std::u32string_view characters);
// Every invalid sequence replaced by U+FFFD.
std::string validUtf8(std::string_view text);

// The whole text as a number, white space around it allowed.
std::optional<std::int64_t> toInteger(std::string_view text);
std::optional<double> toDouble(std::string_view text);
// At most precision significant digits, without trailing zeros: "1", "2.5".
std::string fromDouble(double value, int precision = 6);
// The same with the decimal separator of the user's language.
std::string localNumber(double value, int precision = 6);
// "1.04 KiB", in the user's language.
std::string dataSize(std::int64_t bytes, int decimals = 2);

std::string percentEncoded(std::string_view text);
std::string percentDecoded(std::string_view text);
std::string base64(std::string_view data);
std::optional<std::string> fromBase64(std::string_view text);
std::string toHex(std::string_view data);

// Negative, zero or positive; "2.10" is after "2.9".
int compareVersions(std::string_view a, std::string_view b);

} // namespace Text

} // namespace Kobold
