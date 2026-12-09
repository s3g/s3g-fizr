package com.s3g.fizr;

import android.app.Activity;
import android.app.Dialog;
import android.content.Intent;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.text.InputFilter;
import android.view.Gravity;
import android.view.Window;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;

import static com.s3g.fizr.FizrStyle.*;

final class FizrFiles {
    static final int CHOOSE_FOLDER = 910;
    private static final String TREE = "projectFolder", CURRENT = "currentProject";
    private final FizrActivity owner;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private int pending, transferRequest;
    private boolean transferStarting;
    private FizrWebShare transfer;
    private Dialog transferDialog;

    FizrFiles(FizrActivity owner) { this.owner = owner; }

    boolean linked() { return owner.projectPreference(TREE, null) != null; }
    boolean busy() { return pending > 0; }
    void close() {
        stopWebTransfer();
        worker.shutdown();
    }

    boolean webTransferActive() { return transfer != null; }
    boolean webTransferStarting() { return transferStarting; }

    void webTransfer() {
        if (transferStarting) return;
        if (transfer != null) {
            showWebTransfer();
            return;
        }
        Dialog dialog = new Dialog(owner);
        transferDialog = dialog;
        LinearLayout content = dialogBody("WEB TRANSFER");
        transferText(content, "Choose how the computer connects to FIZR.", DIM);
        transferButton(content, "WI-FI", () -> {
            dialog.dismiss();
            startWebTransfer(true);
        });
        transferButton(content, "USB", () -> {
            dialog.dismiss();
            startWebTransfer(false);
        });
        show(dialog, content);
    }

    private void startWebTransfer(boolean wifi) {
        if (worker.isShutdown()) return;
        int request = ++transferRequest;
        transferStarting = true;
        Uri linkedTree = linked() ? tree() : null;
        owner.fileControlsChanged();
        worker.execute(() -> {
            FizrWebShare result = null;
            String problem = null;
            try {
                InetAddress address = wifi ? wifiAddress() : InetAddress.getByName("127.0.0.1");
                FizrFolder folder = linkedTree == null ? null : new FizrFolder(owner.getContentResolver(), linkedTree);
                if (folder != null) folder.ensureLibrary();
                result = new FizrWebShare(owner.getAssets()::open, address, FizrWebShare.PORT,
                        new FizrTransferLibrary(owner.getContentResolver(), folder, owner.recording::pending));
            } catch (IOException | RuntimeException failure) {
                problem = failure.getMessage() == null ? "Could not start web transfer" : failure.getMessage();
                android.util.Log.w("FizrFiles", "Web transfer could not start", failure);
            }
            FizrWebShare ready = result;
            String error = problem;
            owner.runOnUiThread(() -> {
                if (request != transferRequest || owner.isFinishing() || owner.isDestroyed()) {
                    if (ready != null) ready.close();
                    return;
                }
                transferStarting = false;
                transfer = ready;
                owner.fileControlsChanged();
                if (ready == null) owner.fileMessage(error);
                else showWebTransfer();
            });
        });
    }

    private InetAddress wifiAddress() throws IOException {
        ConnectivityManager manager = owner.getSystemService(ConnectivityManager.class);
        if (manager != null) {
            for (Network network : manager.getAllNetworks()) {
                NetworkCapabilities capabilities = manager.getNetworkCapabilities(network);
                if (capabilities == null || !capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) continue;
                LinkProperties properties = manager.getLinkProperties(network);
                if (properties == null) continue;
                for (LinkAddress link : properties.getLinkAddresses()) {
                    InetAddress address = link.getAddress();
                    if (address instanceof Inet4Address && !address.isLinkLocalAddress() && !address.isLoopbackAddress())
                        return address;
                }
            }
        }
        throw new IOException("Connect the Thor to Wi-Fi first");
    }

    private void showWebTransfer() {
        Dialog dialog = new Dialog(owner);
        transferDialog = dialog;
        LinearLayout content = dialogBody(transfer.wifi ? "WEB TRANSFER  /  WI-FI" : "WEB TRANSFER  /  USB");
        if (transfer.wifi) {
            transferText(content, "Open on a computer on the same Wi-Fi:", DIM);
            transferText(content, transfer.url(), TEXT);
        } else {
            transferText(content, "With USB debugging on, run on the computer:", DIM);
            transferText(content, "python3 scripts/usb-share.py", TEXT);
            transferText(content, "http://127.0.0.1:8767/", TEXT);
        }
        transferText(content, "PAIRING CODE    " + transfer.code, HIT);
        if (!linked()) transferText(content, "Link a folder with SET FOLDER to receive files.", DIM);
        transferButton(content, "DONE", dialog::dismiss);
        transferButton(content, "STOP SHARING", () -> {
            stopWebTransfer();
            owner.fileControlsChanged();
        });
        show(dialog, content);
    }

