// SPDX-License-Identifier: MIT

#include "shelfmetadata.h"
#include "base/archive.h"
#include "base/processrunner.h"
#include "base/xml.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/processrunner.h"
#include "base/text.h"
#include "base/url.h"

#include <poppler-document.h>
#include <poppler-global.h>
#include <poppler-page-renderer.h>
#include <poppler-page.h>

#include <algorithm>
#include <map>
#include <memory>
#include <regex>
#include <regex>
#include <string>
#include <vector>




#include <algorithm>
#include <memory>

namespace Kobold::ShelfMetadata
{

namespace
{
const StringList ImageSuffixes{"jpg", "jpeg", "png", "webp", "gif"};

bool hasIgnoringCase(const StringList &list, const std::string &text)
{
    return std::any_of(list.begin(), list.end(), [&text](const std::string &item) {
        return Text::equalsIgnoringCase(item, text);
    });
}

StringList splitList(const std::string &text)
{
    StringList items;
    const StringList parts = Text::splitNonEmpty(Text::replaced(text, ";", ","), ',');
    for (const std::string &part : parts) {
        const std::string item = Text::trimmed(part);
        if (!item.empty() && !hasIgnoringCase(items, item)) {
            items.push_back(item);
        }
    }
    return items;
}

std::optional<double> parseNumber(const std::string &text)
{
    return Text::toDouble(Text::replaced(text, ",", "."));
}

int toInt(const std::string &text)
{
    return int(std::clamp<std::int64_t>(Text::toInteger(text).value_or(0), -1, 100000));
}

// "2004-05-01…", "2004-05" or "2004".
Date parseDate(const std::string &text)
{
    const std::string trimmed = Text::trimmed(text);
    for (const auto &[size, missing] : {std::pair<std::size_t, const char *>{10, ""}, {7, "-01"}, {4, "-01-01"}}) {
        const Date date = Date::fromIso(trimmed.substr(0, size) + missing);
        if (date.isValid()) {
            return date;
        }
    }
    return {};
}

std::string isbnIn(const std::string &text)
{
    std::string digits;
    for (const char character : text) {
        if ((character >= '0' && character <= '9') || character == 'X' || character == 'x') {
            digits += character;
        }
    }
    return digits.size() == 10 || digits.size() == 13 ? Text::toUpper(digits) : std::string();
}

bool isImage(const std::string &path)
{
    return contains(ImageSuffixes, Text::toLower(Files::extensionOf(path))) && !Files::nameOf(path).starts_with('.');
}

bool isDigit(char character)
{
    return character >= '0' && character <= '9';
}

// Natural order, "page2" before "page10", ignoring case, in any locale.
bool naturalLess(const std::string &left, const std::string &right)
{
    const std::string a = Text::caseFolded(left);
    const std::string b = Text::caseFolded(right);
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() && j < b.size()) {
        if (isDigit(a[i]) && isDigit(b[j])) {
            std::size_t endA = i;
            std::size_t endB = j;
            while (endA < a.size() && isDigit(a[endA])) {
                ++endA;
            }
            while (endB < b.size() && isDigit(b[endB])) {
                ++endB;
            }
            // Compare the numbers without converting them: no overflow on long runs.
            std::string_view numberA = std::string_view(a).substr(i, endA - i);
            std::string_view numberB = std::string_view(b).substr(j, endB - j);
            while (numberA.size() > 1 && numberA.front() == '0') {
                numberA = numberA.substr(1);
            }
            while (numberB.size() > 1 && numberB.front() == '0') {
                numberB = numberB.substr(1);
            }
            if (numberA.size() != numberB.size()) {
                return numberA.size() < numberB.size();
            }
            if (const int order = numberA.compare(numberB); order != 0) {
                return order < 0;
            }
            i = endA;
            j = endB;
            continue;
        }
        if (a[i] != b[j]) {
            return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[j]);
        }
        ++i;
        ++j;
    }
    return a.size() - i < b.size() - j;
}

// The first image in natural name order: the cover of a comic.
std::string firstImage(StringList paths)
{
    std::erase_if(paths, [](const std::string &path) {
        return !isImage(path) || path.starts_with("__MACOSX");
    });
    std::sort(paths.begin(), paths.end(), naturalLess);
    return paths.empty() ? std::string() : paths.front();
}

