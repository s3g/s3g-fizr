package com.s3g.fizr;

import android.graphics.drawable.InsetDrawable;
import android.text.TextUtils;
import android.view.FocusFinder;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.util.Locale;
import static com.s3g.fizr.FizrStyle.*;

/** The upper-screen scene arrangement. Row selection is independent of the audio playhead. */
final class FizrSequenceEditor extends LinearLayout {
    private final FizrActivity app;
    private final Button close, rate, add, remove, play, pause, stop, rewind;
    private final LinearLayout list;
    private FizrDialog activeDialog;
    private final TextView position, empty;
    private final StepRow[] steps = new StepRow[FizrScore.STEPS];
    private int revision = -1, selection = -2, playhead = -2, lastSlot = -2, transportState = -1, hatX, hatY;

    FizrSequenceEditor(FizrActivity owner) {
        super(owner);
        app = owner;
        setOrientation(VERTICAL);
        setBackgroundColor(BACK);
        setPadding(dp(app, 26), dp(app, 18), dp(app, 26), dp(app, 16));
        LinearLayout header = row(0);
        header.addView(label(app, "SEQUENCE", TEXT, 17), weighted(3, MENU_HEIGHT));
        rate = addKey(header, "STEP RATE", () -> editValue(-1), 2, MENU_HEIGHT);
        rate.setContentDescription("Step rate");
        close = addKey(header, "CLOSE VIEW", app::closeSequenceEditor, 1, MENU_HEIGHT);
        menuButton(close, false);
        View divider = new View(app);
        divider.setBackgroundColor(LINE);
        LayoutParams rule = new LayoutParams(-1, dp(app, 1));
        rule.topMargin = dp(app, 2);
        addView(divider, rule);

        LinearLayout tools = row(6);
        add = addKey(tools, "ADD SCENE", () -> chooseScene(app.score.length), 1, ACTION_HEIGHT);
        remove = addKey(tools, "REMOVE STEP", app::removeStep, 1, ACTION_HEIGHT);
        position = label(app, "", DIM, 14);
        position.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        position.setEllipsize(TextUtils.TruncateAt.END);
        tools.addView(position, weighted(3, ACTION_HEIGHT));

        LinearLayout transport = row(8);
        play = icon(transport, "▶", "Play", 0xff9be875, app::playSequence);
        pause = icon(transport, "Ⅱ", "Pause", 0xffffcc70, app::pauseSequence);
        stop = icon(transport, "■", "Stop", 0xffff8490, app::stopSequence);
        rewind = icon(transport, "↤", "Rewind", 0xffd2a9ff, app::rewindSequence);

        LinearLayout headings = row(6);
        for (String title : new String[]{"STEP", "SCENE", "STEP FADE", "MOVE"}) {
            TextView caption = label(app, title, DIM, 12);
            caption.setGravity(Gravity.CENTER);
            headings.addView(caption, weighted(title.equals("SCENE") ? 4 : title.equals("STEP") ? 1 : 2, 25));
        }
        ScrollView scroll = new ScrollView(app);
        list = column(app);
        scroll.addView(list);
        addView(scroll, new LayoutParams(-1, 0, 1));
        empty = label(app, "", DIM, 14);
        list.addView(empty, new LayoutParams(-1, dp(app, ACTION_HEIGHT)));
        for (int i = 0; i < steps.length; i++) steps[i] = new StepRow(i);
        refresh();
    }

    private LinearLayout row(int gap) {
        LinearLayout row = new LinearLayout(app);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LayoutParams size = new LayoutParams(-1, -2);
        size.topMargin = dp(app, gap);
        addView(row, size);
        return row;
    }

    private LayoutParams weighted(int weight, int height) {
        return new LayoutParams(0, dp(app, height), weight);
    }

    private Button addKey(LinearLayout row, String title, Runnable action, int weight, int height) {
        Button b = FizrStyle.key(app, title, action);
        LayoutParams size = weighted(weight, height);
        if (row.getChildCount() > 0) size.leftMargin = dp(app, GAP);
        row.addView(b, size);
        return b;
    }

    private Button icon(LinearLayout row, String glyph, String title, int color, Runnable action) {
        Button b = addKey(row, glyph, action, 1, 48);
        b.setContentDescription(title);
        transportButton(b, color);
        insetFace(b, 4);
        return b;
    }

