// SPDX-License-Identifier: MIT

#include "kobomounter.h"
#include "base/containers.h"
#include "base/files.h"
#include "support/check.h"
#include "support/testfiles.h"

#include <string>
#include <vector>
#include "settings.h"

using namespace Kobold;
using namespace Kobold::Testing;

namespace
{
// Volumes in memory: mounting makes the Kobo's folder appear.
class FakeBackend : public VolumeBackend
{
public:
    std::vector<KoboVolume> list;
    std::string mountRoot;
    bool busy = false;
    bool powerOffWorks = true;
    StringList calls;

    std::vector<KoboVolume> volumes() const override
    {
        return list;
    }

    void mount(const std::string &udi, Done done) override
    {
        calls.push_back("mount " + udi);
        for (KoboVolume &volume : list) {
            if (volume.udi == udi) {
                volume.mounted = true;
                volume.mountPoint = mountRoot;
            }
        }
        done(true, std::string());
    }

    void unmount(const std::string &udi, Done done) override
    {
        calls.push_back("unmount " + udi);
        if (busy) {
            done(false, "busy");
            return;
        }
        for (KoboVolume &volume : list) {
            if (volume.udi == udi) {
                volume.mounted = false;
            }
        }
        done(true, std::string());
    }

    void powerOff(const std::string &udi, Done done) override
    {
        calls.push_back("power off " + udi);
        done(powerOffWorks, powerOffWorks ? std::string() : "cannot power off");
    }
};
}

Files::TemporaryFolder m_dir;
std::unique_ptr<Settings> m_settings;
FakeBackend m_backend;
std::string m_kobo;

std::pair<bool, std::string> run(const std::function<void(KoboMounter::Done)> &call)
{
    std::pair<bool, std::string> result;
    call([&result](bool ok, const std::string &message) {
        result = {ok, message};
    });
    return result;
}

SETUP
{
    m_kobo = m_dir.filePath("KOBOeReader");
    Files::createFolders(m_kobo + "/.kobo");
    writeFile(m_kobo + "/.kobo/version", "N1,1,2,3,4,00000000-0000-0000-0000-000000000386\n");
    Files::remove(m_dir.filePath("koboldrc"));
    m_settings = std::make_unique<Settings>(m_dir.filePath("koboldrc"));
    m_backend = FakeBackend();
    m_backend.mountRoot = m_kobo;
    m_backend.list = {KoboVolume{"/org/freedesktop/UDisks2/block_devices/sdb", "AAAA-1111", false, std::string()}};
}

// MAC 1: a plugged Kobo shows as not mounted; mounting registers it and its UUID.
TEST(mountsAndRecognizes)
{
    KoboMounter mounter(m_settings.get(), &m_backend);
    EQUAL(mounter.unmounted().size(), 1);
    CHECK(!mounter.unmounted().front().kobo);

    const auto [ok, mountPoint] = run([&](KoboMounter::Done done) {
        mounter.mount(m_backend.list.front().udi, done);
    });
    CHECK(ok);
    EQUAL(mountPoint, m_kobo);
    EQUAL(m_settings->koboVolumeUuid("N1"), "AAAA-1111");
    CHECK(mounter.unmounted().empty());

    // Unmounted again: recognized by its UUID, under its name.
    m_backend.list.front().mounted = false;
    EQUAL(mounter.unmounted().front().kobo->serial, "N1");
    EQUAL(mounter.unmounted().front().displayName(), "Clara 2E");
}

// MAC 2: eject unmounts then powers off.
TEST(ejectUnmountsThenPowersOff)
{
    m_backend.list.front().mounted = true;
    m_backend.list.front().mountPoint = m_kobo;
    KoboMounter mounter(m_settings.get(), &m_backend);
    const auto [ok, message] = run([&](KoboMounter::Done done) {
        mounter.eject(m_kobo, done);
    });
    CHECK(ok);
    CHECK(contains(message, "unplugged"));
    EQUAL(m_backend.calls, (StringList{"unmount /org/freedesktop/UDisks2/block_devices/sdb",
                                           "power off /org/freedesktop/UDisks2/block_devices/sdb"}));
    EQUAL(m_settings->koboVolumeUuid("N1"), "AAAA-1111");
}

// MAC 3: a busy Kobo is not forced.
TEST(busyKoboIsNotForced)
{
    m_backend.list.front().mounted = true;
    m_backend.list.front().mountPoint = m_kobo;
    m_backend.busy = true;
    KoboMounter mounter(m_settings.get(), &m_backend);
    const auto [ok, message] = run([&](KoboMounter::Done done) {
        mounter.eject(m_kobo, done);
    });
    CHECK(!ok);
    EQUAL(message, "busy");
    CHECK(!contains(m_backend.calls, "power off /org/freedesktop/UDisks2/block_devices/sdb"));
}

TEST(powerOffRefusedStillUnmounts)
{
    m_backend.list.front().mounted = true;
    m_backend.list.front().mountPoint = m_kobo;
    m_backend.powerOffWorks = false;
    KoboMounter mounter(m_settings.get(), &m_backend);
    const auto [ok, message] = run([&](KoboMounter::Done done) {
        mounter.eject(m_kobo, done);
    });
    CHECK(ok);
    EQUAL(message, "cannot power off");
}

TEST(ejectWithoutKobo)
{
    KoboMounter mounter(m_settings.get(), &m_backend);
    const auto [ok, message] = run([&](KoboMounter::Done done) {
        mounter.eject(m_dir.filePath("elsewhere"), done);
    });
    CHECK(!ok);
}

TEST_MAIN
