# s3g FIZR plugin

[Illustrated plugin manual](https://s3g.github.io/s3g-fizr/plugin.html) · [Project exchange](https://s3g.github.io/s3g-fizr/projects.html#exchange) · [Build and check](#build-and-check)

FIZR is an eight-node stereo feedback instrument. The VST3 and CLAP use the
Thor audio engine. The left side of the resizable editor is Thor’s upper
performance screen. The right side is its touch panel. The two can be used
independently, including while a Control Clip plays.

## Editor and performance

The editor opens at 1317 × 450. Drag a corner to resize both screens together. The performance screen on the left keeps Thor’s 16:9 proportions and the control panel on the right keeps its 31:27 proportions. To compare ROUT and FIZR at the same text size, set their windows to the same height.

Open **Setup → Settings → Helper Text** to show or hide gesture and keyboard hints. Hints start on. VST3 and CLAP share the setting for your user account across projects. Control labels, recording status and patch warnings stay visible.

**Setup → Settings** also shows peak audio processing time in microseconds, the count of callbacks that exceeded the time available for their block, and any overflows of the outgoing gesture queue. **Reset Counters** clears the measurements for this instance. A callback over budget can indicate a risk of glitches. The count does not measure dropouts at the audio interface.

FIZR processes audio directly, with zero added buffering. Simultaneous host automation points are applied as a group. Points at different sample positions remain separate. Project saving uses a snapshot so audio processing can continue during export.

## Direct touch in CLAP and VST3

- In **Wires**, drag from two sources at once. Lift each finger over its destination to connect or disconnect that route. A cancelled drag leaves its cable unchanged.
- In **Grid**, paint with multiple fingers or adjust the XY brush while painting. A pen that reports pressure scales the signed brush gain. Fingers apply the selected gain.
- In **Relay**, hold several rows and slide between them. Releasing a row leaves the other fingers and Shift latches active.
- In **Mix** or **Sends**, move separate faders at once. The first finger on a parameter owns it until release. During Control Clip recording, overlapping gestures share an undo step.

Lift before changing pages. The insert bay and the pan ring each accept one drag at a time. The editor tracks up to ten direct contacts per instance with AppKit on macOS 27 and Windows pointer input. The host must forward direct touch to the embedded editor. A trackpad or a host that sends only mouse events retains mouse operation. Physical touchscreen and pen behavior in DAWs still needs verification.

## Keyboard and DAW controls

Click inside the editor and press **K** for the key list. **M** opens Mixer, **S** Sends, **I** Inserts, **F** FX, **B** Browse, **E** Edit, **L** Scenes, **C** Control Clip and **U** Setup. Use **1–4** for Grid, Wires, Meters and Relay.

Press **D** for **Setup → Settings → DAW**. Enable MIDI Program Change on channel 1 to recall scenes by slot number. Empty slots are skipped. Program 0 recalls the first scene. Choose immediate, quarter-note or bar launches, reset the scene sequence and Control Clip on host Play, or fit Control Clips to 1, 2, 4, 8 or 16 beats. The defaults preserve immediate launches, resume and stored clip durations.

Click a label under **Macro 1–8** to assign a target, then move or automate the macro. **FX Outs** adds Delay on 11–12 and Reverb on 13–14, independently of node outputs. The complete mix stays on 1–2. The DAW session stores these choices per instance.

## Individual node outputs

Under **FX → Output → DAW Outputs**, choose **Main Only** (default) or **Main + Nodes**.
Stereo Out always carries the final mix on 1–2. The second option also sends
nodes 1–8 to mono channels 3–10. These follow node inserts, Relay, faders,
mute, solo and scene fades before pan and shared processing. Main gain and the
limiter affect only Stereo Out. Monitor one route at a time to avoid doubling.

Both formats advertise a fixed layout with optional auxiliary buses. Enable
the buses you want in the host. Each DAW instance recalls its own setting.
Older sessions open in Main Only. Loading a Thor project leaves routing in place.

## Move a project between Thor and your DAW

1. On Thor, use **Setup → Files → Save As** or **Save Current**. Copy the resulting `.fizr` file to your computer.
2. In the plugin, open **Setup → Load Project**. Press **Run** or start the DAW transport. MIDI notes **36–43** strike nodes 1–8.
3. After editing a sound or mix, press **Scenes → Update** to store those settings in the named scene. **Save As** stores the current working sound and the scene’s four clips in a new slot. **Duplicate** copies the stored scene and its clips. In **Library**, select a scene to recall, rename or delete it. **Factory** adds individual scenes or the whole collection.
4. Choose **Scenes → Sequence** to arrange up to 16 steps. **Add Scene** appends a step. Click a scene name to reassign it, drag its fade, or use the row arrows to move it. **Step Rate** sets the speed. The selected row and the playing step are shown separately. **Recall Fade** controls manual scene changes.
5. Use **Setup → Save As** in the plugin to write a portable project, or **Save Current** to update the file last opened or saved. Copy it into Thor’s linked **Projects** folder or upload it through Thor’s **Wi-Fi Share**, then choose **Setup → Files → Load Project** on Thor.

The file keeps the current working patch, named scenes, inserts and cables, all four Control Clips per scene, the selected clip in each scene, and sequence rate, order and fades. Sound, mix and insert edits stay in the working patch until **Update**. During sequence playback, **Update** and **Save As** capture the sounding step. Turning a sound parameter by hand takes that patch into Live. Main output can be adjusted while the sequence continues. DAW parameter automation follows the host timeline and does not take over the sequence. Route Fade is a device preference on Thor and is saved with the DAW session in the plugin.

Saving your DAW session embeds the project. Plugin 0.2.1 opens sessions from versions 0.1.0–0.2.0. After reopening a DAW session, the first portable save asks for a filename.

## Patch, inserts and Control Clips

- **Patch → Routes** edits Brush and Route gain and modulation. **Route Fade**
  sets how long gain connections take to fade in or out (0–1,000 ms, default
  80 ms). **RND** offers Thor’s three speed profiles and **Routes + Nodes**.
- **Patch → Structure** selects Islands, Pairs, Hub or Clusters. Pick the
  central node for Hub, set Amount and click **Apply**. **Undo** preserves routes
  you have edited since applying the structure.
- **Patch → Return** sends individual nodes through an internal processor and
  feeds the result into the selected return node. Select **Dry**, **Wool**,
  **Relay**, **Phase**, **Throat**, **Rphas** or **Weave** to see its controls.
  **Mix → Sends** opens the paired delay and reverb faders for all eight nodes,
  with both effect returns in the ninth strip.
- **Nodes → Insert** opens the patchbay. Click a slot to edit its processor or
  click **Change** to choose an effect. Tap a source jack and then a destination, or drag between the two to connect them. Select the destination for **Add**, **Replace**,
  **Cable Level** or **Unpatch**. The bay supports three serial effects per node,
  copy slot, copy row, swap and randomized patches. A muted loop is flagged on
  its jack. Set its cable level to zero to rearm it.
- **Control Clip** opens four clips per scene. Pick a clip, set its length and
  click **Record** to start from clip time zero. Move an editor control, strike a node or play Relay.
  **Stop Rec** finishes the take. You can reopen **Control Clip** while recording
  to see the playhead or undo successive gestures, including their starting values. Finish recording to switch clips or rewind. While editing other pages, the pink **Stop Rec** button ends the take in place. **Back to Clip** opens the clip controls and keeps recording. Release a fader and its gesture plays on the next loop while recording stays armed. You can record another control over it. When automation moves a value away from its stored setting, the value turns mint and shows its base. It returns to the normal text color when the two match. Changing clips preserves the running scene sequence. **Clip Off**
  silences the automation and retains the take. **Clear Clip** clears that
  variant after confirmation. Main output level is outside clip automation.
  Control Clips capture editor gestures. Your DAW can separately automate the
  plugin’s parameters on its own timeline.

Selecting an empty scene slot and pressing **Save** stores the working sound with four empty Control Clips. **Save As** and **Duplicate** from an occupied scene carry its clips. On the Control Clip page, **Edit Controls** returns to the last editable panel. **Rewind** restarts the selected live clip when it is enabled, contains gestures and is playing. Recording always starts at the beginning.

During a sequence, FIZR’s main **Pause** returns to the live patch. The Sequence page’s **Pause** holds the step, and the status line shows its position and scene. DAW Stop and Play retain the sequence selection. A Shift-latched Relay survives closing and reopening the editor. Whole-instrument and Routes + Nodes rolls and their Undo strike the nodes again during playback. After an insert roll, Undo preserves any processor or cable you edited by hand.

## Performance screens

| Screen | Using it in the plugin |
| --- | --- |
| **Grid** | Source columns feed destination rows. In **Brush**, drag across cells to paint gain and modulation together. In **Route**, select a cell and drag vertically to trim its gain or modulation. |
| **Wires** | Drag a source port to a destination to patch them. Repeat to disconnect. Click a wire to select its route. **Gain** shows its live audio trace. **Mod** shows modulation polarity and live route strength. |
| **XY** | In **Brush**, click or drag to set the values for the next route. In **Route**, drag relative to the existing point to change the selected route without a jump. Horizontal travel adjusts gain and vertical travel adjusts modulation. |
| **Meters** | **Level** shows all eight nodes and the output in dBFS. **Spectrum** shows the spectral peaks per node. **Mix** shows the output sonogram, mid/side stereo plot and channel peaks. |
| **Relay** | Click a node’s response to cycle Gap, Catch, Fold and Pass. Press or drag across its trace for an 8–240 ms fracture. **Travel** sets the hop count and **Hop** sets the interval. Hold to keep the relay active. **Shift-click** a trace to latch or release it independently. Pause clears the holds. |

**Nodes → Browse Sounds** opens Thor’s Network, Electrical and Natural Radio
families. Highlight an engine and click **Load N…** to assign it. **Edit N…**
opens its sound controls, including the independent Fissure, Shift and Ring
parameters. Drag the label or value for a relative edit, or click the rail to set an absolute value. **Reset** restores the selected parameter. Double-click also resets it. **Copy To** offers exact paste and **Paste With Variation** (1–25%) while keeping the destination node’s mix, routing and sends.

**Mix** opens the eight node strips and Main. Select **Sends** for per-node delay
and reverb, or **Pan** for the rotation ring. Switch the upper surface to **Meters** to adjust sends below while reading node peaks in Hz and dBFS. **Shift-click** two or more upper faders, then drag a selected fader to move them together by the same amount. The clip recorder captures the move on each eligible control. Shift-click again to remove a fader, or press **Escape** on the mixer to clear the selection. The Pan ring stays beside Grid or Wires. The two rays from the selected node to L and R show its stereo balance by their brightness. Each mixer strip also marks its pan position. Drag the rim to rotate, drag a node onto another node to swap, or tap the two nodes in succession. In Mix Meters, left and right appear on the corresponding sides of the stereo scope. The sonogram includes elapsed time and a dBFS color scale, with limiter gain reduction below. **Motion** and **FX**
expose the field, filter, delay, reverb and output controls to DAW automation.
Imported insert wiring, internal returns and recorded gestures play through
the same native DSP as Thor.

In the focused editor, **Tab** and **Shift-Tab** select controls, **Enter** activates a button, and **Left/Right** adjust a focused parameter. **Escape** returns from the current detail page.

## Build and check

Use CMake 3.25 or later, a C++17 toolchain, Git and JDK 17 or later. Java runs
only during the build to obtain the exact parameter ranges, defaults and starter
project from the Thor sources. The first configure downloads the pinned SDKs.
Use Xcode command line tools on macOS or Visual Studio 2022 with Desktop
development with C++ on Windows x64.

```sh
cmake -S desktop -B build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build build/desktop --config Release --target desktop_host_test project_audio_test project_exchange_test --parallel
ctest --test-dir build/desktop -C Release --output-on-failure
```

The bundles are under `build/desktop/plugins/`. A multi-configuration generator may add a `Release` subdirectory. For the macOS release, use **Install FIZR Plugin.command** from the extracted ZIP. It installs VST3 and CLAP in the current user’s Library and backs up previous copies. See the [plugin manual](../docs/plugin.html#install) for first-open approval and host scanning.

Tests compare a Thor-written project with the app’s Java-to-DSP control data and
stereo render. The exchange test authors a sparse project in the plugin, edits and saves it with Thor’s Java reader/writer, and loads the result in the plugin. A native test host opens both compiled editors and checks VST3
project import, audio and state recall. DAW sessions embed Thor project
versions 1–12 and reject unsupported or damaged files before changing the live
project. The plugin CI workflow also builds and tests on a Windows x64 runner.