    private void insetFace(Button button, int verticalDp) {
        int inset = dp(app, verticalDp);
        button.setBackground(new InsetDrawable(button.getBackground(), 0, inset, 0, inset));
    }

    private final class StepRow {
        final LinearLayout row;
        final Button number, name, fade, up, down;
        StepRow(int i) {
            row = new LinearLayout(app);
            LayoutParams size = new LayoutParams(-1, -2);
            size.bottomMargin = dp(app, GAP);
            list.addView(row, size);
            number = addKey(row, "", () -> app.chooseStep(i), 1, ACTION_HEIGHT);
            number.setContentDescription("Select step " + (i + 1));
            name = addKey(row, "", () -> { app.chooseStep(i); chooseScene(i); }, 4, ACTION_HEIGHT);
            name.setContentDescription("Assign scene to step " + (i + 1));
            name.setEllipsize(TextUtils.TruncateAt.END);
            fade = addKey(row, "", () -> { app.chooseStep(i); editValue(i); }, 2, ACTION_HEIGHT);
            fade.setContentDescription("Step fade " + (i + 1));
            option(fade, false);
            insetFace(fade, 4);
            action(name, PLOT, TEXT);
            name.setTypeface(mono(app, false));
            up = addKey(row, "↑", () -> app.moveStep(i, -1), 1, ACTION_HEIGHT);
            down = addKey(row, "↓", () -> app.moveStep(i, 1), 1, ACTION_HEIGHT);
            action(up, BACK, TEXT);
            action(down, BACK, TEXT);
            up.setContentDescription("Move step " + (i + 1) + " up");
            down.setContentDescription("Move step " + (i + 1) + " down");
        }
    }

    private String value(int step) {
        if (step < 0) {
            double hz = FizrScore.hertz(app.score.rate);
            return String.format(Locale.US, hz < 1 ? "%.3f Hz" : "%.2f Hz", hz);
        }
        int requested = FizrScore.milliseconds(app.score.fadeAt[step]);
        int limit = (int) Math.round(2000 / FizrScore.hertz(app.score.rate));
        return Math.min(requested, limit) + " ms" + (requested > limit ? " · CAP" : "");
    }

    private void chooseScene(int step) {
        if (step < 0 || step > app.score.length || step >= FizrScore.STEPS) return;
        FizrDialog dialog = new FizrDialog(app, step == app.score.length ? "ADD SCENE" : "ASSIGN SCENE");
        int assigned = step < app.score.length ? app.score.sceneAt[step] : -1;
        FizrScenes.list(app, dialog, assigned >= 0 ? assigned / FizrScore.PAGE_SIZE : app.scenePage, assigned, slot -> {
            dialog.dismiss();
            app.assignStep(step, slot);
            steps[step].number.requestFocusFromTouch();
        });
        dialog.actionButton("CANCEL", false, dialog::dismiss);
        openDialog(dialog);
    }

    private void openDialog(FizrDialog dialog) {
        if (activeDialog != null) activeDialog.dismiss();
        activeDialog = dialog;
        dialog.setOnDismissListener(ignored -> {
            if (activeDialog == dialog) activeDialog = null;
        });
        dialog.show();
    }

    @Override protected void onDetachedFromWindow() {
        if (activeDialog != null) activeDialog.dismiss();
        super.onDetachedFromWindow();
    }

