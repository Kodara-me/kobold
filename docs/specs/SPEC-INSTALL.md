# Kobold — Installation Specification (v1)

Status: draft, pending validation.
Companion to [SPEC.md](SPEC.md).

## 1. Purpose

Make sure Kobold can only be built, installed and run when its dependencies are present,
and that a missing dependency is reported with the exact command that fixes it.

Dependencies are checked at four points:

| Point | Mechanism | Section |
|---|---|---|
| Developer setup | `scripts/check-deps.sh` | 4 |
| Build | CMake, through `pkg-config` | 5 |
| Package install | `packaging/kobold.spec`, `packaging/PKGBUILD` | 6 |
| Runtime | `kobold doctor`, and checks before `sync` / `pull-progress` | 7 |

## 2. Supported platforms

- Fedora (reference: Fedora 45, GNOME, Wayland) and Arch Linux with its derivatives.
- Packages come from the distribution: `dnf`, or `pacman` with an AUR helper (`paru`,
  reference; `yay` accepted) for AUR packages. None of them is from Qt or KDE.
- Other distributions are not tested; the CMake checks (section 5) work everywhere. The code
  specific to Linux stays behind the platform layer of `src/core/`. Windows is not supported:
  the application is not built for it, and the command line is unverified there.

## 3. Dependency inventory

The tables below are the single reference. `scripts/check-deps.sh`, the CMake files, the RPM
spec and the PKGBUILDs must stay consistent with them.

### 3.1 Libraries

| Component | Fedora package | Arch package | Min. version | Purpose |
|---|---|---|---|---|
| Boost | `boost-devel` | `boost` (`boost-libs` to run) | 1.86 | Event loop, child processes |
| nlohmann/json | `json-devel` | `nlohmann-json` | 3.11 | JSON |
| libcurl | `libcurl-devel` | `curl` | 8.5 | HTTP |
| SQLite | `sqlite-devel` | `sqlite` | | Kobo database, shelves |
| libarchive | `libarchive-devel` | `libarchive` | 3.7 | EPUB and CBZ |
| libxml2 | `libxml2-devel` | `libxml2` | 2.12 | EPUB and ComicInfo metadata |
| Poppler (C++) | `poppler-cpp-devel` | `poppler` | 22 | PDF information and first page |
| libpng, libjpeg-turbo, libwebp | `libpng-devel`, `libjpeg-turbo-devel`, `libwebp-devel` | `libpng`, `libjpeg-turbo`, `libwebp` | 1.6, 2, 1.2 | Covers |
| GLib | `glib2-devel` | `glib2`, `glib2-devel` | 2.80 | UDisks2 over D-Bus |
| libsecret | `libsecret-devel` | `libsecret` | 0.20 | System keyring |
| GTK 4 | `gtk4-devel` | `gtk4` | 4.20 | Application |
| libadwaita | `libadwaita-devel` | `libadwaita` | 1.8 | Application |

At run time, `udisks2` finds, mounts and ejects the Kobos.

### 3.2 Build and tests

| Component | Fedora package | Arch package |
|---|---|---|
| Compilers with C++20 and C17 | `gcc`, `gcc-c++` | `base-devel` |
| CMake ≥ 3.24, Ninja | `cmake`, `ninja-build` | `cmake`, `ninja` |
| gettext | `gettext` | `gettext` |
| Virtual display, for the tests of the window | `xorg-x11-server-Xvfb` | `xorg-server-xvfb` |
| Fake keyring, for the tests | `dbus-daemon`, `python3-dbus`, `python3-gobject` | `dbus`, `python-dbus`, `python-gobject` |
| `sqlite3` command, for the tests | `sqlite` | `sqlite` |

### 3.3 Tools that Kobold runs

