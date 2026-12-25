#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compares what `kobold` does with what version 0.2.0 did.

Usage: behavior.py <path to kobold> [--record] [--only <scenario>]

Each scenario of scenarios.py runs in a new folder, with a fake Komga server, fake Kobos, fake
kepubify and KCC, and a keyring in memory on a private session bus. Its transcript (commands,
output, exit codes, then the files on the Kobo, the settings and the keyring) is compared with
expected/<scenario>.txt, which --record writes. The expected files come from version 0.2.0.
"""

import argparse
import concurrent.futures
import difflib
import hashlib
import io
import json
import locale
import os
import pathlib
import pty
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

import fake_komga
import scenarios

HERE = pathlib.Path(__file__).resolve().parent
SERIAL = "N00000A000386"

KEPUBIFY = """#!/bin/sh
[ "$1" = --version ] && { echo "kepubify v4.0.4"; exit 0; }
case "$(cat "$3")" in *BROKEN*) echo "cannot parse the book" >&2; exit 1;; esac
cp "$3" "$2"
"""
KCC = """#!/usr/bin/env python3
import os, sys, zipfile
if "--help" in sys.argv:
    print("comic2ebook v10.2.0\\nprofiles: KoC, KoCC, KoL, KoLC, KoE"); sys.exit(0)
options = [a for a in sys.argv[1:-1] if a != sys.argv[sys.argv.index("--output") + 1]]
out = sys.argv[sys.argv.index("--output") + 1]
name = os.path.splitext(os.path.basename(sys.argv[-1]))[0] + ".kepub.epub"
with zipfile.ZipFile(os.path.join(out, name), "w") as file:
    file.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")
    file.writestr(zipfile.ZipInfo("META-INF/container.xml"), '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="content.opf"/></rootfiles></container>')
    file.writestr(zipfile.ZipInfo("content.opf"), '<package xmlns="http://www.idpf.org/2007/opf" version="3.0"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>' + sys.argv[sys.argv.index("--title") + 1] + '</dc:title></metadata></package>')
    file.writestr(zipfile.ZipInfo("options.txt"), " ".join(options))
