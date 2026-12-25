// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"

#include <string>
#include <functional>
#include <memory>


namespace Kobold
{
class ApiKeyStore;
class HttpClient;
class KomgaClient;
class Settings;
}

namespace Kobold
{

// Lets client answer shelf ids from the shelf database (SPEC-SHELF.md §6). Returns false when
// there is no shelf. The database lives as long as the client.
bool attachShelves(KomgaClient *client);

// Reads the API key, creates a KomgaClient and checks that Komga accepts the key. Calls exactly
// one of onReady or onError (with the exit code and message), unless owner is destroyed before.
// Without a Komga API key, a session still opens when shelves exist: the client then only
// answers shelf ids (SPEC-SHELF.md: Komga stays optional).
void openKomgaSession(const Lifetime &owner,
                      Settings *settings,
                      ApiKeyStore *apiKeyStore,
                      HttpClient *httpClient,
                      std::function<void(const std::shared_ptr<KomgaClient> &client)> onReady,
                      std::function<void(int exitCode, const std::string &message)> onError);

} // namespace Kobold