| Tool | Fedora | Arch | Purpose |
|---|---|---|---|
| `kepubify` ≥ 4.0 | not packaged: [official release](https://github.com/pgaskin/kepubify/releases) | `kepubify` (**AUR**) | EPUB → KEPUB |
| Kindle Comic Converter (`kcc-c2e`) | not packaged: [official release](https://github.com/ciromattia/kcc/releases) | `kcc` (AUR) | Optional, CBR and CBZ ([SPEC-COMICS.md](SPEC-COMICS.md)) |
| 7-Zip | `7zip` | `7zip` | Used by KCC to open CBZ and CBR |
| CFFI | | `python-cffi` | Undeclared dependency of a KCC dependency |
| Secret Service provider | `gnome-keyring` | `gnome-keyring` or another one | Holds the keys; checked at run time (section 7) |

- On Fedora, no Kobold script downloads kepubify or KCC: it tells where they are.
- `kepubify-bin` does not declare `provides=(kepubify)` and therefore cannot satisfy the
  dependency; it is not supported.

## 4. Developer setup script

File: `scripts/check-deps.sh` (Bash, runnable from any shell).

1. Reads the packages of section 3 from a single list in the script, and checks them with
   `pacman -Q` or `rpm -q`, and the tools with `command -v`.
2. Prints one line per dependency, `ok`, `missing` or `too old`, with the installed version.
3. If something is missing, prints the exact command (`sudo dnf install …`, `sudo pacman -S
   --needed …`, `paru -S --needed kepubify`), or the address of a tool that Fedora does not
   package.
4. `--install` runs those commands after an explicit `[y/N]` confirmation. Without it, the
   script never calls `sudo`. Without an AUR helper it stops with code 1.
5. `--with-comics` also requires the tools for comics.

Exit codes: `0` all present, `1` something missing or too old (or installation failed), `2`
neither `pacman` nor `dnf` was found. On Fedora, a missing kepubify alone is reported with
code `0`, since Kobold builds and starts without it.

## 5. Build-time checks (CMake)

- Each library is looked up with its minimum version by the directory that uses it, with
  `pkg_check_modules(… REQUIRED)`, or `find_package` for Boost and nlohmann/json.
- `kepubify` is optional: when it is missing, the configuration says so and the test that runs
  it is skipped. So are the tests of the window without `xvfb-run`, and the behavior test
  without the Python modules, each with a warning.
- The core, the services and the controllers are static libraries linked into the
  executables, so no private shared library is installed.

## 6. Packages

- Package name `kobold`, x86_64, license MIT with its text installed.
- **Fedora**: `packaging/kobold.spec`. It requires `udisks2` and recommends `7zip`; kepubify
  and KCC are not in Fedora, so they are not dependencies. The RPM is built on the machine and
  is not published.
- **Arch Linux**: `packaging/PKGBUILD` builds the last commit of the checkout and depends on
  `kepubify`; the comic tools and the Secret Service provider are optional dependencies.
- Both build in release mode and run every test.

`scripts/install.sh` does it on both: dependency check, build of the last commit, installation
with `dnf`, or with the AUR helper or `makepkg`, then `kobold doctor`. `--uninstall` removes
the package.

### 6.1 Installed files

| Path |
|---|
| `/usr/bin/kobold`, `/usr/bin/kobold-gui` |
| `/usr/share/applications/me.kodara.kobold.desktop` |
| `/usr/share/metainfo/me.kodara.kobold.metainfo.xml` |
| `/usr/share/icons/hicolor/scalable/apps/me.kodara.kobold.svg` |
| `/usr/share/icons/hicolor/{32x32,64x64}/places/folder-kobold.svg` |
| `/usr/share/kobold/icons/` (the icons of SPEC-APP.md §12.1) |
| `/usr/share/locale/fr/LC_MESSAGES/kobold.mo` (one per translation, SPEC-I18N.md) |
| `/usr/share/licenses/kobold/LICENSE` |

### 6.2 Uninstall

`sudo dnf remove kobold` or `sudo pacman -R kobold` removes installed files only. User data is kept and documented
in the README:

- `~/.config/koboldrc` (settings)
- `~/.local/share/kobold/` (selection)
- keychain entries `kobold` / `komga-api-key` and `kobold` / `kobo-sync-key/<serial>`
- `~/.local/share/icons/hicolor/scalable/apps/me.kodara.kobold.svg` (icon picked by the
  user, SPEC-APP.md §12.1)
- `.kobold/` and `kobold/` on the Kobo; `api_endpoint` of a Kobo with Komga sync, which
  `kobold kobo-sync uninstall` restores (SPEC-KOBO-SYNC.md §5.4)

### 6.3 Hosting and releases

Decided by the user on 2026-10-17:

- The sources live on **GitHub, `Kodara-me/kobold`** (first `jstmichel/kobold`).
- **GitHub Actions**: every push and pull request builds and runs the tests on Fedora, with
  and without sanitizers, and on Arch Linux; a `v*` tag builds the package from that tag and attaches it, the source tarball
  and `SHA256SUMS` to a draft release, which the user publishes.
- The release package is built from the tag's archive, not from a local checkout; the
  checkout build of §6 stays for development.
- `packaging/release/PKGBUILD` is that package's recipe: its source is the release's
  `kobold-<version>.tar.gz` (made by `git archive` from the tag), its checksum is filled in by
  the workflow (`updpkgsums`), and `check()` runs every test. The workflow
  (`.github/workflows/release.yml`) refuses a tag that does not match `project()`'s version,
  builds in a fresh `archlinux` container with `makepkg --nodeps` (kepubify, an AUR runtime
  dependency, is not needed to build), and attaches the package, the archive, the PKGBUILD
  and `SHA256SUMS` to a **draft** release using `docs/release-notes/<version>.md`.
- To release: tag `v<version>` on `main` and push the tag; check the draft, then publish it.

### 6.4 Install script for releases (`scripts/get-kobold.sh`)

Chosen by the user on 2026-10-19 (issue #3). One command installs the latest release:

```
curl -fsSL https://github.com/Kodara-me/kobold/releases/latest/download/get-kobold.sh | sh
```

- **Where it lives**: `scripts/get-kobold.sh`, attached to every release by the release
  workflow and listed in its `SHA256SUMS`. `releases/latest/download/` always serves the
  latest release's copy. It is distinct from `scripts/install.sh`, which builds the
  development checkout (§6).
- **Shell**: POSIX `sh`, using only `curl`, `sha256sum`, `mktemp`, `pacman`, `vercmp` and
  `sudo`. No GitHub API call: the release's `SHA256SUMS` names the package to download.
- **Steps**:
  1. Refuse to run as root, on a system without `pacman`, or on a machine other than
     `x86_64` (exit 1, with the reason).
  2. Download `SHA256SUMS` of the latest release (or of `--version <tag>`), then the package
     it lists (`kobold-<version>-<rel>-x86_64.pkg.tar.zst`), into a temporary folder removed
     on exit.
  3. Check the package against `SHA256SUMS`; on a mismatch, stop before installing anything
     (exit 1).
  4. Compare with the installed `kobold` (`vercmp`): the same version is reported and the
     script ends (exit 0); a newer installed version (a development build such as
     `0.1.0.r28.ecd9ec9`) needs a confirmation, since pacman sees a downgrade.
  5. Install `kepubify` when missing, with `paru`, else `yay` (`-S --needed kepubify`); with
     neither, print how to install it and exit 1.
  6. `sudo pacman -U` the package, then run `kobold doctor` and print its result (a fresh
     install reports Komga as not configured yet: not an error of the script).
- **Questions** read the terminal (`/dev/tty`), not standard input, which is the script
  itself under `curl … | sh`; `pacman` and the AUR helper read the terminal too. Without a
  terminal, a question needs `--yes`, or the script stops (exit 1).
- **Options**: `--version <tag>` (for example `v0.1.0`), `--yes` (answer yes, pass
  `--noconfirm`), `--dry-run` (download and check, then print the install commands without
  running them), `--help`.
- **Test hook**: `KOBOLD_RELEASES_URL` replaces `https://github.com/Kodara-me/kobold/releases`.

## 7. Runtime checks

### 7.1 `kobold doctor`

Prints one line per check with `ok`, `warning` or `error`, and a fix hint for each
failure:

| Check | Failure level | Hint |
|---|---|---|
| `kepubify` found in `PATH` | error | how to install it on this distribution (section 3.3) |
| `kepubify --version` ≥ 4.0 | error | the same, for an update |
| Secret Service reachable ("not found" counts as reachable) | error | install or unlock a keyring, such as GNOME Keyring |
| Komga URL configured | error | `kobold config set-url <url>` |
| API key stored | error | `kobold config set-api-key` |
| Komga reachable and key accepted (`GET /api/v2/users/me`) | error | check URL, network, key |
| Device detected | warning | plug in the Kobo or pass `--device` |

Exit code: `0` no error (warnings allowed), otherwise the most specific code from
[SPEC.md §12](SPEC.md#12-command-line-interface) (`5` for a missing tool, `2` for
configuration, `4` for Komga).

### 7.2 Before operations

- `kobold sync` runs the `kepubify`, configuration and Komga checks before computing the
  plan; on failure it exits without touching the device.
- `kobold pull-progress` runs the configuration and Komga checks.
- `kobold status` includes a short "Dependencies" section that reuses the same checks.
- The application shows the same checks in **Diagnostics**, and a banner when Komga cannot be
  used; Sync is disabled until it can.

## 8. Acceptance criteria

1. On a system with all dependencies, `scripts/check-deps.sh` prints only `ok` lines and
   exits 0.
2. With `kepubify` removed, `scripts/check-deps.sh` reports it `missing`; on Arch Linux it
   prints `paru -S --needed kepubify` and exits 1, on Fedora it prints the address of the
   official release.
3. `scripts/check-deps.sh` without `--install` never invokes `sudo`.
4. With a library removed, `cmake -B build` fails and names it.
5. With `kepubify` absent, `cmake -B build` succeeds and says so, and `ctest` passes with the
   test that runs it skipped.
6. `scripts/install.sh` builds, runs the tests and installs `kobold` on Fedora and Arch Linux.
7. The installed programs link no Qt or KDE library.
8. After installation, `kobold doctor` with everything configured exits 0.
9. With `kepubify` moved out of `PATH`, `kobold doctor` reports an error with the hint of the
   distribution and exits 5; `kobold sync` exits 5 without writing to the device.
10. With no Secret Service provider running, `kobold doctor` reports the keychain error
    and `kobold config set-api-key` fails without writing the key anywhere.
11. Removing the package leaves `~/.config/koboldrc`, `~/.local/share/kobold/` and the
    keychain entries untouched.
12. No test reads or writes the system keychain: every test runs with `KOBOLD_KEYCHAIN=memory`,
   which keeps keys in the process, or on a private bus with a fake keyring.
13. `get-kobold.sh` with a release whose package matches `SHA256SUMS` runs
    `sudo pacman -U` on that package and then `kobold doctor`.
14. With a corrupted package, `get-kobold.sh` exits 1 and never runs `sudo` or `pacman -U`.
15. `get-kobold.sh --dry-run` downloads and checks, prints the install commands, and runs
    neither `sudo` nor the AUR helper.
16. Without `kepubify`, `get-kobold.sh` installs it with `paru` when present; without any AUR
    helper it exits 1 and prints how to install kepubify.
17. With the same version installed, `get-kobold.sh` says so and exits 0 without installing;
    with a newer installed version and no terminal, it exits 1 unless `--yes` is given.
18. Run as root, `get-kobold.sh` exits 1 before downloading anything.
