// SPDX-License-Identifier: MIT

#pragma once

#include "base/files.h"
#include "base/i18n.h"
#include "base/json.h"
#include "fakehttpserver.h"
#include "png.h"
#include "testfiles.h"

#include <gio/gio.h>

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Kobold::Testing
{

// A Komga server and the storage of the Kobos, for tests of the whole application: two series, one
// of them for adults, a collection and a read list.
class FakeLibrary
{
public:
    static inline const std::string Key = "test-key";
    static inline const std::string Serial = "N418190012345";

    FakeLibrary()
        : media(folder.filePath("media"))
        , books(folder.filePath("books"))
    {
        for (const std::string &user : {Files::dataFolder(), Files::configFolder(), Files::cacheFolder()}) {
            Files::removeAll(user + "/kobold");
        }
        // From the start: the default address could be a real server on this computer.
        writeFile(Files::configFolder() + "/koboldrc", "[Komga]\nUrl=" + server.url().toString() + "\n");
        // A sync looks for kepubify first; these books are PDF files, which it does not convert.
        static const std::string path = Files::environment("PATH");
        writeProgram(folder.filePath("bin/kepubify"), "#!/bin/sh\necho kepubify v4.0.4\n");
        setEnvironment("PATH", folder.filePath("bin") + ":" + path);
        Files::createFolders(media);
        Files::createFolders(books);
        setEnvironment("KOBOLD_MEDIA_ROOT", media);
        setEnvironment("KOBOLD_LOOKUP_URL", server.url().toString());

        server.setResponse("GET /api/v2/users/me", {200, R"({"id": "U", "email": "reader@example.com"})"});
        server.setResponse("GET /api/v1/libraries", {200, R"([{"id": "L1", "name": "Manga"}, {"id": "L2", "name": "Novels"}])"});
        server.setResponse("POST /api/v1/series/list", {200, page({series("NARUTO", "Naruto", "L1", 0), series("NIGHT", "Night Tales", "L2", 18)})});
        server.setResponse("GET /api/v1/collections", {200, page({Json{{"id", "C1"}, {"name", "Favorites"}, {"seriesIds", Json::array({"NARUTO"})}}})});
        server.setResponse("GET /api/v1/readlists", {200, page({Json{{"id", "RL1"}, {"name", "Summer"}, {"bookIds", Json::array({"N1", "N3"})}}})});
        server.setResponse("GET /api/v1/readlists/RL1/books", {200, page({book("N1", 1), book("N3", 3)})});
        server.setResponse("GET /api/v1/genres", {200, R"(["action", "horror"])"});
        for (const std::string id : {"NARUTO", "NIGHT"}) {
            server.setResponse("GET /api/v1/series/" + id, {200, toCompactJson(id == "NARUTO" ? series(id, "Naruto", "L1", 0) : series(id, "Night Tales", "L2", 18))});
            server.setResponse("GET /api/v1/series/" + id + "/thumbnail", {200, png(id == "NARUTO" ? Red : Blue, 40, 60), "image/png"});
        }
        server.setResponse("POST /api/v1/books/list", {200, page({book("N1", 1), book("N2", 2), book("N3", 3)})});
        for (int i = 1; i <= 3; ++i) {
            const std::string id = "N" + std::to_string(i);
            server.setResponse("GET /api/v1/books/" + id, {200, toCompactJson(book(id, i))});
            server.setResponse("GET /api/v1/books/" + id + "/thumbnail", {200, png(Green, 40, 60), "image/png"});
            server.setResponse("GET /api/v1/books/" + id + "/file", {200, "%PDF-1.4 " + id, "application/pdf"});
        }
    }

    // Plugs a Kobo in, a Clara HD.
    void connectKobo(const std::string &volume = "KOBOeReader", const std::string &serial = Serial) const
    {
        const std::string root = media + "/" + volume;
        Files::createFolders(root + "/.kobo");
        writeFile(root + "/.kobo/KoboReader.sqlite");
        writeFile(root + "/.kobo/version", serial + ",4.9.77,4.38.21908,4.9.77,4.9.77,00000000-0000-0000-0000-000000000376\n");
    }

    static std::string page(const std::vector<Json> &content)
    {
        return toCompactJson(Json{{"content", content}, {"last", true}});
    }
    static Json series(const std::string &id, const std::string &title, const std::string &library, int age)
    {
        Json metadata{{"title", title}};
        if (age > 0) {
            metadata["ageRating"] = age;
        }
        return Json{{"id", id}, {"libraryId", library}, {"booksCount", 3}, {"metadata", metadata}};
    }
    static Json book(const std::string &id, int number)
    {
        return Json{{"id", id},
                    {"seriesId", "NARUTO"},
                    {"seriesTitle", "Naruto"},
                    {"name", id},
                    {"sizeBytes", 11},
                    {"media", Json{{"mediaType", "application/pdf"}, {"status", "READY"}}},
                    {"metadata", Json{{"title", "Naruto " + std::to_string(number)}, {"number", std::to_string(number)}, {"numberSort", number}}}};
    }

    Files::TemporaryFolder folder;
    std::string media;
    std::string books;
    FakeHttpServer server;
};

// Runs both the server and the main context of the interface until condition is true.
inline bool waitWithInterface(const std::function<bool()> &condition, std::chrono::milliseconds patience = std::chrono::seconds(20))
{
    const auto deadline = std::chrono::steady_clock::now() + patience;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        EventLoop::current().runFor(std::chrono::milliseconds(2));
        while (g_main_context_iteration(nullptr, FALSE)) {
        }
    }
    return true;
}

} // namespace Kobold::Testing

#define INTERFACE_WAIT_FOR(condition)                                                                                                                          \
    do {                                                                                                                                                       \
        if (!Kobold::Testing::waitWithInterface([&]() {                                                                                                        \
                return bool(condition);                                                                                                                        \
            })) {                                                                                                                                              \
            Kobold::Testing::fail(__FILE__, __LINE__, #condition " never came");                                                                               \
        }                                                                                                                                                      \
    } while (false)
