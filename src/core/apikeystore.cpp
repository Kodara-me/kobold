// SPDX-License-Identifier: MIT

#include "apikeystore.h"
#include "base/containers.h"
#include "base/files.h"
#include "base/i18n.h"

#include <libsecret/secret.h>

#include <map>
#include <memory>
#include <string>

namespace Kobold
{

namespace
{
using Status = ApiKeyStore::Result::Status;

// The entries of Kobold 0.2 and before, which QtKeychain wrote: the same attributes find them.
const SecretSchema *schema()
{
    static const SecretSchema schema = [] {
        SecretSchema value{};
        value.name = "org.qt.keychain";
        value.flags = SECRET_SCHEMA_DONT_MATCH_NAME;
        value.attributes[0] = {"user", SECRET_SCHEMA_ATTRIBUTE_STRING};
        value.attributes[1] = {"server", SECRET_SCHEMA_ATTRIBUTE_STRING};
        value.attributes[2] = {"type", SECRET_SCHEMA_ATTRIBUTE_STRING};
        return value;
    }();
    return &schema;
}

using Attributes = std::unique_ptr<GHashTable, decltype(&g_hash_table_unref)>;

Attributes attributesOf(const std::string &service, const std::string &key)
{
    return Attributes(secret_attributes_build(schema(), "user", key.c_str(), "server", service.c_str(), "type", "plaintext", nullptr), &g_hash_table_unref);
}

ApiKeyStore::Result failure(const std::string &message)
{
    return {Status::Error, {}, i18n("keychain error: %1", message)};
}

ApiKeyStore::Result failure(GError *error)
{
    const std::unique_ptr<GError, decltype(&g_error_free)> held(error, &g_error_free);
    return failure(std::string(error->message));
}

// What it means when the keyring neither did what was asked nor gave an error: the entry does
// not exist, or it is locked and the user did not unlock it.
ApiKeyStore::Result missingOrLocked(GHashTable *attributes)
{
    GError *error = nullptr;
    GList *const items = secret_password_searchv_sync(schema(), attributes, SECRET_SEARCH_ALL, nullptr, &error);
    if (error) {
        return failure(error);
    }
    if (!items) {
        return {Status::NotFound, {}, {}};
    }
    g_list_free_full(items, g_object_unref);
    return failure(i18n("the keyring is locked"));
}

ApiKeyStore::Result readEntry(const std::string &service, const std::string &key)
{
    const Attributes attributes = attributesOf(service, key);
    GError *error = nullptr;
    char *const secret = secret_password_lookupv_sync(schema(), attributes.get(), nullptr, &error);
    if (error) {
        return failure(error);
    }
    if (!secret) {
        return missingOrLocked(attributes.get());
    }
    ApiKeyStore::Result result{Status::Ok, secret, {}};
    secret_password_free(secret);
    return result;
}

ApiKeyStore::Result writeEntry(const std::string &service, const std::string &key, const std::string &value)
{
    const Attributes attributes = attributesOf(service, key);
    GError *error = nullptr;
    const std::string label = service + '/' + key;
    if (secret_password_storev_sync(schema(), attributes.get(), SECRET_COLLECTION_DEFAULT, label.c_str(), value.c_str(), nullptr, &error)) {
        return {Status::Ok, {}, {}};
    }
    return error ? failure(error) : failure(i18n("the keyring is locked"));
}

ApiKeyStore::Result removeEntry(const std::string &service, const std::string &key)
{
    const Attributes attributes = attributesOf(service, key);
    GError *error = nullptr;
    if (secret_password_clearv_sync(schema(), attributes.get(), nullptr, &error)) {
        return {Status::Ok, {}, {}};
    }
    return error ? failure(error) : missingOrLocked(attributes.get());
}

// KOBOLD_KEYCHAIN=memory: keys live in this process only, the system keychain is never read
// or written. Every test runs with it.
bool inMemory()
{
    static const bool memory = Files::environment("KOBOLD_KEYCHAIN") == "memory";
    return memory;
}

// Used from the event loop only.
std::map<std::string, std::string> &memoryKeys()
{
    static std::map<std::string, std::string> keys;
    return keys;
}
}

ApiKeyStore::ApiKeyStore()
    : ApiKeyStore(DefaultService, DefaultKey)
{
}

ApiKeyStore::ApiKeyStore(const std::string &service, const std::string &key)
    : m_service(service)
    , m_key(key)
{
}

void ApiKeyStore::read(std::function<void(const Result &)> callback)
{
    if (inMemory()) {
        const std::string entry = m_service + '/' + m_key;
        m_lifetime.later([entry, callback = std::move(callback)]() {
            const bool found = contains(memoryKeys(), entry);
            callback(Result{found ? Status::Ok : Status::NotFound, valueOf(memoryKeys(), entry), {}});
        });
        return;
    }
    // The user may have to unlock the keyring: the loop goes on meanwhile.
    runInBackground(m_lifetime, [service = m_service, key = m_key]() {
        return readEntry(service, key);
    }, std::move(callback));
}

void ApiKeyStore::write(const std::string &apiKey, std::function<void(const Result &)> callback)
{
    if (inMemory()) {
        memoryKeys().insert_or_assign(m_service + '/' + m_key, apiKey);
        m_lifetime.later([callback = std::move(callback)]() {
            callback(Result{Status::Ok, {}, {}});
        });
        return;
    }
    runInBackground(m_lifetime, [service = m_service, key = m_key, apiKey]() {
        return writeEntry(service, key, apiKey);
    }, std::move(callback));
}

void ApiKeyStore::remove(std::function<void(const Result &)> callback)
{
    if (inMemory()) {
        memoryKeys().erase(m_service + '/' + m_key);
        m_lifetime.later([callback = std::move(callback)]() {
            callback(Result{Status::Ok, {}, {}});
        });
        return;
    }
    runInBackground(m_lifetime, [service = m_service, key = m_key]() {
        return removeEntry(service, key);
    }, std::move(callback));
}

} // namespace Kobold
