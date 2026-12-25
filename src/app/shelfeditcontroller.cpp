// SPDX-License-Identifier: MIT

#include "shelfeditcontroller.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/httpclient.h"
#include "base/i18n.h"
#include "base/json.h"
#include "base/text.h"

#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "apikeystore.h"
#include "shelfcovers.h"
#include "shelfedits.h"

namespace Kobold
{

namespace
{
// Fields several books can share in one edit (SPEC-SHELF.md §4.4).
const StringList SharedFields{"series",
                               "authors",
                               "genres",
                               "tags",
                               "ageRating",
                               "publisher",
                               "language",
                               "readingDirection"};

std::string fieldLabel(const std::string &field)
{
    const std::map<std::string, std::string> labels{
        {"title", i18nc("@label:textbox", "Title:")},
        {"sortTitle", i18nc("@label:textbox", "Sort title:")},
        {"authors", i18nc("@label:textbox", "Authors:")},
        {"series", i18nc("@label:textbox", "Series:")},
        {"number", i18nc("@label:textbox", "Volume:")},
        {"summary", i18nc("@label:textbox", "Summary:")},
        {"publisher", i18nc("@label:textbox", "Publisher:")},
        {"language", i18nc("@label:textbox", "Language:")},
        {"genres", i18nc("@label:textbox", "Genres:")},
        {"tags", i18nc("@label:textbox", "Tags:")},
        {"ageRating", i18nc("@label:textbox", "Age rating:")},
        {"releaseDate", i18nc("@label:textbox", "Release date:")},
        {"isbn", i18nc("@label:textbox", "ISBN:")},
        {"readingDirection", i18nc("@label:textbox", "Reading direction (rtl or ltr):")},
        {"cover", i18nc("@label", "Cover:")},
        {"name", i18nc("@label:textbox", "Name:")},
        {"sortName", i18nc("@label:textbox", "Sort name:")},
    };
    return contains(labels, field) ? valueOf(labels, field) : field;
}

std::string sourceLabel(const std::string &source)
{
    if (source == "manual") {
        return i18nc("@info value source", "manual");
    }
    if (source == "online") {
        return i18nc("@info value source", "online");
    }
    if (source == "embedded") {
        return i18nc("@info value source", "file");
    }
    if (source == "names") {
        return i18nc("@info value source", "file name");
    }
    if (source == "books") {
        return i18nc("@info value source", "its books");
    }
    return {};
}

std::string seriesValue(const ShelfLibrary &library, const ShelfSeries &series, const std::string &field)
{
    const std::string edited = ShelfMetadata::fieldText(series.edits, field);
    if (!edited.empty()) {
        return edited;
    }
    const KomgaSeries komga = library.toKomgaSeries(series);
    if (field == "name") {
        return series.name;
    }
    if (field == "genres") {
        return Text::join(komga.genres, ", ");
    }
    if (field == "ageRating") {
        return komga.ageRating >= 0 ? std::to_string(komga.ageRating) : std::string();
    }
    if (field == "readingDirection") {
        return komga.readingDirection == "RIGHT_TO_LEFT" ? "rtl" : std::string();
    }
    return {};
}

std::string firstOf(const StringList &texts)
{
    return texts.empty() ? std::string() : texts.front();
}

bool isComic(const ShelfBook &book)
{
    return book.mediaType != "application/epub+zip" && book.mediaType != "application/pdf";
}
}

ShelfEditController::ShelfEditController(const Context &context)
    : m_context(context)
    , m_lookup(std::make_unique<MetadataLookup>(context.httpClient))
{
    if (context.lookupBaseUrl.isValid()) {
        for (const char *source : {"openlibrary", "openlibrary-covers", "google", "comicvine"}) {
            m_lookup->setBaseUrl(source, context.lookupBaseUrl);
        }
    }
}

void ShelfEditController::setLookupBaseUrl(const Url &url)
{
    for (const char *source : {"openlibrary", "openlibrary-covers", "google", "comicvine"}) {
        m_lookup->setBaseUrl(source, url);
    }
}

ShelfEditController::Target ShelfEditController::target() const
{
    Target target;
    ShelfLibrary *library = m_context.library ? m_context.library() : nullptr;
    if (!library) {
        return target;
    }
    if (m_kind == "series") {
        target.series = library->findSeries(firstOf(m_ids));
        if (target.series) {
            target.books = target.series->books;
        }
        return target;
    }
    for (const std::string &id : m_ids) {
        if (const auto found = library->findBook(id)) {
            target.books.push_back(found->second);
            if (m_ids.size() == 1) {
                target.series = found->first;
            }
        }
    }
    return target;
}

std::string ShelfEditController::title() const
{
    const Target current = target();
    if (m_kind == "series" && current.series) {
        return current.series->name;
    }
    if (m_kind == "book" && !current.books.empty()) {
        return current.books.front().effective().title;
    }
    return i18np("1 book", "%1 books", current.books.size());
}

std::string ShelfEditController::openBooks(const StringList &bookIds)
{
    ShelfLibrary *library = m_context.library ? m_context.library() : nullptr;
    if (!library || bookIds.empty()) {
        return i18n("no book to edit");
    }
    for (const std::string &id : bookIds) {
        if (!library->findBook(id)) {
            return i18n("no book or series %1 (see kobold shelf series and books)", id);
        }
    }
    m_kind = bookIds.size() == 1 ? "book" : "books";
    m_ids = bookIds;
    m_pageCount = 0;
    if (bookIds.size() == 1) {
        const auto found = library->findBook(bookIds.front());
        const auto shelf = m_context.database()->shelf(found->second.shelfId);
        if (shelf) {
            m_pageCount = ShelfMetadata::pageCount(Files::joined(shelf->path, found->second.path));
        }
    }
    m_results.clear();
    m_comparison.clear();
    m_found.clear();
    setResult(std::string());
    rebuild();
    targetChanged();
    return {};
}

std::string ShelfEditController::openSeries(const std::string &seriesId)
{
    ShelfLibrary *library = m_context.library ? m_context.library() : nullptr;
    const auto series = library ? library->findSeries(seriesId) : std::nullopt;
    if (!series) {
        return i18n("no book or series %1 (see kobold shelf series and books)", seriesId);
    }
    // A one-shot is its book.
    if (series->key.empty()) {
        return openBooks({ShelfLibrary::bookId(series->shelfId, series->books.front().id)});
    }
    m_kind = "series";
    m_ids = {seriesId};
    m_pageCount = 0;
    m_results.clear();
    m_comparison.clear();
    m_found.clear();
    setResult(std::string());
    rebuild();
    targetChanged();
    return {};
}

void ShelfEditController::rebuild()
{
    const Target current = target();
    Rows rows;
    const auto row = [&rows](const std::string &field, const std::string &value, const std::string &source, bool manual, bool mixed) {
        rows.push_back({{"field", field},
                     {"label", fieldLabel(field)},
                     {"value", value},
                     {"source", source},
                     {"sourceLabel", value.empty() ? std::string() : sourceLabel(source)},
                     {"manual", manual},
                     {"mixed", mixed},
                     {"multiline", field == "summary"}});
    };
    if (m_kind == "series" && current.series) {
        ShelfLibrary *library = m_context.library();
        const SeriesEdit edit = m_context.database()->seriesEdit(current.series->shelfId, current.series->key);
        for (const std::string &field : ShelfMetadata::seriesFields()) {
            if (field == "cover") {
                continue;
            }
            const std::string source = ShelfMetadata::hasField(edit.manual, field) ? "manual"
                : ShelfMetadata::hasField(edit.online, field)                  ? "online"
                                                                               : "books";
            row(field, seriesValue(*library, *current.series, field), source, ShelfMetadata::hasField(edit.manual, field), false);
        }
    } else if (m_kind == "book" && !current.books.empty()) {
        const ShelfBook &book = current.books.front();
        const BookMetadata metadata = book.effective();
        for (const std::string &field : ShelfMetadata::bookFields()) {
            if (field != "cover") {
                row(field, ShelfMetadata::fieldText(metadata, field), book.sourceOf(field), ShelfMetadata::hasField(book.manual, field), false);
            }
        }
    } else if (m_kind == "books") {
        for (const std::string &field : SharedFields) {
            std::set<std::string> values;
            std::set<std::string> sources;
            bool manual = false;
            for (const ShelfBook &book : current.books) {
                values.insert(ShelfMetadata::fieldText(book.effective(), field));
                sources.insert(book.sourceOf(field));
                manual = manual || ShelfMetadata::hasField(book.manual, field);
            }
            const bool mixed = values.size() > 1;
            row(field, mixed ? std::string() : *values.begin(), sources.size() == 1 ? *sources.begin() : std::string(), manual, mixed);
        }
    }
    m_fields.setItems(rows);
}

std::string ShelfEditController::coverChoice() const
{
    const Target current = target();
    if (m_kind == "series" && current.series) {
        return current.series->edits.coverImage.empty() ? "file" : "image";
    }
    if (m_kind != "book" || current.books.empty()) {
        return {};
    }
    const BookMetadata metadata = current.books.front().effective();
    return !metadata.coverImage.empty() ? "image" : metadata.coverPage >= 0 ? "page" : "file";
}

int ShelfEditController::coverPage() const
{
    const Target current = target();
    return m_kind == "book" && !current.books.empty() ? current.books.front().effective().coverPage : -1;
}

std::string ShelfEditController::coverUrl() const
{
    if (m_kind == "series") {
        return "series/" + firstOf(m_ids);
    }
    if (m_kind == "book") {
        return "book/" + firstOf(m_ids);
    }
    return {};
}

void ShelfEditController::setBusy(bool busy)
{
    if (m_busy != busy) {
        m_busy = busy;
        busyChanged();
    }
}

void ShelfEditController::setResult(const std::string &error, const std::string &message)
{
    m_errorString = error;
    m_message = message;
    resultChanged();
}

void ShelfEditController::notify()
{
    const Target current = target();
    StringList bookIds;
    for (const ShelfBook &book : current.books) {
        bookIds.push_back(ShelfLibrary::bookId(book.shelfId, book.id));
    }
    StringList seriesIds;
    if (current.series) {
        seriesIds.push_back(current.series->id);
    }
    ++m_coverStamp;
    if (m_context.changed) {
        m_context.changed(bookIds, seriesIds);
    }
    rebuild();
    targetChanged();
}

std::string ShelfEditController::save(const std::map<std::string, std::string> &values)
{
    const Target current = target();
    if (current.books.empty()) {
        return i18n("no book to edit");
    }
    std::string error;
    bool ok = false;
    if (m_kind == "series") {
        SeriesMetadata metadata;
        StringList fields;
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            if (!contains(ShelfMetadata::seriesFields(), it->first) || !ShelfMetadata::setFieldText(&metadata, it->first, it->second)) {
                return i18n("\"%1\" is not a valid value for %2", it->second, it->first);
            }
            fields.push_back(it->first);
        }
        ok = ShelfEdits::setSeriesFields(m_context.database(), current.series->shelfId, current.series->key, ShelfEdits::Layer::Manual, metadata, fields, {}, &error);
    } else {
        BookMetadata metadata;
        StringList fields;
        const StringList allowed = m_kind == "books" ? SharedFields : ShelfMetadata::bookFields();
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            if (!contains(allowed, it->first) || !ShelfMetadata::setFieldText(&metadata, it->first, it->second)) {
                return i18n("\"%1\" is not a valid value for %2", it->second, it->first);
            }
            fields.push_back(it->first);
        }
        std::vector<std::int64_t> bookIds;
        for (const ShelfBook &book : current.books) {
            bookIds.push_back(book.id);
        }
        ok = ShelfEdits::setBookFields(m_context.database(), bookIds, ShelfEdits::Layer::Manual, metadata, fields, {}, &error);
    }
    if (!ok) {
        return error;
    }
    notify();
    return {};
}