// The OPF path from META-INF/container.xml.
std::string opfPath(const ZipReader &zip)
{
    for (const XmlElement &element : readXml(zip.read("META-INF/container.xml").value_or(std::string()))) {
        if (element.name == "rootfile") {
            return element.attribute("full-path");
        }
    }
    return {};
}

// The output of "7z", which reads CBR archives (SPEC-SHELF.md §8); empty when it fails.
std::string sevenZip(const StringList &arguments)
{
    const std::string program = Files::findProgram("7z");
    if (program.empty()) {
        return {};
    }
    const ProcessRunner::Result result = ProcessRunner::runAndWait(program, arguments, std::chrono::seconds(60));
    return result.succeeded() ? result.output : std::string();
}

// Null when the file is not a PDF or needs a password.
std::unique_ptr<poppler::document> openPdf(const std::string &path)
{
    // Damaged files are common: poppler would write about them on standard error.
    static const bool quiet = [] {
        poppler::set_debug_error_function([](const std::string &, void *) { }, nullptr);
        return true;
    }();
    (void)quiet;
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(path));
    return document && !document->is_locked() ? std::move(document) : nullptr;
}

std::string pdfInfo(const poppler::document &document, const std::string &key)
{
    const poppler::byte_array text = document.info_key(key).to_utf8();
    return Text::validUtf8(std::string(text.begin(), text.end()));
}

Image pdfPage(const std::string &path, int index)
{
    const auto document = openPdf(path);
    if (!document || index < 0 || index >= document->pages()) {
        return {};
    }
    const std::unique_ptr<poppler::page> page(document->create_page(index));
    // At 72 dots per inch, a point of the page is a pixel.
    const poppler::rectf area = page ? page->page_rect() : poppler::rectf();
    if (!(area.width() > 0) || !(area.height() > 0) || area.width() * area.height() > double(Image::MaxPixels)) {
        return {};
    }
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_rgb24);
    renderer.set_render_hint(poppler::page_renderer::antialiasing);
    renderer.set_render_hint(poppler::page_renderer::text_antialiasing);
    const poppler::image rendered = renderer.render_page(page.get(), 72.0, 72.0);
    if (!rendered.is_valid() || rendered.format() != poppler::image::format_rgb24) {
        return {};
    }
    Image image{rendered.width(), rendered.height(), {}};
    for (int y = 0; y < image.height; ++y) {
        const char *const line = rendered.const_data() + std::ptrdiff_t(y) * rendered.bytes_per_row();
        image.pixels.insert(image.pixels.end(), line, line + std::ptrdiff_t(image.width) * 3);
    }
    return image;
}

StringList sevenZipList(const std::string &path)
{
    StringList paths;
    const std::vector<std::string> lines = Text::split(sevenZip({"l", "-slt", "-ba", "--", path}), '\n');
    for (const std::string &line : lines) {
        if (line.starts_with("Path = ")) {
            paths.push_back(Text::trimmed(line.substr(7)));
        }
    }
    return paths;
}

std::string sevenZipFile(const std::string &path, const std::string &name)
{
    // The name comes from the archive: never an option, a list file or a pattern.
    return sevenZip({"e", "-so", "-spd", "-i!" + name, "--", path});
}
}

BookMetadata merge(const BookMetadata &primary, const BookMetadata &fallback)
{
    BookMetadata merged = primary;
    const auto fill = [](auto &target, const auto &source) {
        if (target.empty()) {
            target = source;
        }
    };
    fill(merged.title, fallback.title);
    fill(merged.authors, fallback.authors);
    fill(merged.series, fallback.series);
    if (!merged.number) {
        merged.number = fallback.number;
    }
    fill(merged.summary, fallback.summary);
    fill(merged.publisher, fallback.publisher);
    fill(merged.language, fallback.language);
    fill(merged.genres, fallback.genres);
    fill(merged.tags, fallback.tags);
    if (merged.ageRating < 0) {
        merged.ageRating = fallback.ageRating;
    }
    if (!merged.releaseDate.isValid()) {
        merged.releaseDate = fallback.releaseDate;
    }
    fill(merged.isbn, fallback.isbn);
    fill(merged.readingDirection, fallback.readingDirection);
    fill(merged.sortTitle, fallback.sortTitle);
    // A chosen cover replaces the file's as a whole: an image or a page, not both.
    if (merged.coverImage.empty() && merged.coverPage < 0) {
        merged.coverImage = fallback.coverImage;
        merged.coverPage = fallback.coverPage;
    }
    return merged;
}

