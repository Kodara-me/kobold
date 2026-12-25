#!/usr/bin/env bash
# Builds the Kobold package from the last commit and installs it, on Fedora and
# Arch Linux (SPEC-INSTALL.md §6).
#
# Usage: scripts/install.sh [--uninstall] [--help]
#
# Run it again after new commits to update. Exit codes: 0 success, 1 failure.

set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

usage() {
    sed -n '2,7s/^# \{0,1\}//p' "$0"
}

if command -v pacman >/dev/null 2>&1; then
    system=arch
elif command -v dnf >/dev/null 2>&1; then
    system=fedora
else
    system=other
fi

installed() {
    if [[ $system == arch ]]; then pacman -Q kobold; else rpm -q kobold; fi
}

case "${1:-}" in
    -h|--help)
        usage
        exit 0
        ;;
    --uninstall)
        if ! installed >/dev/null 2>&1; then
            echo "Kobold is not installed."
            exit 0
        fi
        if [[ $system == arch ]]; then sudo pacman -R kobold; else sudo dnf remove kobold; fi
        echo
        echo "Kobold is uninstalled. Settings, selection and API key are kept (see README.md)."
        exit 0
        ;;
    "")
        ;;
    *)
        echo "error: unknown option: $1" >&2
        usage >&2
        exit 1
        ;;
esac

cd "$repo_root"

if [[ $system == other ]]; then
    echo "error: neither pacman nor dnf was found; see \"Building for development\" in README.md" >&2
    exit 1
fi

# The package is built from the last commit, so uncommitted work would be silently left out.
if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
    echo "warning: you have uncommitted changes; the package is built from the last commit only:"
    git status --short --untracked-files=no | sed 's/^/    /'
    read -r -p "Continue anyway? [y/N] " answer
    [[ "$answer" =~ ^[yY]$ ]] || { echo "Aborted."; exit 1; }
fi

echo "Checking dependencies…"
if ! scripts/check-deps.sh >/dev/null; then
    scripts/check-deps.sh || true
    echo
    echo "error: install the missing dependencies first (scripts/check-deps.sh --install)" >&2
    exit 1
fi

# Builds the RPM in a temporary folder, tests included, and installs it.
install_rpm() {
    local work version snapshot
    work=$(mktemp -d)
    # shellcheck disable=SC2064
    trap "rm -rf '$work'" EXIT
    version=$(sed -n 's/^Version: *//p' packaging/kobold.spec)
    snapshot="r$(git rev-list --count HEAD).$(git rev-parse --short HEAD)"
    git archive --format=tar.gz --prefix="kobold-$version/" -o "$work/kobold-$version.tar.gz" HEAD
    rpmbuild -bb --define "_topdir $work/rpm" --define "_sourcedir $work" --define "snapshot $snapshot" \
        --define "debug_package %{nil}" packaging/kobold.spec || return 1
    sudo dnf install "$work"/rpm/RPMS/*/kobold-"$version"-*.rpm
}

install_arch() {
    local helper
    for helper in paru yay; do
        if command -v "$helper" >/dev/null 2>&1; then
            "$helper" -Bi packaging/
            return
        fi
    done
    (cd packaging && makepkg -si)
}

echo "Building and installing Kobold $(git describe --always --dirty)…"
status=0
if [[ $system == fedora ]]; then
    command -v rpmbuild >/dev/null 2>&1 || { echo "error: install rpmbuild first: sudo dnf install rpm-build" >&2; exit 1; }
    install_rpm || status=$?
else
    install_arch || status=$?
    # makepkg writes the computed version into the PKGBUILD; keep the committed file unchanged.
    git checkout --quiet -- packaging/PKGBUILD 2>/dev/null || true
fi

if [[ $status -ne 0 ]]; then
    echo "error: the build or the installation failed (exit code $status)" >&2
    exit 1
fi

echo
echo "Installed: $(installed)"
echo "Checking the installation:"
kobold doctor || true
