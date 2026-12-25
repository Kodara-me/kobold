// SPDX-License-Identifier: MIT

#include "settings.h"
#include "base/files.h"
#include "base/configfile.h"
#include "base/containers.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>
#include <vector>
#include "deviceidentity.h"


namespace Kobold
{

namespace
{
const std::string KomgaGroup = "Komga";
const std::string DeviceGroup = "Device";
const std::string ConversionGroup = "Conversion";
const std::string ParentalGroup = "Parental";
const std::string ApplicationGroup = "Application";

std::string deviceGroup(const std::string &serial)
{
    return "Device " + serial;
}

// The user's file, shared by every Settings alive: one never hides what another changed.
std::shared_ptr<ConfigFile> userConfig()
{
    static std::weak_ptr<ConfigFile> shared;
    const std::string path = Files::joined(Files::configFolder(), "koboldrc");
    std::shared_ptr<ConfigFile> config = shared.lock();
    if (!config || config->path() != path) {
        config = std::make_shared<ConfigFile>(path);
        shared = config;
    }
    return config;
}
}

Settings::Settings()
    : m_config(userConfig())
{
}

Settings::Settings(const std::string &path)
    : m_config(std::make_shared<ConfigFile>(path))
{
}

Url Settings::komgaUrl() const
{
    return Url::parse(m_config->text(KomgaGroup, "Url", DefaultKomgaUrl));
}

bool Settings::setKomgaUrl(const std::string &url, std::string *errorString)
{
    Url parsed = Url::parse(Text::trimmed(url));
    if (!parsed.isValid() || (parsed.scheme != "https" && parsed.scheme != "http")) {
        *errorString = i18n("invalid Komga URL \"%1\": expected http(s)://host[:port][/path]", url);
        return false;
    }
    if (!parsed.userInfo.empty() || !parsed.query.empty() || !parsed.fragment.empty()) {
        *errorString = i18n("invalid Komga URL \"%1\": credentials, query and fragment are not allowed", url);
        return false;
    }
    parsed.path.erase(parsed.path.find_last_not_of('/') + 1);
    m_config->setText(KomgaGroup, "Url", parsed.toString());
    return true;
}

std::string Settings::booksFolder() const
{
    return m_config->text(DeviceGroup, "BooksFolder", DefaultBooksFolder);
}

std::chrono::seconds Settings::conversionTimeout() const
{
    const int seconds = m_config->integer(ConversionGroup, "TimeoutSeconds", int(DefaultConversionTimeout.count()));
    return seconds > 0 ? std::chrono::seconds(seconds) : DefaultConversionTimeout;
}

std::chrono::seconds Settings::comicConversionTimeout() const
{
    const int seconds = m_config->integer(ConversionGroup, "ComicTimeoutSeconds", int(DefaultComicConversionTimeout.count()));
    return seconds > 0 ? std::chrono::seconds(seconds) : DefaultComicConversionTimeout;
}

std::string Settings::comicProfileOverride(const std::string &serial) const
{
    return m_config->text(deviceGroup(serial), "ComicProfile");
}

void Settings::setComicProfileOverride(const std::string &serial, const std::string &profile)
{
    m_config->setText(deviceGroup(serial), "ComicProfile", profile);
}

void Settings::clearComicProfileOverride(const std::string &serial)
{
    m_config->remove(deviceGroup(serial), "ComicProfile");
}

std::string Settings::koboSyncKeyId(const std::string &serial) const
{
    return m_config->text(deviceGroup(serial), "KoboSyncKeyId");
}

void Settings::setKoboSyncKeyId(const std::string &serial, const std::string &keyId)
{
    m_config->setText(deviceGroup(serial), "KoboSyncKeyId", keyId);
}

bool Settings::koboSyncInstalled(const std::string &serial) const
{
    return m_config->boolean(deviceGroup(serial), "KoboSyncInstalled", false);
}

void Settings::setKoboSyncInstalled(const std::string &serial, bool installed)
{
    m_config->setBoolean(deviceGroup(serial), "KoboSyncInstalled", installed);
}

bool Settings::koboSideloaded(const std::string &serial) const
{
    return m_config->boolean(deviceGroup(serial), "KoboSideloaded", false);
}

void Settings::setKoboSideloaded(const std::string &serial, bool sideloaded)
{
    m_config->setBoolean(deviceGroup(serial), "KoboSideloaded", sideloaded);
}

std::string Settings::koboSyncOriginalEndpoint(const std::string &serial) const
{
    return m_config->text(deviceGroup(serial), "KoboSyncOriginalEndpoint");
}

void Settings::setKoboSyncOriginalEndpoint(const std::string &serial, const std::string &endpoint)
{
    m_config->setText(deviceGroup(serial), "KoboSyncOriginalEndpoint", endpoint);
}

ParentalRules Settings::parentalRules() const
{
    ParentalRules rules;
    rules.enabled = m_config->boolean(ParentalGroup, "Enabled", false);
    rules.ageLimit = m_config->integer(ParentalGroup, "AgeLimit", 18);
    rules.keywords = m_config->has(ParentalGroup, "Keywords") ? m_config->list(ParentalGroup, "Keywords") : ParentalRules::defaultKeywords();
    return rules;
}

void Settings::setParentalRules(const ParentalRules &rules)
{
    m_config->setBoolean(ParentalGroup, "Enabled", rules.enabled);
    m_config->setInteger(ParentalGroup, "AgeLimit", rules.ageLimit);
    m_config->setList(ParentalGroup, "Keywords", rules.keywords);
}

int Settings::parentalAutoLockMinutes() const
{
    return m_config->integer(ParentalGroup, "AutoLockMinutes", 15);
}

void Settings::setParentalAutoLockMinutes(int minutes)
{
    m_config->setInteger(ParentalGroup, "AutoLockMinutes", minutes);
}

std::string Settings::koboVolumeUuid(const std::string &serial) const
{
    return m_config->text(deviceGroup(serial), "VolumeUuid");
}

void Settings::setKoboVolumeUuid(const std::string &serial, const std::string &uuid)
{
    m_config->setText(deviceGroup(serial), "VolumeUuid", uuid);
}

std::optional<KnownKobo> Settings::findKoboByVolumeUuid(const std::string &uuid) const
{
    if (uuid.empty()) {
        return std::nullopt;
    }
    for (const KnownKobo &kobo : knownKobos()) {
        if (koboVolumeUuid(kobo.serial) == uuid) {
            return kobo;
        }
    }
    return std::nullopt;
}

bool Settings::backupBeforeSync(const std::string &serial) const
{
    return m_config->boolean(deviceGroup(serial), "BackupBeforeSync", false);
}

void Settings::setBackupBeforeSync(const std::string &serial, bool backup)
{
    m_config->setBoolean(deviceGroup(serial), "BackupBeforeSync", backup);
}

bool Settings::refreshChangedBooks() const
{
    return m_config->boolean(ApplicationGroup, "RefreshChangedBooks", false);
}

void Settings::setRefreshChangedBooks(bool on)
{
    m_config->setBoolean(ApplicationGroup, "RefreshChangedBooks", on);
}

bool Settings::seriesOnConnect() const
{
    return m_config->boolean(ApplicationGroup, "SeriesOnConnect", true);
}

void Settings::setSeriesOnConnect(bool on)
{
    m_config->setBoolean(ApplicationGroup, "SeriesOnConnect", on);
}

bool Settings::showSeriesSteps() const
{
    return m_config->boolean(ApplicationGroup, "ShowSeriesSteps", true);
}

void Settings::setShowSeriesSteps(bool show)
{
    m_config->setBoolean(ApplicationGroup, "ShowSeriesSteps", show);
}

bool Settings::ejectAfterSync() const
{
    return m_config->boolean(ApplicationGroup, "EjectAfterSync", false);
}

void Settings::setEjectAfterSync(bool eject)
{
    m_config->setBoolean(ApplicationGroup, "EjectAfterSync", eject);
}

std::string Settings::appIcon() const
{
    return m_config->text(ApplicationGroup, "Icon", "peek");
}

void Settings::setAppIcon(const std::string &icon)
{
    m_config->setText(ApplicationGroup, "Icon", icon);
}

std::vector<KnownKobo> Settings::knownKobos() const
{
    std::vector<KnownKobo> kobos;
    const StringList groups = m_config->groups();
    for (const std::string &group : groups) {
        if (!group.starts_with("Device ")) {
            continue;
        }
        if (!m_config->has(group, "Name")) {
            continue;
        }
        KnownKobo kobo;
        kobo.serial = group.substr(7);
        kobo.name = m_config->text(group, "Name");
        kobo.productId = m_config->integer(group, "ProductId", 0);
        kobo.lastSeen = DateTime::fromIso(m_config->text(group, "LastSeen"));
        kobos.push_back(kobo);
    }
    std::sort(kobos.begin(), kobos.end(), [](const KnownKobo &a, const KnownKobo &b) {
        return Text::compareIgnoringCase(a.name, b.name) < 0;
    });
    return kobos;
}

KnownKobo Settings::registerKobo(const DeviceIdentity &identity, const DateTime &seen)
{
    const std::string group = deviceGroup(identity.serial);
    if (!m_config->has(group, "Name")) {
        const auto model = koboModel(identity.productId);
        const std::string base = model ? model->name : "Kobo " + identity.serial;
        std::string name = base;
        for (int suffix = 2; findKobo(name); ++suffix) {
            name = formatted("%1 (%2)", base, suffix);
        }
        m_config->setText(group, "Name", name);
    }
    if (identity.productId != 0) {
        m_config->setInteger(group, "ProductId", identity.productId);
    }
    m_config->setText(group, "LastSeen", seen.toIso());
    return *findKobo(identity.serial);
}

bool Settings::renameKobo(const std::string &serial, const std::string &name, std::string *errorString)
{
    const std::string trimmed = Text::trimmed(name);
    if (trimmed.empty() || contains(trimmed, '/')) {
        *errorString = i18n("invalid Kobo name \"%1\"", name);
        return false;
    }
    const auto existing = findKobo(trimmed);
    if (existing && existing->serial != serial) {
        *errorString = i18n("the name \"%1\" is already used by the Kobo %2", trimmed, existing->serial);
        return false;
    }
    const std::string group = deviceGroup(serial);
    if (!m_config->has(group, "Name")) {
        *errorString = i18n("unknown Kobo %1", serial);
        return false;
    }
    m_config->setText(group, "Name", trimmed);
    return true;
}

std::optional<KnownKobo> Settings::findKobo(const std::string &nameOrSerial) const
{
    const std::string wanted = Text::trimmed(nameOrSerial);
    const std::vector<KnownKobo> kobos = knownKobos();
    for (const KnownKobo &kobo : kobos) {
        if (kobo.serial == wanted || Text::compareIgnoringCase(kobo.name, wanted) == 0) {
            return kobo;
        }
    }
    return std::nullopt;
}

StringList Settings::collapsedSections() const
{
    return m_config->list(ApplicationGroup, "CollapsedSections");
}

void Settings::setCollapsedSections(const StringList &sections)
{
    m_config->setList(ApplicationGroup, "CollapsedSections", sections);
}

std::string Settings::lastKobo() const
{
    return m_config->text(ApplicationGroup, "CurrentKobo");
}

void Settings::setLastKobo(const std::string &serial)
{
    m_config->setText(ApplicationGroup, "CurrentKobo", serial);
}

bool Settings::sync()
{
    return m_config->save();
}

} // namespace Kobold
