# s3g FIZR

s3g FIZR is an eight-node feedback instrument for the AYN Thor. Use the signed
matrix or animated wire view to patch circuits, Fissure, frequency shifters,
ring modulators, pulse dividers, tuning receivers and spectral memory alongside engines for electrical interference and natural radio. Browse sounds by family and edit the selected node on the upper screen. Patch three insert effects per node in series, or cable between nodes’ effects on the upper screen. Record control gestures, arrange scenes in Hz, and capture a
performance as stereo WAV or video.

[Illustrated manual](https://s3g.github.io/s3g-fizr/) ·
[Manual source](docs/index.html)

Download the APK and optionally donate to support the project on [itch.io](https://s3g-dsp.itch.io/s3g-fizr).

![s3g FIZR on the AYN Thor, with animated feedback wires beside the XY brush.](docs/images/wires.webp)

## Install

FIZR requires Android 9 or later and a 64-bit ARM device. On the Thor, the patch
opens on the upper screen and the controls on the lower screen.

Download the signed APK from the [latest release](https://github.com/s3g/s3g-fizr/releases/latest) and open it on the Thor. The same page includes optional USB file-transfer tools. To build your own APK, follow the [build instructions](docs/building.md).

## Start playing

Press **RUN** or **Start** to seed the network. Set the XY brush and paint the
matrix, or drag from a source to a destination in **WIRES**. **L1** strikes the
selected node and **R1** fractures it. **L2** switches between Meters and your last Grid or Wires surface, and **R2** switches D-pad focus between the matrix and the lower panel.

Tap **RELAY** to play a gap, a forward repeat or a reversed fragment on any node. With **TRAVEL** enabled, tap for one to three hops or hold the trace to keep the trigger traveling through the patch.

For a playable example, open **SCENES → LIBRARY → FACTORY**, add a scene, then recall it and press **RUN**. In **Hollow Exchange**, listen for the pitches that take over when a sustained tone is attenuated in the two-Circuit feedback loop. Open **PATCH → RETURN → RPHAS** and vary **DEPTH** to hear how the return responds to level. The seven [factory scenes](docs/scenes.html#factory) each include an editable Control Clip.

Open **MIX** for the eight strips and **MIX → PAN** to rotate the stereo ring.
**MIX → SENDS** opens eight pairs of multitouch send faders and both returns on the upper screen.
Set delay time in milliseconds under **FX → DELAY**, or choose Room or Plate under **FX → REVERB**.
Pause lets the effects ring out. Panic clears them.
**FX → FILTER** processes the dry mix and effect returns. Each scene has four selectable Control Clips with independent loop lengths. Open **CONTROL CLIP** to choose a slot, record gestures and see how many parameters it controls. Use **SETUP → FILES** to save a
`.fizr` file and **SETUP → RECORD** to record a take. **FILES → WI-FI SHARE** displays the browser address and pairing code. **FILES → USB FINDER** mounts the linked FIZR folder on a Mac with [Mount FIZR.command](scripts/Mount%20FIZR.command).
See [Web transfer](docs/projects.html#web-transfer).

## License

[BSD 3-Clause](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Citation](CITATION.cff)
