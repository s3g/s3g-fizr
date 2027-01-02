# s3g FIZR

Patch eight sound generators into one another. Strike a node and listen as the
feedback builds, breaks up and settles into a new tone. FIZR is a stereo feedback
instrument for the **AYN Thor** and a **VST3 and CLAP plugin** for DAWs.

[Illustrated manual](https://s3g.github.io/s3g-fizr/) ·
[Plugin 0.2.1](https://github.com/s3g/s3g-fizr/releases/tag/plugin-v0.2.1) ·
[Thor APK 0.6.0](https://github.com/s3g/s3g-fizr/releases/tag/v0.6.0) ·
[Project exchange](https://s3g.github.io/s3g-fizr/projects.html#exchange)

![FIZR plugin showing signal paths between eight nodes in Wires and the Patch controls on the right](docs/images/desktop-wires.webp)

## Play the network

1. Open **Scenes → Library → Factory**. Add **Hollow Exchange**, recall it and press **Run**. Select node 1 and press **Strike**. Listen for a new pitch as the return attenuates a sustained tone.
2. Open **Wires** and drag from a source to a destination. Switch to **Grid** to paint the same connections with the XY brush. Try **Patch → Return → RPHAS → Depth** to change the response to level.
3. Open **Nodes** to choose a sound. Try a circuit, frequency shifter, ring modulator, radio receiver or spectral memory. The [insert patchbay](https://s3g.github.io/s3g-fizr/nodes.html#inserts) has three slots per node. Patch effects in series or cable across nodes.
4. In **Relay**, play a gap, repeat or reversed fragment. With **Travel** enabled, tap for one to three hops or hold a trace to keep the trigger moving.

Open **Mix → Pan** to rotate the stereo ring and **Mix → Sends** to feed the delay
and reverb. **Pause** lets the tails decay. **Panic** clears them.

Each of the seven [factory scenes](https://s3g.github.io/s3g-fizr/scenes.html#factory)
includes an editable Control Clip. Choose one of four clips per scene, record a
gesture and layer another on the next pass. Arrange scenes in a sequence with
a rate in Hz and a fade for each step.

## FIZR plugin

[Download VST3 and CLAP](https://github.com/s3g/s3g-fizr/releases/tag/plugin-v0.2.1)
for macOS 11 or later on Apple silicon or Intel, or try the **experimental Windows x64**
build. The Mac package includes a per-user installer.

- Insert FIZR as a stereo instrument. The plugin opens on **Hollow Exchange**. Press **Run** or start the DAW. MIDI notes 36–43 strike nodes 1–8.
- On a compatible touchscreen, patch several wires, paint the grid or move multiple faders together. Your DAW must forward direct touch to the editor.
- Each instance has its own patch, clips, scenes and transport. Use **Setup → Save As** to take an editable `.fizr` project to Thor. Record a Control Clip for gestures you want to travel with the project.
- The [plugin guide](https://s3g.github.io/s3g-fizr/plugin.html) covers installation, MIDI, transport and automation.
- Press **K** for [keyboard navigation](https://s3g.github.io/s3g-fizr/plugin.html#keys) and **D** for [DAW settings](https://s3g.github.io/s3g-fizr/plugin.html#daw). Queue scenes and clips on the beat or bar, recall scenes by MIDI, sync clip lengths, automate eight macros and record stereo effects returns.
- Choose [FX → Output → Main + Nodes](https://s3g.github.io/s3g-fizr/plugin.html#outputs) to keep the stereo mix on 1–2 and send nodes 1–8 to mono channels 3–10. Open [Setup → Settings](https://s3g.github.io/s3g-fizr/plugin.html#performance) to check audio performance.

## FIZR on Thor

[Download the signed APK and optional USB tools](https://github.com/s3g/s3g-fizr/releases/tag/v0.6.0)
or download the APK and optionally donate on [itch.io](https://s3g-dsp.itch.io/s3g-fizr).
The app requires Android 9 or later and a 64-bit ARM device.

<img src="docs/images/wires.webp" width="560" alt="FIZR on Thor with animated feedback wires and the XY brush">

On Thor, the patch opens on the upper screen and the controls on the lower screen.
**L1** strikes the selected node. **R1** fractures it. **L2** switches between
Meters and the last Grid or Wires view. **R2** switches D-pad focus between
the matrix and lower panel.

Use **Setup → Files** for projects and **Setup → Record** for audio and video.
[Wi-Fi Share](https://s3g.github.io/s3g-fizr/projects.html#web-transfer) displays a browser address
and pairing code. **USB Finder** mounts the linked FIZR folder on a Mac with
[Mount FIZR.command](scripts/Mount%20FIZR.command).

## Source and credits

[Build the Thor app](docs/building.md) · [Build and test the plugin](desktop/README.md#build-and-check) ·
[BSD 3-Clause](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Citation](CITATION.cff)
