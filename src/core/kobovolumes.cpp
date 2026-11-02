// SPDX-License-Identifier: MIT

#include "kobovolumes.h"
#include "devicelocator.h"

#include <KLocalizedString>

#ifdef KOBOLD_HAVE_SOLID
#include <Solid/Device>
#include <Solid/StorageAccess>
#include <Solid/StorageVolume>

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QTimer>
#include <QVariantMap>
#else
#include <QStorageInfo>
#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#endif
#endif

namespace Kobold
{

#ifdef KOBOLD_HAVE_SOLID
namespace
{
const QString UDisks = QStringLiteral("org.freedesktop.UDisks2");

// Solid's UDisks2 backend uses the UDisks object path as device id.
QString udisksPath(const QString &udi)
{
    return udi.startsWith(QLatin1String("/org/freedesktop/UDisks2/")) ? udi : QString();
}
}

QList<KoboVolume> SolidVolumeBackend::volumes() const
{
    QList<KoboVolume> result;
    if (qEnvironmentVariableIsSet("KOBOLD_MEDIA_ROOT")) {
        return result;
    }
    const QList<Solid::Device> devices = Solid::Device::listFromType(Solid::DeviceInterface::StorageVolume);
    for (const Solid::Device &device : devices) {
        const auto *volume = device.as<Solid::StorageVolume>();
        const auto *access = device.as<Solid::StorageAccess>();
        if (!volume || !access || volume->label() != DeviceLocator::VolumeLabel) {
            continue;
        }
        result.append(KoboVolume{device.udi(), volume->uuid(), access->isAccessible(), access->filePath()});
    }
    return result;
}

void SolidVolumeBackend::mount(const QString &udi, Done done)
{
    Solid::Device device(udi);
    auto *access = device.as<Solid::StorageAccess>();
    if (!access) {
        done(false, i18n("this Kobo cannot be mounted"));
        return;
    }
    if (access->isAccessible()) {
        done(true, QString());
        return;
    }
    connect(access, &Solid::StorageAccess::setupDone, this, [done](Solid::ErrorType error, const QVariant &details, const QString &) {
        done(error == Solid::NoError, error == Solid::NoError ? QString() : details.toString());
    }, Qt::SingleShotConnection);
    access->setup();
}

void SolidVolumeBackend::unmount(const QString &udi, Done done)
{
    Solid::Device device(udi);
    auto *access = device.as<Solid::StorageAccess>();
    if (!access) {
        done(false, i18n("this Kobo cannot be unmounted"));
        return;
    }
    if (!access->isAccessible()) {
        done(true, QString());
        return;
    }
    connect(access, &Solid::StorageAccess::teardownDone, this, [done](Solid::ErrorType error, const QVariant &details, const QString &) {
        if (error == Solid::NoError) {
            done(true, QString());
        } else if (error == Solid::DeviceBusy) {
            done(false, i18n("the Kobo is busy: close the file manager or terminal using it, then try again"));
        } else {
            done(false, details.toString());
        }
    }, Qt::SingleShotConnection);
    access->teardown();
}

void SolidVolumeBackend::powerOff(const QString &udi, Done done)
{
    const QString blockPath = udisksPath(udi);
    if (blockPath.isEmpty()) {
        done(false, i18n("the Kobo cannot be powered off; unplug it"));
        return;
    }
    // org.freedesktop.UDisks2.Block.Drive, then Drive.PowerOff({}).
    QDBusInterface properties(UDisks, blockPath, QStringLiteral("org.freedesktop.DBus.Properties"), QDBusConnection::systemBus());
    const QDBusReply<QVariant> drive = properties.call(QStringLiteral("Get"), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Drive"));
    const QString drivePath = drive.isValid() ? drive.value().value<QDBusObjectPath>().path() : QString();
    if (drivePath.isEmpty() || drivePath == QLatin1String("/")) {
        done(false, i18n("the Kobo cannot be powered off; unplug it"));
        return;
    }
    QDBusInterface driveInterface(UDisks, drivePath, QStringLiteral("org.freedesktop.UDisks2.Drive"), QDBusConnection::systemBus());
    auto *watcher = new QDBusPendingCallWatcher(driveInterface.asyncCall(QStringLiteral("PowerOff"), QVariantMap()), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        const QDBusPendingReply<> reply = *call;
        done(!reply.isError(), reply.isError() ? i18n("the Kobo is unmounted but could not be powered off (%1); unplug it", reply.error().message()) : QString());
    });
}

#else

// Without Solid, the volumes are the ones the system already mounted (drive letters on
// Windows): the device id is the root path, and the user unplugs the Kobo from the system.
QList<KoboVolume> SolidVolumeBackend::volumes() const
{
    QList<KoboVolume> result;
    if (qEnvironmentVariableIsSet("KOBOLD_MEDIA_ROOT")) {
        return result;
    }
    const QList<QStorageInfo> storages = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &storage : storages) {
        if (storage.isValid() && storage.isReady() && storage.name() == DeviceLocator::VolumeLabel) {
            result.append(KoboVolume{storage.rootPath(), QString::fromUtf8(storage.device()), true, storage.rootPath()});
        }
    }
    return result;
}