std::string ShelfEditController::clear(const std::string &field)
{
    const Target current = target();
    if (current.books.empty()) {
        return i18n("no book to edit");
    }
    std::string error;
    bool ok = false;
    if (m_kind == "series") {
        ok = ShelfEdits::setSeriesFields(m_context.database(), current.series->shelfId, current.series->key, ShelfEdits::Layer::Manual, {}, {}, {field}, &error);
    } else {
        std::vector<std::int64_t> bookIds;
        for (const ShelfBook &book : current.books) {
            bookIds.push_back(book.id);
        }
        ok = ShelfEdits::setBookFields(m_context.database(), bookIds, ShelfEdits::Layer::Manual, {}, {}, {field}, &error);
    }
    if (!ok) {
        return error;
    }
    notify();
    return {};
}

std::string ShelfEditController::saveCover(const BookMetadata &values, const SeriesMetadata &seriesValues, bool clearing)
{
    const Target current = target();
    if (current.books.empty()) {
        return i18n("no book to edit");
    }
    const StringList fields = clearing ? StringList() : StringList{"cover"};
    const StringList cleared = clearing ? StringList{"cover"} : StringList();
    std::string error;
    bool ok = true;
    if (m_kind == "series") {
        ok = ShelfEdits::setSeriesFields(m_context.database(), current.series->shelfId, current.series->key, ShelfEdits::Layer::Manual, seriesValues, fields, cleared, &error);
        // Back to the first book's cover: the online one goes too.
        if (ok && clearing) {
            ok = ShelfEdits::setSeriesFields(m_context.database(), current.series->shelfId, current.series->key, ShelfEdits::Layer::Online, {}, {}, cleared, &error);
        }
    } else if (m_kind == "book") {
        const std::vector<std::int64_t> bookIds{current.books.front().id};
        ok = ShelfEdits::setBookFields(m_context.database(), bookIds, ShelfEdits::Layer::Manual, values, fields, cleared, &error);
        if (ok && clearing) {
            ok = ShelfEdits::setBookFields(m_context.database(), bookIds, ShelfEdits::Layer::Online, {}, {}, cleared, &error);
        }
    }
    if (!ok) {
        return error;
    }
    notify();
    return {};
}