"""


class World:
    """The computer, the Komga server and the Kobos of one scenario."""

    def __init__(self, kobold, folder, language):
        self.kobold, self.folder, self.lines, self.shelf_books = kobold, folder, [], {}
        self.komga = fake_komga.Komga()
        self.media = folder / "media"
        self.media.mkdir()
        tools = folder / "bin"
        tools.mkdir()
        for name, script in (("kepubify", KEPUBIFY), ("kcc-c2e", KCC), ("7z", "#!/bin/sh\n")):
            (tools / name).write_text(script)
            (tools / name).chmod(0o755)
        (folder / "home").mkdir()
        (folder / "tmp").mkdir()
        self.environment = {
            "PATH": f"{tools}:/usr/bin:/bin", "HOME": str(folder / "home"), "TMPDIR": str(folder / "tmp"),
            "XDG_CONFIG_HOME": str(folder / "config"), "XDG_DATA_HOME": str(folder / "data"), "XDG_CACHE_HOME": str(folder / "cache"),
            "KOBOLD_MEDIA_ROOT": str(self.media), "XDG_CURRENT_DESKTOP": "GNOME", "TZ": "America/Toronto",
            "LANG": "fr_CA.UTF-8" if language == "fr" else "C.UTF-8", "LANGUAGE": language, "QT_LOGGING_RULES": "kobold.*.warning=false",
        }
        self.environment.update({k: os.environ[k] for k in ("LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "ASAN_OPTIONS", "LSAN_OPTIONS", "UBSAN_OPTIONS") if k in os.environ})
        self.secrets_file = folder / "secrets.json"
        self.bus = self.secrets = None
        self.start_secrets({})

    def start_secrets(self, entries, locked=False):
        """A private bus with a keyring holding entries ({key: secret}), stored as version 0.2.0 does."""
        self.stop_secrets()
        items = [{"label": key, "attributes": {"user": key, "server": "kobold", "type": "plaintext", "xdg:schema": "org.qt.keychain"}, "secret": secret}
                 for key, secret in entries.items()]
        self.secrets_file.write_text(json.dumps({"locked": locked, "items": items}))
        self.bus = subprocess.Popen(["dbus-daemon", "--session", "--nofork", "--print-address=1"], stdout=subprocess.PIPE, text=True)
        address = self.bus.stdout.readline().strip()
        self.secrets = subprocess.Popen([sys.executable, str(HERE / "fake_secrets.py"), str(self.secrets_file)], stdout=subprocess.PIPE, text=True,
                                        env={**os.environ, "KOBOLD_TEST_BUS": address})
        if self.secrets.stdout.readline().strip() != "ready":
            raise RuntimeError("the fake keyring did not start")
        self.environment["DBUS_SESSION_BUS_ADDRESS"] = address

    def stop_secrets(self):
        for process in (self.secrets, self.bus):
            if process:
                process.terminate()
                process.wait()
        self.secrets = self.bus = None

    def close(self):
        self.stop_secrets()
        self.komga.close()

    # What a scenario does.

    def connect(self, key=True):
        """Settings that reach the fake server, as after `config set-url` and `config set-api-key`."""
        self.run("config", "set-url", f"http://127.0.0.1:{self.komga.port}", quiet=True)
        if key:
            self.run("config", "set-api-key", stdin=fake_komga.KEY + "\n", quiet=True)

    def kobo(self, name="KOBOeReader", serial=SERIAL, product=386, rows=()):
        """A Kobo with an empty library, or the given (path or id, title, author, status, percent, last read, user) rows."""
        root = self.media / name
        (root / ".kobo" / "Kobo").mkdir(parents=True)
        (root / ".kobo" / "version").write_text(f"{serial},4.1.15,4.38.23828,4.1.15,4.1.15,00000000-0000-0000-0000-000000000{product}\n")
        (root / ".kobo" / "Kobo" / "Kobo eReader.conf").write_text("[OneStoreServices]\napi_endpoint=https://storeapi.kobo.com\n\n[ApplicationPreferences]\nSideloadedMode=false\n")
        database = sqlite3.connect(root / ".kobo" / "KoboReader.sqlite")
        database.executescript("""CREATE TABLE user (UserID TEXT NOT NULL, UserDisplayName TEXT);
            INSERT INTO user VALUES ('11111111-1111-4111-8111-111111111111', 'reader');
            CREATE TABLE content (ContentID TEXT NOT NULL, ContentType TEXT NOT NULL, MimeType TEXT, BookID TEXT, Title TEXT, Attribution TEXT,
                Series TEXT, SeriesNumber TEXT, SeriesID TEXT, SeriesNumberFloat REAL, IsDownloaded BOOL DEFAULT 'true', ReadStatus INTEGER,
                ___PercentRead INTEGER, DateLastRead TEXT, ___ExpirationStatus INT, ___UserID TEXT NOT NULL, ImageId TEXT, PRIMARY KEY (ContentID));""")
        database.close()
        self.imported(rows, name)
        return root

    def imported(self, rows, name="KOBOeReader"):
        """The Kobo's library after it indexed these books."""
        database = sqlite3.connect(self.media / name / ".kobo" / "KoboReader.sqlite")
        for book, title, author, status, percent, last_read, user in rows:
            content = book if "/" not in book else "file:///mnt/onboard/" + book
            database.execute("INSERT INTO content (ContentID, ContentType, Title, Attribution, IsDownloaded, ReadStatus, ___PercentRead, DateLastRead, "
                             "___ExpirationStatus, ___UserID) VALUES (?, '6', ?, ?, 'true', ?, ?, ?, 0, ?)", (content, title, author, status, percent, last_read, user))
        database.commit()
        database.close()

    def run(self, *arguments, stdin="", typed=None, quiet=False):
        """Runs kobold with stdin as its input, or with typed in a terminal."""
        arguments = [str(a) for a in arguments]
        options = {"capture_output": True, "text": True, "env": self.environment, "cwd": self.folder, "timeout": 120}
        if typed is None:
            done = subprocess.run([self.kobold, *arguments], input=stdin, **options)
        else:
            done, stdin = self.run_in_terminal([self.kobold, *arguments], typed, options), typed
        if quiet:
            if done.returncode:
                raise RuntimeError(f"{arguments}: {done.returncode}\n{done.stdout}{done.stderr}")
            return done.stdout
        self.lines.append("$ kobold " + " ".join(arguments) + (f" <<< {stdin!r}" if stdin else ""))
        self.lines += sorted_updates(done.stdout.splitlines())
        # Without the log, meant for the developer.
        self.lines += ["stderr: " + line for line in done.stderr.splitlines() if not re.match(r"kobold\.\w+: ", line)]
        self.lines.append(f"exit code {done.returncode}\n")
        return done.stdout

    @staticmethod
    def run_in_terminal(command, typed, options):
        keyboard, terminal = pty.openpty()
        # Turning the echo off discards what was typed before: each line is typed once kobold waits for it.
        process = subprocess.Popen(command, stdin=terminal, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=options["env"], cwd=options["cwd"])
        output, errors = {}, []

        def read(stream, name):
            output[name] = stream.read()

        def read_prompts():
            data = b""
            lines = typed.splitlines(True)
            while chunk := os.read(process.stderr.fileno(), 4096):
                data += chunk
                # A prompt ends with a space instead of a line break.
                if lines and data.endswith(b" "):
                    time.sleep(0.05)
                    os.write(keyboard, lines.pop(0).encode())
            errors.append(data)

        threads = [threading.Thread(target=read, args=(process.stdout, "out")), threading.Thread(target=read_prompts)]
        for thread in threads:
            thread.start()
        try:
            process.wait(options["timeout"])
        finally:
            process.kill()
            for thread in threads:
                thread.join()
            os.close(keyboard)
            os.close(terminal)
            process.stdout.close()
            process.stderr.close()
        return subprocess.CompletedProcess(command, process.returncode, output["out"].decode(), errors[0].decode())

    def note(self, text):
        self.lines.append(f"# {text}\n")

    # What a scenario shows.

    def show_kobo(self, name="KOBOeReader"):
        root = self.media / name
        self.lines.append(f"files on {name}:")
        for path in sorted(p for p in root.rglob("*") if p.is_file()):
            relative = path.relative_to(root)
            if relative.name.startswith("KoboReader.sqlite"):
                continue
            self.lines.append(f"  {relative}: {describe(path)}")
        manifest = root / ".kobold" / "manifest.json"
        if manifest.exists():
            content = json.loads(manifest.read_text())
            for book in content["books"]:
                # The size of an archive depends on the library that compressed it.
                path = root / book["path"]
                if path.exists() and zipfile.is_zipfile(path) and book["outputSizeBytes"] == path.stat().st_size:
                    book["outputSizeBytes"] = "the size of the file"
            self.lines += ["manifest:", *json.dumps(content, indent=1, sort_keys=True, ensure_ascii=False).splitlines()]
        self.lines.append("library:")
        database = sqlite3.connect(root / ".kobo" / "KoboReader.sqlite")
        for row in database.execute("SELECT ContentID, Title, Series, SeriesNumber, SeriesID, SeriesNumberFloat, IsDownloaded, ReadStatus, ___PercentRead, "
                                    "DateLastRead, ___ExpirationStatus, ___UserID FROM content ORDER BY ContentID"):
            self.lines.append("  " + " | ".join(str(value) for value in row))
        database.close()
        self.lines.append("")

    def show_file(self, path):
        text = pathlib.Path(self.folder / path).read_text()
        if path.endswith(".json"):
            # The spaces of an empty list depend on the JSON library.
            text = json.dumps(json.loads(text), indent=4, ensure_ascii=False)
        self.lines += [f"{path}:", *text.splitlines(), ""]

    def shelf_book(self, path):
        """The id of a book of the first shelf. Books are numbered in the order the folder gives them, so the transcript names them."""
        database = sqlite3.connect(self.folder / "data" / "kobold" / "shelves.sqlite")
        book = "shelf:1:" + str(database.execute("SELECT id FROM books WHERE path = ?", (path,)).fetchone()[0])
        database.close()
        self.shelf_books[book] = f"shelf:1:<{path}>"
        return book

    def show_settings(self):
        """The groups and entries of koboldrc, whatever their order."""
        groups, current = {}, None
        for line in (self.folder / "config" / "koboldrc").read_text().splitlines():
            if line.startswith("["):
                current = groups.setdefault(line, [])
            elif line:
                current.append(line)
        self.lines.append("koboldrc:")
        for group in sorted(groups):
            self.lines += [group, *("  " + entry for entry in sorted(groups[group]))]
        self.lines.append("")

    def show_secrets(self):
        self.lines.append("keyring:")
        for item in sorted(json.loads(self.secrets_file.read_text())["items"], key=lambda i: sorted(i["attributes"].items())):
            self.lines.append(f"  {json.dumps(item['attributes'], sort_keys=True)}: {item['secret']}")
        self.lines.append("")

    def show_requests(self):
        self.lines += ["requests that change Komga:", *("  " + request for request in sorted(self.komga.requests)), ""]

    def transcript(self):
        text = "\n".join(self.lines) + "\n"
        text = text.replace(str(self.folder), "WORK").replace(f"127.0.0.1:{self.komga.port}", "KOMGA").replace(f"localhost:{self.komga.port}", "KOMGA2")
        text = text.replace(self.kobold, "kobold")
        # The day and time of the test, in each of the forms Kobold writes.
        text = re.sub(r"20(?!26-(?:09-01|10-))\d\d-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d+)?Z?", "NOW", text)
        text = re.sub(r"\b20\d{6}-?T?\d{6}(?:-?\d{3})?(?:Z|\b)", "NOW", text)
        text = re.sub(r"\b\d\d \d\d 20\d\d \d\d:\d\d\b", "NOW", text)
        text = re.sub(r"\b\d\d/\d\d/\d\d \d\d:\d\d\b", "NOW", text)
        text = re.sub(r"shelf:1:\d+\b", lambda m: self.shelf_books.get(m[0], m[0]), text)
        text = re.sub(r"shelf:1:o(\d+)\b", lambda m: self.shelf_books.get("shelf:1:" + m[1], m[0]).replace("shelf:1:", "shelf:1:o"), text)
        text = re.sub(r"SQLite \d[.\d]+", "SQLite VERSION", text)
        # How to install a tool depends on the distribution.
        text = re.sub(r"(kepubify not found(?: in PATH;| —)) .*", r"\1 HOW TO INSTALL IT", text)
        # The size of an archive depends on the library that compressed it.
        text = re.sub(r"\(\d+[.,]\d+ (KiB|Kio)\)", r"(N \1)", text)
        # The explanation comes from the JSON library.
        text = re.sub(r"(invalid JSON in .*?) at offset \d+: .*", r"\1", text)
        text = re.sub(r"tmp/kobold[-.\w]*", "tmp/TEMPORARY", text)
        return re.sub(r"[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}", lambda m: m[0] if len(set(m[0])) < 5 else "UUID", text)


