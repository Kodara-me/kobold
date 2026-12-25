// SPDX-License-Identifier: MIT

#pragma once

#include "parental.h"
#include "base/datetime.h"
#include "base/text.h"
#include "base/url.h"

#include <memory>
#include <string>
#include <vector>


#include <chrono>
#include <optional>

namespace Kobold
{

class ConfigFile;
struct DeviceIdentity;

// A Kobo Kobold has seen (SPEC-DEVICES.md §2).
struct KnownKobo {
    std::string serial;
    std::string name;
    int productId = 0;
    DateTime lastSeen;
};

// Persistent settings in ~/.config/koboldrc (SPEC.md §3). Never holds the API key.
class Settings
{
public:
    static inline const std::string DefaultKomgaUrl = "http://localhost:25600";
    static inline const std::string DefaultBooksFolder = "kobold";
    static constexpr std::chrono::seconds DefaultConversionTimeout{300};
    static constexpr std::chrono::seconds DefaultComicConversionTimeout{1800};

    // Uses koboldrc in the user configuration directory.
    Settings();
    // Another file, for tests.
    explicit Settings(const std::string &path);

    Url komgaUrl() const;
    // Accepts an http(s) URL with a host and no credentials, query or fragment.
    // Stores it without trailing slash. Returns false and sets errorString otherwise.
    bool setKomgaUrl(const std::string &url, std::string *errorString);

    std::string booksFolder() const;
    std::chrono::seconds conversionTimeout() const;
    std::chrono::seconds comicConversionTimeout() const;

    // KCC profile chosen for the Kobo with this serial number (SPEC-COMICS.md §4.3),
    // or empty when none is set.
    std::string comicProfileOverride(const std::string &serial) const;
    void setComicProfileOverride(const std::string &serial, const std::string &profile);
    void clearComicProfileOverride(const std::string &serial);

    // Komga Kobo sync of a Kobo (SPEC-KOBO-SYNC.md §4.1). The key itself is in the keychain.
    std::string koboSyncKeyId(const std::string &serial) const;
    void setKoboSyncKeyId(const std::string &serial, const std::string &keyId);
    bool koboSyncInstalled(const std::string &serial) const;
    void setKoboSyncInstalled(const std::string &serial, bool installed);
    // Sideload mode of a Kobo (SideloadedMode in its conf): excludes the Komga sync.
    bool koboSideloaded(const std::string &serial) const;
    void setKoboSideloaded(const std::string &serial, bool sideloaded);
    // The api_endpoint found before the first install; empty when there was none.
    std::string koboSyncOriginalEndpoint(const std::string &serial) const;
    void setKoboSyncOriginalEndpoint(const std::string &serial, const std::string &endpoint);

    // Parental control (SPEC-PARENTAL.md §3); the PIN itself is in the keychain.
    ParentalRules parentalRules() const;
    void setParentalRules(const ParentalRules &rules);
    int parentalAutoLockMinutes() const;
    void setParentalAutoLockMinutes(int minutes);

    // File system UUID of a Kobo's volume, to recognize it before mounting (SPEC-MOUNT.md §2).
    std::string koboVolumeUuid(const std::string &serial) const;
    void setKoboVolumeUuid(const std::string &serial, const std::string &uuid);
    std::optional<KnownKobo> findKoboByVolumeUuid(const std::string &uuid) const;
    // Back up a Kobo's database before each sync (SPEC-KOBO-BOOKS.md §4).
    bool backupBeforeSync(const std::string &serial) const;
    void setBackupBeforeSync(const std::string &serial, bool backup);
    // Eject a Kobo after a sync that changed it (SPEC-MOUNT.md §4).
    bool ejectAfterSync() const;
    void setEjectAfterSync(bool eject);
    // Set the series of Kobold's books in a Kobo's library as soon as the Kobo is connected
    // (SPEC-KOBO-BOOKS.md §3.2); on by default.
    // Refresh, at the end of a sync, the Kobo's records of books the sync replaced (SPEC-KOBO-BOOKS.md
    // §3.3). Off by default: it writes to the Kobo's database.
    bool refreshChangedBooks() const;
    void setRefreshChangedBooks(bool on);
    bool seriesOnConnect() const;
    void setSeriesOnConnect(bool on);
    // Show the steps to group new books by series at the end of a sync; on by default.
    bool showSeriesSteps() const;
    void setShowSeriesSteps(bool show);

    // Application icon picked by the user: "peek", "sync" or "face" (SPEC-APP.md §12.1).
    std::string appIcon() const;
    void setAppIcon(const std::string &icon);

    // Known Kobos, sorted by name (SPEC-DEVICES.md §2).
    std::vector<KnownKobo> knownKobos() const;
    // Registers the Kobo or updates its product id and last-seen date; gives a new Kobo a
    // unique default name. Returns its current entry.
    KnownKobo registerKobo(const DeviceIdentity &identity, const DateTime &seen = DateTime::now());
    // Returns false and sets errorString when the name is empty, contains '/', or is used
    // by another Kobo (ignoring case).
    bool renameKobo(const std::string &serial, const std::string &name, std::string *errorString);
    // Finds a known Kobo by name (ignoring case) or serial.
    std::optional<KnownKobo> findKobo(const std::string &nameOrSerial) const;

    // Sidebar sections the user collapsed in the application (SPEC-APP.md §5).
    StringList collapsedSections() const;
    void setCollapsedSections(const StringList &sections);

    // Serial of the Kobo the application showed last (SPEC-APP.md §4), or empty.
    std::string lastKobo() const;
    void setLastKobo(const std::string &serial);

    // Writes pending changes to disk.
    bool sync();

private:
    std::shared_ptr<ConfigFile> m_config;
};

} // namespace Kobold
