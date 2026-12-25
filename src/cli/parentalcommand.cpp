// SPDX-License-Identifier: MIT

#include "parentalcommand.h"
#include "base/containers.h"
#include "base/eventloop.h"
#include "base/i18n.h"
#include "base/text.h"

#include <climits>
#include <string>

#include "apikeystore.h"
#include "commandline.h"
#include "console.h"
#include "exitcode.h"
#include "parentallock.h"
#include "settings.h"

namespace Kobold::Cli
{

namespace
{
const std::string Usage =
    "usage: kobold parental status | enable | disable [--reset-pin] | set-age <age> | add-keyword <word> | remove-keyword <word>";

// Runs one asynchronous lock operation to its end.
std::pair<bool, std::string> wait(const std::function<void(ParentalLock::Callback)> &call)
{
    std::pair<bool, std::string> outcome;
    runToEnd([&](const std::function<void(int)> &finished) {
        call([&outcome, finished](bool ok, const std::string &message) {
            outcome = {ok, message};
            finished(Success);
        });
    });
    return outcome;
}

std::string askPin(const std::string &prompt)
{
    return readSecret(prompt);
}

void printStatus(const ParentalLock &lock)
{
    const ParentalRules rules = lock.rules();
    if (!rules.enabled) {
        printLine(i18n("Parental control: off"));
        return;
    }
    printLine(i18n("Parental control: on"));
    printLine(rules.ageLimit > 0 ? i18n("  Age rating from: %1", rules.ageLimit) : i18n("  Age rule: off"));
    printLine(rules.keywords.empty() ? i18n("  Genre rule: off") : i18n("  Genres containing: %1", Text::join(rules.keywords, ", ")));
}
}

bool unlockParental(Settings *settings)
{
    if (!settings->parentalRules().enabled) {
        return true;
    }
    if (!isInteractive()) {
        printError(i18n("--unlock needs a terminal to type the parental PIN"));
        return false;
    }
    ApiKeyStore pinStore(ApiKeyStore::DefaultService, ParentalLock::PinEntry);
    ParentalLock lock(settings, &pinStore);
    const std::string pin = askPin(i18n("Parental PIN: "));
    const auto [ok, message] = wait([&](ParentalLock::Callback done) {
        lock.unlock(pin, done);
    });
    if (!ok) {
        printError(message);
    }
    return ok;
}

int runParentalCommand(Settings *settings, const StringList &arguments, bool resetPin)
{
    const std::string action = wordAt(arguments, 0);
    ApiKeyStore pinStore(ApiKeyStore::DefaultService, ParentalLock::PinEntry);
    ParentalLock lock(settings, &pinStore);

    if (action == "status" && arguments.size() == 1) {
        printStatus(lock);
        return Success;
    }

    const bool known = (action == "enable" && arguments.size() == 1) || (action == "disable" && arguments.size() == 1)
        || (arguments.size() == 2
            && (action == "set-age" || action == "add-keyword" || action == "remove-keyword"));
    if (!known) {
        printError(Usage);
        return UsageError;
    }
    if (!isInteractive()) {
        printError(i18n("kobold parental %1 needs a terminal to type the PIN", action));
        return UsageError;
    }

    if (action == "enable") {
        if (lock.enabled()) {
            printLine(i18n("Parental control is already on."));
            return Success;
        }
        const std::string pin = askPin(i18n("New parental PIN (4 to 8 digits): "));
        if (askPin(i18n("New parental PIN again: ")) != pin) {
            printError(i18n("the two PINs differ"));
            return UsageError;
        }
        const auto [ok, message] = wait([&](ParentalLock::Callback done) {
            lock.enable(pin, done);
        });
        if (!ok) {
            printError(message);
            return UsageError;
        }
        printLine(i18n("Parental control is on; adult series are hidden until the PIN is given."));
        printStatus(lock);
        return Success;
    }

    if (!lock.enabled()) {
        printError(i18n("parental control is off; turn it on with: kobold parental enable"));
        return UsageError;
    }

    if (action == "disable") {
        if (resetPin) {
            const std::string answer = readLine(i18n("Forget the parental PIN and turn parental control off? [y/N] "));
            if (!isYes(answer)) {
                printLine(i18n("Nothing was changed."));
                return Success;
            }
            wait([&](ParentalLock::Callback done) {
                lock.resetPin(done);
            });
            printLine(i18n("Parental control is off."));
            return Success;
        }
        const std::string pin = askPin(i18n("Parental PIN: "));
        const auto [ok, message] = wait([&](ParentalLock::Callback done) {
            lock.disable(pin, done);
        });
        if (!ok) {
            printError(message);
            return UsageError;
        }
        printLine(i18n("Parental control is off."));
        return Success;
    }

    // Rules: the PIN opens the lock for this change.
    const std::string pin = askPin(i18n("Parental PIN: "));
    const auto [ok, message] = wait([&](ParentalLock::Callback done) {
        lock.unlock(pin, done);
    });
    if (!ok) {
        printError(message);
        return UsageError;
    }
    ParentalRules rules = lock.rules();
    const std::string value = arguments.at(1);
    if (action == "set-age") {
        const auto age = Text::toInteger(value);
        if (!age || *age < 0 || *age > INT_MAX) {
            printError(Usage);
            return UsageError;
        }
        rules.ageLimit = int(*age);
    } else if (action == "add-keyword") {
        rules.keywords.push_back(value);
    } else {
        std::erase_if(rules.keywords, [&value](const std::string &keyword) {
            return Text::compareIgnoringCase(keyword, value) == 0;
        });
    }
    std::string error;
    if (!lock.setRules(rules.ageLimit, rules.keywords, &error)) {
        printError(error);
        return UsageError;
    }
    printStatus(lock);
    return Success;
}

} // namespace Kobold::Cli
