# s3g FIZR

s3g FIZR is an eight-node feedback instrument for the AYN Thor. Use the signed
matrix or animated wire view to patch circuits, Fissure, frequency shifters, and
ring modulators. Record control gestures, arrange scenes in Hz, and capture a
performance as stereo WAV or video.

[Illustrated manual](https://s3g.github.io/s3g-fizr/) ·
[Manual source](docs/index.html)

![s3g FIZR on the AYN Thor, with animated feedback wires beside the XY brush.](docs/images/wires.webp)

## Install

FIZR requires Android 9 or later and a 64-bit ARM device. On the Thor, the patch
opens on the upper screen and the controls on the lower screen.

For a published build, open the APK under [Releases](https://github.com/s3g/s3g-fizr/releases)
on the Thor. To build your own APK, follow the [build instructions](docs/building.md).

## Start playing

Press **RUN** or **Start** to seed the network. Set the XY brush and paint the
matrix, or drag from a source to a destination in **WIRES**. **L1** strikes the
selected node and **R1** fractures it. **L2** switches between Meters and your last Grid or Wires surface, and **R2** switches D-pad focus between the matrix and the lower panel.

Open **MIX** for the eight strips and **MIX → PAN** to rotate the stereo ring.
**MIX → SENDS** opens eight pairs of multitouch send faders and both returns on the upper screen.
Set delay time in milliseconds under **FX → DELAY**, or choose Room or Plate under **FX → REVERB**.
Pause lets the effects ring out. Panic clears them.
**FX → FILTER** processes the dry mix and effect returns. Store patches and control clips under **SCENES**. Use **SETUP → FILES** to save a
`.fizr` file and **SETUP → RECORD** to record a take. **FILES → WI-FI SHARE** displays the browser address and pairing code. **FILES → USB FINDER** mounts the linked FIZR folder on a Mac with [Mount FIZR.command](scripts/Mount%20FIZR.command).
See [Web transfer](docs/projects.html#web-transfer).

## License

[BSD 3-Clause](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