std::string ShelfEditController::setCoverPage(int page)
{
    BookMetadata values;
    values.coverPage = page;
    return saveCover(values, {}, false);
}

std::string ShelfEditController::setCoverImage(const std::string &file)
{
    BookMetadata values;
    values.coverImage = file;
    SeriesMetadata seriesValues;
    seriesValues.coverImage = file;
    return saveCover(values, seriesValues, false);
}

std::string ShelfEditController::resetCover()
{
    return saveCover({}, {}, true);
}

std::string ShelfEditController::lookupText() const
{
    const Target current = target();
    if (m_kind == "series" && current.series) {
        return current.series->name;
    }
    if (m_kind != "book" || current.books.empty()) {
        return {};
    }
    const BookMetadata metadata = current.books.front().effective();
    if (!metadata.isbn.empty()) {
        return metadata.isbn;
    }
    if (isComic(current.books.front()) && !metadata.series.empty() && metadata.number) {
        return formatted("%1 %2", metadata.series, Text::fromDouble(*metadata.number));
    }
    return metadata.title;
}

void ShelfEditController::search(const std::string &text)
{
    const Target current = target();
    if (current.books.empty() || m_kind == "books") {
        return;
    }
    LookupQuery query;
    query.series = m_kind == "series";
    query.comic = isComic(current.books.front());
    const std::string trimmed = Text::trimmed(text);
    if (!query.series && trimmed.size() >= 10 && trimmed.size() <= 17 && trimmed.find_first_not_of("0123456789Xx-") == std::string::npos) {
        query.isbn = Text::replaced(trimmed, "-", "");
    } else {
        query.title = trimmed;
        if (!query.series) {
            query.author = firstOf(current.books.front().effective().authors);
        }
    }
    m_lookup->setComicVineKey(m_comicVineKey);
    m_results.clear();
    m_comparison.clear();
    m_found.clear();
    m_chosen = -1;
    setBusy(true);
    setResult(std::string());
    m_lookup->search(query, [this](const std::vector<LookupResult> &results, const std::string &error) {
        setBusy(false);
        m_found = results;
        Rows rows;
        for (const LookupResult &result : results) {
            rows.push_back({{"label", result.label}, {"coverUrl", result.coverUrl.toString()}, {"source", result.source}});
        }
        m_results.setItems(rows);
        if (results.empty()) {
            setResult(error.empty() ? i18n("nothing found") : error);
            lookupFinished(false);
        }
    });
}

