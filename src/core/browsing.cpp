// SPDX-License-Identifier: MIT

#include "browsing.h"
#include "base/containers.h"
#include "base/text.h"

#include <string>
#include <vector>

namespace Kobold::Browsing
{

namespace
{
std::string bookTitle(const KomgaBook &book)
{
    return book.title.empty() ? book.name : book.title;
}

// Orders items by their position in ids; items not in ids follow, by name.
template<typename T, typename NameOf>
std::vector<T> orderByIds(const StringList &ids, const std::vector<T> &items, NameOf nameOf)
{
    std::vector<T> listed;
    std::vector<T> unlisted;
    for (const T &item : items) {
        (contains(ids, item.id) ? listed : unlisted).push_back(item);
    }
    std::stable_sort(listed.begin(), listed.end(), [&ids](const T &a, const T &b) {
        return std::find(ids.begin(), ids.end(), a.id) < std::find(ids.begin(), ids.end(), b.id);
    });
    const std::vector<T> others = sortedByName(unlisted, nameOf);
    listed.insert(listed.end(), others.begin(), others.end());
    return listed;
}
}

Resolution<KomgaLibrary> resolveLibrary(const std::vector<KomgaLibrary> &libraries, const std::string &argument)
{
    return resolve(libraries, argument, &KomgaLibrary::id, &KomgaLibrary::name);
}

Resolution<KomgaSeries> resolveSeries(const std::vector<KomgaSeries> &series, const std::string &argument)
{
    return resolve(series, argument, &KomgaSeries::id, &KomgaSeries::title);
}

Resolution<KomgaCollection> resolveCollection(const std::vector<KomgaCollection> &collections, const std::string &argument)
{
    return resolve(collections, argument, &KomgaCollection::id, &KomgaCollection::name);
}

Resolution<KomgaReadList> resolveReadList(const std::vector<KomgaReadList> &readLists, const std::string &argument)
{
    return resolve(readLists, argument, &KomgaReadList::id, &KomgaReadList::name);
}

std::vector<KomgaBook> sortSeriesBooks(std::vector<KomgaBook> books)
{
    std::stable_sort(books.begin(), books.end(), [](const KomgaBook &a, const KomgaBook &b) {
        if (a.numberSort != b.numberSort) {
            return a.numberSort < b.numberSort;
        }
        return Text::compareIgnoringCase(bookTitle(a), bookTitle(b)) < 0;
    });
    return books;
}

std::vector<KomgaSeries> orderCollectionSeries(const KomgaCollection &collection, const std::vector<KomgaSeries> &series)
{
    if (!collection.ordered) {
        return sortedByName(series, &KomgaSeries::title);
    }
    return orderByIds(collection.seriesIds, series, &KomgaSeries::title);
}

std::vector<KomgaBook> orderReadListBooks(const KomgaReadList &readList, const std::vector<KomgaBook> &books)
{
    if (!readList.ordered) {
        return sortedByName(books, bookTitle);
    }
    return orderByIds(readList.bookIds, books, bookTitle);
}

} // namespace Kobold::Browsing