SeriesMetadata merge(const SeriesMetadata &primary, const SeriesMetadata &fallback)
{
    SeriesMetadata merged = primary;
    const auto fill = [](auto &target, const auto &source) {
        if (target.empty()) {
            target = source;
        }
    };
    fill(merged.name, fallback.name);
    fill(merged.sortName, fallback.sortName);
    fill(merged.summary, fallback.summary);
    fill(merged.genres, fallback.genres);
    if (merged.ageRating < 0) {
        merged.ageRating = fallback.ageRating;
    }
    fill(merged.readingDirection, fallback.readingDirection);
    fill(merged.coverImage, fallback.coverImage);
    return merged;
}

StringList bookFields()
{
    return {"title",
            "sortTitle",
            "authors",
            "series",
            "number",
            "summary",
            "publisher",
            "language",
            "genres",
            "tags",
            "ageRating",
            "releaseDate",
            "isbn",
            "readingDirection",
            "cover"};
}

StringList seriesFields()
{
    return {"name",
            "sortName",
            "summary",
            "genres",
            "ageRating",
            "readingDirection",
            "cover"};
}

namespace
{
bool parseDirection(const std::string &text, std::string *direction)
{
    const std::string value = Text::toLower(Text::trimmed(text));
    if (value.empty() || value == "ltr") {
        *direction = std::string();
        return true;
    }
    if (value == "rtl") {
        *direction = "rtl";
        return true;
    }
    return false;
}

bool parseAge(const std::string &text, int *age)
{
    if (Text::trimmed(text).empty()) {
        *age = -1;
        return true;
    }
    const auto value = Text::toInteger(text);
    if (!value || *value < 0 || *value > 99) {
        return false;
    }
    *age = int(*value);
    return true;
}
}

bool hasField(const BookMetadata &metadata, const std::string &field)
{
    if (field == "number") {
        return metadata.number.has_value();
    }
    if (field == "ageRating") {
        return metadata.ageRating >= 0;
    }
    if (field == "releaseDate") {
        return metadata.releaseDate.isValid();
    }
    if (field == "cover") {
        return !metadata.coverImage.empty() || metadata.coverPage >= 0;
    }
    return !fieldText(metadata, field).empty();
}

bool hasField(const SeriesMetadata &metadata, const std::string &field)
{
    if (field == "ageRating") {
        return metadata.ageRating >= 0;
    }
    return !fieldText(metadata, field).empty();
}

void copyField(BookMetadata *target, const BookMetadata &source, const std::string &field)
{
    if (field == "title") {
        target->title = source.title;
    } else if (field == "sortTitle") {
        target->sortTitle = source.sortTitle;
    } else if (field == "authors") {
        target->authors = source.authors;
    } else if (field == "series") {
        target->series = source.series;
    } else if (field == "number") {
        target->number = source.number;
    } else if (field == "summary") {
        target->summary = source.summary;
    } else if (field == "publisher") {
        target->publisher = source.publisher;
    } else if (field == "language") {
        target->language = source.language;
    } else if (field == "genres") {
        target->genres = source.genres;
    } else if (field == "tags") {
        target->tags = source.tags;
    } else if (field == "ageRating") {
        target->ageRating = source.ageRating;
    } else if (field == "releaseDate") {
        target->releaseDate = source.releaseDate;
    } else if (field == "isbn") {
        target->isbn = source.isbn;
    } else if (field == "readingDirection") {
        target->readingDirection = source.readingDirection;
    } else if (field == "cover") {
        target->coverImage = source.coverImage;
        target->coverPage = source.coverPage;
    }
}

void copyField(SeriesMetadata *target, const SeriesMetadata &source, const std::string &field)
{
    if (field == "name") {
        target->name = source.name;
    } else if (field == "sortName") {
        target->sortName = source.sortName;
    } else if (field == "summary") {
        target->summary = source.summary;
    } else if (field == "genres") {
        target->genres = source.genres;
    } else if (field == "ageRating") {
        target->ageRating = source.ageRating;
    } else if (field == "readingDirection") {
        target->readingDirection = source.readingDirection;
    } else if (field == "cover") {
        target->coverImage = source.coverImage;
    }
}

