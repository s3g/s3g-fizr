#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
if [[ $(uname -s) == Darwin ]]; then default_sdk="$HOME/Library/Android/sdk"
else default_sdk="$HOME/Android/Sdk"; fi
sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$default_sdk}}"
tools="$sdk/build-tools/34.0.0"
android="$sdk/platforms/android-34/android.jar"
ndk="$sdk/ndk/${FIZR_NDK_VERSION:-30.0.16248370}"
if [[ ! -x "$tools/aapt2" || ! -f "$android" || ! -f "$ndk/build/cmake/android.toolchain.cmake" ]]; then
    printf 'Android Platform 34, Build Tools 34.0.0 and NDK are needed in %s.\n' "$sdk" >&2
    exit 1
fi

if [[ -z "${JAVA_HOME:-}" && $(uname -s) == Darwin ]]; then
    if jdk=$(/usr/libexec/java_home -v 17 2>/dev/null); then
        export JAVA_HOME="$jdk"
    elif command -v brew >/dev/null && jdk=$(brew --prefix openjdk@17 2>/dev/null); then
        export JAVA_HOME="$jdk/libexec/openjdk.jdk/Contents/Home"
    fi
fi
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi

version=0.6.0
version_code=65
variant=app
case "${1:-}" in
    "") ;;
    --panel-test) variant=panel-test ;;
    --release) variant=release ;;
    *) echo "Usage: $0 [--panel-test|--release]" >&2; exit 2 ;;
esac

build="$root/build"
native="$build/arm64"
cmake -S "$root" -B "$native" -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$native" --parallel

work=$(mktemp -d "$build/apk.XXXXXXXX")
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work/classes" "$work/dex" "$work/lib/arm64-v8a"
cp -R "$root/assets" "$work/assets"
mkdir -p "$work/assets/licenses"
cp "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$work/assets/licenses/"
if [[ -f "$ndk/NOTICE.toolchain" ]]; then
    cp "$ndk/NOTICE.toolchain" "$work/assets/licenses/Android-NDK-NOTICE.toolchain.txt"
fi
manifest="$root/AndroidManifest.xml"
output="$build/s3g-fizr.apk"
sources=("$root"/src/com/s3g/fizr/*.java "$root"/src/com/s3g/finder/*.java)
if [[ $variant == panel-test ]]; then
    sources+=("$root/tests/android/FizrPanelCheck.java")
    manifest="$work/AndroidManifest.xml"
    output="$build/s3g-fizr-panel-test.apk"
    python3 - "$root/AndroidManifest.xml" "$manifest" "${FIZR_PANEL_TEST_SUFFIX:-paneltest}" <<'PYMANIFEST'
import sys
import xml.etree.ElementTree as ET
ns = "http://schemas.android.com/apk/res/android"
ET.register_namespace("android", ns)
key = lambda name: "{%s}%s" % (ns, name)
tree = ET.parse(sys.argv[1])
root = tree.getroot()
production = root.attrib["package"]
import re
if not re.fullmatch(r"[a-z][a-z0-9_]*", sys.argv[3]):
    sys.exit("Invalid panel test package suffix")
package = production + "." + sys.argv[3]
root.set("package", package)
app = root.find("application")
app.set(key("label"), "FIZR panel test")
app.set(key("debuggable"), "true")
for activity in app.findall("activity"):
    name = activity.get(key("name"))
    if name and name.startswith("."):
        activity.set(key("name"), production + name)
ET.SubElement(root, "instrumentation", {key("name"): production + ".FizrPanelCheck", key("targetPackage"): package})
tree.write(sys.argv[2], encoding="utf-8", xml_declaration=True)
PYMANIFEST
fi
javac --release 8 -encoding UTF-8 -classpath "$android" -d "$work/classes" "${sources[@]}"
jar cf "$work/classes.jar" -C "$work/classes" .
"$tools/d8" --min-api 28 --lib "$android" --output "$work/dex" "$work/classes.jar"
"$tools/aapt2" compile --dir "$root/res" -o "$work/resources.zip"
"$tools/aapt2" link -R "$work/resources.zip" --manifest "$manifest" -I "$android" -A "$work/assets" \
    --min-sdk-version 28 --target-sdk-version 34 --version-code "$version_code" --version-name "$version" -o "$work/fizr.apk"
cp "$work/dex/classes.dex" "$work/"
cp "$native/libfizr.so" "$work/lib/arm64-v8a/"
for strip in "$ndk"/toolchains/llvm/prebuilt/*/bin/llvm-strip; do
    if [[ -x "$strip" ]]; then "$strip" --strip-unneeded "$work/lib/arm64-v8a/libfizr.so"; break; fi
done
(cd "$work" && zip -q fizr.apk classes.dex lib/arm64-v8a/libfizr.so)
"$tools/zipalign" -f 4 "$work/fizr.apk" "$work/aligned.apk"

if [[ $variant == release ]]; then
    key=${FIZR_RELEASE_KEYSTORE:?Set FIZR_RELEASE_KEYSTORE to the official keystore}
    : "${FIZR_RELEASE_KEY_PASSWORD:?Set the release keystore password}"
    alias=fizr-release
    password=env:FIZR_RELEASE_KEY_PASSWORD
    output="$build/s3g-fizr-$version.apk"
else
    key="$root/.debug/fizr.keystore"
    alias=fizr-debug
    password=pass:android
    if [[ ! -f "$key" ]]; then
        (umask 077
         mkdir -p "$root/.debug"
         keytool -genkeypair -keystore "$key" -alias "$alias" -storepass android \
            -keypass android -dname "CN=s3g FIZR Local Debug" -keyalg RSA -keysize 2048 -validity 10000)
    fi
fi
"$tools/apksigner" sign --ks "$key" --ks-key-alias "$alias" --ks-pass "$password" \
    --out "$work/s3g-fizr.apk" "$work/aligned.apk"
"$tools/zipalign" -c 4 "$work/s3g-fizr.apk"
certs=$("$tools/apksigner" verify --print-certs "$work/s3g-fizr.apk")
if [[ $variant == release ]] && ! grep -Fxq 'Signer #1 certificate SHA-256 digest: d848de683de7f79d802e220d1075f42354820ec85a40da9c7580b642007549ce' <<< "$certs"; then
    echo 'Release certificate differs from the installed FIZR signing identity.' >&2
    exit 1
fi
mv "$work/s3g-fizr.apk" "$output"
printf 'Built %s\n' "$output"
