package com.s3g.fizr;

import android.text.InputFilter;
import android.widget.Button;
import android.widget.EditText;
import static com.s3g.fizr.FizrStyle.*;

final class FizrScenes {
    static void name(FizrActivity app, int slot, boolean save) {
        boolean saveAs = save && slot != app.sceneSlot;
        FizrDialog dialog = new FizrDialog(app, saveAs ? "SAVE SCENE AS" : save ? "SAVE SCENE" : "RENAME SCENE");
        EditText name = new EditText(app);
        name.setSingleLine(true);
        name.setTextColor(TEXT);
        name.setTypeface(mono(app, false));
        name.setFilters(new InputFilter[] {new InputFilter.LengthFilter(32)});
        name.setText(saveAs ? app.score.title(app.sceneSlot) + " copy" : app.score.title(slot));
        name.setSelectAllOnFocus(true);
        dialog.body.addView(name);
        dialog.actionButton("CANCEL", false, dialog::dismiss);
        dialog.actionButton(save ? "SAVE" : "RENAME", true, () -> {
            String title = name.getText().toString().trim();
            if (title.isEmpty()) {
                name.setError("Enter a scene name");
                return;
            }
            if (save) {
                app.storeScene(slot, title);
            } else
                app.renameScene(slot, title);
            dialog.dismiss();
            if (!save)
                library(app);
        });
        dialog.show();
    }

    static void library(FizrActivity app) {
        FizrDialog dialog = new FizrDialog(app, "SCENE LIBRARY");
        for (int i = 0; i < FizrScore.SCENES; i++) {
            if (app.score.scenes[i] == null)
                continue;
            final int slot = i;
            Button scene = key(app, (slot + 1) + "   " + app.score.title(slot), () -> {
                dialog.dismiss();
                manage(app, slot);
            });
            listRow(scene, app.sceneSlot == slot);
            dialog.body.addView(scene);
        }
        if (app.score.firstSaved() < 0)
            dialog.body.addView(label(app, "Save a scene to add it here.", DIM, 14));
        dialog.actionButton("BACK", false, dialog::dismiss);
        int empty = app.score.firstEmpty();
        if (empty >= 0 && app.score.scenes[app.sceneSlot] != null) {
            dialog.actionButton("SAVE AS", true, () -> {
                dialog.dismiss();
                name(app, empty, true);
            });
        }
        dialog.show();
    }

    private static void manage(FizrActivity app, int slot) {
        FizrDialog dialog = new FizrDialog(app, app.score.title(slot));
        dialog.body.addView(key(app, "RECALL", () -> {
            dialog.dismiss();
            app.chooseScene(slot);
        }));
        dialog.body.addView(key(app, "RENAME", () -> {
            dialog.dismiss();
            name(app, slot, false);
        }));
        dialog.body.addView(key(app, "DELETE", () -> {
            dialog.dismiss();
            FizrDialog confirm = new FizrDialog(app, "DELETE SCENE");
            confirm.body.addView(
                label(app, "Remove " + app.score.title(slot) + ", its clip and its sequence steps?", TEXT, 14));
            confirm.actionButton("CANCEL", false, () -> {
                confirm.dismiss();
                manage(app, slot);
            });
            confirm.actionButton("DELETE", true, () -> {
                confirm.dismiss();
                app.deleteScene(slot);
                library(app);
            });
            confirm.show();
        }));
        dialog.actionButton("BACK", false, () -> {
            dialog.dismiss();
            library(app);
        });
        dialog.show();
    }

    private FizrScenes() {}
}
