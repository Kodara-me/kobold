// SPDX-License-Identifier: MIT

#include "komgabook.h"
#include "base/json.h"
#include "support/check.h"

#include <string>

using namespace Kobold;
using namespace Kobold::Testing;

TEST(parsesBookDto)
{
    const std::string json = R"({
        "id": "0ABC",
        "name": "the-dispossessed",
        "seriesTitle": "Hainish Cycle",
        "fileHash": "abc123",
        "fileLastModified": "2026-09-01T10:00:00.5Z",
        "sizeBytes": 3000000000,
        "media": {"mediaType": "application/epub+zip", "status": "READY", "pagesCount": 412, "epubIsKepub": true},
        "metadata": {"title": "The Dispossessed", "authors": [{"name": "Ursula K. Le Guin", "role": "writer"}]},
        "readProgress": {"page": 12, "completed": false, "readDate": "2026-10-01T08:00:00Z", "lastModified": "2026-10-01T08:00:01Z"}
    })";
    const auto book = KomgaBook::fromJson(parseJson(json).value.value_or(Json()));
    CHECK(book);
    EQUAL(book->id, "0ABC");
    EQUAL(book->seriesTitle, "Hainish Cycle");
    EQUAL(book->title, "The Dispossessed");
    EQUAL(book->authors.size(), 1);
    EQUAL(book->authors.front().role, "writer");
    EQUAL(book->mediaType, "application/epub+zip");
    EQUAL(book->mediaStatus, "READY");
    EQUAL(book->pagesCount, 412);
    CHECK(book->epubIsKepub);
    EQUAL(book->sizeBytes, 3000000000);
    EQUAL(book->fileLastModified, DateTime::fromIso("2026-09-01T10:00:00.500Z"));
    CHECK(book->readProgress);
    EQUAL(book->readProgress->page, 12);
    CHECK(!book->readProgress->completed);
    CHECK(book->readProgress->readDate.isValid());
}

TEST(readProgressIsOptional)
{
    const auto book = KomgaBook::fromJson(parseJson(R"({"id": "X", "readProgress": null})").value.value_or(Json()));
    CHECK(book);
    CHECK(!book->readProgress);
}

TEST(missingIdIsRejected)
{
    CHECK(!KomgaBook::fromJson(Json()));
}

TEST(supportedMediaTypes)
{
    CHECK(isSupportedMediaType("application/epub+zip"));
    CHECK(isSupportedMediaType("application/pdf"));
    CHECK(isSupportedMediaType("application/zip"));
    CHECK(isComicMediaType("application/x-rar-compressed; version=4"));
    CHECK(!isComicMediaType(std::string(MediaTypeEpub)));
    CHECK(!isSupportedMediaType("application/x-mobipocket-ebook"));
    CHECK(!isSupportedMediaType(std::string()));
}

TEST_MAIN