std::string fieldText(const BookMetadata &metadata, const std::string &field)
{
    if (field == "title") {
        return metadata.title;
    }
    if (field == "sortTitle") {
        return metadata.sortTitle;
    }
    if (field == "authors") {
        return Text::join(metadata.authors, ", ");
    }
    if (field == "series") {
        return metadata.series;
    }
    if (field == "number") {
        return metadata.number ? Text::fromDouble(*metadata.number) : std::string();
    }
    if (field == "summary") {
        return metadata.summary;
    }
    if (field == "publisher") {
        return metadata.publisher;
    }
    if (field == "language") {
        return metadata.language;
    }
    if (field == "genres") {
        return Text::join(metadata.genres, ", ");
    }
    if (field == "tags") {
        return Text::join(metadata.tags, ", ");
    }
    if (field == "ageRating") {
        return metadata.ageRating >= 0 ? std::to_string(metadata.ageRating) : std::string();
    }
    if (field == "releaseDate") {
        return metadata.releaseDate.isValid() ? metadata.releaseDate.toIso() : std::string();
    }
    if (field == "isbn") {
        return metadata.isbn;
    }
    if (field == "readingDirection") {
        return metadata.readingDirection;
    }
    if (field == "cover") {
        return !metadata.coverImage.empty() ? metadata.coverImage : metadata.coverPage >= 0 ? formatted("page:%1", metadata.coverPage + 1) : std::string();
    }
    return {};
}

std::string fieldText(const SeriesMetadata &metadata, const std::string &field)
{
    if (field == "name") {
        return metadata.name;
    }
    if (field == "sortName") {
        return metadata.sortName;
    }
    if (field == "summary") {
        return metadata.summary;
    }
    if (field == "genres") {
        return Text::join(metadata.genres, ", ");
    }
    if (field == "ageRating") {
        return metadata.ageRating >= 0 ? std::to_string(metadata.ageRating) : std::string();
    }
    if (field == "readingDirection") {
        return metadata.readingDirection;
    }
    if (field == "cover") {
        return metadata.coverImage;
    }
    return {};
}

bool setFieldText(BookMetadata *metadata, const std::string &field, const std::string &text)
{
    const std::string value = Text::trimmed(text);
    if (field == "title") {
        metadata->title = value;
    } else if (field == "sortTitle") {
        metadata->sortTitle = value;
    } else if (field == "authors") {
        metadata->authors = splitList(value);
    } else if (field == "series") {
        metadata->series = value;
    } else if (field == "number") {
        if (value.empty()) {
            metadata->number.reset();
            return true;
        }
        const auto number = parseNumber(value);
        if (!number) {
            return false;
        }
        metadata->number = number;
    } else if (field == "summary") {
        metadata->summary = value;
    } else if (field == "publisher") {
        metadata->publisher = value;
    } else if (field == "language") {
        metadata->language = value;
    } else if (field == "genres") {
        metadata->genres = splitList(value);
    } else if (field == "tags") {
        metadata->tags = splitList(value);
    } else if (field == "ageRating") {
        return parseAge(value, &metadata->ageRating);
    } else if (field == "releaseDate") {
        if (value.empty()) {
            metadata->releaseDate = Date();
            return true;
        }
        Date date = Date::fromIso(value);
        if (!date.isValid() && value.size() == 4) {
            date = Date(toInt(value), 1, 1);
        }
        if (!date.isValid()) {
            return false;
        }
        metadata->releaseDate = date;
    } else if (field == "isbn") {
        metadata->isbn = Text::replaced(Text::replaced(value, "-", ""), " ", "");
    } else if (field == "readingDirection") {
        return parseDirection(value, &metadata->readingDirection);
    } else if (field == "cover") {
        metadata->coverImage.clear();
        metadata->coverPage = -1;
        if (value.starts_with("page:")) {
            const int page = toInt(value.substr(5));
            if (page < 1) {
                return false;
            }
            metadata->coverPage = page - 1;
        } else {
            metadata->coverImage = value;
        }
    } else {
        return false;
    }
    return true;
}

