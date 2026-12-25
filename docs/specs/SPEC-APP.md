# Kobold — Desktop Application Specification

Status: rewritten for version 0.3.0, when the application moved from Kirigami to GTK 4 and
libadwaita (issue #12). Choices to revisit are marked *(decision)*.
Builds on [SPEC.md](SPEC.md), [SPEC-LIBRARY.md](SPEC-LIBRARY.md),
[SPEC-COMICS.md](SPEC-COMICS.md), [SPEC-SELECTION.md](SPEC-SELECTION.md) and
[SPEC-DEVICES.md](SPEC-DEVICES.md). The application is a front end: every rule of those
specifications applies unchanged.

## 1. Purpose

A desktop application, `kobold-gui`, to browse the Komga library with covers, choose what
goes on each Kobo, sync, send reading progress, and configure Kobold, without the terminal.

## 2. Scope

Library browsing and selection, sync and reading progress, covers, shelves, the books on a
Kobo, settings and diagnostics. Out of scope: automatic sync on connection and notifications
(SPEC.md §16), editing Komga metadata and reading books.

## 3. Architecture

- `src/services/` holds the orchestration that the command line and the application share.
- `src/app/` holds the controllers, in C++, and a C interface over them, `kobold-app.h`: an
  object whose functions queue an action, and signals that tell what changed.
- `src/gui/` is the application, in C with GTK 4 and libadwaita. It displays and asks; every
  rule stays in C++.
- The controllers run on a thread of their own, with their event loop. The interface reads
  immutable copies of their state on the main thread, so no network, file, database or
  conversion work ever blocks the window.

## 4. Window layout

Two columns (`AdwNavigationSplitView`): where to go, and what is there. The window stays
simple: one main action, and nothing said twice *(decision, 2026-12-25)*.

```
┌ [⌕]   Kobold   [☰] ┬                      [ Sync |▾]  – □ × ┐
│ ▯ Clara 2E         │ Clara 2E                      [+] [⏏]  │
│   Connected · 16 … │ Connected · 16 books                   │
│ ▾ Comics           │ Followed                               │
│   series…        ☆ │   series…                          [−] │
│ ▾ Novels           │ Books                                  │
│ ▸ Collections      │   book…                            [−] │
└────────────────────┴────────────────────────────────────────┘
```

- **Sidebar**: the current Kobo, then the library (§5). The window opens on the page of the
  Kobo (§7); a row of the library opens its content (§6) in its place.
- **Sync** is in the header bar of every page. The menu beside it has **Preview Sync**,
  **Sync All Connected Kobos** (with several known Kobos only), **Send Reading Progress** and
  **Preview Reading Progress**.
- **Main menu**, in the sidebar's header bar: **Reload Library**, **Diagnostics**;
  **Preferences**, **Keyboard Shortcuts**, **About Kobold**. The padlock of the parental
  control is in that header bar when that control is on.
- **Width**: up to 620 sp the sidebar and the page are two pages of one stack. Everything
  stays usable from 360 px. The size of the window is kept in
  `$XDG_STATE_HOME/kobold/window.ini`.
- **Current Kobo**: the single connected Kobo; else the Kobo used last (`koboldrc`, group
  `Application`, key `CurrentKobo`); else the first known. Without any known Kobo, its page
  says so and the selection controls are disabled.
- Without an API key or with an unreachable Komga, an `AdwBanner` gives the cause and an
  **Open Preferences…** button.
- **Keyboard**: every control is reached with the keyboard. Shortcuts: Ctrl+S sync, Ctrl+P
  preview, Ctrl+F search, F5 or Ctrl+R reload the library, Ctrl+K look for Kobos,
  Alt+Home the Kobo, Ctrl+, preferences, Ctrl+? shortcuts, Ctrl+W or Ctrl+Q close.

## 5. Library (sidebar)

- The current Kobo first: its name, whether it is connected and how many books are selected, or
  "Needs attention" when its page has a problem to tell.
- A search button shows a field filtering series by name. The library is a list with
  **collapsible sections**: one per Komga library or shelf with its series, then
  **Collections** and **Read Lists**.
- Section headers show the name and the number of items; clicking toggles the section
  (collapsed sections are remembered). While searching, every section is expanded.
- Rows show the cover, the title and the number of books.
- Series rows end with a **Follow** button, a star that is filled when the series is followed
  on the current Kobo, so several series can be followed without opening each one (issue #2):
  - not followed: it follows every volume, present and future; a volume range stays a setting
    of the content;
  - followed (with or without a range): it stops following; the next sync applies the usual
    removal rules;
  - the tooltip and accessible name give the action and the current Kobo; disabled while an
    operation runs or without a current Kobo; adult series are hidden with their row while
    parental control is locked.
  Collections and read lists keep the content's switch only *(decision, 2026-10-19)*.

## 6. Content

- Header: cover, title, details (library, number of books, *Read right to left*), a
  **Follow** switch, and for a followed series a **Volumes** field with an apply button (range
  validated per SPEC-SELECTION.md §4; an invalid range is refused with the reason).
- Books of a series (volume order), of a read list (list order), or of every series of a
  collection, with a check box, the cover, the title, and a subtitle:
  - selected directly: checked; toggling removes it;
  - selected through a followed group: checked and disabled, subtitle *Selected through …*
    unless the switch above already says so;
  - books sync would skip show the reason in the subtitle.

## 7. Current Kobo (page)

- Its name, or a chooser with several known Kobos; its connection state and the number of books
  selected; **Mount** or **Eject**, and **+** to add local files.
- **Followed**, **Books**, **Local Files** and **Kept on the Kobo**, each row with a visible
  button to remove it; clicking a followed series opens it.

## 8. Operations

- **Sync** and **Preview** act on the current Kobo and are enabled when it is connected and
  Komga is ready; **Sync All Connected Kobos** runs each connected Kobo in turn
  (SPEC-DEVICES.md §5). One operation at a time; actions are disabled while one runs.
- A dialog shows each operation, even one that ends at once: its steps and progress, then the
  outcome, the failures, **Eject Now** when the Kobo changed, and in **Details** the lines of
  the command line.
- Closing the window during an operation asks for confirmation.
- The removal questions of a sync come in one dialog (SPEC-UNSYNC.md §3).

## 9. Covers

- Series covers: `GET /api/v1/series/{id}/thumbnail`; book covers:
  `GET /api/v1/books/{id}/thumbnail`, with the API key.
- Loaded when their row comes into view, and decoded away from the main thread.
- Disk cache in `~/.cache/kobold/thumbnails/` *(decision)*: an entry is reused for 7 days,
  then fetched again; settings offer to clear it. A missing cover shows a placeholder icon.

## 10. Preferences

An `AdwPreferencesDialog` with these pages:

- **Komga**: server URL (validated as SPEC.md §3); API key (password field, never displayed
  back; it follows `config set-api-key`: refused key → not stored); status.
- **Kobos**: the known Kobos, eject after a sync, the series on the Kobo, and one page per Kobo: name, model, serial, connected or not;
  the books on the Kobo (SPEC-KOBO-BOOKS.md); backup before each sync; comic profile
  (*Automatic* or a KCC Kobo profile); Komga sync (SPEC-KOBO-SYNC.md); sideload mode.
- **Shelves**: SPEC-SHELF.md.
- **Parental Control**: SPEC-PARENTAL.md.
- **Application**: the icon (§12.1) and the cover cache, with its size and **Clear Cover
  Cache**.

**Diagnostics**, the checks of `kobold doctor` with their hints, is a dialog of the main menu.

### 10.1 Text

Title Case for buttons, actions, menu items, headings and window titles; sentence case for
field labels, subtitles, tooltips, placeholders and status messages. "…" only on actions that
ask for more input.

## 11. About

`AdwAboutDialog`, see [SPEC-ABOUT.md](SPEC-ABOUT.md).

## 12. Look

The libadwaita style as it is, light or dark as the system, with symbolic icons. Colors and
sizes come from the style; the covers bring the rest.

### 12.1 Application icon (added 2026-10-17)

The user picks one of three icons in Preferences → **Application**:

| Id | Name | Picture |
|---|---|---|
| `peek` (default) | Peeking Kobold | a kobold peeking over an e-reader |
| `sync` | Sync | an e-reader with a sync badge |
| `face` | Kobold | a kobold's face holding an e-reader |

- Stored in `koboldrc`, group `Application`, key `Icon`.
- So that the launcher and the task manager show it too, a non-default choice is copied to
  `~/.local/share/icons/hicolor/scalable/apps/me.kodara.kobold.svg`, which takes precedence
  over the installed icon; choosing the default removes that copy. Kobold writes nothing
  else there.
- The desktop may need a moment (or a new session) to show the new launcher icon; the page
  says so.

## 13. Desktop integration

`data/me.kodara.kobold.desktop`, `data/me.kodara.kobold.metainfo.xml` (AppStream) and an
SVG icon (the default of §12.1), installed as listed in SPEC-INSTALL.md §6.1.

## 14. Acceptance criteria

1. `kobold-gui` starts on the page of the Kobo, with the sidebar sections of the reference server and
   their covers, without GTK warnings.
2. The Manga section lists only Naruto and Ranma ½; collapsing it hides them; the search field
   narrows by name and expands every section.
3. With Naruto open, enabling *Follow* with `1-10` updates the current Kobo's selection
   file exactly like `kobold select add --series Naruto --volumes 1-10`; books 1–10 show
   *via series*.
4. Checking a book adds it directly; unchecking removes it; an invalid range is refused.
5. Switching the current Kobo shows that Kobo's selection; the other Kobo's file is
   unchanged.
6. Preview on a connected Kobo shows the same plan as `kobold sync --dry-run`; Sync applies
   it and logs live; failures are listed.
7. Settings: changing the URL, a refused API key not stored, renaming a Kobo, choosing a
   comic profile all match the CLI commands' effects; diagnostics match `kobold doctor`.
8. Covers are cached on disk and reused on the next start.
9. Without an API key, the application explains it and leads to the preferences.
10. The CLI behaves as before (its tests and outputs unchanged) after the move to
    `kobold-services`.
11. At 360 px wide, every page and dialog fits without cutting a control.
12. One click on a series row's **Follow** button follows the series on the current Kobo
    (the page of the Kobo lists it under *Followed*); a second click stops following it; the button
    is reachable with the keyboard and has an accessible name.
13. Closing the window while a sync runs asks first; refusing keeps the sync going.
