#!/bin/sh
# Takes the screenshots of the README with demo data only: a fake Komga server with public-domain
# books, a fake Kobo, temporary settings and the keychain in memory. Nothing of the user's own
# settings, library, keychain or devices is read.
#
# Usage: scripts/demo/screenshots.sh [build folder] [output folder]
#   defaults: build, docs/screenshots (one sub-folder per language: en, fr)
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${1:-$root/build}
out=${2:-$root/docs/screenshots}
tool="$build/bin/kobold-gui-screenshots"
[ -x "$tool" ] || { echo "error: $tool not found; build first (cmake --build --preset dev)" >&2; exit 1; }

work=$(mktemp -d)
server=""
cleanup() {
    [ -n "$server" ] && kill "$server" 2>/dev/null
    rm -rf "$work"
}
trap cleanup EXIT INT TERM

python3 "$root/scripts/demo/demo-komga.py" 0 "$work/covers" >"$work/server.log" 2>&1 &
server=$!
url=""
for _ in $(seq 50); do
    url=$(sed -n 's/^demo Komga on //p' "$work/server.log")
    [ -n "$url" ] && break
    sleep 0.1
done
[ -n "$url" ] || { echo "error: the demo Komga server did not start" >&2; cat "$work/server.log" >&2; exit 1; }

export XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data"\
    XDG_CACHE_HOME="$work/home/cache" XDG_STATE_HOME="$work/home/state"
export KOBOLD_MEDIA_ROOT="$work/home/media" KOBOLD_KEYCHAIN=memory
# A virtual display, without the session bus: the settings of the user's desktop are not read.
export DBUS_SESSION_BUS_ADDRESS=disabled: GDK_BACKEND=x11 GSK_RENDERER=cairo GTK_A11Y=none
export GSETTINGS_BACKEND=memory ADW_DISABLE_PORTAL=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/kobold/selections" "$KOBOLD_MEDIA_ROOT"
printf '[Komga]\nUrl=%s\n' "$url" >"$XDG_CONFIG_HOME/koboldrc"
python3 "$root/scripts/demo/demo-kobo.py" "$KOBOLD_MEDIA_ROOT/KOBOeReader" "$url"
cat >"$XDG_DATA_HOME/kobold/selections/N00000A000386.json" <<'EOF'
{
  "version": 2,
  "books": ["SFRANK-1", "SPRIDE-1"],
  "series": [{ "id": "SVERNE" }, { "id": "SHOLMES", "volumes": "1-3" }, { "id": "SNEMO" }],
  "collections": [],
  "readlists": [{ "id": "RMYSTERY" }]
}
EOF

# The language comes from LANGUAGE, on top of any locale of the system: gettext ignores LANGUAGE under
# the C locale.
locale=$(locale -a | grep -i 'utf-\?8$' | grep -vi '^C\.\|^POSIX' | sort -r | head -n 1)
[ -n "$locale" ] || { echo "error: no UTF-8 locale of a language is installed" >&2; exit 1; }
# Both at once: each one has its own copy of the settings and of the Kobo.
pids=""
display=290
for language in en fr; do
    mkdir -p "$out/$language"
    cp -r "$work/home" "$work/$language"
    display=$((display + 10))
    XDG_CONFIG_HOME="$work/$language/config" XDG_DATA_HOME="$work/$language/data" \
        XDG_CACHE_HOME="$work/$language/cache" XDG_STATE_HOME="$work/$language/state" \
        KOBOLD_MEDIA_ROOT="$work/$language/media" HOME=/home/reader LANGUAGE=$language LC_ALL="$locale" \
        xvfb-run -a -n "$display" -s "-screen 0 1280x1024x24" "$tool" "$out/$language" "Voyages extraordinaires" &
    pids="$pids $!"
done
status=0
for pid in $pids; do
    wait "$pid" || status=1
done
[ "$status" -eq 0 ] || exit 1
echo "screenshots in $out"