bool setFieldText(SeriesMetadata *metadata, const std::string &field, const std::string &text)
{
    const std::string value = Text::trimmed(text);
    if (field == "name") {
        metadata->name = value;
    } else if (field == "sortName") {
        metadata->sortName = value;
    } else if (field == "summary") {
        metadata->summary = value;
    } else if (field == "genres") {
        metadata->genres = splitList(value);
    } else if (field == "ageRating") {
        return parseAge(value, &metadata->ageRating);
    } else if (field == "readingDirection") {
        return parseDirection(value, &metadata->readingDirection);
    } else if (field == "cover") {
        metadata->coverImage = value;
    } else {
        return false;
    }
    return true;
}

Json toJson(const BookMetadata &metadata)
{
    Json object = Json::object();
    const auto put = [&object](const char *key, const std::string &value) {
        if (!value.empty()) {
            object[key] = value;
        }
    };
    const auto putList = [&object](const char *key, const StringList &value) {
        if (!value.empty()) {
            object[key] = value;
        }
    };
    put("title", metadata.title);
    put("sortTitle", metadata.sortTitle);
    putList("authors", metadata.authors);
    put("series", metadata.series);
    if (metadata.number) {
        object["number"] = JsonValue::fromNumber(*metadata.number);
    }
    put("summary", metadata.summary);
    put("publisher", metadata.publisher);
    put("language", metadata.language);
    putList("genres", metadata.genres);
    putList("tags", metadata.tags);
    if (metadata.ageRating >= 0) {
        object["ageRating"] = metadata.ageRating;
    }
    if (metadata.releaseDate.isValid()) {
        object["releaseDate"] = metadata.releaseDate.toIso();
    }
    put("isbn", metadata.isbn);
    put("readingDirection", metadata.readingDirection);
    put("coverImage", metadata.coverImage);
    if (metadata.coverPage >= 0) {
        object["coverPage"] = metadata.coverPage;
    }
    return object;
}

BookMetadata bookFromJson(const Json &object)
{
    BookMetadata metadata;
    metadata.title = JsonValue::text(object, "title");
    metadata.sortTitle = JsonValue::text(object, "sortTitle");
    metadata.authors = JsonValue::texts(object, "authors");
    metadata.series = JsonValue::text(object, "series");
    if (contains(object, "number")) {
        metadata.number = JsonValue::number(object, "number");
    }
    metadata.summary = JsonValue::text(object, "summary");
    metadata.publisher = JsonValue::text(object, "publisher");
    metadata.language = JsonValue::text(object, "language");
    metadata.genres = JsonValue::texts(object, "genres");
    metadata.tags = JsonValue::texts(object, "tags");
    metadata.ageRating = int(JsonValue::integer(object, "ageRating", -1));
    metadata.releaseDate = Date::fromIso(JsonValue::text(object, "releaseDate"));
    metadata.isbn = JsonValue::text(object, "isbn");
    metadata.readingDirection = JsonValue::text(object, "readingDirection");
    metadata.coverImage = JsonValue::text(object, "coverImage");
    metadata.coverPage = int(JsonValue::integer(object, "coverPage", -1));
    return metadata;
}

Json toJson(const SeriesMetadata &metadata)
{
    Json object = Json::object();
    const auto put = [&object](const char *key, const std::string &value) {
        if (!value.empty()) {
            object[key] = value;
        }
    };
    put("name", metadata.name);
    put("sortName", metadata.sortName);
    put("summary", metadata.summary);
    if (!metadata.genres.empty()) {
        object["genres"] = metadata.genres;
    }
    if (metadata.ageRating >= 0) {
        object["ageRating"] = metadata.ageRating;
    }
    put("readingDirection", metadata.readingDirection);
    put("coverImage", metadata.coverImage);
    return object;
}

SeriesMetadata seriesFromJson(const Json &object)
{
    SeriesMetadata metadata;
    metadata.name = JsonValue::text(object, "name");
    metadata.sortName = JsonValue::text(object, "sortName");
    metadata.summary = JsonValue::text(object, "summary");
    metadata.genres = JsonValue::texts(object, "genres");
    metadata.ageRating = int(JsonValue::integer(object, "ageRating", -1));
    metadata.readingDirection = JsonValue::text(object, "readingDirection");
    metadata.coverImage = JsonValue::text(object, "coverImage");
    return metadata;
}

