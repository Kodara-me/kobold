// SPDX-License-Identifier: MIT

#include "memorykeystore.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"

#include <map>
#include <string>
#include "parentallock.h"
#include "settings.h"

using namespace Kobold;
using namespace Kobold::Testing;

Files::TemporaryFolder m_dir;
std::map<std::string, std::string> m_keys;
std::unique_ptr<Settings> m_settings;
std::unique_ptr<MemoryKeyStore> m_store;
std::unique_ptr<ParentalLock> m_lock;

std::pair<bool, std::string> wait(const std::function<void(ParentalLock::Callback)> &call)
{
    std::optional<std::pair<bool, std::string>> result;
    call([&result](bool ok, const std::string &message) {
        result = {ok, message};
    });
    if (!waitFor([&result]() {
            return result.has_value();
        })) {
        return {false, "timeout"};
    }
    return *result;
}

SETUP
{
    m_keys.clear();
    Files::remove(m_dir.filePath("koboldrc"));
    m_settings = std::make_unique<Settings>(m_dir.filePath("koboldrc"));
    m_store = std::make_unique<MemoryKeyStore>(&m_keys, ParentalLock::PinEntry);
    m_lock = std::make_unique<ParentalLock>(m_settings.get(), m_store.get());
}

CLEANUP
{
    m_lock.reset();
    m_store.reset();
    m_settings.reset();
}

TEST(offByDefault)
{
    CHECK(!m_lock->enabled());
    CHECK(!m_lock->hidesAdult());
}

// PAC 4, 6.
TEST(enableUnlockLock)
{
    CHECK(!wait([](auto cb) { m_lock->enable("12", cb); }).first);
    CHECK(wait([](auto cb) { m_lock->enable("2468", cb); }).first);
    CHECK(m_lock->enabled());
    CHECK(m_lock->hidesAdult());
    CHECK(valueOf(m_keys, ParentalLock::PinEntry).starts_with("pbkdf2-sha256$"));
    CHECK(!contains(valueOf(m_keys, ParentalLock::PinEntry), "2468"));

    int changed = 0;
    m_lock->changed.connect([&changed]() {
        ++changed;
    });
    CHECK(!wait([](auto cb) { m_lock->unlock("1111", cb); }).first);
    CHECK(m_lock->hidesAdult());
    CHECK(wait([](auto cb) { m_lock->unlock("2468", cb); }).first);
    CHECK(!m_lock->hidesAdult());
    m_lock->lock();
    CHECK(m_lock->hidesAdult());
    EQUAL(changed, 2);
}

// PAC 4: three wrong PINs, then even the right one waits.
TEST(wrongPinsDelay)
{
    CHECK(wait([](auto cb) { m_lock->enable("2468", cb); }).first);
    for (int i = 0; i < ParentalLock::MaxWrongPins; ++i) {
        CHECK(!wait([](auto cb) { m_lock->unlock("0000", cb); }).first);
    }
    CHECK(m_lock->secondsBeforeRetry() > 0);
    const auto [ok, message] = wait([](auto cb) { m_lock->unlock("2468", cb); });
    CHECK(!ok);
    CHECK(contains(message, "Too many"));
}

// PAC 7.
TEST(rulesNeedTheLockOpen)
{
    CHECK(wait([](auto cb) { m_lock->enable("2468", cb); }).first);
    std::string error;
    CHECK(!m_lock->setRules(16, {}, &error));
    CHECK(wait([](auto cb) { m_lock->unlock("2468", cb); }).first);
    CHECK(m_lock->setRules(16, {"hentai", " HENTAI "}, &error));
    EQUAL(m_lock->rules().ageLimit, 16);
    EQUAL(m_lock->rules().keywords, StringList{"hentai"});
    CHECK(!m_lock->setRules(30, {}, &error));
}

TEST(disableNeedsThePin)
{
    CHECK(wait([](auto cb) { m_lock->enable("2468", cb); }).first);
    CHECK(!wait([](auto cb) { m_lock->disable("1357", cb); }).first);
    CHECK(m_lock->enabled());
    CHECK(wait([](auto cb) { m_lock->disable("2468", cb); }).first);
    CHECK(!m_lock->enabled());
    CHECK(!contains(m_keys, ParentalLock::PinEntry));
}

TEST(inactivityLocks)
{
    CHECK(wait([](auto cb) { m_lock->enable("2468", cb); }).first);
    m_settings->setParentalAutoLockMinutes(0);
    CHECK(wait([](auto cb) { m_lock->unlock("2468", cb); }).first);
    CHECK(!m_lock->hidesAdult());
    // 0 means only when quitting: still unlocked later.
    pause(std::chrono::milliseconds(50));
    CHECK(!m_lock->hidesAdult());
}

TEST_MAIN
