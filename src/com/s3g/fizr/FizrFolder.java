package com.s3g.fizr;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.IOException;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.UUID;

import static android.provider.DocumentsContract.Document.COLUMN_DISPLAY_NAME;
import static android.provider.DocumentsContract.Document.COLUMN_DOCUMENT_ID;
import static android.provider.DocumentsContract.Document.COLUMN_MIME_TYPE;
import static android.provider.DocumentsContract.Document.COLUMN_SIZE;
import static android.provider.DocumentsContract.Document.MIME_TYPE_DIR;

final class FizrFolder {
    static final String NAME = "s3g FIZR", PROJECTS = "Projects", RECORDINGS = "Recordings";
    static final String PROJECT_MIME = "application/octet-stream";
    private static final String[] COLUMNS = {COLUMN_DOCUMENT_ID, COLUMN_DISPLAY_NAME, COLUMN_MIME_TYPE, COLUMN_SIZE};
    private static final Object NAMES = new Object();
    private static final Set<Uri> WRITING = new HashSet<>();
    private final ContentResolver resolver;
    private final Uri tree;
    private Uri root;

    interface Writer { void write(OutputStream stream) throws IOException; }

    static final class Entry {
        final Uri uri;
        final String name, mime;
        final long bytes;

        Entry(Uri uri, String name, String mime) { this(uri, name, mime, -1); }

        Entry(Uri uri, String name, String mime, long bytes) {
            this.uri = uri;
            this.bytes = bytes;
            this.name = name;
            this.mime = mime;
        }
    }

    FizrFolder(ContentResolver resolver, Uri tree) throws IOException {
        this.resolver = resolver;
        this.tree = tree;
        try {
            Uri folder = document(DocumentsContract.getTreeDocumentId(tree));
            try (Cursor selected = resolver.query(folder, COLUMNS, null, null, null)) {
                if (selected == null || !selected.moveToFirst() || !MIME_TYPE_DIR.equals(selected.getString(2))) {
                    throw new IOException("Choose an available folder in Android Files.");
                }
                root = NAME.equalsIgnoreCase(selected.getString(1)) ? folder : null;
            }
            if (root == null) root = directory(folder, NAME);
        } catch (IllegalArgumentException | SecurityException failure) {
            throw new IOException("Choose Documents again to restore folder access.", failure);
        }
    }

    Uri root() { return root; }

    void ensureLibrary() throws IOException {
        directory(root, PROJECTS);
        directory(root, RECORDINGS);
    }

    List<Entry> projects() throws IOException { return sharedFiles(PROJECTS); }

    List<Entry> recordings() throws IOException { return sharedFiles(RECORDINGS); }

    private List<Entry> sharedFiles(String subfolder) throws IOException {
        synchronized (NAMES) {
            ArrayList<Entry> entries = children(directory(root, subfolder));
            entries.removeIf(entry -> MIME_TYPE_DIR.equals(entry.mime) || WRITING.contains(entry.uri)
                    || !(subfolder.equals(PROJECTS) ? FizrWebShare.isProject(entry.name) : FizrWebShare.isRecording(entry.name)));
            entries.sort((a, b) -> String.CASE_INSENSITIVE_ORDER.compare(a.name, b.name));
            return entries;
        }
    }

    Entry save(String subfolder, String name, String mime, Writer writer) throws IOException {
        Uri parent = directory(root, subfolder);
        Uri file;
        String candidate;
        synchronized (NAMES) {
            candidate = availableName(parent, name);
            file = create(parent, mime, candidate);
            WRITING.add(file);
        }
        try (OutputStream output = resolver.openOutputStream(file, "w")) {
            if (output == null) throw new IOException("Android Files could not open the destination.");
            writer.write(output);
        } catch (IOException | RuntimeException failure) {
            try { DocumentsContract.deleteDocument(resolver, file); }
            catch (IOException | RuntimeException cleanup) { failure.addSuppressed(cleanup); }
            throw failure;
        } finally {
            synchronized (NAMES) { WRITING.remove(file); }
        }
        return new Entry(file, candidate, mime);
    }

    Entry receive(String subfolder, String name, Writer writer) throws IOException {
        Entry pending = save(subfolder, "FIZR-" + UUID.randomUUID() + ".pending", PROJECT_MIME, writer);
        try {
            synchronized (NAMES) {
                Uri parent = directory(root, subfolder);
                Uri saved = rename(pending.uri, availableName(parent, name));
                return new Entry(saved, displayName(saved), PROJECT_MIME);
            }
        } catch (IOException | RuntimeException failure) {
            discard(pending.uri);
            throw failure;
        }
    }

