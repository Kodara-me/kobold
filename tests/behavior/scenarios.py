# SPDX-License-Identifier: MIT
"""The scenarios of behavior.py. One whose name ends with _fr runs in French."""

USER = "11111111-1111-4111-8111-111111111111"
VERNE = "kobold/Jules Verne - Le Château des Carpathes.kepub.epub"


def configuration(w):
    w.run("config", "show")
    w.run("config", "set-url", "ftp://komga")
    w.run("config", "set-url", "http://user:secret@komga")
    w.run("config", "set-url", f"HTTP://127.0.0.1:{w.komga.port}/")
    w.run("config", "set-api-key", stdin="wrong\n")
    w.run("config", "set-api-key", stdin="\n")
    w.run("config", "set-api-key", stdin=" test-api-key \n")
    w.run("config", "show")
    w.run("config")
    w.run("config", "bogus")
    w.run("bogus")
    w.run("--bogus")
    w.run("--all", "status")
    w.show_settings()
    w.show_secrets()


def keyring(w):
    w.connect(key=False)
    w.note("no key")
    w.run("library", "libraries")
    w.note("a key stored by 0.2.0")
    w.start_secrets({"komga-api-key": "test-api-key"})
    w.run("library", "libraries")
    w.note("a locked keyring")
    w.start_secrets({"komga-api-key": "test-api-key"}, locked=True)
    w.run("library", "libraries")


def library(w):
    w.connect()
    for arguments in (["libraries"], ["series"], ["series", "naruto"], ["series", "0SVERNE"], ["series", "Nothing"], ["series", "Secret"], ["collections"],
                      ["collection", "Favourites"], ["readlists"], ["readlist", "summer"], ["readlist", "none"], [], ["bogus"]):
        w.run("library", *arguments)
    w.run("library", "series", "--library", "Manga")
    w.run("library", "series", "--library", "Nothing")
    w.komga.series["0SMANUAL"]["metadata"]["title"] = "Naruto"
    w.run("library", "series", "Naruto")


def selection(w):
    w.connect()
    w.kobo()
    w.run("select", "list")
    w.run("select", "search", "naruto")
    w.run("select", "search", "nothing at all")
    w.run("select", "add", "0VERNE001", "0MISSING1")
    w.run("select", "add", "0VERNE001", "0MANUAL01")
    w.run("select", "add", "--series", "Naruto", "--volumes", "10-, 1 ,2-3")
    w.run("select", "add", "--series", "Naruto", "--volumes", "3-1")
    w.run("select", "add", "--collection", "Favourites")
    w.run("select", "add", "--readlist", "Summer")
    w.run("select", "list")
    w.run("select", "search", "naruto")
    w.run("select", "remove", "0MANUAL01", "0MISSING1")
    w.run("select", "remove", "--series", "Naruto")
    w.run("select", "remove", "--series", "Naruto")
    w.run("select", "list")
    w.run("select")
    w.show_file("data/kobold/selections/N00000A000386.json")
    w.show_settings()


def sync(w):
    w.connect()
    w.kobo()
    w.run("select", "add", "0VERNE001", "0VERNE002", "0MANUAL01", quiet=True)
    w.run("select", "add", "--series", "Naruto", "--volumes", "1-2", quiet=True)
    w.run("sync", "--dry-run")
    w.run("sync")
    w.run("sync")
    w.show_kobo()
    w.note("the Kobo imports a book, which gets its series")
    w.imported([(VERNE, "Le Château des Carpathes", "Jules Verne", 0, 0, None, "")])
    w.run("sync")
    w.note("Komga changes a file and a title")
    w.komga.books["0VERNE001"]["fileHash"] = "changed"
    w.komga.books["0VERNE002"]["metadata"]["title"] = "L'Île à hélice"
    w.run("sync", "--dry-run")
    w.run("sync")
    w.run("status")
    w.show_kobo()


def removals(w):
    w.connect()
    w.kobo()
    w.run("select", "add", "0VERNE001", "0VERNE002", "0MANUAL01", "0NARUTO01", quiet=True)
    w.run("sync", quiet=True)
    w.run("select", "remove", "0VERNE001", "0MANUAL01", quiet=True)
    del w.komga.books["0VERNE002"]
    w.run("sync", "--dry-run")
    w.run("sync")
    w.run("sync", "--remove-deselected")
    w.run("sync", "--yes")
    w.show_kobo()
    w.run("sync", "--remove-missing")
    w.run("select", "add", "0MANUAL01")
    w.run("sync")
    w.show_kobo()