BookMetadata parseOpf(const std::string &opf)
{
    BookMetadata metadata;
    std::map<std::string, std::string> collections; // EPUB 3 collection id → name
    std::map<std::string, std::string> positions;   // collection id → group-position
    std::map<std::string, std::string> roles;       // creator id → role (EPUB 3 refines)
    std::vector<std::pair<std::string, std::string>> creators; // id, name
    std::string calibreIndex;

    for (const XmlElement &element : readXml(opf)) {
        const std::string &name = element.name;
        const std::string text = Text::trimmed(element.text);
        if (name == "title" && metadata.title.empty()) {
            metadata.title = text;
        } else if (name == "creator") {
            const std::string prefixed = element.attribute("opf:role");
            const std::string role = prefixed.empty() ? element.attribute("role") : prefixed;
            // EPUB 3 refines roles by id; EPUB 2 puts the role on the element.
            const std::string id = element.attribute("id");
            const std::string key = id.empty() ? text : id;
            if (!role.empty()) {
                roles.insert_or_assign(key, role);
            }
            creators.push_back({key, text});
        } else if (name == "publisher") {
            metadata.publisher = text;
        } else if (name == "language" && metadata.language.empty()) {
            metadata.language = text;
        } else if (name == "subject") {
            if (!text.empty() && !hasIgnoringCase(metadata.genres, text)) {
                metadata.genres.push_back(text);
            }
        } else if (name == "description") {
            metadata.summary = textOfHtml(element.text);
        } else if (name == "date" && !metadata.releaseDate.isValid()) {
            metadata.releaseDate = parseDate(text);
        } else if (name == "identifier") {
            if (metadata.isbn.empty()
                && (Text::equalsIgnoringCase(element.attribute("opf:scheme"), "ISBN") || Text::containsIgnoringCase(text, "isbn"))) {
                metadata.isbn = isbnIn(text);
            }
        } else if (name == "meta") {
            const std::string metaName = element.attribute("name");
            const std::string property = element.attribute("property");
            const std::string refines = Text::replaced(element.attribute("refines"), "#", "");
            if (metaName == "calibre:series") {
                metadata.series = Text::trimmed(element.attribute("content"));
            } else if (metaName == "calibre:series_index") {
                calibreIndex = element.attribute("content");
            } else if (property == "belongs-to-collection") {
                collections.insert_or_assign(element.attribute("id"), text);
            } else if (property == "group-position") {
                positions.insert_or_assign(refines, text);
            } else if (property == "role") {
                roles.insert_or_assign(refines, text);
            }
        }
    }

    for (const auto &[id, creator] : creators) {
        const std::string role = valueOf(roles, id);
        if ((role.empty() || role == "aut") && !creator.empty()) {
            metadata.authors.push_back(creator);
        }
    }
    if (metadata.series.empty() && !collections.empty()) {
        const std::string id = collections.begin()->first;
        metadata.series = valueOf(collections, id);
        calibreIndex = valueOf(positions, id);
    }
    if (!metadata.series.empty()) {
        metadata.number = parseNumber(calibreIndex);
    }
    return metadata;
}

int ageFromRating(const std::string &rating)
{
    const std::string text = Text::toLower(Text::trimmed(rating));
    if (text.empty() || contains(text, "unknown") || contains(text, "pending")) {
        return -1;
    }
    static const std::regex digits("(\\d+)\\s*\\+");
    if (std::smatch match; std::regex_search(text, match, digits)) {
        return toInt(match[1].str());
    }
    if (contains(text, "adult") || text == "x" || text.starts_with("r18") || text.starts_with("x18")) {
        return 18;
    }
    if (text.starts_with("mature") || text == "m") {
        return 17;
    }
    if (text.starts_with("teen")) {
        return 13;
    }
    if (contains(text, "kids to adults")) {
        return 6;
    }
    if (contains(text, "early childhood")) {
        return 3;
    }
    if (text.starts_with("everyone") || text == "g") {
        return 0;
    }
    return -1;
}

