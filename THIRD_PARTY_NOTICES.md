# Source and asset notices

s3g FIZR is distributed under the [BSD 3-Clause License](LICENSE).

## IBM Plex Mono

The Thor app and plug-ins include IBM Plex Mono Regular and Medium. The manual uses Regular.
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
same project. The four node inserts in `native/fizr_node_insert.h` adapt the
Wool, Relay, Phase and Throat processors from its No Input Mixer. The cut clocks,
variable gaps and windowed history splices in `native/fizr_fracture_puck.h`
adapt the cut-up method from s3g Fissure.

The stereo delay in `native/fizr_send_fx.h` ports the delay return from
[s3g ROUT](https://github.com/s3g/s3g-rout). The Room and Plate networks in
`native/fizr_rout_reverb.h` port ROUT’s adaptation of s3g Thru’s reverb.
The [BSD 3-Clause notice](assets/licenses/Thru-Reverb-LICENSE.txt) ships in the APK.

The audio and video capture code, controller overlay, browser file transfer,
and USB forwarding script adapt [s3g TRKR](https://github.com/s3g/s3g-trkr).
The manual stylesheet, image viewer, and Thor drawing also adapt the TRKR manual.

Copyright © 2026 Shawn Greenlee. The derived source and manual assets use the
[BSD 3-Clause License](LICENSE).

## VST3 and CLAP plug-ins

The plug-in build uses the [CLAP SDK](https://github.com/free-audio/clap) and
[clap-wrapper](https://github.com/free-audio/clap-wrapper) to build the CLAP and
self-contained VST3, and [VSTGUI](https://github.com/steinbergmedia/vstgui) to
draw the editor. The VST3 target uses Steinberg’s MIT-licensed
[VST 3.8 SDK](https://github.com/steinbergmedia/vst3sdk).
The plug-in build copies the upstream license files from its pinned dependencies
into the distribution. VST is a trademark of Steinberg Media Technologies GmbH.
