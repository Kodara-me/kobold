// SPDX-License-Identifier: MIT

#include "comicsetup.h"
#include "base/containers.h"
#include "base/i18n.h"

#include <string>

#include "comicconverter.h"
#include "installhint.h"
#include "settings.h"

namespace Kobold
{

std::string modelDescription(const DeviceIdentity &identity)
{
    if (!identity.ok || identity.productId == 0) {
        return i18n("unknown model");
    }
    if (const auto model = koboModel(identity.productId)) {
        return formatted("%1 (%2)", model->name, identity.productId);
    }
    return i18n("unknown model (%1)", identity.productId);
}

void prepareComics(const Lifetime &owner, Settings *settings, const std::string &deviceRoot, std::function<void(const ComicSetup &)> done)
{
    ComicSetup setup;
    setup.identity = DeviceIdentity::read(deviceRoot);
    const std::string override = setup.identity.ok ? settings->comicProfileOverride(setup.identity.serial) : std::string();
    setup.choice = chooseComicProfile(setup.identity, override);

    const auto converter = std::make_shared<ComicConverter>();
    converter->setTimeout(settings->comicConversionTimeout());
    if (converter->executable().empty()) {
        setup.unavailableReason = i18n("kcc not installed; %1", InstallHint::kcc());
        done(setup);
        return;
    }

    converter->probe(owner.guard([setup, converter, done](const ComicConverter::ProbeResult &probe) mutable {
        setup.kccVersion = probe.version;
        if (!probe.found || !probe.supported || !probe.errorString.empty()) {
            setup.unavailableReason = probe.errorString;
        } else if (setup.choice.profile.empty()) {
            setup.unavailableReason = setup.identity.ok ? i18n("unknown Kobo model %1; run: kobold config set-profile <profile>", setup.identity.productId)
                                                        : i18n("Kobo model unknown (%1); run: kobold config set-profile <profile>", setup.identity.errorString);
        } else if (!contains(probe.profiles, setup.choice.profile)) {
            setup.unavailableReason = i18n("KCC %1 has no profile %2", probe.version, setup.choice.profile);
        } else {
            setup.profile = setup.choice.profile;
            setup.converter = converter;
        }
        done(setup);
    }));
}

} // namespace Kobold