BookMetadata parseComicInfo(const std::string &xmlData)
{
    BookMetadata metadata;
    std::string year;
    std::string month;
    std::string day;
    for (const XmlElement &element : readXml(xmlData)) {
        const std::string &name = element.name;
        const std::string value = Text::trimmed(element.text);
        if (name == "Series") {
            metadata.series = value;
        } else if (name == "Number") {
            metadata.number = parseNumber(value);
        } else if (name == "Title") {
            metadata.title = value;
        } else if (name == "Writer") {
            metadata.authors = splitList(value);
        } else if (name == "Publisher") {
            metadata.publisher = value;
        } else if (name == "Genre") {
            metadata.genres = splitList(value);
        } else if (name == "Tags") {
            metadata.tags = splitList(value);
        } else if (name == "Summary") {
            metadata.summary = value;
        } else if (name == "AgeRating") {
            metadata.ageRating = ageFromRating(value);
        } else if (name == "LanguageISO") {
            metadata.language = value;
        } else if (name == "Year") {
            year = value;
        } else if (name == "Month") {
            month = value;
        } else if (name == "Day") {
            day = value;
        } else if (name == "Manga" && value == "YesAndRightToLeft") {
            metadata.readingDirection = "rtl";
        }
    }
    if (!year.empty()) {
        metadata.releaseDate = Date(toInt(year), month.empty() ? 1 : toInt(month), day.empty() ? 1 : toInt(day));
    }
    return metadata;
}

std::optional<double> volumeInName(const std::string &baseName)
{
    static const std::vector<std::regex> patterns{
        std::regex("\\b(?:tome|vol(?:ume)?\\.?|t|v|n°|no\\.?)\\s*(\\d+(?:[.,]\\d+)?)\\b", std::regex::ECMAScript | std::regex::icase),
        std::regex("#\\s*(\\d+(?:[.,]\\d+)?)"),
        std::regex("\\s-\\s*(\\d+(?:[.,]\\d+)?)\\b"),
        std::regex("(\\d+(?:[.,]\\d+)?)\\s*$"),
    };
    for (const std::regex &pattern : patterns) {
        if (std::smatch match; std::regex_search(baseName, match, pattern)) {
            return parseNumber(match[1].str());
        }
    }
    return std::nullopt;
}

BookMetadata fromNames(const std::string &relativePath)
{
    BookMetadata metadata;
    std::string base = Files::nameOf(relativePath);
    for (const std::string_view extension : {".kepub.epub",
                                              ".epub",
                                              ".pdf",
                                              ".cbz",
                                              ".cbr"}) {
        if (Text::endsWithIgnoringCase(base, extension)) {
            base.resize(base.size() - extension.size());
            break;
        }
    }
    std::replace(base.begin(), base.end(), '_', ' ');
    if (!contains(base, ' ') && std::count(base.begin(), base.end(), '.') >= 2) {
        std::replace(base.begin(), base.end(), '.', ' ');
    }
    base = Text::simplified(base);
    metadata.title = base;
    metadata.number = volumeInName(base);

    const std::string folder = Files::nameOf(Files::parentOf(relativePath));
    if (Files::parentOf(relativePath) != "." && !folder.empty()) {
        metadata.series = folder;
    } else if (metadata.number) {
        // At the shelf's root: the series is the name without its volume part.
        static const std::regex volumePart(
            "\\s*(?:-|–)?\\s*(?:tome|vol(?:ume)?\\.?|t|v|n°|no\\.?|#)?\\s*\\d+(?:[.,]\\d+)?\\s*$",
            std::regex::ECMAScript | std::regex::icase);
        metadata.series = Text::trimmed(std::regex_replace(base, volumePart, "", std::regex_constants::format_first_only));
    }
    return metadata;
}

BookMetadata readEmbedded(const std::string &path)
{
    const std::string lower = Text::toLower(path);
    if (lower.ends_with(".epub")) {
        const ZipReader zip(path);
        if (!zip.isValid()) {
            return {};
        }
        return parseOpf(zip.read(opfPath(zip)).value_or(std::string()));
    }
    if (lower.ends_with(".cbz")) {
        const ZipReader zip(path);
        if (!zip.isValid()) {
            return {};
        }
        for (const std::string &file : zip.files()) {
            if (Text::compareIgnoringCase(Files::nameOf(file), "ComicInfo.xml") == 0) {
                return parseComicInfo(zip.read(file).value_or(std::string()));
            }
        }
        return {};
    }
    if (lower.ends_with(".cbr")) {
        for (const std::string &file : sevenZipList(path)) {
            if (Text::compareIgnoringCase(Files::nameOf(file), "ComicInfo.xml") == 0) {
                return parseComicInfo(sevenZipFile(path, file));
            }
        }
        return {};
    }
    if (lower.ends_with(".pdf")) {
        const auto document = openPdf(path);
        if (!document) {
            return {};
        }
        BookMetadata metadata;
        metadata.title = Text::trimmed(pdfInfo(*document, "Title"));
        metadata.authors = splitList(pdfInfo(*document, "Author"));
        metadata.summary = Text::trimmed(pdfInfo(*document, "Subject"));
        metadata.tags = splitList(pdfInfo(*document, "Keywords"));
        return metadata;
    }
    return {};
}