    private void editValue(int step) {
        boolean tempo = step < 0;
        String title = tempo ? "STEP RATE" : "STEP FADE";
        FizrDialog dialog = new FizrDialog(app, title);
        TextView display = label(app, value(step), TEXT, 18);
        dialog.body.addView(display);
        int max = tempo ? FizrScore.RATE_MAX : FizrScore.FADE_MAX;
        SeekBar bar = slider(app, max);
        bar.setContentDescription(title);
        bar.setKeyProgressIncrement(1);
        bar.setProgress(tempo ? app.score.rate : app.score.fadeAt[step]);
        dialog.body.addView(bar, new LayoutParams(-1, dp(app, ACTION_HEIGHT)));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int n, boolean user) {
                if (!user) return;
                if (tempo) app.setSequenceRate(n); else app.setStepFade(step, n);
                display.setText(value(step));
            }
            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
        if (step == 0) dialog.body.addView(label(app, "Fade into step 1, including the return from the last step.", DIM, 12));
        dialog.actionButton("DONE", true, dialog::dismiss);
        openDialog(dialog);
    }

    void refresh() {
        FizrScore score = app.score;
        int state = !app.isSequencing() ? 0 : app.sequencePaused ? 2 : 1;
        int sounding = app.playingStep;
        boolean scoreChanged = revision != app.scoreRevision;
        if (!scoreChanged && playhead == sounding && lastSlot == app.playingSlot && selection == app.editStep && transportState == state) return;
        revision = app.scoreRevision;
        if (scoreChanged) {
            rate.setText("STEP RATE   " + value(-1));
            add.setEnabled(score.firstSaved() >= 0 && score.length < steps.length);
            remove.setEnabled(score.length > 0);
            empty.setVisibility(score.length == 0 ? VISIBLE : GONE);
            empty.setText(score.firstSaved() < 0 ? "Save a scene in Scenes, then choose Add Scene." : "Choose Add Scene to start the sequence.");
        }
        play.setEnabled(score.length > 0);
        play.setSelected(state == 1);
        pause.setEnabled(state != 0);
        pause.setSelected(state == 2);
        rewind.setEnabled(state != 0);
        stop.setEnabled(state != 0);
        String where = sounding >= 0 && sounding < score.length ? "  " + (sounding + 1) + "/" + score.length + " · " + score.title(app.playingSlot) : "";
        position.setText((state == 0 ? "STOPPED" : state == 2 ? "PAUSED" : "PLAY") + where);
        for (int i = 0; i < steps.length; i++) {
            StepRow s = steps[i];
            if (scoreChanged) {
                s.row.setVisibility(i < score.length ? VISIBLE : GONE);
                if (i >= score.length) continue;
                s.name.setText(score.title(score.sceneAt[i]));
                s.fade.setText(value(i));
                s.up.setEnabled(i > 0);
                s.down.setEnabled(i + 1 < score.length);
            }
            if (i >= score.length) continue;
            if (scoreChanged || i == playhead || i == sounding)
                s.number.setText((i == sounding ? (state == 2 ? "Ⅱ " : "▶ ") : "") + (i + 1));
            if (scoreChanged || i == selection || i == app.editStep) tab(s.number, i == app.editStep);
        }
        lastSlot = app.playingSlot;
        playhead = sounding;
        selection = app.editStep;
        transportState = state;
    }

    void focusFirst() { (add.isEnabled() ? add : close).requestFocusFromTouch(); }

    private void navigate(int direction) {
        View current = findFocus();
        if (current == null) { focusFirst(); return; }
        View next = FocusFinder.getInstance().findNextFocus(this, current, direction);
        if (next != null) next.requestFocusFromTouch();
    }

    boolean motion(MotionEvent e) {
        int x = Math.round(e.getAxisValue(MotionEvent.AXIS_HAT_X)), y = Math.round(e.getAxisValue(MotionEvent.AXIS_HAT_Y));
        if (x != 0 && x != hatX) navigate(x > 0 ? FOCUS_RIGHT : FOCUS_LEFT);
        if (y != 0 && y != hatY) navigate(y > 0 ? FOCUS_DOWN : FOCUS_UP);
        hatX = x; hatY = y;
        return true;
    }

    boolean key(KeyEvent e) {
        int key = e.getKeyCode();
        if (key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_BUTTON_B) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) app.closeSequenceEditor();
            return true;
        }
        if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_LEFT: navigate(FOCUS_LEFT); break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: navigate(FOCUS_RIGHT); break;
            case KeyEvent.KEYCODE_DPAD_UP: navigate(FOCUS_UP); break;
            case KeyEvent.KEYCODE_DPAD_DOWN: navigate(FOCUS_DOWN); break;
            case KeyEvent.KEYCODE_BUTTON_START:
                if (e.getRepeatCount() == 0) {
                    if (app.isSequencing() && !app.sequencePaused) app.pauseSequence(); else app.playSequence();
                }
                break;
            case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_BUTTON_SELECT: case KeyEvent.KEYCODE_BUTTON_A:
                if (e.getRepeatCount() == 0) {
                    View focus = findFocus();
                    if (focus != null) focus.performClick(); else focusFirst();
                }
                break;
            default: return false;
        }
        return true;
    }
}