    void stopWebTransfer() {
        transferRequest++;
        transferStarting = false;
        if (transfer != null) {
            transfer.close();
            transfer = null;
        }
        if (transferDialog != null) {
            transferDialog.dismiss();
            transferDialog = null;
        }
    }

    private void transferText(LinearLayout content, String message, int color) {
        TextView line = label(owner, message, color, 13);
        line.setMinHeight(dp(owner, 28));
        content.addView(line, new LinearLayout.LayoutParams(-1, -2));
    }

    private void transferButton(LinearLayout content, String title, Runnable action) {
        LinearLayout.LayoutParams layout = new LinearLayout.LayoutParams(-1, dp(owner, 44));
        layout.topMargin = dp(owner, 5);
        content.addView(key(owner, title, action), layout);
    }

    void chooseFolder() {
        if (busy()) return;
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                        | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        String linked = owner.projectPreference(TREE, null);
        Uri initial = linked == null
                ? DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Documents")
                : Uri.parse(linked);
        intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, initial);
        try { owner.startActivityForResult(intent, CHOOSE_FOLDER); }
        catch (RuntimeException denied) { owner.fileMessage("Android Files is unavailable."); }
    }

    void folderResult(int result, Intent data) {
        if (result != Activity.RESULT_OK || data == null || data.getData() == null) return;
        Uri tree = data.getData();
        int rights = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        try {
            owner.getContentResolver().takePersistableUriPermission(tree, rights);
        } catch (SecurityException denied) {
            owner.fileMessage("Android Files did not grant folder access.");
            return;
        }
        work(() -> {
            FizrFolder folder = new FizrFolder(owner.getContentResolver(), tree);
            folder.ensureLibrary();
            return tree.toString();
        }, path -> {
            if (!path.equals(owner.projectPreference(TREE, null))) owner.setProjectPreference(CURRENT, null);
            owner.setProjectPreference(TREE, path);
            owner.fileMessage("FIZR folder ready");
        });
    }

    void saveProject() {
        if (busy()) return;
        if (!linked()) { chooseFolder(); return; }
        Dialog dialog = new Dialog(owner);
        LinearLayout content = dialogBody("SAVE PROJECT");
        EditText name = new EditText(owner);
        name.setSingleLine(true);
        name.setTypeface(mono(owner, false));
        name.setTextColor(TEXT);
        name.setText("FIZR-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()));
        name.setSelectAllOnFocus(true);
        name.setFilters(new InputFilter[]{new InputFilter.LengthFilter(64)});
        content.addView(name, new LinearLayout.LayoutParams(-1, dp(owner, 52)));
        content.addView(key(owner, "SAVE", () -> {
            String title = fileName(name.getText().toString());
            if (title.isEmpty()) {
                name.setError("Enter a project name");
                return;
            }
            dialog.dismiss();
            writeProject(title, owner.projectSnapshot());
        }), new LinearLayout.LayoutParams(-1, dp(owner, 44)));
        show(dialog, content);
    }

    String currentProjectName() {
        String selection = owner.projectPreference(CURRENT, "");
        int divider = selection.indexOf('\n');
        return divider < 0 ? "" : selection.substring(divider + 1);
    }

    void saveCurrent() {
        if (busy()) return;
        String selection = owner.projectPreference(CURRENT, "");
        int divider = selection.indexOf('\n');
        if (!linked() || divider < 0) {
            saveProject();
            return;
        }
        Uri tree = tree();
        Uri projectFile = Uri.parse(selection.substring(0, divider));
        FizrProject project = owner.projectSnapshot();
        work(() -> new FizrFolder(owner.getContentResolver(), tree).replaceProject(projectFile, project::write), this::projectSaved);
    }

    private void writeProject(String name, FizrProject project) {
        Uri tree = tree();
        work(() -> new FizrFolder(owner.getContentResolver(), tree).save(FizrFolder.PROJECTS,
                name, FizrFolder.PROJECT_MIME, project::write), this::projectSaved);
    }

    private void projectSaved(FizrFolder.Entry saved) {
        rememberProject(saved);
        owner.fileMessage("Saved " + saved.name);
    }

    private void rememberProject(FizrFolder.Entry entry) {
        owner.setProjectPreference(CURRENT, entry.uri + "\n" + entry.name);
    }

    void openProject() {
        if (busy()) return;
        if (!linked()) { chooseFolder(); return; }
        Uri tree = tree();
        work(() -> new FizrFolder(owner.getContentResolver(), tree).projects(), this::showProjects);
    }

    private void showProjects(List<FizrFolder.Entry> entries) {
        if (entries.isEmpty()) {
            owner.fileMessage("No saved projects");
            return;
        }
        Dialog dialog = new Dialog(owner);
        LinearLayout content = dialogBody("OPEN PROJECT");
        LinearLayout list = column(owner);
        for (FizrFolder.Entry entry : entries) {
            Button choice = key(owner, entry.name, () -> {
                dialog.dismiss();
                work(() -> {
                    try (InputStream input = owner.getContentResolver().openInputStream(entry.uri)) {
                        if (input == null) throw new IOException("Could not open " + entry.name);
                        return FizrProject.read(input);
                    }
                }, project -> {
                    owner.loadProject(project);
                    rememberProject(entry);
                    owner.fileMessage("Opened " + entry.name);
                });
            });
            choice.setAllCaps(false);
            choice.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
            choice.setPadding(dp(owner, 10), 0, dp(owner, 10), 0);
            list.addView(choice, new LinearLayout.LayoutParams(-1, dp(owner, 44)));
        }
        ScrollView scroll = new ScrollView(owner);
        scroll.addView(list);
        content.addView(scroll, new LinearLayout.LayoutParams(-1, dp(owner, Math.min(264, 44 * entries.size()))));
        show(dialog, content);
    }

    void saveTake(File take, String warning) {
        if (!linked()) {
            owner.fileMessage(warning == null ? "Take ready · use COPY TAKES" : warning + " · take kept");
            return;
        }
        Uri tree = tree();
        work(() -> copyTake(new FizrFolder(owner.getContentResolver(), tree), take), saved ->
                owner.fileMessage(warning == null ? "Saved " + saved : warning + " · " + saved));
    }

    void copyTakes(File[] takes) {
        if (!linked()) { chooseFolder(); return; }
        Uri tree = tree();
        work(() -> {
            FizrFolder folder = new FizrFolder(owner.getContentResolver(), tree);
            int copied = 0;
            for (File take : takes) {
                if (take.isFile()) {
                    copyTake(folder, take);
                    copied++;
                }
            }
            return copied;
        }, copied -> owner.fileMessage("Copied " + copied + (copied == 1 ? " take" : " takes")));
    }

    private static String copyTake(FizrFolder folder, File take) throws IOException {
        String mime = take.getName().endsWith(".wav") ? "audio/wav" : "video/mp4";
        FizrFolder.Entry saved = folder.save(FizrFolder.RECORDINGS, take.getName(), mime, stream -> Files.copy(take.toPath(), stream));
        if (!take.delete()) android.util.Log.w("FizrFiles", "Exported take remains in FIZR storage");
        return saved.name;
    }

    private Uri tree() { return Uri.parse(owner.projectPreference(TREE, "")); }

    private interface Task<T> { T execute() throws IOException; }

    private <T> void work(Task<T> task, Consumer<T> complete) {
        if (worker.isShutdown()) return;
        pending++;
        owner.fileControlsChanged();
        worker.execute(() -> {
            T result = null;
            String error = null;
            try { result = task.execute(); }
            catch (IOException | RuntimeException failure) {
                error = failure instanceof IOException && failure.getMessage() != null
                    ? failure.getMessage() : "Android Files could not finish the operation.";
                android.util.Log.w("FizrFiles", "File operation failed", failure);
            }
            T reply = result;
            String message = error;
            owner.runOnUiThread(() -> {
                pending--;
                if (owner.isDestroyed() || owner.isFinishing()) return;
                if (message == null) complete.accept(reply);
                else owner.fileMessage(message);
                owner.fileControlsChanged();
            });
        });
    }

    private LinearLayout dialogBody(String headline) {
        LinearLayout content = column(owner);
        content.setBackground(block(owner, BACK, LINE));
        int inset = dp(owner, 14);
        content.setPadding(inset, inset, inset, inset);
        TextView title = label(owner, headline, HIT, 14);
        content.addView(title, new LinearLayout.LayoutParams(-1, dp(owner, 30)));
        return content;
    }

    private void show(Dialog dialog, LinearLayout content) {
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(content);
        dialog.show();
        Window window = dialog.getWindow();
        if (window != null) {
            window.setBackgroundDrawableResource(android.R.color.transparent);
            window.setLayout(Math.min(dp(owner, 430), owner.getResources().getDisplayMetrics().widthPixels - dp(owner, 20)), -2);
        }
    }

    static String fileName(String raw) {
        String clean = raw.trim().replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", "_").replaceAll("^\\.+|[. ]+$", "");
        if (clean.isEmpty()) return "";
        return clean.toLowerCase(Locale.ROOT).endsWith(FizrProject.EXT) ? clean : clean + FizrProject.EXT;
    }
}
