// SPDX-License-Identifier: MIT

#pragma once

#include "parental.h"
#include "base/eventloop.h"
#include "base/text.h"

#include <string>


#include <chrono>
#include <functional>

namespace Kobold
{
class ApiKeyStore;
class Settings;

// Locked or unlocked view of adult content (SPEC-PARENTAL.md §3, §4). The PIN hash lives in
// the keychain; the lock state lives only in memory, so every start is locked.
class ParentalLock
{
public:
    static constexpr int MaxWrongPins = 3;
    static constexpr int WrongPinDelaySeconds = 30;

    static inline const std::string PinEntry = "parental-pin";

    // pinStore keeps the PIN hash (the keychain entry PinEntry outside tests).
    ParentalLock(Settings *settings, ApiKeyStore *pinStore);

    bool enabled() const;
    ParentalRules rules() const;
    // True when adult content must be hidden: enabled and not unlocked.
    bool hidesAdult() const;
    bool isAdult(const KomgaSeries &series) const;

    // Seconds before a PIN may be tried again after too many wrong ones, 0 when allowed.
    int secondsBeforeRetry() const;

    using Callback = std::function<void(bool ok, const std::string &message)>;

    void unlock(const std::string &pin, Callback callback);
    void lock();
    // Counts as activity for the inactivity lock.
    void touch();

    // Turns parental control on with a new PIN (already typed twice by the caller).
    void enable(const std::string &newPin, Callback callback);
    // Needs the PIN.
    void disable(const std::string &pin, Callback callback);
    // Turns it off and forgets the PIN, for a forgotten PIN (confirmed by the caller).
    void resetPin(Callback callback);
    // Needs the lock to be open.
    bool setRules(int ageLimit, const StringList &keywords, std::string *errorString);
    void setAutoLockMinutes(int minutes);

    // Signals.
    // Enabled, rules or lock state changed: what is hidden may differ.
    Signal<> changed;

private:
    void checkPin(const std::string &pin, std::function<void(bool ok, const std::string &message)> callback);
    void restartInactivityTimer();

    Settings *m_settings;
    ApiKeyStore *m_pinStore;
    bool m_unlocked = false;
    int m_wrongPins = 0;
    std::chrono::steady_clock::time_point m_retryAfter;
    Timer m_inactivity;
    // Last: the callbacks stop first.
    Lifetime m_lifetime;
};

} // namespace Kobold