void ShelfEditController::choose(int index)
{
    if (index < 0 || index >= int(m_found.size())) {
        return;
    }
    m_chosen = index;
    const LookupResult &result = m_found.at(std::size_t(index));
    const bool series = m_kind == "series";
    const Target current = target();
    Rows rows;
    for (const std::string &field : series ? ShelfMetadata::seriesFields() : ShelfMetadata::bookFields()) {
        const std::string found = field == "cover" ? (result.coverUrl.isValid() ? result.coverUrl.toString() : std::string())
            : series                                          ? ShelfMetadata::fieldText(result.series, field)
                                                              : ShelfMetadata::fieldText(result.metadata, field);
        if (found.empty()) {
            continue;
        }
        std::string now;
        if (field != "cover") {
            now = series ? seriesValue(*m_context.library(), *current.series, field) : ShelfMetadata::fieldText(current.books.front().effective(), field);
        }
        // Nothing is checked over a value already there (SPEC-SHELF.md §4.3).
        rows.push_back({{"field", field},
                     {"label", fieldLabel(field)},
                     {"current", now},
                     {"found", found},
                     {"checked", now.empty() && field != "cover"}});
    }
    m_comparison.setItems(rows);
}

void ShelfEditController::setCompared(const std::string &field, bool checked)
{
    Rows rows = m_comparison.items();
    for (Json &row : rows) {
        if (JsonValue::text(row, "field") == field) {
            row["checked"] = checked;
        }
    }
    m_comparison.setItems(rows);
}