    private String availableName(Uri parent, String name) throws IOException {
        Set<String> existing = new HashSet<>();
        for (Entry entry : children(parent)) existing.add(entry.name.toLowerCase(Locale.ROOT));
        int dot = name.lastIndexOf('.');
        if (dot <= 0) throw new IOException("Missing file extension.");
        String candidate = name;
        for (int suffix = 2; existing.contains(candidate.toLowerCase(Locale.ROOT)); suffix++) {
            candidate = name.substring(0, dot) + " (" + suffix + ")" + name.substring(dot);
        }
        return candidate;
    }

    Entry replaceProject(Uri target, Writer writer) throws IOException {
        Entry current = null;
        for (Entry entry : projects()) {
            if (entry.uri.equals(target)) {
                current = entry;
                break;
            }
        }
        if (current == null) throw new IOException("Current project was moved or deleted. Use OPEN or SAVE AS.");

        // Keep the last complete version recoverable if the provider fails between renames.
        String token = UUID.randomUUID().toString().substring(0, 8);
        String recoveryName = "FIZR recovery " + token + FizrProject.EXT;
        Entry pending = save(PROJECTS, "FIZR-" + token + ".pending", PROJECT_MIME, writer);
        synchronized (NAMES) { return replace(current, pending.uri, recoveryName); }
    }

    private Entry replace(Entry current, Uri pending, String recoveryName) throws IOException {
        Uri recovery;
        try {
            recovery = rename(current.uri, recoveryName);
        } catch (IOException | RuntimeException failure) {
            discard(pending);
            throw failure;
        }

        Uri saved;
        try {
            saved = rename(pending, current.name);
        } catch (IOException | RuntimeException failure) {
            discard(pending);
            String previousName;
            try {
                previousName = displayName(rename(recovery, current.name));
            } catch (IOException | RuntimeException restore) {
                failure.addSuppressed(restore);
                throw new IOException("Save failed. Check Projects for " + recoveryName + ".", failure);
            }
            throw new IOException("Save failed. Previous version kept as " + previousName + ".", failure);
        }

        String name = displayName(saved);
        if (name.equals(current.name)) discard(recovery);
        return new Entry(saved, name, PROJECT_MIME);
    }

    private Uri rename(Uri file, String name) throws IOException {
        Uri moved = DocumentsContract.renameDocument(resolver, file, name);
        if (moved == null) throw new IOException("Android Files could not rename " + name + ".");
        return document(DocumentsContract.getDocumentId(moved));
    }

    private String displayName(Uri file) throws IOException {
        try (Cursor row = resolver.query(file, COLUMNS, null, null, null)) {
            if (row != null && row.moveToFirst() && row.getString(1) != null) return row.getString(1);
        }
        throw new IOException("Android Files could not read the project name.");
    }

    private void discard(Uri file) {
        try {
            if (!DocumentsContract.deleteDocument(resolver, file)) Log.w("FizrFolder", "Project temporary file kept");
        } catch (IOException | RuntimeException failure) {
            Log.w("FizrFolder", "Project temporary file kept", failure);
        }
    }

    private Uri directory(Uri parent, String name) throws IOException {
        synchronized (NAMES) {
            for (Entry entry : children(parent)) {
                if (MIME_TYPE_DIR.equals(entry.mime) && entry.name.equalsIgnoreCase(name)) return entry.uri;
            }
            return create(parent, MIME_TYPE_DIR, name);
        }
    }

    private Uri create(Uri parent, String mime, String name) throws IOException {
        Uri file = DocumentsContract.createDocument(resolver, parent, mime, name);
        if (file == null) throw new IOException("Android Files could not create " + name + ".");
        return document(DocumentsContract.getDocumentId(file));
    }

    private ArrayList<Entry> children(Uri directory) throws IOException {
        Uri query = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getDocumentId(directory));
        ArrayList<Entry> results = new ArrayList<>();
        try (Cursor rows = resolver.query(query, COLUMNS, null, null, null)) {
            if (rows == null) throw new IOException("Android Files could not read the folder.");
            while (rows.moveToNext()) {
                String name = rows.getString(1);
                if (name != null) results.add(new Entry(document(rows.getString(0)), name, rows.getString(2),
                        rows.isNull(3) ? -1 : rows.getLong(3)));
            }
        }
        return results;
    }

    private Uri document(String id) { return DocumentsContract.buildDocumentUriUsingTree(tree, id); }
}
