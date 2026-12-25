// SPDX-License-Identifier: MIT

#include "komgasession.h"
#include "base/files.h"
#include "base/i18n.h"

#include <string>
#include "exitcode.h"

#include "apikeystore.h"
#include "komgaclient.h"
#include "settings.h"
#include "shelfdatabase.h"
#include "shelflibrary.h"

#include <memory>

namespace Kobold
{

namespace
{
// The shelf database and the book source that reads it.
struct ShelfSource {
    ShelfDatabase database;
    ShelfLibrary library{&database};
};
}

bool attachShelves(KomgaClient *client)
{
    if (!Files::exists(ShelfDatabase::defaultFilePath())) {
        return false;
    }
    const auto source = std::make_shared<ShelfSource>();
    std::string error;
    if (!source->database.open(&error) || source->database.shelves().empty()) {
        return false;
    }
    client->setBookSource(std::shared_ptr<BookSource>(source, &source->library));
    return true;
}

void openKomgaSession(const Lifetime &owner,
                      Settings *settings,
                      ApiKeyStore *apiKeyStore,
                      HttpClient *httpClient,
                      std::function<void(const std::shared_ptr<KomgaClient> &client)> onReady,
                      std::function<void(int exitCode, const std::string &message)> onError)
{
    const std::function<void(const std::shared_ptr<KomgaClient> &, const KomgaError &)> checked =
        owner.guard([onReady, onError](const std::shared_ptr<KomgaClient> &client, const KomgaError &error) {
            if (error.isError()) {
                onError(KomgaFailure, error.message);
            } else {
                onReady(client);
            }
        });
    apiKeyStore->read(owner.guard([=](const ApiKeyStore::Result &key) {
        if (key.status == ApiKeyStore::Result::Status::Error) {
            onError(UsageError, key.errorString);
            return;
        }
        const auto client = std::make_shared<KomgaClient>(httpClient);
        const bool hasShelves = attachShelves(client.get());
        if (key.status == ApiKeyStore::Result::Status::NotFound) {
            // Shelves only: no Komga needed.
            if (hasShelves) {
                onReady(client);
            } else {
                onError(UsageError, i18n("no Komga API key; run: kobold config set-api-key"));
            }
            return;
        }
        client->setBaseUrl(settings->komgaUrl());
        client->setApiKey(key.apiKey);
        // The request holds the client until its answer.
        client->fetchCurrentUser([client, checked](const KomgaResult<KomgaUser> &user) {
            checked(client, user.error);
        });
    }));
}

} // namespace Kobold
