# s3g FIZR

An eight-node feedback instrument for the AYN Thor. A shared signed matrix links no-input circuits, Fissure material bodies, frequency shifters, and ring modulators.

## Play

Press **RUN** to seed the network. **STRIKE** injects the selected node. **FRACTURE** opens a short break and forces a material failure on a Fissure node. **PANIC** clears the sounding network. The patch is saved on the device. Start, L1, and R1 control Run, Strike, and Fracture. The D-pad moves lower-panel focus. Select activates a button or toggles slider adjustment.

On the upper **GRID**, columns send and rows receive. Tap a cell to cycle polarity and clear it. Drag with **PAINT** to stamp the signed **BRUSH** value, including on cells crossed between touch events. Brush zero erases. **TRIM** makes a vertical drag adjust a single cell. **WIRES** edits the same matrix as cables. Drag from source to destination to connect or remove a route, or tap a cable to select it.

On the lower **MOTION** page, Flow, Chase, and Scatter move the gains of patched routes. **WEIGHT** in the patch page changes how much each route follows that field. Positive weights follow the field and negative weights invert its movement. **HOLD** freezes the field. The upper display shows the effective gain, which also follows destination normalization.

**NODE** selects the circuit and sets its level, drive, tuning, and color. Tune varies shift frequency in Shift and Ring. In Circuit and Fissure it tunes the resonant body. **MIX** sets output level and network regeneration.

## Build

Run `./scripts/build-apk.sh` with JDK 17, CMake, Android Platform and Build Tools 34, and Android NDK 30.0.16248370. The local build is signed at `build/s3g-fizr.apk`. Run `./scripts/test-host.sh` for the engine and patch checks.
