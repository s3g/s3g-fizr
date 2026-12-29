package com.s3g.fizr;

import android.text.InputFilter;
import android.widget.Button;
import android.widget.EditText;
import java.util.function.IntConsumer;
import static com.s3g.fizr.FizrStyle.*;

final class FizrScenes {
    static void name(FizrActivity app, int slot, boolean save) {
        boolean saveAs = save && slot != app.sceneSlot;
        FizrDialog dialog = new FizrDialog(app, saveAs ? "SAVE SCENE AS" : save ? "SAVE SCENE" : "RENAME SCENE");
        EditText name = new EditText(app);
        name.setSingleLine(true);
        name.setBackgroundTintList(null);
        name.setBackground(PopupInk.field(app));
        name.setPadding(dp(app, 10), 0, dp(app, 10), 0);
        name.setMinimumHeight(dp(app, 46));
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
        list(app, dialog, app.scenePage, app.sceneSlot, slot -> {
            dialog.dismiss();
            manage(app, slot);
        });
        dialog.actionButton("BACK", false, dialog::dismiss);
        dialog.actionButton("FACTORY", false, ()->{dialog.dismiss(); factory(app);});
        int empty = app.score.firstEmpty();
        if (empty >= 0 && app.score.scenes[app.sceneSlot] != null) {
            dialog.actionButton("SAVE AS", true, () -> {
                dialog.dismiss();
                name(app, empty, true);
            });
        }
        dialog.show();
    }

    private static void factory(FizrActivity app) {
        FizrDialog dialog=new FizrDialog(app,"ADD FACTORY SCENES");
        for(int i=0;i<FizrFactory.NAMES.length;i++) {
            final int index=i;
            Button entry=command(app,FizrFactory.NAMES[i]+"   ·   "+FizrFactory.ROUTING[i],()->{
                app.addFactory(index,index);
                dialog.dismiss();
                library(app);
            });
            entry.setSingleLine(false);
            entry.setMinimumHeight(dp(app,ACTION_HEIGHT));
            entry.setMinHeight(dp(app,ACTION_HEIGHT));
            dialog.body.addView(entry);
        }
        dialog.actionButton("BACK",false,()->{dialog.dismiss();library(app);});
        dialog.actionButton("ADD ALL",true,()->{
            app.addFactory(0,FizrFactory.NAMES.length-1);
            dialog.dismiss();
            library(app);
        });
        dialog.show();
    }

    static void list(FizrActivity app, FizrDialog dialog, int page, int selected, IntConsumer choose) {
        dialog.body.removeAllViews();
        int pages = app.score.scenes.length / FizrScore.PAGE_SIZE;
        if (pages > 1) {
            android.widget.LinearLayout row = new android.widget.LinearLayout(app);
            Button previous = key(app, "‹", () -> list(app, dialog, page - 1, selected, choose));
            Button next = key(app, "›", () -> list(app, dialog, page + 1, selected, choose));
            PopupInk.action(previous, false);
            PopupInk.action(next, false);
            previous.setContentDescription("Previous page of scenes");
            next.setContentDescription("Next page of scenes");
            previous.setEnabled(page > 0);
            next.setEnabled(page + 1 < pages);
            row.addView(previous);
            android.widget.TextView counter = label(app, (page + 1) + "/" + pages, DIM, 14);
            counter.setGravity(android.view.Gravity.CENTER);
            row.addView(counter, new android.widget.LinearLayout.LayoutParams(0, -1, 1));
            row.addView(next);
            dialog.body.addView(row);
        }
        int start = page * FizrScore.PAGE_SIZE;
        boolean empty = true;
        for (int i = start; i < start + FizrScore.PAGE_SIZE; i++) {
            if (app.score.scenes[i] == null) continue;
            final int slot = i;
            Button scene = key(app, (slot + 1) + "   " + app.score.title(slot), () -> choose.accept(slot));
            listRow(scene, slot == selected);
            dialog.body.addView(scene);
            empty = false;
        }
        if (empty) dialog.body.addView(label(app, "No saved scenes on this page.", DIM, 14));
    }

    private static Button command(FizrActivity app, String name, Runnable click) {
        Button button = key(app, name, click);
        listRow(button, false);
        return button;
    }

    static void manage(FizrActivity app, int slot) {
        FizrDialog dialog = new FizrDialog(app, app.score.title(slot));
        dialog.body.addView(command(app, "RECALL", () -> {
            dialog.dismiss();
            app.chooseScene(slot);
        }));
        dialog.body.addView(command(app, "RENAME", () -> {
            dialog.dismiss();
            name(app, slot, false);
        }));
        dialog.body.addView(command(app, "DELETE", () -> {
            dialog.dismiss();
            FizrDialog confirm = new FizrDialog(app, "DELETE SCENE");
            confirm.body.addView(
                label(app, "Remove " + app.score.title(slot) + ", its four clips and its sequence steps?", TEXT, 14));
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