def removal_questions(w):
    w.connect()
    w.kobo()
    w.run("select", "add", "0VERNE001", "0VERNE002", "0MANUAL01", quiet=True)
    w.run("sync", quiet=True)
    w.run("select", "remove", "0VERNE001", "0MANUAL01", quiet=True)
    del w.komga.books["0VERNE002"]
    w.run("sync", typed="c\n")
    w.run("sync", typed="x\nk\nr\n\n")
    w.run("select", "add", "0VERNE001", quiet=True)
    w.run("sync")
    w.show_kobo()


def failures(w):
    w.connect()
    w.run("sync")
    root = w.kobo()
    w.run("select", "add", "0VERNE001", "0VERNE002", "0NARUTO01", quiet=True)
    w.komga.files["0VERNE001"] = b"BROKEN"
    (root / "kobold").mkdir()
    (root / "kobold" / "Masashi Kishimoto - Naruto 1.kepub.epub").write_text("a file of the user")
    w.run("sync")
    w.show_kobo()
    w.note("another server")
    w.run("config", "set-url", f"http://localhost:{w.komga.port}", quiet=True)
    w.run("sync")
    w.run("sync", "--force-url-change")
    w.note("a manifest that cannot be read")
    (root / ".kobold" / "manifest.json").write_text("{ broken")
    w.run("sync")
    w.note("without kepubify")
    (w.folder / "bin" / "kepubify").unlink()
    w.run("sync")
    w.run("doctor")
    w.note("without a server")
    w.run("config", "set-url", "http://127.0.0.1:9", quiet=True)
    w.run("select", "search", "x")


def empty_manifest(w):
    w.connect()
    root = w.kobo()
    w.run("select", "add", "0VERNE001", quiet=True)
    w.run("sync", quiet=True)
    (root / ".kobold" / "manifest.json").write_text("")
    w.run("sync")
    w.show_kobo()


def progress(w):
    w.connect()
    w.kobo()
    w.run("select", "add", "0VERNE001", "0VERNE002", "0NARUTO01", "0MANUAL01", quiet=True)
    w.run("sync", quiet=True)
    w.imported([(VERNE, "Le Château des Carpathes", "Jules Verne", 1, 40, "2026-10-16T17:53:01Z", ""),
                ("kobold/Masashi Kishimoto - Naruto 1.kepub.epub", "Naruto 1", "Masashi Kishimoto", 2, 100, "2026-10-17T17:53:01Z", ""),
                ("kobold/Manual - Manual.pdf", "Manual", "", 1, 10, "2026-10-01T00:00:00.000", ""),
                ("Books/Other.epub", "Other", "Somebody", 1, 10, "2026-10-01T00:00:00Z", "")])
    w.komga.books["0MANUAL01"]["readProgress"] = {"page": 50, "completed": False, "readDate": "2026-10-02T00:00:00Z", "lastModified": "2026-10-02T00:00:00Z"}
    w.run("pull-progress", "--dry-run")
    w.run("pull-progress")
    w.run("pull-progress", "--all")
    w.show_requests()


def local_files(w):
    w.connect()
    w.kobo()
    books = w.folder / "books"
    books.mkdir()
    (books / "A Gift.epub").write_bytes(w.komga.files["0VERNE001"])
    (books / "notes.pdf").write_bytes(b"%PDF-1.4 notes")
    (books / "comic.cbz").write_bytes(w.komga.files["0NARUTO01"])
    (books / "text.txt").write_text("no")
    w.run("select", "add-file", "books/A Gift.epub", "books/notes.pdf", "books/comic.cbz", "books/text.txt", "books/none.pdf")
    w.run("select", "add-file", "books/A Gift.epub", "books/notes.pdf", "books/comic.cbz")
    w.run("sync")
    w.run("select", "remove-file", "books/notes.pdf")
    (books / "A Gift.epub").unlink()
    w.run("select", "list")
    w.run("sync", "--dry-run")
    w.run("sync", "--remove-deselected", "--remove-missing")
    w.run("select", "list")


