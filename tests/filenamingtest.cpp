// SPDX-License-Identifier: MIT

#include "filenaming.h"
#include "support/check.h"

#include <string>
#include "testbooks.h"

using namespace Kobold;
using namespace Kobold::Testing;

static std::string repeated(const std::string &text, int times)
{
    std::string result;
    for (int i = 0; i < times; ++i) {
        result += text;
    }
    return result;
}

TEST(primaryAuthorPrefersWriter)
{
    KomgaBook book = makeBook("A", std::string(), "T");
    book.authors = {{"Penciller Person", "penciller"}, {"Writer Person", "writer"}};
    EQUAL(FileNaming::primaryAuthor(book), "Writer Person");

    book.authors = {{"Penciller Person", "penciller"}};
    EQUAL(FileNaming::primaryAuthor(book), "Penciller Person");

    book.authors.clear();
    EQUAL(FileNaming::primaryAuthor(book), "Series");
}

TEST(sanitize)
{
    const struct {
        const char *label;
        std::string input;
        std::string expected;
    } rows[] = {
        {"plain", "Le Guin", "Le Guin"},
        {"forbidden", "a/b\\c:d*e?f\"g<h>i|j", "a_b_c_d_e_f_g_h_i_j"},
        {"control", "a\tb\nc", "a_b_c"},
        {"trim", " ..Title.. ", "Title"},
        {"empty", std::string(), "_"},
        {"only dots", "...", "_"},
        {"unicode kept", "Élise — 東京", "Élise — 東京"},
    };
    for (const auto &[label, input, expected] : rows) {
        currentCase() = label;
        EQUAL(FileNaming::sanitize(input), expected);
    }
}

TEST(extensions)
{
    EQUAL(FileNaming::extensionFor("application/epub+zip"), "kepub.epub");
    EQUAL(FileNaming::extensionFor("application/pdf"), "pdf");
    EQUAL(FileNaming::extensionFor("application/zip"), "kepub.epub");
    CHECK(FileNaming::extensionFor("application/x-mobipocket-ebook").empty());
}

TEST(truncateUtf8DoesNotSplitCharacters)
{
    const std::string text = "aé東😀";
    EQUAL(FileNaming::truncateUtf8(text, 100), text);
    EQUAL(FileNaming::truncateUtf8(text, 1), "a");
    EQUAL(FileNaming::truncateUtf8(text, 2), "a");
    EQUAL(FileNaming::truncateUtf8(text, 3), "aé");
    EQUAL(FileNaming::truncateUtf8(text, 6), "aé東");
    EQUAL(FileNaming::truncateUtf8(text, 9), "aé東");
    EQUAL(FileNaming::truncateUtf8(text, 10), text);
}

TEST(candidates)
{
    const KomgaBook book = makeBook("0ABCDEFGH", "Ursula K. Le Guin", "The Dispossessed");
    EQUAL(FileNaming::candidateFileNames(book),
             StringList({"Ursula K. Le Guin - The Dispossessed.kepub.epub",
                          "Ursula K. Le Guin - The Dispossessed [0ABCDE].kepub.epub",
                          "Ursula K. Le Guin - The Dispossessed [0ABCDEFGH].kepub.epub"}));
}

TEST(pdfKeepsPdfExtension)
{
    const KomgaBook book = makeBook("P", "A", "T", "application/pdf");
    EQUAL(FileNaming::candidateFileNames(book).front(), "A - T.pdf");
}

TEST(unsupportedHasNoCandidates)
{
    const KomgaBook book = makeBook("C", "A", "T", "application/x-mobipocket-ebook");
    CHECK(FileNaming::candidateFileNames(book).empty());
}

TEST(titleFallsBackToNameThenId)
{
    KomgaBook book = makeBook("ID", "A", std::string());
    book.name = "file-name";
    EQUAL(FileNaming::candidateFileNames(book).front(), "A - file-name.kepub.epub");
    book.name.clear();
    EQUAL(FileNaming::candidateFileNames(book).front(), "A - ID.kepub.epub");
}

TEST(longNamesAreTruncated)
{
    const KomgaBook book = makeBook("0ABCDEFGH", "Auteur", repeated("\u00e9", 300));
    const StringList names = FileNaming::candidateFileNames(book);
    for (const std::string &name : names) {
        CHECK_WITH(name.size() <= FileNaming::MaxFileNameBytes, name);
        CHECK(name.ends_with(".kepub.epub"));
    }
    CHECK(names.at(1).ends_with(" [0ABCDE].kepub.epub"));
}

TEST_MAIN