def sorted_updates(lines):
    """Progress is sent for several books at once: the order of these lines depends on the network."""
    result, updates = [], []
    for line in lines:
        if re.fullmatch(r"  .*: (?:page \d+|finished)", line):
            updates.append(line)
            continue
        result += sorted(updates) + [line]
        updates = []
    return result + sorted(updates)


def describe(path):
    data = path.read_bytes()
    if not zipfile.is_zipfile(io.BytesIO(data)):
        if path.suffix == ".json":
            return "JSON" if path.name == "manifest.json" else "JSON " + json.dumps(json.loads(data), sort_keys=True)
        return f"{len(data)} bytes, {hashlib.sha256(data).hexdigest()[:12]}"
    # The content of a book, not how the library that wrote it compresses.
    with zipfile.ZipFile(path) as file:
        first = file.infolist()[0]
        entries = [f"{i.filename} {hashlib.sha256(file.read(i)).hexdigest()[:12]}" for i in file.infolist()]
        # KArchive wrote them in no particular order, except the first one.
        entries[1:] = sorted(entries[1:])
        stored = " (first entry stored)" if first.compress_type == zipfile.ZIP_STORED else ""
    return f"archive{stored}: " + ", ".join(entries)


def has_french():
    """The French scenarios need the French locale, which a small installation may not have."""
    # Only the numbers: the rest would change how this program reads text.
    try:
        locale.setlocale(locale.LC_NUMERIC, "fr_CA.UTF-8")
        return locale.localeconv()["decimal_point"] == ","
    except locale.Error:
        return False
    finally:
        locale.setlocale(locale.LC_NUMERIC, "C")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kobold")
    parser.add_argument("--record", action="store_true")
    parser.add_argument("--only")
    options = parser.parse_args()
    kobold = str(pathlib.Path(options.kobold).resolve())

    def play(name):
        folder = pathlib.Path(tempfile.mkdtemp(prefix="kobold-behavior-"))
        world = World(kobold, folder, "fr" if name.endswith("_fr") else "en")
        try:
            scenarios.ALL[name](world)
            return world.transcript()
        finally:
            world.close()
            shutil.rmtree(folder)

    failed = 0
    names = [name for name in scenarios.ALL if options.only in (None, name)]
    if not has_french():
        print("skipped, without the locale fr_CA.UTF-8:", *[name for name in names if name.endswith("_fr")])
        names = [name for name in names if not name.endswith("_fr")]
    with concurrent.futures.ThreadPoolExecutor(min(8, os.cpu_count() or 1)) as pool:
        for name, actual in zip(names, pool.map(play, names)):
            expected = HERE / "expected" / f"{name}.txt"
            if options.record:
                expected.parent.mkdir(exist_ok=True)
                expected.write_text(actual)
                print(f"recorded {name}")
            elif not expected.exists() or expected.read_text() != actual:
                failed += 1
                print(f"FAIL {name}")
                sys.stdout.writelines(difflib.unified_diff((expected.read_text() if expected.exists() else "").splitlines(True), actual.splitlines(True), "expected", "now", n=2))
            else:
                print(f"ok {name}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
