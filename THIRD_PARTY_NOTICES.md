# Source and asset notices

s3g FIZR is distributed under the [BSD 3-Clause License](LICENSE).

## IBM Plex Mono

FIZR includes IBM Plex Mono Regular and Medium, and the manual uses Regular.
Copyright © 2017 IBM Corp., with reserved font name “Plex”. The fonts are
distributed under the SIL Open Font License 1.1.
[App font license](assets/fonts/OFL.txt) · [Manual font license](docs/assets/fonts/OFL.txt)

## Android NDK C++ runtime

The APK statically links the Android NDK C++ runtime. Builds with an NDK that
provides `NOTICE.toolchain` include that file in the APK at
`assets/licenses/Android-NDK-NOTICE.toolchain.txt`.
[Android NDK C++ support](https://developer.android.com/ndk/guides/cpp-support)

## Code and manual assets from other s3g projects

The structural failure model and matrix flow functions in `native/s3g` come
from [s3g-dsp](https://github.com/s3g/s3g-dsp). The frequency shifter in
`native/fizr_engine.h` adapts the phase splitter from s3g Feedback Shift in the
same project.

The audio and video capture code, controller overlay, browser file transfer,
and USB forwarding script adapt [s3g TRKR](https://github.com/s3g/s3g-trkr).
The manual stylesheet, image viewer, and Thor drawing also adapt the TRKR manual.

Copyright © 2026 Shawn Greenlee. The derived source and manual assets use the
[BSD 3-Clause License](LICENSE).
