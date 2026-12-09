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
import static android.provider.DocumentsContract.Document.MIME_TYPE_DIR;

final class FizrFolder {
    static final String NAME = "s3g FIZR", PROJECTS = "Projects", RECORDINGS = "Recordings";
    static final String PROJECT_MIME = "application/octet-stream";
    private static final String[] COLUMNS = {COLUMN_DOCUMENT_ID, COLUMN_DISPLAY_NAME, COLUMN_MIME_TYPE};
    private final ContentResolver resolver;
    private final Uri tree;
    private Uri root;

    interface Writer { void write(OutputStream stream) throws IOException; }

    static final class Entry {
        final Uri uri;
        final String name, mime;
        Entry(Uri uri, String name, String mime) {
            this.uri = uri;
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

    void ensureLibrary() throws IOException {
        directory(root, PROJECTS);
        directory(root, RECORDINGS);
    }

    List<Entry> projects() throws IOException {
        ArrayList<Entry> entries = children(directory(root, PROJECTS));
        entries.removeIf(entry -> MIME_TYPE_DIR.equals(entry.mime) || !entry.name.toLowerCase(Locale.ROOT).endsWith(FizrProject.EXT));
        entries.sort((a, b) -> String.CASE_INSENSITIVE_ORDER.compare(a.name, b.name));
        return entries;
    }

    Entry save(String subfolder, String name, String mime, Writer writer) throws IOException {
        Uri parent = directory(root, subfolder);
        Set<String> existing = new HashSet<>();
        for (Entry entry : children(parent)) existing.add(entry.name.toLowerCase(Locale.ROOT));
        int dot = name.lastIndexOf('.');
        if (dot <= 0) throw new IOException("Missing file extension.");
        String candidate = name;
        for (int suffix = 2; existing.contains(candidate.toLowerCase(Locale.ROOT)); suffix++) {
            candidate = name.substring(0, dot) + " (" + suffix + ")" + name.substring(dot);
        }
        Uri file = create(parent, mime, candidate);
        try (OutputStream output = resolver.openOutputStream(file, "w")) {
            if (output == null) throw new IOException("Android Files could not open the destination.");
            writer.write(output);
        } catch (IOException | RuntimeException failure) {
            try { DocumentsContract.deleteDocument(resolver, file); }
            catch (IOException | RuntimeException cleanup) { failure.addSuppressed(cleanup); }
            throw failure;
        }
        return new Entry(file, candidate, mime);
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
        Uri recovery;
        try {
            recovery = rename(current.uri, recoveryName);
        } catch (IOException | RuntimeException failure) {
            discard(pending.uri);
            throw failure;
        }

        Uri saved;
        try {
            saved = rename(pending.uri, current.name);
        } catch (IOException | RuntimeException failure) {
            discard(pending.uri);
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
        for (Entry entry : children(parent)) {
            if (MIME_TYPE_DIR.equals(entry.mime) && entry.name.equalsIgnoreCase(name)) return entry.uri;
        }
        return create(parent, MIME_TYPE_DIR, name);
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
                if (name != null) results.add(new Entry(document(rows.getString(0)), name, rows.getString(2)));
            }
        }
        return results;
    }

    private Uri document(String id) { return DocumentsContract.buildDocumentUriUsingTree(tree, id); }
}
