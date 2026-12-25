# SPDX-License-Identifier: MIT
"""A Komga server for the behavior tests: a small library whose answers a scenario can change."""

import copy
import io
import json
import threading
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlparse

KEY = "test-api-key"
EPUB, PDF, CBZ = "application/epub+zip", "application/pdf", "application/zip"
DATE = (1980, 1, 1, 0, 0, 0)


def archive(entries):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as file:
        for name, content in entries:
            info = zipfile.ZipInfo(name, DATE)
            # Not compressed: the size would depend on the zlib of the machine.
            info.compress_type = zipfile.ZIP_STORED
            file.writestr(info, content)
    return data.getvalue()


def epub(title, author, extra=""):
    return archive([
        ("mimetype", EPUB),
        ("META-INF/container.xml",
         '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
         '<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>'),
        ("OEBPS/content.opf",
         '<?xml version="1.0" encoding="UTF-8"?>\n<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">\n'
         f'  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">\n    <dc:identifier id="id">{title}</dc:identifier>\n'
         f'    <dc:title>{title}</dc:title>\n    <dc:creator>{author}</dc:creator>\n    <dc:language>en</dc:language>\n{extra}  </metadata>\n'
         '  <manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/></manifest>\n'
         '  <spine><itemref idref="c1"/></spine>\n</package>\n'),
        ("OEBPS/c1.xhtml", f'<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title></head><body><p>{title}</p></body></html>'),
    ])


def comic(title):
    return archive([("ComicInfo.xml", f"<ComicInfo><Title>{title}</Title></ComicInfo>"), ("001.png", b"page 1"), ("002.png", b"page 2")])


# id, series, library, title, number, author, media type
BOOKS = [
    ("0NARUTO01", "0SNARUTO", "0LMANGA", "Naruto 1", 1, "Masashi Kishimoto", CBZ),
    ("0NARUTO02", "0SNARUTO", "0LMANGA", "Naruto 2", 2, "Masashi Kishimoto", CBZ),
    ("0NARUTO10", "0SNARUTO", "0LMANGA", "Naruto 10", 10, "Masashi Kishimoto", CBZ),
    ("0VERNE001", "0SVERNE", "0LNOVEL", "Le Château des Carpathes", 1, "Jules Verne", EPUB),
    ("0VERNE002", "0SVERNE", "0LNOVEL", "L'Île à hélice: une/histoire", 2.5, "Jules Verne", EPUB),
    ("0MANUAL01", "0SMANUAL", "0LNOVEL", "Manual", 1, "", PDF),
    ("0ADULT001", "0SADULT", "0LMANGA", "Secret 1", 1, "Nobody", EPUB),
]
SERIES = [("0SNARUTO", "0LMANGA", "Naruto", "RIGHT_TO_LEFT", None, ["Action"]),
          ("0SVERNE", "0LNOVEL", "Jules Verne", "LEFT_TO_RIGHT", 12, ["Aventure"]),
          ("0SMANUAL", "0LNOVEL", "Manual", "", None, []),
          ("0SADULT", "0LMANGA", "Secret", "RIGHT_TO_LEFT", 18, ["Hentai"])]


