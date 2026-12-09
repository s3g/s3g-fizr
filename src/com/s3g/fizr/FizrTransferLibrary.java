package com.s3g.fizr;

import android.content.ContentResolver;
import android.content.res.AssetFileDescriptor;

import java.io.ByteArrayInputStream;
import java.io.DataInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;
import java.util.function.Supplier;

final class FizrTransferLibrary implements FizrWebShare.Library {
    private final ContentResolver resolver;
    private final FizrFolder folder;
    private final Supplier<File[]> pendingTakes;

    FizrTransferLibrary(ContentResolver resolver, FizrFolder folder, Supplier<File[]> pendingTakes) {
        this.resolver = resolver;
        this.folder = folder;
        this.pendingTakes = pendingTakes;
    }

    @Override public boolean writable() { return folder != null; }

    @Override public List<FizrWebShare.Entry> list() throws IOException {
        List<FizrWebShare.Entry> files = new ArrayList<>();
        if (folder != null) {
            add(files, "P", folder.projects());
            add(files, "R", folder.recordings());
        }
        File[] pending = pendingTakes.get();
        Arrays.sort(pending, Comparator.comparing(File::getName, String.CASE_INSENSITIVE_ORDER));
        for (File take : pending) {
            if (!FizrWebShare.validName(take.getName())) continue;
            files.add(new FizrWebShare.Entry("T", take.getName(), take.length(), () -> open(take)));
        }
        return files;
    }

    private void add(List<FizrWebShare.Entry> files, String group, List<FizrFolder.Entry> entries) {
        for (FizrFolder.Entry entry : entries) {
            if (!FizrWebShare.validName(entry.name)) continue;
            files.add(new FizrWebShare.Entry(group, entry.name, entry.bytes, () -> open(entry)));
        }
    }

    private FizrWebShare.Download open(FizrFolder.Entry entry) throws IOException {
        AssetFileDescriptor descriptor = resolver.openAssetFileDescriptor(entry.uri, "r");
        if (descriptor == null) throw new IOException("Could not open " + entry.name + ".");
        try {
            long size = descriptor.getLength();
            return new FizrWebShare.Download(descriptor.createInputStream(), size);
        } catch (IOException | RuntimeException failure) {
            try { descriptor.close(); }
            catch (IOException cleanup) { failure.addSuppressed(cleanup); }
            throw failure;
        }
    }

    private static FizrWebShare.Download open(File take) throws IOException {
        FileInputStream source = new FileInputStream(take);
        try { return new FizrWebShare.Download(source, source.getChannel().size()); }
        catch (IOException failure) {
            try { source.close(); }
            catch (IOException cleanup) { failure.addSuppressed(cleanup); }
            throw failure;
        }
    }

    @Override public String receive(String name, long length, InputStream input) throws IOException {
        if (folder == null) throw new IOException("Choose a FIZR folder on the Thor.");
        if (FizrWebShare.isProject(name)) {
            if (length <= 0 || length > FizrProject.MAX_FILE_BYTES) throw new IOException("Invalid FIZR project size.");
            byte[] contents = new byte[(int) length];
            new DataInputStream(input).readFully(contents);
            try { FizrProject.read(new ByteArrayInputStream(contents)); }
            catch (EOFException malformed) { throw new IOException("Incomplete FIZR project.", malformed); }
            return folder.receive(FizrFolder.PROJECTS, name, out -> out.write(contents)).name;
        }
        return folder.receive(FizrFolder.RECORDINGS, name, out -> FizrWebShare.copyExact(input, out, length)).name;
    }
}
