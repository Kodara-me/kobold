// SPDX-License-Identifier: MIT

#pragma once

#include "komgabook.h"
#include "base/text.h"

#include <string>
#include <vector>
#include "komgatypes.h"

#include <algorithm>
#include <functional>

namespace Kobold::Browsing
{

// Result of designating a library, series, collection or read list by id or name
// (SPEC-LIBRARY.md §4).
template<typename T>
struct Resolution {
    enum class Status {
        Found,
        NotFound,
        Ambiguous,
    };

    Status status = Status::NotFound;
    // One item when found, every candidate when ambiguous.
    std::vector<T> matches;
};

// An item whose id equals argument wins; otherwise items whose name equals argument,
// ignoring case.
template<typename T, typename IdOf, typename NameOf>
Resolution<T> resolve(const std::vector<T> &items, const std::string &argument, IdOf idOf, NameOf nameOf)
{
    Resolution<T> result;
    const std::string wanted = Text::trimmed(argument);
    for (const T &item : items) {
        if (std::invoke(idOf, item) == wanted) {
            result.status = Resolution<T>::Status::Found;
            result.matches = {item};
            return result;
        }
    }
    for (const T &item : items) {
        if (Text::compareIgnoringCase(std::invoke(nameOf, item), wanted) == 0) {
            result.matches.push_back(item);
        }
    }
    if (result.matches.size() == 1) {
        result.status = Resolution<T>::Status::Found;
    } else if (result.matches.size() > 1) {
        result.status = Resolution<T>::Status::Ambiguous;
    }
    return result;
}

Resolution<KomgaLibrary> resolveLibrary(const std::vector<KomgaLibrary> &libraries, const std::string &argument);
Resolution<KomgaSeries> resolveSeries(const std::vector<KomgaSeries> &series, const std::string &argument);
Resolution<KomgaCollection> resolveCollection(const std::vector<KomgaCollection> &collections, const std::string &argument);
Resolution<KomgaReadList> resolveReadList(const std::vector<KomgaReadList> &readLists, const std::string &argument);

// Sorts by name, ignoring case; ties keep their order.
template<typename T, typename NameOf>
std::vector<T> sortedByName(std::vector<T> items, NameOf nameOf)
{
    std::stable_sort(items.begin(), items.end(), [&nameOf](const T &a, const T &b) {
        return Text::compareIgnoringCase(std::invoke(nameOf, a), std::invoke(nameOf, b)) < 0;
    });
    return items;
}

// Books of a series: by book number, then title.
std::vector<KomgaBook> sortSeriesBooks(std::vector<KomgaBook> books);

// Series of a collection: collection order when ordered (series missing from seriesIds
// come last, by title), otherwise by title.
std::vector<KomgaSeries> orderCollectionSeries(const KomgaCollection &collection, const std::vector<KomgaSeries> &series);

// Books of a read list: read list order when ordered (books missing from bookIds come last,
// by title), otherwise by title.
std::vector<KomgaBook> orderReadListBooks(const KomgaReadList &readList, const std::vector<KomgaBook> &books);

} // namespace Kobold::Browsing