class Komga:
    def __init__(self):
        self.requests, self.keys, self.refuse_keys = [], [], False
        self.libraries = [{"id": "0LMANGA", "name": "Manga"}, {"id": "0LNOVEL", "name": "Romans"}]
        self.series = {i: {"id": i, "libraryId": library, "name": title, "booksCount": sum(1 for b in BOOKS if b[1] == i),
                           "metadata": {"title": title, "readingDirection": direction, "ageRating": age, "genres": genres}}
                       for i, library, title, direction, age, genres in SERIES}
        self.collections = [{"id": "0CSHELF", "name": "Favourites", "ordered": True, "seriesIds": ["0SVERNE", "0SNARUTO"]}]
        self.readlists = [{"id": "0RSUMMER", "name": "Summer", "ordered": True, "bookIds": ["0VERNE002", "0NARUTO01"]}]
        self.books, self.files = {}, {}
        for i, series, library, title, number, author, media in BOOKS:
            self.files[i] = epub(title, author) if media == EPUB else comic(title) if media == CBZ else b"%PDF-1.4\n" + title.encode()
            self.books[i] = {"id": i, "seriesId": series, "seriesTitle": self.series[series]["name"], "libraryId": library, "name": title,
                             "url": "/books/" + i, "fileHash": "hash-" + i, "fileLastModified": "2026-09-01T10:00:00Z", "sizeBytes": len(self.files[i]),
                             "media": {"mediaType": media, "status": "READY", "pagesCount": 200, "epubIsKepub": False},
                             "metadata": {"title": title, "number": str(number), "numberSort": number,
                                          "authors": [{"name": author, "role": "writer"}] if author else []},
                             "readProgress": None}

        komga = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *_args):
                pass

            def answer(self, status, payload=None, content_type="application/json"):
                data = payload if isinstance(payload, bytes) else b"" if payload is None else json.dumps(payload).encode()
                self.send_response(status)
                self.send_header("Content-Type", content_type)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

            def handle_request(self):
                length = int(self.headers.get("Content-Length") or 0)
                body = json.loads(self.rfile.read(length) or b"null")
                url = urlparse(self.path)
                komga.answer(self, self.command, unquote(url.path), {k: v[0] for k, v in parse_qs(url.query).items()}, body)

            do_GET = do_POST = do_PATCH = do_DELETE = handle_request

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.server.server_port
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()

    @staticmethod
    def page(items, query):
        size, number = int(query.get("size", 20)), int(query.get("page", 0))
        return {"content": items[number * size:(number + 1) * size], "last": (number + 1) * size >= len(items), "totalElements": len(items)}

    def answer(self, http, method, path, query, body):
        if method != "GET" and not path.endswith("/list"):
            self.requests.append(" ".join([method, path] + [f"{k}={v}" for k, v in sorted(query.items())] + ([json.dumps(body, sort_keys=True)] if body else [])))
        if http.headers.get("X-API-Key") != KEY:
            return http.answer(401, {})
        condition = (body or {}).get("condition") or {}
        wanted = {name: rule["value"] for name, rule in condition.items()}
        parts = path.strip("/").split("/")[2:]
        kind, rest = parts[0], parts[1:]
        if path == "/api/v2/users/me":
            return http.answer(200, {"id": "U1", "email": "reader@example.org", "roles": ["USER", "KOBO_SYNC", "FILE_DOWNLOAD"]})
        if path.startswith("/api/v2/users/me/api-keys"):
            if self.refuse_keys:
                return http.answer(403, {})
            if method == "POST":
                key = {"id": f"K{len(self.requests)}", "comment": body["comment"], "key": f"secret-sync-key-{len(self.requests)}"}
                self.keys.append(key)
                return http.answer(200, key)
            if method == "DELETE":
                self.keys = [key for key in self.keys if key["id"] != parts[-1]]
                return http.answer(204)
            return http.answer(200, [{**key, "key": "******"} for key in self.keys])
        if kind == "libraries":
            return http.answer(200, self.libraries)
        if kind == "genres":
            return http.answer(200, sorted({g for s in self.series.values() for g in s["metadata"]["genres"]}))
        if kind == "syncpoints":
            return http.answer(204)
        if kind in ("series", "books") and rest == ["list"]:
            items = list(getattr(self, kind).values())
            items = [i for i in items if all(i[name] == value for name, value in wanted.items())]
            text = (body or {}).get("fullTextSearch", "").lower()
            return http.answer(200, self.page([i for i in items if text in i["name"].lower()], query))
        if kind in ("collections", "readlists"):
            groups = getattr(self, kind)
            if not rest:
                return http.answer(200, self.page(groups, query))
            group = next((g for g in groups if g["id"] == rest[0]), None)
            if not group:
                return http.answer(404, {})
            if len(rest) == 1:
                return http.answer(200, group)
            members = [self.series[i] for i in group["seriesIds"]] if kind == "collections" else [self.books[i] for i in group["bookIds"]]
            return http.answer(200, self.page(members, query))
        item = getattr(self, kind, {}).get(rest[0]) if kind in ("series", "books") else None
        if not item:
            return http.answer(404, {})
        if len(rest) == 1:
            return http.answer(200, copy.deepcopy(item))
        if rest[1] == "file":
            return http.answer(200, self.files[item["id"]], "application/octet-stream")
        if rest[1] == "read-progress":
            return http.answer(204)
        return http.answer(404, {})