def shelves(w):
    folder = w.folder / "shelf"
    (folder / "Naruto").mkdir(parents=True)
    from fake_komga import archive, comic, epub
    info = "<ComicInfo><Series>Naruto</Series><Number>{0}</Number><Title>Tome {0}</Title><Writer>Masashi Kishimoto</Writer><Manga>YesAndRightToLeft</Manga><Genre>Action, Shōnen</Genre><AgeRating>Teen</AgeRating><Summary>Un &amp; deux</Summary><Year>2002</Year></ComicInfo>"
    for number in (1, 2):
        (folder / "Naruto" / f"Naruto - Tome 0{number}.cbz").write_bytes(archive([("ComicInfo.xml", info.format(number)), ("1.png", b"x")]))
    (folder / "Naruto" / "Naruto v03.cbz").write_bytes(archive([("1.png", b"x")]))
    extra = '    <meta name="calibre:series" content="Voyages"/>\n    <meta name="calibre:series_index" content="4"/>\n    <dc:description>&lt;p&gt;Une île&lt;/p&gt;</dc:description>\n    <dc:date>1895-01-01</dc:date>\n'
    (folder / "ile.epub").write_bytes(epub("L'Île à hélice", "Jules Verne", extra))
    (folder / "Jane Doe - Alone.epub").write_bytes(epub("Alone", "Jane Doe"))
    (folder / "broken.epub").write_bytes(b"not a zip")
    w.kobo()
    w.run("shelf", "list")
    w.run("shelf", "add", "Home", folder)
    alone, broken, island, first, second, third = (w.shelf_book(path) for path in (
        "Jane Doe - Alone.epub", "broken.epub", "ile.epub", "Naruto/Naruto - Tome 01.cbz", "Naruto/Naruto - Tome 02.cbz", "Naruto/Naruto v03.cbz"))
    for arguments in (["list"], ["series"], ["series", "Home"], ["books", "Naruto"], ["show", "Naruto"], ["show", alone], ["show", broken], ["show", island], ["show", first],
                      ["show", second], ["show", third], ["books", "none"], ["bogus"]):
        w.run("shelf", *arguments)
    w.run("shelf", "edit", alone, "--set", "title=Uzumaki", "--set", "ageRating=12", "--set", "number=1.5")
    w.run("shelf", "edit", alone, broken, "--set", "genres=Shōnen, Action")
    w.run("shelf", "edit", alone, "--set", "bogus=1")
    w.run("shelf", "edit", alone, "--set", "ageRating=old")
    w.run("shelf", "show", alone)
    w.run("shelf", "export", "edits.json")
    w.show_file("edits.json")
    w.run("shelf", "edit", alone, "--unset", "title")
    w.run("shelf", "import", "edits.json")
    w.run("shelf", "show", alone)
    (folder / "Naruto" / "Naruto - Tome 02.cbz").unlink()
    w.run("shelf", "scan")
    w.run("select", "add", alone, third)
    w.run("sync")
    w.connect()
    w.run("sync")
    w.show_kobo()
    w.run("select", "remove", third)
    w.run("select", "add", broken)
    w.run("sync")
    w.show_kobo()
    w.run("shelf", "rename", "Home", "House")
    w.run("shelf", "remove", "House")


def kobo_books(w):
    w.connect()
    w.kobo(rows=[("22222222-2222-4222-8222-222222222222", "The Odyssey", "Homer", 1, 37, "2026-10-16T17:53:01Z", USER),
                 ("0KOMGABOOK001", "Lanterns 1", "Jane Doe", 2, 100, "2026-10-17T10:00:00Z", USER),
                 ("Books/Other.epub", "Other", "Somebody", 0, 0, None, "")])
    (w.media / "KOBOeReader" / "Books").mkdir()
    (w.media / "KOBOeReader" / "Books" / "Other.epub").write_text("other")
    other = "file:///mnt/onboard/Books/Other.epub"
    w.run("device", "books")
    w.run("device", "books", "--origin", "store")
    w.run("device", "books", "--origin", "bogus")
    w.run("device", "books", "--search", "lantern")
    w.run("device", "history")
    w.run("device", "hide", other, "0KOMGABOOK001", "--yes")
    w.show_kobo()
    w.run("device", "books", "--hidden")
    w.run("device", "undo", "--yes")
    w.run("device", "mark-read", other, "--yes")
    w.run("device", "mark-unread", "0KOMGABOOK001", "--yes")
    w.run("device", "delete", "22222222-2222-4222-8222-222222222222", "--yes")
    w.run("device", "delete", other, "--yes")
    w.show_kobo()
    w.run("device", "undo", "--yes")
    w.run("device", "history")
    w.run("device", "backups")
    w.run("device", "restore", "none", "--yes")
    w.show_kobo()


