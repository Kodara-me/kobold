#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A Secret Service that keeps its secrets in memory, for a private session bus.

Usage: fake_secrets.py <state file>

It answers the part of org.freedesktop.secrets that libsecret uses, with the "plain" session
only. The state file is read at the start (when it exists) and written after every change, so
that a test can prepare entries and look at the ones a program stored. It refuses to run on
the session bus of the user: KOBOLD_TEST_BUS must hold the address of the bus.
"""

import json
import os
import sys

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

SERVICE = "org.freedesktop.Secret.Service"
COLLECTION = "org.freedesktop.Secret.Collection"
ITEM = "org.freedesktop.Secret.Item"
SESSION = "org.freedesktop.Secret.Session"
PROPERTIES = "org.freedesktop.DBus.Properties"
ROOT = "/org/freedesktop/secrets"
LOGIN = ROOT + "/collection/login"
NO_PROMPT = dbus.ObjectPath("/")


class Item(dbus.service.Object):
    def __init__(self, store, number, label, attributes, secret):
        self.path = f"{LOGIN}/{number}"
        super().__init__(store.bus, self.path)
        self.store, self.label, self.attributes, self.secret = store, label, attributes, secret

    def struct(self, session):
        return dbus.Struct((dbus.ObjectPath(session), dbus.ByteArray(b""), dbus.ByteArray(self.secret.encode()), "text/plain"),
                           signature="oayays")

    def properties(self):
        return {"Locked": dbus.Boolean(self.store.locked), "Label": self.label, "Created": dbus.UInt64(0), "Modified": dbus.UInt64(0),
                "Attributes": dbus.Dictionary(self.attributes, signature="ss")}

    @dbus.service.method(ITEM, out_signature="o")
    def Delete(self):
        self.store.items.remove(self)
        self.remove_from_connection()
        self.store.save()
        return NO_PROMPT

    @dbus.service.method(ITEM, in_signature="o", out_signature="(oayays)")
    def GetSecret(self, session):
        return self.struct(session)

    @dbus.service.method(ITEM, in_signature="(oayays)")
    def SetSecret(self, secret):
        self.secret = bytes(secret[2]).decode()
        self.store.save()

    @dbus.service.method(PROPERTIES, in_signature="ss", out_signature="v")
    def Get(self, _interface, name):
        return self.properties()[name]

    @dbus.service.method(PROPERTIES, in_signature="s", out_signature="a{sv}")
    def GetAll(self, _interface):
        return self.properties()


class Collection(dbus.service.Object):
    def __init__(self, store, path):
        super().__init__(store.bus, path)
        self.store = store

    def properties(self):
        return {"Items": dbus.Array([dbus.ObjectPath(item.path) for item in self.store.items], signature="o"), "Label": "Login",
                "Locked": dbus.Boolean(self.store.locked), "Created": dbus.UInt64(0), "Modified": dbus.UInt64(0)}

    @dbus.service.method(COLLECTION, in_signature="a{ss}", out_signature="ao")
    def SearchItems(self, attributes):
        return dbus.Array([dbus.ObjectPath(item.path) for item in self.store.search(attributes)], signature="o")

    @dbus.service.method(COLLECTION, in_signature="a{sv}(oayays)b", out_signature="oo")
    def CreateItem(self, properties, secret, replace):
        attributes = {str(k): str(v) for k, v in properties.get(ITEM + ".Attributes", {}).items()}
        label = str(properties.get(ITEM + ".Label", ""))
        value = bytes(secret[2]).decode()
        found = [item for item in self.store.items if item.attributes == attributes] if replace else []
        if found:
            item = found[0]
            item.label, item.secret = label, value
        else:
            item = self.store.add(label, attributes, value)
        self.store.save()
        return dbus.ObjectPath(item.path), NO_PROMPT

    @dbus.service.method(PROPERTIES, in_signature="ss", out_signature="v")
    def Get(self, _interface, name):
        return self.properties()[name]

    @dbus.service.method(PROPERTIES, in_signature="s", out_signature="a{sv}")
    def GetAll(self, _interface):
        return self.properties()


class Session(dbus.service.Object):
    @dbus.service.method(SESSION)
    def Close(self):
        pass


class Store(dbus.service.Object):
    def __init__(self, bus, path):
        super().__init__(bus, ROOT)
        self.bus, self.file, self.items, self.number = bus, path, [], 0
        state = {}
        if os.path.exists(path):
            with open(path, encoding="utf-8") as file:
                state = json.load(file)
        self.locked = state.get("locked", False)
        for entry in state.get("items", []):
            self.add(entry["label"], entry["attributes"], entry["secret"])
        # libsecret stores in the default collection through its alias.
        self.collections = [Collection(self, LOGIN), Collection(self, ROOT + "/aliases/default")]
        self.session = Session(bus, ROOT + "/session/s1")

    def add(self, label, attributes, secret):
        self.number += 1
        item = Item(self, self.number, label, dict(attributes), secret)
        self.items.append(item)
        return item

    def search(self, attributes):
        return [item for item in self.items if all(item.attributes.get(str(k)) == str(v) for k, v in attributes.items())]

    def save(self):
        entries = [{"label": i.label, "attributes": i.attributes, "secret": i.secret} for i in self.items]
        with open(self.file, "w", encoding="utf-8") as file:
            json.dump({"locked": self.locked, "items": entries}, file, indent=1, sort_keys=True)

    @dbus.service.method(SERVICE, in_signature="sv", out_signature="vo")
    def OpenSession(self, algorithm, _input):
        if algorithm != "plain":
            raise dbus.exceptions.DBusException("only plain sessions", name="org.freedesktop.DBus.Error.NotSupported")
        return dbus.String("", variant_level=1), dbus.ObjectPath(ROOT + "/session/s1")

    @dbus.service.method(SERVICE, in_signature="a{ss}", out_signature="aoao")
    def SearchItems(self, attributes):
        paths = dbus.Array([dbus.ObjectPath(item.path) for item in self.search(attributes)], signature="o")
        nothing = dbus.Array([], signature="o")
        return (nothing, paths) if self.locked else (paths, nothing)

    @dbus.service.method(SERVICE, in_signature="ao", out_signature="aoo")
    def Unlock(self, objects):
        # A locked store stays locked: the user is taken to have closed the prompt.
        return dbus.Array([] if self.locked else objects, signature="o"), NO_PROMPT

    @dbus.service.method(SERVICE, in_signature="aoo", out_signature="a{o(oayays)}")
    def GetSecrets(self, paths, session):
        if self.locked:
            raise dbus.exceptions.DBusException("the store is locked", name="org.freedesktop.Secret.Error.IsLocked")
        return dbus.Dictionary({dbus.ObjectPath(i.path): i.struct(session) for i in self.items if i.path in paths}, signature="o(oayays)")

    @dbus.service.method(SERVICE, in_signature="s", out_signature="o")
    def ReadAlias(self, _name):
        return dbus.ObjectPath(LOGIN)

    @dbus.service.method(PROPERTIES, in_signature="ss", out_signature="v")
    def Get(self, _interface, _name):
        return dbus.Array([dbus.ObjectPath(LOGIN)], signature="o")

    @dbus.service.method(PROPERTIES, in_signature="s", out_signature="a{sv}")
    def GetAll(self, _interface):
        return {"Collections": dbus.Array([dbus.ObjectPath(LOGIN)], signature="o")}


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: fake_secrets.py <state file>")
    address = os.environ.get("KOBOLD_TEST_BUS")
    if not address:
        sys.exit("fake_secrets.py: KOBOLD_TEST_BUS is not set; refusing to use the session bus")
    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.bus.BusConnection(address)
    store = Store(bus, sys.argv[1])
    name = dbus.service.BusName("org.freedesktop.secrets", bus, do_not_queue=True)
    print("ready", flush=True)
    GLib.MainLoop().run()
    del store, name


if __name__ == "__main__":
    main()
