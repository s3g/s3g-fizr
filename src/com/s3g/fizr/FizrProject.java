package com.s3g.fizr;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.zip.CRC32;

final class FizrProject {
    static final String EXT = ".fizr";
    private static final int MAGIC = 0x46495a52, VERSION = 10, MAX_BYTES = 16 * 1024 * 1024;
    static final int MAX_FILE_BYTES = MAX_BYTES + 16;
    final FizrState patch;
    final FizrScore score;
    final int scene, brushGain, brushMod, route;
    final boolean wires, trim, mod, padEditsRoute;

    FizrProject(FizrState patch, FizrScore score, int scene, int brushGain, int brushMod, int route,
                boolean wires, boolean trim, boolean mod, boolean padEditsRoute) {
        this.patch = patch;
        this.score = score;
        this.scene = scene >= 0 && scene < score.scenes.length && score.scenes[scene] != null ? scene : -1;
        this.brushGain = brushGain;
        this.brushMod = brushMod;
        this.route = route;
        this.wires = wires;
        this.trim = trim;
        this.mod = mod;
        this.padEditsRoute = padEditsRoute;
    }

    void write(OutputStream destination) throws IOException {
        String controls = scene + "," + brushGain + "," + brushMod + "," + route + ","
                + (wires ? 1 : 0) + "," + (trim ? 1 : 0) + "," + (mod ? 1 : 0) + "," + (padEditsRoute ? 1 : 0);
        byte[] payload = (patch.encode() + "\n" + score.encode() + "\n" + controls).getBytes(StandardCharsets.UTF_8);
        if (payload.length > MAX_BYTES) throw new IOException("The project is too large.");
        CRC32 crc = new CRC32();
        crc.update(payload);
        DataOutputStream output = new DataOutputStream(destination);
        output.writeInt(MAGIC);
        output.writeInt(VERSION);
        output.writeInt(payload.length);
        output.write(payload);
        output.writeInt((int) crc.getValue());
        output.flush();
    }

    static FizrProject read(InputStream source) throws IOException {
        DataInputStream input = new DataInputStream(source);
        if (input.readInt() != MAGIC) throw new IOException("Unknown FIZR project format.");
        int version = input.readInt();
        if (version < 1 || version > VERSION) throw new IOException("Unsupported FIZR project version.");
        int length = input.readInt();
        if (length < 1 || length > MAX_BYTES) throw new IOException("Invalid FIZR project size.");
        byte[] payload = new byte[length];
        input.readFully(payload);
        CRC32 crc = new CRC32();
        crc.update(payload);
        if (input.readInt() != (int) crc.getValue() || input.read() != -1) {
            throw new IOException("The FIZR project is damaged.");
        }
        String[] lines = new String(payload, StandardCharsets.UTF_8).split("\n", -1);
        if (lines.length != 3 || !lines[0].startsWith("1,") || lines[1].indexOf('|') != 1) {
            throw new IOException("The FIZR project is missing patch data.");
        }
        String[] controls = lines[2].split(",", -1);
        if (controls.length != 8) throw new IOException("The FIZR project is missing controls.");
        try {
            return new FizrProject(FizrState.decode(lines[0]), FizrScore.decode(lines[1]), Integer.parseInt(controls[0]),
                bound(Integer.parseInt(controls[1]), -100, 100), bound(Integer.parseInt(controls[2]), -100, 100),
                bound(Integer.parseInt(controls[3]), 0, FizrState.ROUTES - 1),
                controls[4].equals("1"), controls[5].equals("1"), controls[6].equals("1"), controls[7].equals("1"));
        } catch (NumberFormatException malformed) {
            throw new IOException("Invalid FIZR project controls.", malformed);
        }
    }

    private static int bound(int value, int low, int high) { return Math.max(low, Math.min(high, value)); }
}
