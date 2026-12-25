// SPDX-License-Identifier: MIT

#include "deviceidentity.h"
#include "base/files.h"
#include "base/i18n.h"
#include "base/text.h"

#include <string>

#include <array>

namespace Kobold
{

namespace
{
// Product ids from pgaskin/koboutils (kobo/device.go); profiles from KCC (image.py).
const std::array<KoboModel, 15> Models{{
    {373, "Aura ONE", "KoAO"},
    {381, "Aura ONE Limited Edition", "KoAO"},
    {376, "Clara HD", "KoC"},
    {377, "Forma", "KoF"},
    {380, "Forma 32GB", "KoF"},
    {382, "Nia", "KoN"},
    {383, "Sage", "KoS"},
    {384, "Libra H2O", "KoL"},
    {386, "Clara 2E", "KoC"},
    {387, "Elipsa", "KoE"},
    {388, "Libra 2", "KoL"},
    {389, "Elipsa 2E", "KoE"},
    {390, "Libra Colour", "KoLC"},
    {391, "Clara BW", "KoC"},
    {393, "Clara Colour", "KoCC"},
}};
}

DeviceIdentity DeviceIdentity::read(const std::string &deviceRoot)
{
    const std::string path = Files::joined(deviceRoot, ".kobo/version");
    const auto content = Files::read(path);
    if (!content) {
        DeviceIdentity identity;
        identity.errorString = i18n("cannot read %1", path);
        return identity;
    }
    return parse(content->substr(0, content->find('\n')));
}

DeviceIdentity DeviceIdentity::parse(const std::string &versionLine)
{
    DeviceIdentity identity;
    const StringList fields = Text::split(Text::trimmed(versionLine), ',');
    if (fields.size() < 6 || Text::trimmed(fields.front()).empty()) {
        identity.errorString = i18n("unexpected .kobo/version content");
        return identity;
    }
    identity.serial = Text::trimmed(fields.front());
    const std::string product = Text::trimmed(fields.at(5));
    identity.productId = int(Text::toInteger(product.substr(product.size() - std::min<std::size_t>(product.size(), 3))).value_or(0));
    identity.ok = true;
    return identity;
}

std::optional<KoboModel> koboModel(int productId)
{
    for (const KoboModel &model : Models) {
        if (model.productId == productId) {
            return model;
        }
    }
    return std::nullopt;
}

const StringList &kccKoboProfiles()
{
    static const StringList profiles{
        "KoMT",
        "KoG",
        "KoGHD",
        "KoA",
        "KoAHD",
        "KoAH2O",
        "KoAO",
        "KoN",
        "KoC",
        "KoCC",
        "KoL",
        "KoLC",
        "KoF",
        "KoS",
        "KoE",
    };
    return profiles;
}

bool isColorComicProfile(const std::string &profile)
{
    return profile == "KoCC" || profile == "KoLC";
}

std::string comicConversionKey(const std::string &profile)
{
    return isColorComicProfile(profile) ? profile + "+color" : profile;
}

ComicProfileChoice chooseComicProfile(const DeviceIdentity &identity, const std::string &override)
{
    if (!override.empty()) {
        return {override, "override"};
    }
    if (identity.ok) {
        if (const auto model = koboModel(identity.productId)) {
            return {model->kccProfile, "model"};
        }
    }
    return {};
}

} // namespace Kobold
