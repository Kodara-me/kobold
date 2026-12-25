// SPDX-License-Identifier: MIT

#pragma once

#include "komgatypes.h"
#include "base/containers.h"
#include "base/text.h"

#include <set>
#include <string>

namespace Kobold
{

// Which series are adult (SPEC-PARENTAL.md §2). Pure: no I/O.
struct ParentalRules {
    bool enabled = false;
    // 0 turns the age rule off.
    int ageLimit = 18;
    // Empty turns the genre rule off.
    StringList keywords;

    static StringList defaultKeywords();

    bool isAdult(const KomgaSeries &series) const;
    // True when the genre contains a keyword, ignoring case and accents.
    bool genreMatches(const std::string &genre) const;
};

// Books and series whose names must not be shown while adult content is locked
// (SPEC-PARENTAL.md §4). Empty: everything is shown.
struct HiddenContent {
    std::set<std::string> seriesIds;
    std::set<std::string> bookIds;

    bool isEmpty() const
    {
        return seriesIds.empty() && bookIds.empty();
    }
    bool hidesBook(const std::string &bookId, const std::string &seriesId = std::string()) const
    {
        return contains(bookIds, bookId) || (!seriesId.empty() && contains(seriesIds, seriesId));
    }
    // text, or "a hidden book" when the book is hidden.
    std::string book(const std::string &bookId, const std::string &seriesId, const std::string &text) const;
    // text, or "a hidden series" when the series is hidden.
    std::string series(const std::string &seriesId, const std::string &text) const;
};

// Lower case without accents, for comparisons.
std::string foldForComparison(const std::string &text);

// The parental PIN (SPEC-PARENTAL.md §3): 4 to 8 digits, kept as a salted PBKDF2-SHA256 hash.
namespace ParentalPin
{
inline constexpr int Iterations = 100000;

bool isValid(const std::string &pin);
// "pbkdf2-sha256$<iterations>$<salt base64>$<hash base64>"; a random salt when none is given.
std::string hash(const std::string &pin, const std::string &salt = std::string(), int iterations = Iterations);
bool verify(const std::string &pin, const std::string &stored);
} // namespace ParentalPin

} // namespace Kobold
