#!/usr/bin/env bash
# Checks that what Kobold needs is installed, on Fedora and Arch Linux (SPEC-INSTALL.md §4).
#
# Usage: scripts/check-deps.sh [--with-comics] [--install] [--help]
#
# --with-comics also requires the tools that convert comics (SPEC-COMICS.md §3).
# --install runs the commands it prints, after a confirmation. Tools that the distribution does not
# package are never downloaded: the script tells where to find them.
# Exit codes: 0 all present, 1 missing/too old/installation failed, 2 another distribution.

set -euo pipefail

# Kept in sync with SPEC-INSTALL.md §3: Arch package|Fedora package|minimum version.
# An empty name: nothing to install on that distribution.
DEPENDENCIES=(
    "base-devel|gcc-c++|"
    "|gcc|"
    "cmake|cmake|3.24"
    "ninja|ninja-build|"
    "gettext|gettext|"
    "boost|boost-devel|1.86"
    "nlohmann-json|json-devel|3.11"
    "curl|libcurl-devel|8.5"
    "sqlite|sqlite-devel|"
    "|sqlite|"
    "libarchive|libarchive-devel|3.7"
    "libxml2|libxml2-devel|2.12"
    "poppler|poppler-cpp-devel|22"
    "libpng|libpng-devel|1.6"
    "libjpeg-turbo|libjpeg-turbo-devel|2"
    "libwebp|libwebp-devel|1.2"
    "glib2-devel|glib2-devel|2.80"
    "libsecret|libsecret-devel|0.20"
    "gtk4|gtk4-devel|4.20"
    "libadwaita|libadwaita-devel|1.8"
    "udisks2|udisks2|"
    # For the tests.
    "xorg-server-xvfb|xorg-x11-server-Xvfb|"
    "dbus|dbus-daemon|"
    "python-dbus|python3-dbus|"
    "python-gobject|python3-gobject|"
)

# Outside the official repositories: command|AUR package|minimum version|where to find it.
TOOLS=(
    "kepubify|kepubify|4.0|https://github.com/pgaskin/kepubify/releases"
)
COMIC_TOOLS=(
    "kcc-c2e|kcc|10.0|https://github.com/ciromattia/kcc/releases"
)
# KCC opens every archive with 7z; python-cffi is a dependency that its AUR package forgets.
COMIC_PACKAGES=(
    "7zip|7zip|"
    "python-cffi||"
)

install=0
with_comics=0

usage() {
    sed -n '2,9s/^# \{0,1\}//p' "$0"
}

for argument in "$@"; do
    case "$argument" in
        --install) install=1 ;;
        --with-comics) with_comics=1 ;;
        -h|--help) usage; exit 0 ;;
        *)
            echo "error: unknown option: $argument" >&2
            usage >&2
            exit 1
            ;;
    esac
done

if command -v pacman >/dev/null 2>&1; then
    system=arch
elif command -v dnf >/dev/null 2>&1; then
    system=fedora
else
    echo "error: neither pacman nor dnf was found; the packages are in SPEC-INSTALL.md §3" >&2
    exit 2
fi

# Prints the installed version of a package, without its epoch and release, or nothing.
installed_version() {
    if [[ $system == arch ]]; then
        # base-devel and a few others are provided by another package.
        pacman -Q "$1" 2>/dev/null | awk '{print $2; exit}' | sed 's/^[0-9]*://; s/-[^-]*$//' || true
    else
        rpm -q --qf '%{VERSION}\n' "$1" 2>/dev/null | grep -v 'not installed' | head -n 1 || true
    fi
}

# older <version> <minimum>
older() {
    [[ "$1" != "$2" && "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -n 1)" == "$1" ]]
}

missing_packages=()
missing_tools=()

# report <name> <version> <minimum>: prints the line, and fails when it has to be installed.
report() {
    local status=ok
    if [[ -z "$2" ]]; then
        status=missing
    elif [[ -n "$3" && "$2" != unknown ]] && older "$2" "$3"; then
        status="too old"
    fi
    printf '%-24s %-8s %-16s %s\n' "$1" "$status" "${2:--}" "${3:+>= $3}"
    [[ $status == ok ]]
}