void SolidVolumeBackend::mount(const QString &, Done done)
{
    done(true, QString());
}

#ifdef Q_OS_WIN
namespace
{
QString windowsError(DWORD code)
{
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                        nullptr,
                                        code,
                                        0,
                                        reinterpret_cast<LPWSTR>(&buffer),
                                        0,
                                        nullptr);
    QString message = length > 0 ? QString::fromWCharArray(buffer, int(length)).trimmed() : QStringLiteral("error %1").arg(code);
    if (buffer) {
        LocalFree(buffer);
    }
    return message;
}
}

// Like "Eject" in Explorer: the volume is flushed, locked and dismounted, then the drive is told
// to eject its medium, which makes the Kobo leave its USB mode. The id of the volume is its root
// path ("E:/"). Failing to lock means another program uses the Kobo.
void SolidVolumeBackend::unmount(const QString &udi, Done done)
{
    const QString drive = udi.left(2);
    const QString path = QStringLiteral("\\\\.\\") + drive;
    HANDLE volume = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (volume == INVALID_HANDLE_VALUE) {
        done(false, i18n("cannot open the Kobo's volume %1: %2", drive, windowsError(GetLastError())));
        return;
    }

    DWORD bytes = 0;
    FlushFileBuffers(volume);
    bool locked = false;
    for (int attempt = 0; attempt < 10 && !locked; ++attempt) {
        locked = DeviceIoControl(volume, FSCTL_LOCK_VOLUME, nullptr, 0, nullptr, 0, &bytes, nullptr) != 0;
        if (!locked) {
            Sleep(300);
        }
    }
    if (!locked) {
        CloseHandle(volume);
        done(false, i18n("the Kobo is in use by another program; close its files and folders, then try again"));
        return;
    }
    DeviceIoControl(volume, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0, &bytes, nullptr);

    PREVENT_MEDIA_REMOVAL allowRemoval{FALSE};
    DeviceIoControl(volume, IOCTL_STORAGE_MEDIA_REMOVAL, &allowRemoval, sizeof(allowRemoval), nullptr, 0, &bytes, nullptr);
    const bool ejected = DeviceIoControl(volume, IOCTL_STORAGE_EJECT_MEDIA, nullptr, 0, nullptr, 0, &bytes, nullptr) != 0;
    const DWORD ejectCode = ejected ? 0 : GetLastError();
    CloseHandle(volume);

    // The volume is unmounted either way; powerOff() reports whether the drive could eject.
    m_ejectErrors.insert(udi, ejected ? QString() : windowsError(ejectCode));
    done(true, QString());
}

void SolidVolumeBackend::powerOff(const QString &udi, Done done)
{
    const QString error = m_ejectErrors.take(udi);
    done(error.isEmpty(), error.isEmpty() ? QString() : i18n("the Kobo is unmounted but could not be ejected (%1); unplug it", error));
}
#else
void SolidVolumeBackend::unmount(const QString &, Done done)
{
    done(true, QString());
}

void SolidVolumeBackend::powerOff(const QString &, Done done)
{
    done(false, i18n("the Kobo cannot be powered off; unplug it"));
}
#endif

#endif

} // namespace Kobold
