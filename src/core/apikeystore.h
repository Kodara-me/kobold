// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"

#include <string>
#include <functional>

namespace Kobold
{

// Komga API key in the system keyring, through the Secret Service (SPEC.md §3). The key is
// never written anywhere else: without a keyring, or with a locked one, the calls fail.
class ApiKeyStore
{
public:
    static inline const std::string DefaultService = "kobold";
    static inline const std::string DefaultKey = "komga-api-key";

    // Keychain entry of the ComicVine API key (SPEC-SHELF.md §4.3).
    static inline const std::string ComicVineKey = "comicvine-api-key";

    // Keychain entry of the Komga Kobo sync key of a Kobo (SPEC-KOBO-SYNC.md §4.1).
    static std::string koboSyncKey(const std::string &serial)
    {
        return "kobo-sync-key/" + serial;
    }

    struct Result {
        enum class Status {
            Ok,
            // No key stored yet. The keychain itself is reachable.
            NotFound,
            // Keychain unavailable, access denied, or other failure.
            Error,
        };

        Status status = Status::Error;
        // The key, for a successful read.
        std::string apiKey;
        std::string errorString;
    };

    explicit ApiKeyStore();
    ApiKeyStore(const std::string &service, const std::string &key);
    virtual ~ApiKeyStore() = default;

    // Virtual so that tests can keep keys in memory instead of the real keychain.
    virtual void read(std::function<void(const Result &)> callback);
    virtual void write(const std::string &apiKey, std::function<void(const Result &)> callback);
    virtual void remove(std::function<void(const Result &)> callback);

private:
    std::string m_service;
    std::string m_key;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