check_packages() {
    local arch fedora minimum package
    for entry in "$@"; do
        IFS='|' read -r arch fedora minimum <<<"$entry"
        package=$([[ $system == arch ]] && echo "$arch" || echo "$fedora")
        [[ -n "$package" ]] || continue
        report "$package" "$(installed_version "$package")" "$minimum" || missing_packages+=("$package")
    done
}

check_tools() {
    local tool package minimum address version
    for entry in "$@"; do
        IFS='|' read -r tool package minimum address <<<"$entry"
        version=""
        if command -v "$tool" >/dev/null 2>&1; then
            version=unknown
            [[ $tool != kepubify ]] || version=$(kepubify --version 2>/dev/null | grep -oE '[0-9]+(\.[0-9]+)+' | head -n 1) || version=unknown
        fi
        report "$tool" "$version" "$minimum" || missing_tools+=("$tool|$package|$address")
    done
}

printf '%-24s %-8s %-16s %s\n' PACKAGE STATUS INSTALLED REQUIRED
check_packages "${DEPENDENCIES[@]}"
packages_failed=${#missing_packages[@]}
check_tools "${TOOLS[@]}"
if [[ $with_comics -eq 1 ]]; then
    check_packages "${COMIC_PACKAGES[@]}"
    check_tools "${COMIC_TOOLS[@]}"
    packages_failed=${#missing_packages[@]}
else
    echo "(--with-comics also checks the tools that convert comics)"
fi

if [[ $packages_failed -eq 0 && ${#missing_tools[@]} -eq 0 ]]; then
    echo
    echo "Everything is installed."
    exit 0
fi

aur_helper=""
if [[ $system == arch ]]; then
    for candidate in paru yay; do
        if command -v "$candidate" >/dev/null 2>&1; then
            aur_helper=$candidate
            break
        fi
    done
fi

commands=()
by_hand=()
if [[ $packages_failed -gt 0 ]]; then
    if [[ $system == arch ]]; then
        commands+=("sudo pacman -S --needed ${missing_packages[*]}")
    else
        commands+=("sudo dnf install ${missing_packages[*]}")
    fi
fi
for entry in "${missing_tools[@]}"; do
    IFS='|' read -r tool package address <<<"$entry"
    if [[ $system == arch ]]; then
        commands+=("${aur_helper:-paru} -S --needed $package")
    else
        by_hand+=("$tool: download it from $address and put it in your PATH")
    fi
done

echo
echo "Missing or too old. To install:"
echo
[[ ${#commands[@]} -eq 0 ]] || printf '    %s\n' "${commands[@]}"
[[ ${#by_hand[@]} -eq 0 ]] || printf '    %s\n' "${by_hand[@]}"

# Without its packages Kobold cannot be built; a tool that Fedora does not have is only needed to convert.
result=1
[[ $packages_failed -gt 0 || $system == arch || $with_comics -eq 1 ]] || result=0

if [[ $install -eq 0 || ${#commands[@]} -eq 0 ]]; then
    exit $result
fi
if [[ $system == arch && ${#missing_tools[@]} -gt 0 && -z "$aur_helper" ]]; then
    echo
    echo "error: no AUR helper (paru or yay) was found; install the AUR packages by hand" >&2
    exit 1
fi

echo
read -r -p "Run these commands now? [y/N] " answer
if [[ ! "$answer" =~ ^[yY]$ ]]; then
    echo "Aborted."
    exit 1
fi
for command in "${commands[@]}"; do
    echo "+ $command"
    # Word splitting is intended: the commands are built from package names only.
    # shellcheck disable=SC2086
    $command || { echo "error: command failed: $command" >&2; exit 1; }
done
[[ ${#by_hand[@]} -eq 0 ]] || { echo; echo "Still to do by hand:"; printf '    %s\n' "${by_hand[@]}"; }