void ShelfEditController::applyLookup(bool copyToVolumes)
{
    if (m_chosen < 0 || m_chosen >= int(m_found.size())) {
        return;
    }
    StringList chosen;
    for (const Json &row : m_comparison.items()) {
        if (JsonValue::boolean(row, "checked")) {
            chosen.push_back(JsonValue::text(row, "field"));
        }
    }
    if (chosen.empty()) {
        return;
    }
    const LookupResult result = m_found.at(std::size_t(m_chosen));
    const auto apply = [this, result, chosen, copyToVolumes](const std::string &coverImage) {
        const Target current = target();
        BookMetadata bookValues = result.metadata;
        SeriesMetadata seriesValues = result.series;
        StringList fields = chosen;
        if (contains(fields, "cover")) {
            if (coverImage.empty()) {
                std::erase(fields, "cover");
            }
            bookValues.coverImage = coverImage;
            bookValues.coverPage = -1;
            seriesValues.coverImage = coverImage;
        }
        std::string error;
        bool ok = false;
        if (m_kind == "series") {
            ok = ShelfEdits::setSeriesFields(m_context.database(), current.series->shelfId, current.series->key, ShelfEdits::Layer::Online, seriesValues, fields, {}, &error);
            StringList shared;
            for (const char *field : {"genres", "ageRating"}) {
                if (contains(fields, field)) {
                    shared.push_back(field);
                }
            }
            if (ok && copyToVolumes && !shared.empty()) {
                BookMetadata copied;
                copied.genres = seriesValues.genres;
                copied.ageRating = seriesValues.ageRating;
                std::vector<std::int64_t> bookIds;
                for (const ShelfBook &book : current.books) {
                    bookIds.push_back(book.id);
                }
                ok = ShelfEdits::setBookFields(m_context.database(), bookIds, ShelfEdits::Layer::Online, copied, shared, {}, &error);
            }
        } else {
            ok = ShelfEdits::setBookFields(m_context.database(), {current.books.front().id}, ShelfEdits::Layer::Online, bookValues, fields, {}, &error);
        }
        setBusy(false);
        if (!ok) {
            setResult(error);
            lookupFinished(false);
            return;
        }
        notify();
        setResult(std::string(), i18n("Applied: %1.", Text::join(fields, ", ")));
        lookupFinished(true);
    };
    setBusy(true);
    if (!contains(chosen, "cover")) {
        apply(std::string());
        return;
    }
    m_lookup->fetchCover(result.coverUrl, [apply](const std::string &data) {
        std::string error;
        apply(ShelfCovers::storeImage(data, &error));
    });
}

std::string ShelfEditController::exportEdits(const std::string &file)
{
    std::string error;
    if (!ShelfEdits::exportEdits(*m_context.database(), file, &error)) {
        return error;
    }
    return {};
}

std::string ShelfEditController::importEdits(const std::string &file)
{
    const ShelfEdits::ImportReport report = ShelfEdits::importEdits(m_context.database(), file);
    if (!report.ok) {
        return report.errorString;
    }
    if (m_context.changed) {
        m_context.changed({}, {});
    }
    setResult(std::string(),
              i18n("Imported: %1 book(s), %2 series; %3 book(s) not found on these shelves.", report.books, report.series, report.unmatched));
    return {};
}

ApiKeyStore *ShelfEditController::keyStore()
{
    if (m_context.comicVineKeys) {
        return m_context.comicVineKeys;
    }
    if (!m_ownKeyStore) {
        m_ownKeyStore = std::make_unique<ApiKeyStore>(ApiKeyStore::DefaultService, ApiKeyStore::ComicVineKey);
    }
    return m_ownKeyStore.get();
}

void ShelfEditController::loadComicVineKey()
{
    keyStore()->read([this](const ApiKeyStore::Result &result) {
        m_comicVineKey = result.status == ApiKeyStore::Result::Status::Ok ? result.apiKey : std::string();
        comicVineKeyChanged();
    });
}

void ShelfEditController::setComicVineKey(const std::string &key)
{
    const std::string trimmed = Text::trimmed(key);
    const auto done = [this, trimmed](const ApiKeyStore::Result &result) {
        if (result.status == ApiKeyStore::Result::Status::Error) {
            setResult(result.errorString);
            return;
        }
        m_comicVineKey = trimmed;
        comicVineKeyChanged();
        setResult(std::string(), trimmed.empty() ? i18n("ComicVine key removed.") : i18n("ComicVine key stored in the keychain."));
    };
    if (trimmed.empty()) {
        keyStore()->remove(done);
    } else {
        keyStore()->write(trimmed, done);
    }
}

} // namespace Kobold
