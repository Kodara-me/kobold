// SPDX-License-Identifier: MIT

#include "text.h"
#include "i18n.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <memory>

namespace Kobold::Text
{

namespace
{
std::string take(char *text)
{
    std::string result = text ? text : "";
    g_free(text);
    return result;
}

bool isSpace(gunichar character)
{
    // GLib leaves the no-break spaces out for some versions of Unicode.
    return g_unichar_isspace(character) || character == 0xA0 || character == 0x202F || character == 0x85;
}

// Calls visit(character, start, end) for each character of valid UTF-8.
template<typename Visit>
void forEachCharacter(const std::string &text, Visit visit)
{
    const char *const begin = text.data();
    const char *const end = begin + text.size();
    for (const char *position = begin; position < end;) {
        const char *next = g_utf8_next_char(position);
        visit(g_utf8_get_char(position), std::size_t(position - begin), std::size_t(next - begin));
        position = next;
    }
}
}

std::string validUtf8(std::string_view text)
{
    // g_utf8_make_valid also replaces the null bytes, which g_utf8_validate_len refuses.
    if (g_utf8_validate_len(text.data(), text.size(), nullptr)) {
        return std::string(text);
    }
    return take(g_utf8_make_valid(text.data(), gssize(text.size())));
}

std::string trimmed(std::string_view text)
{
    const std::string valid = validUtf8(text);
    std::size_t first = valid.size();
    std::size_t last = 0;
    forEachCharacter(valid, [&](gunichar character, std::size_t start, std::size_t end) {
        if (!isSpace(character)) {
            first = std::min(first, start);
            last = end;
        }
    });
    return first < last ? valid.substr(first, last - first) : std::string();
}

std::string simplified(std::string_view text)
{
    const std::string valid = validUtf8(text);
    std::string result;
    bool pending = false;
    forEachCharacter(valid, [&](gunichar character, std::size_t start, std::size_t end) {
        if (isSpace(character)) {
            pending = !result.empty();
            return;
        }
        if (pending) {
            result += ' ';
            pending = false;
        }
        result.append(valid, start, end - start);
    });
    return result;
}

std::string toLower(std::string_view text)
{
    return take(g_utf8_strdown(validUtf8(text).c_str(), -1));
}

std::string toUpper(std::string_view text)
{
    return take(g_utf8_strup(validUtf8(text).c_str(), -1));
}

std::string caseFolded(std::string_view text)
{
    return take(g_utf8_casefold(validUtf8(text).c_str(), -1));
}

bool equalsIgnoringCase(std::string_view a, std::string_view b)
{
    return a == b || caseFolded(a) == caseFolded(b);
}

int compareIgnoringCase(std::string_view a, std::string_view b)
{
    return caseFolded(a).compare(caseFolded(b));
}

bool containsIgnoringCase(std::string_view text, std::string_view part)
{
    return contains(caseFolded(text), caseFolded(part));
}

bool endsWithIgnoringCase(std::string_view text, std::string_view end)
{
    return caseFolded(text).ends_with(caseFolded(end));
}

int compareInLocale(const std::string &a, const std::string &b)
{
    return g_utf8_collate(validUtf8(a).c_str(), validUtf8(b).c_str());
}

int compareNaturally(std::string_view a, std::string_view b)
{
    const auto keyOf = [](std::string_view text) {
        const std::string folded = caseFolded(text);
        char *const key = g_utf8_collate_key_for_filename(folded.data(), gssize(folded.size()));
        const std::string result = key;
        g_free(key);
        return result;
    };
    return keyOf(a).compare(keyOf(b));
}

std::string decomposed(std::string_view text)
{
    return take(g_utf8_normalize(validUtf8(text).c_str(), -1, G_NORMALIZE_NFKD));
}

bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

StringList split(std::string_view text, char separator)
{
    StringList parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find(separator, start);
        parts.emplace_back(text.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) {
            return parts;
        }
        start = end + 1;
    }
}

StringList splitNonEmpty(std::string_view text, char separator)
{
    StringList parts = split(text, separator);
    std::erase(parts, std::string());
    return parts;
}

std::string join(const StringList &parts, std::string_view separator)
{
    std::string result;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            result += separator;
        }
        result += parts[i];
    }
    return result;
}

std::string replaced(std::string text, std::string_view before, std::string_view after)
{
    if (before.empty()) {
        return text;
    }
    for (std::size_t position = text.find(before); position != std::string::npos; position = text.find(before, position + after.size())) {
        text.replace(position, before.size(), after);
    }
    return text;
}

std::size_t length(std::string_view text)
{
    const std::string valid = validUtf8(text);
    return std::size_t(g_utf8_strlen(valid.data(), gssize(valid.size())));
}

std::string left(std::string_view text, std::size_t count)
{
    const std::string valid = validUtf8(text);
    std::size_t taken = 0;
    std::size_t bytes = 0;
    forEachCharacter(valid, [&](gunichar, std::size_t, std::size_t end) {
        if (taken < count) {
            ++taken;
            bytes = end;
        }
    });
    return valid.substr(0, bytes);
}

std::string padded(std::string_view text, std::size_t width)
{
    std::string result(text);
    const std::size_t characters = length(text);
    if (characters < width) {
        result.append(width - characters, ' ');
    }
    return result;
}

