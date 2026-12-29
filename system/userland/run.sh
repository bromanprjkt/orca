#!/bin/sh
# Run only the client in the current UserLAnd desktop. Keep the X11 session intact.
set -eu
umask 077

fail() {
    printf 'ORCA UserLAnd — %s\n' "$1" >&2
    exit 1
}

usage='Gunakan ./run, ./run --compact atau ./run --check'
[ "$#" -le 1 ] || fail "$usage"
mode=${1:-}
scale=1
case "$mode" in
    --help) printf '%s\n' "$usage"; exit 0 ;;
    --compact) scale=0.75 ;;
    --check|'') ;;
    *) fail "$usage" ;;
esac

[ "$(id -u)" -ne 0 ] || fail 'Gunakan akun biasa tanpa sudo.'
case "$(uname -m)" in
    aarch64|arm64) ;;
    *) fail 'Pilih sesi Linux ARM64 di UserLAnd.' ;;
esac
case "${DISPLAY:-}" in
    :*|unix:*) ;;
    *) fail 'Buka terminal di desktop VNC UserLAnd dengan DISPLAY lokal.' ;;
esac
case "${DISPLAY#*:}" in
    ''|*[!0-9.]*) fail 'Nomor DISPLAY lokal tidak valid.' ;;
esac
case "${HOME:-}" in
    /storage/*|/sdcard/*|/mnt/*) fail 'Gunakan HOME privat di Linux.' ;;
    /*) ;;
    *) fail 'HOME harus menunjuk ke direktori akun UserLAnd.' ;;
esac
unset CDPATH
home=$(cd -P "$HOME" && pwd -P)
cd -P "$(dirname "$0")"
base=$(pwd -P)
case "$base" in
    *:*|/storage/*|/sdcard/*|/mnt/*) fail 'Gunakan direktori privat di HOME Linux.' ;;
    "$home"/*) ;;
    *) fail 'Ekstrak arsip di HOME Linux.' ;;
esac
sha256sum --quiet --check SHA256SUMS || fail 'Checksum tidak cocok. Ekstrak ulang di direktori baru.'
loader="$base/lib/ld-musl-aarch64.so.1"
[ -x "$loader" ] || fail 'Loader tidak bisa dijalankan. Ekstrak ulang di HOME Linux.'
state="$HOME/.orca-userland"
for folder in "$state" "$state/files" "$state/config" "$state/cache" "$state/run"; do
    [ ! -L "$folder" ] || fail 'Direktori sesi tidak boleh berupa tautan.'
    if [ ! -d "$folder" ]; then mkdir -m 700 "$folder"; fi
    [ "$(stat -c '%u:%a' "$folder")" = "$(id -u):700" ] || fail 'Periksa pemilik dan izin 0700 direktori sesi.'
done

if [ "$mode" = --check ]; then
    set -- --help
else
    set -- --files "$state/files" --database /dev/null
fi
# Do not load the guest distro's Qt plugins or expose any developer switches.
launch() {
    env -i HOME="$HOME" PATH=/usr/bin:/bin LANG=C.UTF-8 \
        DISPLAY="$DISPLAY" XAUTHORITY="${XAUTHORITY:-$HOME/.Xauthority}" \
        XDG_RUNTIME_DIR="$state/run" XDG_CONFIG_HOME="$state/config" XDG_CACHE_HOME="$state/cache" \
        FONTCONFIG_FILE="$base/fonts.conf" ICU_DATA="$base/icu" \
        QT_QPA_PLATFORM=xcb QT_XCB_NO_MITSHM=1 QT_XCB_GL_INTEGRATION=none \
        QT_PLUGIN_PATH="$base/lib/qt6/plugins" QML_IMPORT_PATH="$base/lib/qt6/qml" QT_QUICK_CONTROLS_STYLE=Basic \
        QT_SCALE_FACTOR="$scale" QT_QUICK_BACKEND=software QML_DISABLE_DISK_CACHE=1 QV4_FORCE_INTERPRETER=1 \
        "$loader" --library-path "$base/lib" "$base/bin/orca-shell" "$@"
}
if [ "$mode" = --check ]; then
    launch "$@" >/dev/null || fail 'Periksa sesi X11 dan hak eksekusi di HOME.'
    printf '%s\n' 'ORCA UserLAnd — checksum, loader ARM64 dan koneksi X11 lulus.'
else
    printf '%s\n' 'ORCA UserLAnd — tutup jendela untuk kembali ke desktop.'
    launch "$@"
fi
