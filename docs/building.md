# Build and test s3g FIZR

[README](../README.md)

## Thor prerequisites

Install Bash, CMake 3.22 or later, JDK 17, `zip`, Android Platform 34,
Android Build Tools 34.0.0, and Android NDK 30.0.16248370. Use
`ANDROID_SDK_ROOT` if your SDK lives outside the standard location for
your operating system. To select another installed NDK, set
`FIZR_NDK_VERSION` to its directory name under the SDK’s `ndk` folder.

## Build an APK

Run these commands from the repository root.

```sh
./scripts/build-apk.sh
./scripts/test-host.sh
```

The APK is written to `build/s3g-fizr.apk`. It targets `arm64-v8a` with a minimum
Android API level of 28. The host tests cover the C++ feedback engine and the Java
patch, scene, clip, and project formats.

Connect the Thor over USB with debugging enabled and approved, then install the
APK.

```sh
adb install -r build/s3g-fizr.apk
```

The build script generates a local signing key in `.debug/` on the first build.
Keep it private and retain it to update APKs signed with it. Save your projects
to Documents before switching to an APK signed with a different key.

## Official release build

Maintainers run `./scripts/build-apk.sh --release` with `FIZR_RELEASE_KEYSTORE` pointing to the private keystore and `FIZR_RELEASE_KEY_PASSWORD` in the environment. The script uses the `fizr-release` alias, verifies the official certificate and writes the signed, versioned APK to `build/`. For personal builds use the default command above.

## Check the panels on Thor

Connect an unlocked Thor over USB. Run the panel test to check both screens, D-pad focus,
slider edits and resets, scene controls, and the return from Control Clip and Setup.
It launches a separate test app with its own project store and removes it when finished.
Pass a folder to keep screenshots of the tested panels.

```sh
./scripts/test-panel-thor.sh
./scripts/test-panel-thor.sh /tmp/fizr-panels
```

## Build the VST3 and CLAP plug-ins

From the repository root, configure the `desktop` project with CMake 3.25 or later, Git and JDK 17 or later. On macOS use the Xcode command line tools. On Windows x64 use Visual Studio 2022 with Desktop development with C++. The first configure fetches the pinned plug-in SDKs.

```sh
cmake -S desktop -B build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build build/desktop --config Release --target desktop_host_test project_audio_test project_exchange_test --parallel
ctest --test-dir build/desktop -C Release --output-on-failure
```

Look in `build/desktop/plugins` for the VST3 and CLAP builds. A multi-configuration generator can add a `Release` subdirectory. See the [plug-in manual](plugin.html#install) for installation and first sound.

## Preview the manual

Run a local static server and open the address it prints.

```sh
python3 -m http.server 8000 --bind 127.0.0.1 --directory docs
```

### Package the plug-ins

Build the Release configuration with both architectures by adding
`-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` to the configure command. Run the tests
above to generate the example project. Then run the following from the repository root.

```sh
python3 scripts/package-fizr-plugin-macos.py build/desktop build/plugin-releases --release
```

This writes a local ZIP and SHA-256 file. The ZIP contains the per-user installer,
both plug-in formats, a playable project, the illustrated manual and the test checklist.

On Windows x64, run the same build and tests, then package the experimental binaries with the manual, fonts, license notices and example project.

```sh
python scripts/package-fizr-plugin-windows.py build/desktop build/plugin-releases
```
