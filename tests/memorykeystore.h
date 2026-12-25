// SPDX-License-Identifier: MIT

#pragma once

#include "apikeystore.h"
#include "base/containers.h"
#include "base/eventloop.h"

#include <map>
#include <string>

namespace Kobold::Testing
{

// Keeps keys in memory: the tests never touch the real keychain.
class MemoryKeyStore : public ApiKeyStore
{
public:
    MemoryKeyStore(std::map<std::string, std::string> *keys, const std::string &entry)
        : ApiKeyStore("unused", entry)
        , m_keys(keys)
        , m_entry(entry)
    {
    }

    void read(std::function<void(const Result &)> callback) override
    {
        Result result;
        result.status = contains(*m_keys, m_entry) ? Result::Status::Ok : Result::Status::NotFound;
        result.apiKey = valueOf(*m_keys, m_entry);
        m_lifetime.later([result, callback]() {
            callback(result);
        });
    }

    void write(const std::string &apiKey, std::function<void(const Result &)> callback) override
    {
        m_keys->insert_or_assign(m_entry, apiKey);
        m_lifetime.later([callback]() {
            callback(Result{Result::Status::Ok, {}, {}});
        });
    }

    void remove(std::function<void(const Result &)> callback) override
    {
        m_keys->erase(m_entry);
        m_lifetime.later([callback]() {
            callback(Result{Result::Status::Ok, {}, {}});
        });
    }

private:
    std::map<std::string, std::string> *m_keys;
    std::string m_entry;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold::Testing
