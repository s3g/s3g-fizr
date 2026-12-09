#!/usr/bin/env bash
set -euo pipefail

destination=${1:-"$HOME/Documents/s3g FIZR"}
remote=${FIZR_ANDROID_DIR:-"/sdcard/Documents/s3g FIZR"}
mkdir -p -- "$destination"
snapshot=$(mktemp -d "$destination/Thor-$(date +%Y%m%d-%H%M%S).XXXXXX")
adb pull "$remote/." "$snapshot/"
if [[ $(uname -s) == Darwin ]]; then open "$snapshot"; fi
printf '%s\n' "$snapshot"
