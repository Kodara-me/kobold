// SPDX-License-Identifier: MIT

#include "udisks.h"
#include "base/logging.h"

#include <gio/gio.h>

#include <memory>

namespace Kobold::UDisks
{

namespace
{
constexpr const char *Service = "org.freedesktop.UDisks2";
constexpr const char *BlockInterface = "org.freedesktop.UDisks2.Block";
constexpr const char *FilesystemInterface = "org.freedesktop.UDisks2.Filesystem";
constexpr const char *DriveInterface = "org.freedesktop.UDisks2.Drive";
constexpr int ReadTimeoutMs = 5000;

struct Unref {
    void operator()(GVariant *variant) const
    {
        g_variant_unref(variant);
    }
    void operator()(GDBusConnection *connection) const
    {
        g_object_unref(connection);
    }
    void operator()(GError *error) const
    {
        g_error_free(error);
    }
    void operator()(char *text) const
    {
        g_free(text);
    }
};
using Variant = std::unique_ptr<GVariant, Unref>;
using Error = std::unique_ptr<GError, Unref>;
using CText = std::unique_ptr<char, Unref>;

// The answer to a call, or null with an error. Takes a floating parameters.
Variant call(const char *path, const char *interface, const char *method, GVariant *parameters, int timeoutMs, Error *error)
{
    const Variant held(parameters ? g_variant_ref_sink(parameters) : nullptr);
    GError *raw = nullptr;
    const std::unique_ptr<GDBusConnection, Unref> bus(g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &raw));
    GVariant *answer = nullptr;
    if (bus) {
        answer = g_dbus_connection_call_sync(bus.get(), Service, path, interface, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NONE, timeoutMs, nullptr, &raw);
    }
    error->reset(raw);
    return Variant(answer);
}

Outcome outcomeOf(const Variant &answer, const Error &error)
{
    if (answer) {
        return {true, false, {}};
    }
    const CText name(error ? g_dbus_error_get_remote_error(error.get()) : nullptr);
    if (error) {
        g_dbus_error_strip_remote_error(error.get());
    }
    return {false, name && std::string(name.get()) == "org.freedesktop.UDisks2.Error.DeviceBusy", error ? error->message : ""};
}

GVariant *noOptions()
{
    return g_variant_new("(a{sv})", nullptr);
}

// "ay" values end with a zero byte.
std::string pathFrom(GVariant *bytes)
{
    const char *const path = bytes ? g_variant_get_bytestring(bytes) : nullptr;
    return path ? path : "";
}

std::string textOf(GVariant *properties, const char *name)
{
    const char *value = nullptr;
    return g_variant_lookup(properties, name, "&s", &value) && value ? value : "";
}
}

std::vector<Volume> volumesLabelled(const std::string &label)
{
    std::vector<Volume> volumes;
    Error error;
    const Variant answer =
        call("/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, ReadTimeoutMs, &error);
    if (!answer) {
        Log::debug(Log::Category::Device, "UDisks does not answer: %1", outcomeOf(answer, error).error);
        return volumes;
    }
    const Variant objects(g_variant_get_child_value(answer.get(), 0));
    GVariantIter iterator;
    g_variant_iter_init(&iterator, objects.get());
    const char *path = nullptr;
    GVariant *rawInterfaces = nullptr;
    while (g_variant_iter_next(&iterator, "{&o@a{sa{sv}}}", &path, &rawInterfaces)) {
        const Variant interfaces(rawInterfaces);
        const Variant block(g_variant_lookup_value(interfaces.get(), BlockInterface, G_VARIANT_TYPE_VARDICT));
        const Variant filesystem(g_variant_lookup_value(interfaces.get(), FilesystemInterface, G_VARIANT_TYPE_VARDICT));
        if (!block || !filesystem || textOf(block.get(), "IdLabel") != label) {
            continue;
        }
        Volume volume{path, label, textOf(block.get(), "IdUUID"), {}};
        const Variant mountPoints(g_variant_lookup_value(filesystem.get(), "MountPoints", G_VARIANT_TYPE("aay")));
        if (mountPoints && g_variant_n_children(mountPoints.get()) > 0) {
            const Variant first(g_variant_get_child_value(mountPoints.get(), 0));
            volume.mountPoint = pathFrom(first.get());
        }
        volumes.push_back(std::move(volume));
    }
    return volumes;
}

Outcome mount(const std::string &objectPath)
{
    Error error;
    // No limit: the system may ask for a password.
    const Variant answer = call(objectPath.c_str(), FilesystemInterface, "Mount", noOptions(), G_MAXINT, &error);
    return outcomeOf(answer, error);
}

Outcome unmount(const std::string &objectPath)
{
    Error error;
    // No limit: what is not written yet goes to the device first.
    const Variant answer = call(objectPath.c_str(), FilesystemInterface, "Unmount", noOptions(), G_MAXINT, &error);
    return outcomeOf(answer, error);
}

std::string driveOf(const std::string &objectPath)
{
    Error error;
    const Variant answer =
        call(objectPath.c_str(), "org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", BlockInterface, "Drive"), ReadTimeoutMs, &error);
    if (!answer) {
        return {};
    }
    GVariant *raw = nullptr;
    g_variant_get(answer.get(), "(v)", &raw);
    const Variant drive(raw);
    return g_variant_is_of_type(drive.get(), G_VARIANT_TYPE_OBJECT_PATH) ? g_variant_get_string(drive.get(), nullptr) : "";
}

Outcome powerOff(const std::string &drivePath)
{
    Error error;
    const Variant answer = call(drivePath.c_str(), DriveInterface, "PowerOff", noOptions(), 60000, &error);
    return outcomeOf(answer, error);
}

} // namespace Kobold::UDisks
