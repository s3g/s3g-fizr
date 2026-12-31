#!/bin/bash
# Finder installer for the two FIZR macOS instrument bundles.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
root=$(cd -P "$(dirname "$0")" && pwd)
library="$HOME/Library"
format=
dry=0
fail() { printf 'Installation stopped: %s\n' "$*" >&2; exit 1; }
usage() { echo "Install FIZR Plugin.command [--format both|vst3|clap] [--dry-run] [--library /absolute/path]"; }
while [[ $# -gt 0 ]]; do
    case "$1" in
        --format) [[ $# -ge 2 ]] || fail "Missing format"; format=$2; shift 2 ;;
        --library) [[ $# -ge 2 ]] || fail "Missing Library path"; library=$2; shift 2 ;;
        --dry-run) dry=1; shift ;;
        --help) usage; exit 0 ;;
        *) usage; exit 1 ;;
    esac
done
[[ "$library" == /* && "$library" != / && -d "$library" ]] || fail "Choose an existing Library folder"
[[ -f "$root/Package.version" ]] || fail "Extract the complete ZIP before running the installer."
version=$(cat "$root/Package.version")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "Invalid package version"
printf 's3g FIZR plugin %s\n\n' "$version"
if [[ -z "$format" ]]; then
    echo 'Quit your DAW before installing. The verified copies will be cleared for local use.'
    echo '1  VST3 and CLAP    2  VST3 only    3  CLAP only    4  Cancel'
    read -r -p 'Choose [1]: ' choice || exit 1
    case "$choice" in ""|1) format=both ;; 2) format=vst3 ;; 3) format=clap ;; 4) exit 0 ;; *) fail 'Choose 1, 2, 3 or 4' ;; esac
fi
case "$format" in both) formats=(vst3 clap) ;; vst3|clap) formats=("$format") ;; *) fail "Unknown format $format" ;; esac
folder() { case "$1" in vst3) echo VST3 ;; clap) echo CLAP ;; esac; }
target() { echo "$library/Audio/Plug-Ins/$(folder "$1")/s3g FIZR.$1"; }
support="$library/Application Support/s3g FIZR"
backups="$support/Plugin Backups"
check_dir() {
    [[ ! -L "$1" && ( ! -e "$1" || -d "$1" ) ]] || fail "Expected a directory at $1"
}
id_of() { /usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$1/Contents/Info.plist"; }
verify() {
    local bundle=$1 ext=$2 binary="$1/Contents/MacOS/s3g FIZR" expected actual
    [[ -d "$bundle" && -z "$(find "$bundle" -type l -print)" ]] || fail "Incomplete or linked bundle: $bundle"
    [[ -x "$binary" && "$(id_of "$bundle")" == "com.s3g.fizr.$ext" ]] || fail "Wrong bundle: $bundle"
    [[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$bundle/Contents/Info.plist")" == "$version" ]] || fail "Unexpected version in $bundle"
    expected=$(cat "$root/Checksums/$ext.sha256")
    actual=$(shasum -a 256 "$binary" | cut -c1-64)
    [[ "$actual" == "$expected" ]] || fail "Checksum mismatch in $bundle"
    codesign --verify --deep --strict --all-architectures "$bundle" || fail "Bundle signature or resource validation failed"
}
preflight() {
    local ext dest
    for ext in "${formats[@]}"; do
        dest=$(target "$ext")
        check_dir "$(dirname "$dest")"
        check_dir "$dest"
        if [[ -d "$dest" ]]; then
            [[ "$(id_of "$dest")" == "com.s3g.fizr.$ext" ]] || fail "A different product already occupies $dest"
        fi
    done
}
for dir in "$library/Audio" "$library/Audio/Plug-Ins" "$library/Application Support" "$support" "$backups"; do check_dir "$dir"; done
for ext in "${formats[@]}"; do
    verify "$root/Plugins/s3g FIZR.$ext" "$ext"
    printf 'Destination: %s\n' "$(target "$ext")"
done
preflight
if [[ $dry == 1 ]]; then echo 'Preflight passed. No files installed.'; exit 0; fi
mkdir -p "$backups"
lock="$support/.plugin-install-lock"
mkdir "$lock" 2>/dev/null || fail "Another installation owns $lock. If a previous install was interrupted, inspect Plugin Backups before retrying."
stage=
backup=
attempted=()
cleanup() {
    local status=$? ext dest
    trap - EXIT
    trap '' HUP INT TERM
    if [[ $status -ne 0 && ${#attempted[@]} -gt 0 ]]; then
        for ext in "${attempted[@]}"; do
            dest=$(target "$ext")
            # If the staged directory disappeared, our rename installed that exact bundle.
            if [[ ! -d "$stage/s3g FIZR.$ext" && -d "$dest" ]]; then
                mv "$dest" "$stage/s3g FIZR.$ext" || echo "Inspect $dest before retrying" >&2
            fi
            if [[ -n "$backup" && -d "$backup/s3g FIZR.$ext" && ! -e "$dest" ]]; then
                mv "$backup/s3g FIZR.$ext" "$dest" || echo "Restore your original from $backup" >&2
            fi
        done
    fi
    if [[ -n "$stage" ]]; then rm -rf "$stage"; fi
    rmdir "$lock"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
preflight
stage=$(mktemp -d "$support/.plugin-staging.XXXXXXXX")
for ext in "${formats[@]}"; do
    name="s3g FIZR.$ext"
    ditto "$root/Plugins/$name" "$stage/$name"
    verify "$stage/$name" "$ext"
    # Only the newly staged, validated FIZR bundle is approved for local use.
    xattr -dr com.apple.quarantine "$stage/$name"
    verify "$stage/$name" "$ext"
    dest=$(target "$ext")
    mkdir -p "$(dirname "$dest")"
    [[ "$(stat -f %d "$(dirname "$dest")")" == "$(stat -f %d "$stage")" ]] || fail "Destination must share the Library volume"
done
for ext in "${formats[@]}"; do
    name="s3g FIZR.$ext"
    dest=$(target "$ext")
    if [[ -d "$dest" && -z "$backup" ]]; then
        backup=$(mktemp -d "$backups/$(date +%Y%m%d-%H%M%S).XXXXXXXX")
        printf 'Previous bundles: %s\n' "$backup"
    fi
    attempted+=("$ext")
    if [[ -d "$dest" ]]; then mv "$dest" "$backup/$name"; fi
    mv "$stage/$name" "$dest"
    verify "$dest" "$ext"
done
echo 'Installed. Open your DAW, rescan instruments, and insert s3g FIZR on a stereo track.'
