# Kobold — About and Credits Specification

Status: draft, pending validation. The author's GitHub profile is
`https://github.com/jstmichel`.
Extends [SPEC-APP.md](SPEC-APP.md) §11 (About) and [SPEC-I18N.md](SPEC-I18N.md).

## 1. Purpose

Show who made Kobold: names, roles and profile links.

## 2. People

| Kind | Name | Task | Web address |
|---|---|---|---|
| Author | Jonathan St-Michel | Author and maintainer | `https://github.com/jstmichel` |
| Credit | Kira | AI pair programmer: specifications and code | `https://github.com/kira-kodara` |

- Tasks are translated (SPEC-I18N.md); names are not.
- No email address is shown.

## 3. Photo

None since 0.3.0: `AdwAboutDialog` shows names and links, and opening it uses no network.

## 4. Project links

- Homepage: the repository, `https://github.com/Kodara-me/kobold`, in the About dialog and the
  metainfo (with its `bugtracker` and `vcs-browser` links).
- Bug reports: the repository's issues, `https://github.com/Kodara-me/kobold/issues`.
- The metainfo `<developer>` gets the author's name.

## 5. Where it shows

- Main menu → **About Kobold**: version, author, credits, license (MIT), links.
- `kobold --author`: the author and where to report bugs, in the user's language.
- `kobold --license`: the license.

## 6. Acceptance criteria

1. The About dialog lists Jonathan St-Michel with a link that opens
   `https://github.com/jstmichel`; screenshot taken in English and French.
2. The About dialog lists Kira as a credit with its task and GitHub profile.
3. Opening the About dialog makes no network request.
4. The author's email address appears neither in the About dialog nor in `kobold --author`.
5. The About dialog reports bugs to the repository's issues, and its homepage is the
   repository.
6. `kobold --author` lists the author, in French with `LANGUAGE=fr`.
7. `appstreamcli validate` passes on the metainfo.
