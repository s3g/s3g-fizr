#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/fizr-tests.XXXXXXXX")
trap 'rm -r -- "$work"' EXIT
if [[ -z "${JAVA_HOME:-}" && $(uname -s) == Darwin ]]; then
    if jdk=$(/usr/libexec/java_home -v 17 2>/dev/null); then
        export JAVA_HOME="$jdk"
    elif command -v brew >/dev/null && jdk=$(brew --prefix openjdk@17 2>/dev/null); then
        export JAVA_HOME="$jdk/libexec/openjdk.jdk/Contents/Home"
    fi
fi
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror "$root/tests/engine_smoke.cpp" -o "$work/engine"
javac --release 8 -d "$work" "$root/src/com/s3g/fizr/FizrState.java" "$root/src/com/s3g/fizr/FizrInsertRandomizer.java" "$root/src/com/s3g/fizr/FizrPatchProfile.java" "$root/src/com/s3g/fizr/FizrNodeSound.java" "$root/src/com/s3g/fizr/FizrScore.java" "$root/src/com/s3g/fizr/FizrClip.java" "$root/src/com/s3g/fizr/FizrClipUndo.java" \
    "$root/src/com/s3g/fizr/FizrProject.java" "$root/src/com/s3g/fizr/FizrSpectrum.java" "$root/src/com/s3g/fizr/FizrStereoScope.java" "$root/src/com/s3g/fizr/FizrFactory.java" "$root/tests/PatchCheck.java"
java -cp "$work" com.s3g.fizr.PatchCheck "$work/factory.txt" "$work/insert-rolls.txt" "$work/profiles.txt"
"$work/engine" "$work/factory.txt" "$work/insert-rolls.txt" "$work/profiles.txt"
