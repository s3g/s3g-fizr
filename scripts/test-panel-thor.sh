#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
suffix=${FIZR_PANEL_TEST_SUFFIX:-paneltest}
[[ $suffix =~ ^[a-z][a-z0-9_]*$ ]] || { echo "Invalid panel test package suffix" >&2; exit 2; }
package="com.s3g.fizr.$suffix"
adb=(adb)
if [[ -n ${ANDROID_SERIAL:-} ]]; then adb+=(-s "$ANDROID_SERIAL"); else adb+=(-d); fi
"${adb[@]}" get-state >/dev/null
if "${adb[@]}" shell pm path "$package" | grep -q '^package:'; then
    echo "A FIZR panel test copy is already installed on this device. Remove it before running." >&2
    exit 1
fi
"$root/scripts/build-apk.sh" --panel-test
"${adb[@]}" install --no-streaming "$root/build/s3g-fizr-panel-test.apk"
trap '"${adb[@]}" uninstall "$package" >/dev/null' EXIT
"${adb[@]}" shell input keyevent KEYCODE_WAKEUP
report=$("${adb[@]}" shell am instrument -w "$package/com.s3g.fizr.FizrPanelCheck")
printf '%s\n' "$report"
grep -q '^PASS:' <<< "$report"
if [[ -n ${1:-} ]]; then
    mkdir -p -- "$1"
    for panel in factory-scenes divider scenes setup patch internal-return fracture-relay grid wires wires-mod node sound-browser sound-editor sound-copy node-insert insert-bay insert-chooser grain-insert weave-return sequence clips projects mixer mix-clip-upper mix-clip-lower pan analysis node-meters node-spectrum sends upper-sends delay reverb fx output; do
        "${adb[@]}" exec-out run-as "$package" cat "files/$panel.png" > "$1/$panel.png"
    done
fi
