// SPDX-License-Identifier: MIT

#include "parental.h"
#include "base/checksum.h"
#include "base/containers.h"
#include "base/i18n.h"
#include "base/text.h"

#include <regex>
#include <string>

#include <glib.h>

namespace Kobold
{

namespace
{
constexpr int SaltBytes = 16;
constexpr int HashBytes = 32;
// Refuses a stored value that would take for ever to check.
constexpr std::int64_t MaxIterations = 100'000'000;
const std::string Scheme = "pbkdf2-sha256";

std::string derive(const std::string &pin, const std::string &salt, int iterations)
{
    return Checksum::pbkdf2Sha256(pin, salt, iterations, HashBytes);
}
}

std::string HiddenContent::book(const std::string &bookId, const std::string &seriesId, const std::string &text) const
{
    return hidesBook(bookId, seriesId) ? i18n("a hidden book") : text;
}

std::string HiddenContent::series(const std::string &seriesId, const std::string &text) const
{
    return contains(seriesIds, seriesId) ? i18n("a hidden series") : text;
}

std::string foldForComparison(const std::string &text)
{
    std::u32string letters;
    for (const char32_t character : Text::toCharacters(Text::decomposed(text))) {
        if (!g_unichar_ismark(character)) {
            letters += character;
        }
    }
    return Text::caseFolded(Text::fromCharacters(letters));
}

StringList ParentalRules::defaultKeywords()
{
    return {"hentai", "erotica", "erotic", "érotique"};
}

bool ParentalRules::genreMatches(const std::string &genre) const
{
    const std::string folded = foldForComparison(genre);
    for (const std::string &keyword : keywords) {
        const std::string foldedKeyword = foldForComparison(Text::trimmed(keyword));
        if (!foldedKeyword.empty() && contains(folded, foldedKeyword)) {
            return true;
        }
    }
    return false;
}

bool ParentalRules::isAdult(const KomgaSeries &series) const
{
    if (!enabled) {
        return false;
    }
    if (ageLimit > 0 && series.ageRating >= ageLimit) {
        return true;
    }
    for (const std::string &genre : series.genres) {
        if (genreMatches(genre)) {
            return true;
        }
    }
    return false;
}

namespace ParentalPin
{

bool isValid(const std::string &pin)
{
    return pin.size() >= 4 && pin.size() <= 8 && pin.find_first_not_of("0123456789") == std::string::npos;
}

std::string hash(const std::string &pin, const std::string &salt, int iterations)
{
    std::string actualSalt = salt;
    if (actualSalt.empty()) {
        actualSalt = Checksum::randomBytes(SaltBytes);
    }
    return Scheme + '$' + std::to_string(iterations) + '$' + Text::base64(actualSalt) + '$'
        + Text::base64(derive(pin, actualSalt, iterations));
}

bool verify(const std::string &pin, const std::string &stored)
{
    const StringList parts = Text::split(stored, '$');
    if (parts.size() != 4 || parts.at(0) != Scheme) {
        return false;
    }
    const std::int64_t iterations = Text::toInteger(parts.at(1)).value_or(0);
    if (iterations < 1 || iterations > MaxIterations) {
        return false;
    }
    const std::string salt = Text::fromBase64(parts.at(2)).value_or(std::string());
    const std::string expected = Text::fromBase64(parts.at(3)).value_or(std::string());
    const std::string actual = derive(pin, salt, int(iterations));
    // Constant-time comparison.
    if (expected.empty() || actual.size() != expected.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (std::size_t i = 0; i < actual.size(); ++i) {
        difference |= static_cast<unsigned char>(actual.at(i) ^ expected.at(i));
    }
    return difference == 0;
}

} // namespace ParentalPin

} // namespace Kobold