std::u32string toCharacters(std::string_view text)
{
    std::u32string characters;
    forEachCharacter(validUtf8(text), [&](gunichar character, std::size_t, std::size_t) {
        characters += char32_t(character);
    });
    return characters;
}

std::string fromCharacters(std::u32string_view characters)
{
    std::string text;
    for (const char32_t character : characters) {
        std::array<char, 6> bytes;
        text.append(bytes.data(), std::size_t(g_unichar_to_utf8(g_unichar_validate(character) ? character : 0xFFFD, bytes.data())));
    }
    return text;
}

std::optional<std::int64_t> toInteger(std::string_view text)
{
    const std::string value = trimmed(text);
    const char *begin = value.data();
    const char *const end = begin + value.size();
    // from_chars refuses the plus sign.
    if (begin != end && *begin == '+' && begin + 1 != end && begin[1] != '-') {
        ++begin;
    }
    std::int64_t number = 0;
    const auto result = std::from_chars(begin, end, number);
    return result.ec == std::errc() && result.ptr == end && begin != end ? std::optional(number) : std::nullopt;
}

std::optional<double> toDouble(std::string_view text)
{
    const std::string value = trimmed(text);
    const char *begin = value.data();
    const char *const end = begin + value.size();
    if (begin != end && *begin == '+' && begin + 1 != end && begin[1] != '-') {
        ++begin;
    }
    double number = 0;
    const auto result = std::from_chars(begin, end, number);
    return result.ec == std::errc() && result.ptr == end && begin != end ? std::optional(number) : std::nullopt;
}

std::string fromDouble(double value, int precision)
{
    std::array<char, 64> buffer;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::general, precision);
    return std::string(buffer.data(), result.ptr);
}

namespace
{
std::string withLocalSeparator(std::string number)
{
    const std::string separator = std::localeconv()->decimal_point;
    return separator == "." || separator.empty() ? number : replaced(std::move(number), ".", separator);
}
}

std::string localNumber(double value, int precision)
{
    return withLocalSeparator(fromDouble(value, precision));
}

std::string dataSize(std::int64_t bytes, int decimals)
{
    double value = double(bytes);
    int unit = 0;
    while (std::abs(value) >= 1024 && unit < 4) {
        value /= 1024;
        ++unit;
    }
    if (unit == 0) {
        return i18nc("@info size in bytes", "%1 bytes", bytes);
    }
    std::array<char, 64> buffer;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed, decimals);
    const std::string number = withLocalSeparator(std::string(buffer.data(), result.ptr));
    switch (unit) {
    case 1:
        return i18nc("@info size in kibibytes", "%1 KiB", number);
    case 2:
        return i18nc("@info size in mebibytes", "%1 MiB", number);
    case 3:
        return i18nc("@info size in gibibytes", "%1 GiB", number);
    default:
        return i18nc("@info size in tebibytes", "%1 TiB", number);
    }
}

std::string percentEncoded(std::string_view text)
{
    static constexpr char Digits[] = "0123456789ABCDEF";
    std::string result;
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (g_ascii_isalnum(character) || character == '-' || character == '.' || character == '_' || character == '~') {
            result += character;
        } else {
            result += '%';
            result += Digits[byte >> 4];
            result += Digits[byte & 15];
        }
    }
    return result;
}

std::string percentDecoded(std::string_view text)
{
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && g_ascii_isxdigit(text[i + 1]) && g_ascii_isxdigit(text[i + 2])) {
            result += char(g_ascii_xdigit_value(text[i + 1]) * 16 + g_ascii_xdigit_value(text[i + 2]));
            i += 2;
        } else {
            result += text[i];
        }
    }
    return result;
}

std::string base64(std::string_view data)
{
    return data.empty() ? std::string() : take(g_base64_encode(reinterpret_cast<const guchar *>(data.data()), data.size()));
}

std::optional<std::string> fromBase64(std::string_view text)
{
    const bool valid = text.size() % 4 == 0 && std::all_of(text.begin(), text.end(), [](char character) {
                           return g_ascii_isalnum(character) || character == '+' || character == '/' || character == '=';
                       });
    if (!valid) {
        return std::nullopt;
    }
    gsize size = 0;
    const std::string copy(text);
    const std::unique_ptr<guchar, decltype(&g_free)> data(g_base64_decode(copy.c_str(), &size), &g_free);
    return std::string(reinterpret_cast<const char *>(data.get()), size);
}

std::string toHex(std::string_view data)
{
    static constexpr char Digits[] = "0123456789abcdef";
    std::string result;
    for (const char character : data) {
        const auto byte = static_cast<unsigned char>(character);
        result += Digits[byte >> 4];
        result += Digits[byte & 15];
    }
    return result;
}

int compareVersions(std::string_view a, std::string_view b)
{
    const StringList left = split(a, '.');
    const StringList right = split(b, '.');
    for (std::size_t i = 0; i < std::min(left.size(), right.size()); ++i) {
        const std::int64_t first = toInteger(left[i]).value_or(0);
        const std::int64_t second = toInteger(right[i]).value_or(0);
        if (first != second) {
            return first < second ? -1 : 1;
        }
    }
    return left.size() == right.size() ? 0 : (left.size() < right.size() ? -1 : 1);
}

} // namespace Kobold::Text