namespace
{
// Images of a comic in reading order.
StringList comicPages(StringList files)
{
    std::erase_if(files, [](const std::string &file) {
        return !isImage(file) || file.starts_with("__MACOSX");
    });
    std::sort(files.begin(), files.end(), naturalLess);
    return files;
}

std::string pageAt(const StringList &pages, int index)
{
    return std::size_t(index) < pages.size() ? pages[std::size_t(index)] : std::string();
}
}

Image readPage(const std::string &path, int index)
{
    const std::string lower = Text::toLower(path);
    if (index < 0) {
        return {};
    }
    if (lower.ends_with(".cbz")) {
        const ZipReader zip(path);
        if (!zip.isValid()) {
            return {};
        }
        const std::string page = pageAt(comicPages(zip.files()), index);
        return page.empty() ? Image() : Image::decode(zip.read(page).value_or(std::string()));
    }
    if (lower.ends_with(".cbr")) {
        const std::string page = pageAt(comicPages(sevenZipList(path)), index);
        return page.empty() ? Image() : Image::decode(sevenZipFile(path, page));
    }
    if (lower.ends_with(".pdf")) {
        return pdfPage(path, index);
    }
    return {};
}

int pageCount(const std::string &path)
{
    const std::string lower = Text::toLower(path);
    if (lower.ends_with(".cbz")) {
        return int(comicPages(ZipReader(path).files()).size());
    }
    if (lower.ends_with(".cbr")) {
        return int(comicPages(sevenZipList(path)).size());
    }
    if (lower.ends_with(".pdf")) {
        const auto document = openPdf(path);
        return document ? document->pages() : 0;
    }
    return 0;
}

Image readCover(const std::string &path)
{
    const std::string lower = Text::toLower(path);
    if (lower.ends_with(".epub")) {
        const ZipReader zip(path);
        if (!zip.isValid()) {
            return {};
        }
        const std::string opf = opfPath(zip);
        const std::string base = Files::parentOf(opf) == "." ? std::string() : Files::parentOf(opf) + '/';
        // <meta name="cover" content="id"/> or an item with properties="cover-image".
        std::string coverId;
        std::map<std::string, std::string> hrefs;
        std::string coverHref;
        for (const XmlElement &element : readXml(zip.read(opf).value_or(std::string()))) {
            if (element.name == "meta" && element.attribute("name") == "cover") {
                coverId = element.attribute("content");
            } else if (element.name == "item") {
                const std::string href = Text::percentDecoded(element.attribute("href"));
                hrefs.insert_or_assign(element.attribute("id"), href);
                if (contains(element.attribute("properties"), "cover-image")) {
                    coverHref = href;
                }
            }
        }
        if (coverHref.empty()) {
            coverHref = valueOf(hrefs, coverId);
        }
        if (coverHref.empty()) {
            return {};
        }
        return Image::decode(zip.read(Files::cleaned(base + coverHref)).value_or(std::string()));
    }
    if (lower.ends_with(".cbz")) {
        const ZipReader zip(path);
        if (!zip.isValid()) {
            return {};
        }
        const std::string first = firstImage(zip.files());
        return first.empty() ? Image() : Image::decode(zip.read(first).value_or(std::string()));
    }
    if (lower.ends_with(".cbr")) {
        const std::string first = firstImage(sevenZipList(path));
        return first.empty() ? Image() : Image::decode(sevenZipFile(path, first));
    }
    if (lower.ends_with(".pdf")) {
        return pdfPage(path, 0);
    }
    return {};
}

} // namespace Kobold::ShelfMetadata