def devices(w):
    w.connect()
    w.run("device")
    w.kobo()
    w.run("device")
    w.kobo("Second", "N00000B000390", 390)
    w.run("device")
    w.run("device", "list")
    w.run("device", "rename", "Bedside", "--kobo", "clara 2e")
    w.run("device", "rename", "bedside", "--kobo", "N00000B000390")
    w.run("device", "rename", "a/b", "--kobo", "Bedside")
    w.run("select", "add", "0VERNE001", "--kobo", "Bedside")
    w.run("select", "add", "0NARUTO01", "--kobo", "Libra Colour")
    w.run("select", "add", "0NARUTO01")
    w.run("config", "set-profile", "KoL", "--kobo", "Bedside")
    w.run("config", "set-profile", "bogus", "--kobo", "Bedside")
    w.run("sync", "--all")
    w.run("sync", "--all", "--kobo", "Bedside")
    w.run("device", "eject")
    w.show_kobo("Second")
    w.show_settings()


def kobo_sync(w):
    w.connect()
    w.kobo()
    w.run("select", "add", "0VERNE001", "0MANUAL01", quiet=True)
    w.run("sync", quiet=True)
    w.run("kobo-sync", "status")
    w.run("kobo-sync", "install", "--dry-run")
    w.run("kobo-sync", "install")
    w.run("kobo-sync", "status")
    w.show_file("media/KOBOeReader/.kobo/Kobo/Kobo eReader.conf")
    w.show_secrets()
    w.run("sync")
    w.run("kobo-sync", "set-key", "--create", "--delete-old")
    w.run("kobo-sync", "reset", "--yes")
    w.run("kobo-sync", "sideload-on")
    w.show_file("media/KOBOeReader/.kobo/Kobo/Kobo eReader.conf")
    w.run("kobo-sync", "sideload-off")
    w.run("kobo-sync", "uninstall", "--delete-key")
    w.run("kobo-sync", "status")
    w.show_kobo()
    w.show_settings()
    w.show_secrets()
    w.show_requests()


def parental(w):
    w.connect()
    w.kobo()
    w.run("parental", "status")
    w.run("parental", "enable", typed="1234\n1234\n")
    w.run("parental", "status")
    w.run("select", "add", "0ADULT001")
    w.run("select", "add", "0ADULT001", "--unlock", typed="0000\n")
    w.run("select", "add", "0ADULT001", "--unlock", typed="1234\n")
    w.run("select", "list")
    w.run("library", "series")
    w.run("library", "series", "--unlock", typed="1234\n")
    w.run("sync")
    w.run("parental", "set-age", "10", typed="1234\n")
    w.run("parental", "add-keyword", "aventure", typed="1234\n")
    w.run("parental", "remove-keyword", "hentai", typed="1234\n")
    w.run("library", "series")
    w.run("parental", "disable", typed="1234\n")
    w.show_settings()


def french_fr(w):
    w.run("--help")
    configuration(w)
    w.connect()
    w.run("library", "series")
    w.kobo()
    w.run("select", "add", "--series", "Naruto", "--volumes", "1-2")
    w.run("select", "add", "0VERNE001")
    w.run("select", "list")
    w.run("sync")
    w.run("select", "remove", "0VERNE001")
    w.run("sync")
    w.run("doctor")
    w.run("status")
    w.run("device", "books")


def restore(w):
    w.kobo(rows=[("0KOMGABOOK001", "Lanterns 1", "Jane Doe", 2, 100, "2026-10-17T10:00:00Z", USER)])
    w.run("device", "mark-unread", "0KOMGABOOK001", "--yes", quiet=True)
    backup = next(p for p in (w.folder / "data" / "kobold" / "backups" / "N00000A000386").iterdir() if p.is_dir()).name
    w.run("device", "restore", backup, "--yes")
    w.show_kobo()


ALL = {scenario.__name__: scenario for scenario in (configuration, keyring, library, selection, sync, removals, removal_questions, failures, empty_manifest, progress, local_files,
                                                    shelves, kobo_books, restore, devices, kobo_sync, parental, french_fr)}
