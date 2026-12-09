package com.s3g.fizr;

import android.content.Context;
import android.view.FocusFinder;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Locale;
import java.util.function.IntConsumer;
import java.util.function.IntFunction;
import java.util.function.IntSupplier;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPanel extends LinearLayout {
    static final int MIX_PAGE = 3, SCENES_PAGE = 5, PROJECT_PAGE = 6;
    private static final String[] PAGES = {"PATCH", "NODE", "MOTION", "MIX", "METERS", "SCENES", "PROJECT"};
    private final FizrActivity app;
    private final LinearLayout body;
    private final TextView readout;
    private final Button[] tabs = new Button[PAGES.length];
    private final Button run, analysis, capture;
    private Button linkFolder, saveCurrent, saveProject, openProject, copyTakes, webTransfer, wave, upperVideo, bothVideo;
    private TextView folderStatus;
    private final ArrayList<Fader> controls = new ArrayList<>();
    private final ArrayList<Choice> choices = new ArrayList<>();
    private TextView heading;
    private Button undoRandom;
    private final Button[] sceneButtons = new Button[FizrScore.SCENES];
    private final Button[] stepButtons = new Button[FizrScore.STEPS];
    private Button sceneSave, sceneDuplicate, sequencePlay, stepAdd, stepRemove;
    private Fader sequenceFade, clipLength;
    private Button clipRecord, clipToggle, clipClear;
    private SeekBar motionRateControl;
    private int motionRange = -1;
    private FizrMeterView meters;
    private int page, runStyle = -1, analysisStyle = -1;
    private SeekBar adjusting;

    FizrPanel(Context context, FizrActivity activity, int initialPage) {
        super(context);
        app = activity;
        setOrientation(VERTICAL);
        setBackgroundColor(BACK);
        setPadding(dp(context, 14), dp(context, 7), dp(context, 14), dp(context, 5));
        LinearLayout header = row();
        for (int i = 0; i < tabs.length; i++) {
            final int selected = i;
            Button tab = key(context, PAGES[i], () -> show(selected));
            tabs[i] = tab;
            share(header, tab, 46);
        }
        addView(header);
        rule(this, 5);

        ScrollView scroll = new ScrollView(context);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setFillViewport(true);
        body = column(context);
        scroll.addView(body, new ScrollView.LayoutParams(-1, -2));
        addView(scroll, new LayoutParams(-1, 0, 1));

        readout = label(context, "", DIM, 12);
        addView(readout, new LayoutParams(-1, dp(context, 26)));
        rule(this, 4);
        LinearLayout footer = row();
        run = key(context, "RUN", app::toggle);
        share(footer, run, 51);
        share(footer, key(context, "STRIKE", () -> app.strike(false)), 51);
        share(footer, key(context, "FRACTURE", () -> app.strike(true)), 51);
        Button panic = key(context, "PANIC", app::panic);
        panic.setTextColor(DANGER);
        share(footer, panic, 51);
        analysis = key(context, "ANALYSIS", app::toggleAnalysis);
        share(footer, analysis, 51);
        capture = key(context, "CAPTURE", app::captureButton);
        share(footer, capture, 51);
        for (int i = 0; i < footer.getChildCount(); i++) ((Button) footer.getChildAt(i)).setTextSize(12);
        addView(footer);
        show(initialPage);
        focusControls(!app.matrixFocus);
    }

    void show(int next) {
        endAdjustment();
        page = next;
        app.setPanelPage(next);
        controls.clear();
        choices.clear();
        body.removeAllViews();
        heading = null;
        undoRandom = null;
        sceneSave = sceneDuplicate = sequencePlay = stepAdd = stepRemove = null;
        sequenceFade = clipLength = null;
        clipRecord = clipToggle = clipClear = null;
        motionRateControl = null;
        Arrays.fill(sceneButtons, null);
        Arrays.fill(stepButtons, null);
        meters = null;
        linkFolder = saveCurrent = saveProject = openProject = copyTakes = webTransfer = wave = upperVideo = bothVideo = null;
        folderStatus = null;
        for (int i = 0; i < tabs.length; i++) tab(tabs[i], i == page);
        if (page == 0) patchPage();
        else if (page == 1) nodePage();
        else if (page == 2) motionPage();
        else if (page == MIX_PAGE) mixPage();
        else if (page == 4) {
            meters = new FizrMeterView(getContext(), app);
            body.addView(meters, new LayoutParams(-1, -2, 1));
        } else if (page == PROJECT_PAGE) projectPage();
        else scenePage();
        refresh();
    }

    private void patchPage() {
        LinearLayout views = row();
        choice(views, "GRID", () -> app.setWires(false), () -> app.wires ? 0 : 1);
        choice(views, "WIRES", () -> app.setWires(true), () -> app.wires ? 1 : 0);
        share(views, key(getContext(), "RND", app::randomize), 43);
        undoRandom = key(getContext(), "UNDO RND", app::undoRandomize);
        share(views, undoRandom, 43);
        body.addView(views);
        section();
        LinearLayout tools = row();
        choice(tools, "PAINT", () -> {
            app.setPadEditsRoute(false);
            app.setTools(false, app.editMotion);
        }, () -> !app.trim && !app.padEditsRoute ? 1 : 0);
        choice(tools, "TRIM", () -> app.setTools(true, app.editMotion), () -> app.trim ? 1 : 0);
        choice(tools, "GAIN", () -> app.setTools(app.trim, false), () -> app.editMotion ? 0 : 1);
        choice(tools, "MOD", () -> app.setTools(app.trim, true), () -> app.editMotion ? 1 : 0);
        body.addView(tools);
        LinearLayout gain = row();
        fader(gain, "GAIN", -100, 100, () -> app.displayedValue(app.route),
                value -> app.edit(app.route, value, false), FizrState::signed);
        fader(gain, "ROUTE MOD", -100, 100, () -> app.displayedValue(MOTION + app.route),
                value -> app.edit(MOTION + app.route, value, false), FizrState::signed);
        body.addView(gain);
        LinearLayout brush = row();
        fader(brush, "BRUSH GAIN", -100, 100, () -> app.brushGain,
                value -> app.setBrush(value, app.brushWeight), FizrState::signed);
        fader(brush, "BRUSH MOD", -100, 100, () -> app.brushWeight,
                value -> app.setBrush(app.brushGain, value), FizrState::signed);
        body.addView(brush);
        LinearLayout keys = row();
        share(keys, key(getContext(), "FLIP", () -> {
            int parameter = app.activeParameter();
            app.edit(parameter, -app.displayedValue(parameter), true);
        }), 42);
        share(keys, key(getContext(), "CLEAR", () -> app.edit(app.activeParameter(), 0, true)), 42);
        Fader fade = fader(keys, "ROUTE FADE", 0, FizrActivity.MAX_ROUTE_FADE_MS, () -> app.routeFadeMs,
                app::setRouteFadeMs, value -> value + " ms");
        fade.slider.setKeyProgressIncrement(5);
        body.addView(keys);
    }

    private void nodePage() {
        nodeRow();
        section();
        LinearLayout types = row();
        for (int i = 0; i < ENGINES.length; i++) {
            final int type = i;
            choice(types, ENGINES[i], () -> app.edit(node(app.node, KIND), type, true),
                    () -> app.displayedValue(node(app.node, KIND)) == type ? 1 : 0);
        }
        body.addView(types);
        nodeFaders("LEVEL", LEVEL, "DRIVE", DRIVE);
        nodeFaders("TUNE", TUNE, "COLOR", MATERIAL);
    }

    private void nodeFaders(String first, int a, String second, int b) {
        LinearLayout row = row();
        parameter(row, first, () -> node(app.node, a));
        parameter(row, second, () -> node(app.node, b));
        body.addView(row);
    }

    private void motionPage() {
        section();
        LinearLayout modes = row();
        for (int i = 0; i < SHAPES.length; i++) {
            final int shape = i;
            choice(modes, SHAPES[i], () -> app.edit(SHAPE, shape, true),
                    () -> app.displayedValue(SHAPE) == shape ? 1 : 0);
        }
        body.addView(modes);
        LinearLayout responses = row();
        for (int i = 0; i < RESPONSES.length; i++) {
            final int response = i;
            choice(responses, RESPONSES[i], () -> app.edit(RESPONSE, response, true),
                    () -> app.displayedValue(RESPONSE) == response ? 1 : 0);
        }
        choice(responses, "RATE ×1", () -> app.edit(FAST, 0, true), () -> app.displayedValue(FAST) == 0 ? 1 : 0);
        choice(responses, "RATE ×8", () -> app.edit(FAST, 1, true), () -> app.displayedValue(FAST));
        body.addView(responses);
        LinearLayout timings = row();
        parameter(timings, "DEPTH", () -> DEPTH);
        motionRateControl = fader(timings, "RATE", 0, 100, () -> app.displayedValue(RATE), rate -> app.edit(RATE, rate, false),
                this::motionRate).slider;
        body.addView(timings);
        LinearLayout performance = row();
        choice(performance, "HOLD", () -> app.edit(HOLD, 1 - app.displayedValue(HOLD), true), () -> app.displayedValue(HOLD));
        fader(performance, "ROUTE MOD", -100, 100, () -> app.displayedValue(MOTION + app.route),
                value -> app.edit(MOTION + app.route, value, false), FizrState::signed);
        body.addView(performance);
    }

    private String motionRate(int rate) {
        double base = app.displayedValue(FAST) == 0 ? .03125 : .25;
        return String.format(Locale.US, "%.2f Hz", base * Math.pow(2, 8.0 * rate / 100));
    }

    private void mixPage() {
        LinearLayout modes = row();
        choice(modes, "LEVELS", () -> mixMode(false), () -> app.mixPanPage ? 0 : 1);
        choice(modes, "PAN", () -> mixMode(true), () -> app.mixPanPage ? 1 : 0);
        body.addView(modes);
        rule(body, 4);
        if (app.mixPanPage) {
            LinearLayout options = row();
            choice(options, "LINEAR", () -> app.edit(PAN_MODE, 0, true), () -> app.displayedValue(PAN_MODE) == 0 ? 1 : 0);
            choice(options, "RING", () -> app.edit(PAN_MODE, 1, true), () -> app.displayedValue(PAN_MODE));
            share(options, key(getContext(), "RESET RING", app::resetPan), 43);
            body.addView(options);
            LinearLayout angles = row();
            SeekBar rotation = fader(angles, "ROTATION", 0, 359, () -> app.displayedValue(PAN_ROTATION),
                    app::rotatePan, value -> value + "°").slider;
            rotation.setKeyProgressIncrement(1);
            body.addView(angles);
            return;
        }
        LinearLayout levels = row();
        parameter(levels, "OUTPUT", () -> OUT);
        parameter(levels, "REGEN", () -> REGEN);
        body.addView(levels);
        section();
        nodeRow();
        LinearLayout selected = row();
        parameter(selected, "NODE LEVEL", () -> node(app.node, LEVEL));
        parameter(selected, "NODE DRIVE", () -> node(app.node, DRIVE));
        body.addView(selected);
    }

    private void mixMode(boolean pan) {
        if (app.mixPanPage == pan) return;
        app.setMixPanPage(pan);
        show(page);
    }

    private void projectPage() {
        folderStatus = label(getContext(), "", DIM, 12);
        folderStatus.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);
        body.addView(folderStatus, new LayoutParams(-1, dp(getContext(), 26)));
        LinearLayout storage = row();
        linkFolder = key(getContext(), "SET FOLDER", app.files::chooseFolder);
        saveCurrent = key(getContext(), "SAVE CURRENT", app.files::saveCurrent);
        saveProject = key(getContext(), "SAVE AS", app.files::saveProject);
        openProject = key(getContext(), "OPEN", app.files::openProject);
        share(storage, linkFolder, 44);
        share(storage, saveCurrent, 44);
        share(storage, saveProject, 44);
        share(storage, openProject, 44);
        body.addView(storage);
        rule(body, 7);
        TextView format = label(getContext(), "PERFORMANCE RECORDING", DIM, 12);
        body.addView(format, new LayoutParams(-1, dp(getContext(), 27)));
        LinearLayout takes = row();
        wave = key(getContext(), "STEREO WAV", () -> app.recording.start(FizrRecording.WAV));
        upperVideo = key(getContext(), "UPPER MP4", () -> app.recording.start(FizrRecording.UPPER));
        bothVideo = key(getContext(), "BOTH MP4", () -> app.recording.start(FizrRecording.BOTH));
        share(takes, wave, 48);
        share(takes, upperVideo, 48);
        share(takes, bothVideo, 48);
        body.addView(takes);
        LinearLayout exports = row();
        copyTakes = key(getContext(), "COPY TAKES", app.recording::copyPending);
        webTransfer = key(getContext(), "WEB TRANSFER", app.files::webTransfer);
        share(exports, copyTakes, 44);
        share(exports, webTransfer, 44);
        body.addView(exports);
    }

    private void refreshProject() {
        String caption = app.recording.buttonLabel();
        if (!caption.contentEquals(capture.getText())) {
            capture.setText(caption);
            style(capture, app.recording.active(), false);
        }
        if (folderStatus == null) return;
        boolean active = app.recording.active(), busy = app.files.busy();
        int pending = app.recording.pendingCount();
        String current = app.files.currentProjectName();
        String location = !current.isEmpty() ? "CURRENT  /  " + current
                : app.files.linked() ? "s3g FIZR  /  PROJECTS + RECORDINGS" : "CHOOSE DOCUMENTS TO SHARE FILES";
        if (!location.contentEquals(folderStatus.getText())) folderStatus.setText(location);
        available(linkFolder, !busy && !active);
        available(saveCurrent, !busy);
        available(saveProject, !busy);
        available(openProject, !busy);
        available(wave, !active);
        available(upperVideo, !active);
        available(bothVideo, !active && app.captureLower() != null);
        buttonText(copyTakes, pending == 0 ? "COPY TAKES" : "COPY TAKES (" + pending + ")");
        available(copyTakes, !busy && pending > 0);
        buttonText(webTransfer, app.files.webTransferStarting() ? "STARTING..." :
                app.files.webTransferActive() ? "WEB TRANSFER ON" : "WEB TRANSFER");
        available(webTransfer, !app.files.webTransferStarting());
    }

    private void scenePage() {
        LinearLayout modes = row();
        choice(modes, "LIVE", () -> selectScenePage(false), () -> app.sequencePage ? 0 : 1);
        choice(modes, "SEQ", () -> selectScenePage(true), () -> app.sequencePage ? 1 : 0);
        body.addView(modes);
        rule(body, 4);
        if (app.sequencePage) sequencePage();
        else liveScenes();
    }

    private void selectScenePage(boolean sequence) {
        if (app.sequencePage == sequence) return;
        app.setSequencePage(sequence);
        show(page);
    }

    private void liveScenes() {
        for (int start = 0; start < FizrScore.SCENES; start += 4) {
            LinearLayout slots = row();
            for (int i = start; i < start + 4; i++) {
                final int slot = i;
                sceneButtons[i] = choice(slots, number(i), () -> app.chooseScene(slot),
                        () -> app.sceneSlot == slot ? 1 : 0);
            }
            body.addView(slots);
        }
        rule(body, 4);
        LinearLayout actions = row();
        sceneSave = key(getContext(), "SAVE", app::saveScene);
        sceneDuplicate = key(getContext(), "DUPLICATE", app::duplicateScene);
        share(actions, sceneSave, 43);
        share(actions, sceneDuplicate, 43);
        body.addView(actions);
        LinearLayout timings = row();
        SeekBar fade = fader(timings, "RECALL FADE", 0, FizrScore.FADE_MAX,
                () -> app.score.liveFade, app::setLiveFade, FizrPanel::fadeText).slider;
        fade.setKeyProgressIncrement(1);
        clipLength = fader(timings, "CLIP LENGTH", FizrClip.MIN_LENGTH, FizrClip.MAX_LENGTH,
                () -> app.selectedClip().length, app::setClipLength, value -> String.format(Locale.US, "%.2f s", value / 1000.0));
        clipLength.slider.setKeyProgressIncrement(100);
        body.addView(timings);
        LinearLayout clipActions = row();
        clipRecord = choice(clipActions, "REC CLIP", app::toggleClipRecord, () -> app.recordClipSlot >= 0 ? 2 : 0);
        clipToggle = choice(clipActions, "CLIP ON", app::toggleClipEnabled, () -> app.selectedClip().enabled ? 1 : 0);
        clipClear = key(getContext(), "CLEAR CLIP", app::clearClip);
        share(clipActions, clipClear, 43);
        body.addView(clipActions);
    }

    private void sequencePage() {
        for (int start = 0; start < FizrScore.STEPS; start += 8) {
            LinearLayout steps = row();
            for (int i = start; i < start + 8; i++) {
                final int step = i;
                stepButtons[i] = choice(steps, number(i), () -> app.chooseStep(step),
                        () -> app.playingStep == step ? 2 : app.editStep == step ? 1 : 0);
                stepButtons[i].setTextSize(12);
            }
            body.addView(steps);
        }
        LinearLayout assign = row();
        assign.addView(label(getContext(), "SCENE", DIM, 12),
                new LayoutParams(dp(getContext(), 53), -1));
        for (int i = 0; i < FizrScore.SCENES; i++) {
            final int slot = i;
            sceneButtons[i] = choice(assign, number(i), () -> app.assignStep(slot),
                    () -> app.editStep < app.score.length && app.score.sceneAt[app.editStep] == slot ? 1 : 0);
            sceneButtons[i].setTextSize(12);
        }
        body.addView(assign);

        rule(body, 4);
        LinearLayout timings = row();
        fader(timings, "STEP RATE", 0, FizrScore.RATE_MAX, () -> app.score.rate, app::setSequenceRate,
                value -> String.format(Locale.US, value < 400 ? "%.3f Hz" : "%.2f Hz", FizrScore.hertz(value)));
        sequenceFade = fader(timings, "CROSSFADE", 0, FizrScore.FADE_MAX,
                () -> app.editStep < app.score.length ? app.score.fadeAt[app.editStep] : 0, app::setStepFade,
                this::sequenceFadeText);
        sequenceFade.slider.setKeyProgressIncrement(1);
        body.addView(timings);

        LinearLayout actions = row();
        sequencePlay = choice(actions, "PLAY SEQ", app::toggleSequence, () -> app.isSequencing() ? 2 : 0);
        stepAdd = key(getContext(), "ADD STEP", app::addStep);
        stepRemove = key(getContext(), "REMOVE", app::removeStep);
        share(actions, stepAdd, 43);
        share(actions, stepRemove, 43);
        body.addView(actions);
    }

    private static String fadeText(int value) {
        return value == 0 ? "0 ms · CUT" : FizrScore.milliseconds(value) + " ms";
    }

    private String sequenceFadeText(int value) {
        int limit = (int) Math.round(2000.0 / FizrScore.hertz(app.score.rate));
        return FizrScore.milliseconds(value) > limit ? limit + " ms · CAP" : fadeText(value);
    }

    private void refreshScore() {
        if (sceneSave != null) {
            boolean saved = app.score.scenes[app.sceneSlot] != null;
            buttonText(sceneSave, saved ? "UPDATE" : "SAVE");
            available(sceneDuplicate, saved && app.score.firstEmpty() >= 0);
            boolean hasClip = saved && !app.selectedClip().lanes.isEmpty();
            buttonText(clipRecord, app.recordClipSlot >= 0 ? "STOP REC" : "REC CLIP");
            buttonText(clipToggle, app.selectedClip().enabled ? "CLIP ON" : "CLIP OFF");
            available(clipRecord, saved);
            available(clipToggle, hasClip || app.recordClipSlot >= 0);
            available(clipClear, hasClip);
            clipLength.slider.setEnabled(saved);
            clipLength.slider.setAlpha(saved ? 1f : .48f);
            for (int i = 0; i < sceneButtons.length; i++) {
                buttonText(sceneButtons[i], number(i) + (app.score.scenes[i] == null ? "  —" : ""));
            }
        }
        if (sequencePlay == null) return;
        FizrScore score = app.score;
        buttonText(sequencePlay, app.isSequencing() ? "STOP SEQ" : "PLAY SEQ");
        available(sequencePlay, score.length > 0);
        available(stepAdd, score.length < FizrScore.STEPS && score.firstSaved() >= 0);
        available(stepRemove, app.editStep < score.length);
        String name = app.editStep == 0 ? "LOOP XFADE" : "CROSSFADE";
        if (!name.contentEquals(sequenceFade.title.getText())) {
            sequenceFade.title.setText(name);
            sequenceFade.slider.setContentDescription(name);
        }
        String time = sequenceFadeText(sequenceFade.read.getAsInt());
        if (!time.contentEquals(sequenceFade.label.getText())) sequenceFade.label.setText(time);
        sequenceFade.slider.setEnabled(app.editStep < score.length);
        sequenceFade.slider.setAlpha(sequenceFade.slider.isEnabled() ? 1f : .48f);
        for (int i = 0; i < stepButtons.length; i++) {
            String scene = i < score.length ? "·" + (score.sceneAt[i] + 1) : "";
            buttonText(stepButtons[i], number(i) + scene);
            available(stepButtons[i], i <= score.length);
        }
        for (int i = 0; i < sceneButtons.length; i++) available(sceneButtons[i], score.scenes[i] != null);
    }

    private static void available(Button button, boolean enabled) {
        if (button.isEnabled() == enabled) return;
        button.setEnabled(enabled);
        button.setAlpha(enabled ? 1f : .48f);
    }

    private static void buttonText(Button button, String text) {
        if (!text.contentEquals(button.getText())) button.setText(text);
    }

    private static String number(int index) { return index < 9 ? "0" + (index + 1) : Integer.toString(index + 1); }

    private void nodeRow() {
        LinearLayout nodes = row();
        for (int i = 0; i < NODES; i++) {
            final int node = i;
            choice(nodes, Integer.toString(i + 1), () -> app.selectNode(node), () -> app.node == node ? 1 : 0);
        }
        body.addView(nodes);
    }

    private void section() {
        rule(body, 6);
        heading = label(getContext(), "", DIM, 12);
        body.addView(heading, new LayoutParams(-1, dp(getContext(), 25)));
    }

    private void rule(LinearLayout layout, int margin) {
        View line = new View(getContext());
        line.setBackgroundColor(LINE);
        LayoutParams size = new LayoutParams(-1, Math.max(1, dp(getContext(), .6f)));
        size.topMargin = dp(getContext(), margin);
        layout.addView(line, size);
    }

    private void parameter(LinearLayout row, String name, IntSupplier parameter) {
        int min = minimum(parameter.getAsInt());
        fader(row, name, min, 100, () -> app.displayedValue(parameter.getAsInt()),
                value -> app.edit(parameter.getAsInt(), value, false), min < 0 ? FizrState::signed : value -> value + "%");
    }

    private Fader fader(LinearLayout row, String name, int low, int high, IntSupplier read, IntConsumer edit,
                       IntFunction<String> format) {
        Context c = getContext();
        LinearLayout column = column(c);
        LinearLayout title = row();
        TextView label = label(c, name, DIM, 12);
        title.addView(label);
        TextView value = label(c, "", HIT, 13);
        value.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        title.addView(value, new LayoutParams(0, -1, 1));
        column.addView(title, new LayoutParams(-1, dp(c, 22)));
        SeekBar fader = slider(c, high - low);
        fader.setContentDescription(name);
        fader.setKeyProgressIncrement(2);
        column.addView(fader, new LayoutParams(-1, dp(c, 39)));
        LayoutParams place = new LayoutParams(0, -2, 1);
        if (row.getChildCount() != 0) place.leftMargin = dp(c, 10);
        place.topMargin = dp(c, 3);
        row.addView(column, place);
        Fader control = new Fader(fader, label, value, low, read, format);
        controls.add(control);
        fader.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean user) {
                if (!user) return;
                edit.accept(low + progress);
                value.setText(format.apply(low + progress));
                if (!bar.isPressed()) app.savePatch();
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) {
                app.savePatch();
                refresh();
            }
        });
        return control;
    }

    private Button choice(LinearLayout row, String name, Runnable action, IntSupplier test) {
        Button button = key(getContext(), name, action);
        choices.add(new Choice(button, test));
        share(row, button, 43);
        return button;
    }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        return row;
    }

    private void share(LinearLayout row, View view, int height) {
        LayoutParams size = new LayoutParams(0, dp(getContext(), height), 1);
        if (row.getChildCount() != 0) size.leftMargin = dp(getContext(), 5);
        row.addView(view, size);
    }

    boolean navigate(KeyEvent event) {
        int key = event.getKeyCode();
        boolean activate = key == KeyEvent.KEYCODE_BUTTON_SELECT || key == KeyEvent.KEYCODE_DPAD_CENTER
                || key == KeyEvent.KEYCODE_BUTTON_A;
        int direction;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_LEFT: direction = View.FOCUS_LEFT; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: direction = View.FOCUS_RIGHT; break;
            case KeyEvent.KEYCODE_DPAD_UP: direction = View.FOCUS_UP; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: direction = View.FOCUS_DOWN; break;
            default:
                if (!activate) return false;
                direction = 0;
        }
        if (event.getAction() != KeyEvent.ACTION_DOWN) return true;
        View current = findFocus();
        if (current == null || current == this) {
            tabs[page].requestFocusFromTouch();
            return true;
        }
        if (activate) {
            if (event.getRepeatCount() != 0) return true;
            boolean wasAdjusting = current == adjusting;
            endAdjustment();
            if (current instanceof SeekBar && !wasAdjusting) {
                adjusting = (SeekBar) current;
                adjusting.setBackground(block(getContext(), PANEL, HIT));
            } else if (!(current instanceof SeekBar)) current.performClick();
        } else if (current == adjusting && (direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT)) {
            adjusting.onKeyDown(key, event);
        } else {
            endAdjustment();
            View next = FocusFinder.getInstance().findNextFocus(this, current, direction);
            if (next != null) next.requestFocus();
        }
        return true;
    }

    void focusControls(boolean enabled) {
        endAdjustment();
        setDescendantFocusability(enabled ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (enabled) {
            tabs[page].requestFocusFromTouch();
        } else {
            View focused = findFocus();
            if (focused != null) focused.clearFocus();
        }
    }

    void refreshMeters() {
        if (meters != null) meters.invalidate();
    }

    private void endAdjustment() {
        if (adjusting == null) return;
        adjusting.setBackground(null);
        adjusting = null;
    }

    void refresh() {
        if (heading != null) {
            String route = "S" + (app.route % NODES + 1) + " → D" + (app.route / NODES + 1);
            heading.setText(page == 1 || page == 3 ? "NODE " + (app.node + 1) : "ROUTE  " + route);
        }
        for (Fader control : controls) {
            if (control.slider.isPressed()) continue;
            int value = control.read.getAsInt();
            boolean changed = value != control.shown;
            if (changed) {
                control.shown = value;
                control.slider.setProgress(value - control.low);
            }
            if (changed || (control.slider == motionRateControl && motionRange != app.displayedValue(FAST))) {
                control.label.setText(control.format.apply(value));
            }
        }
        motionRange = app.displayedValue(FAST);
        for (Choice choice : choices) {
            int selected = choice.test.getAsInt();
            if (selected != choice.shown) {
                choice.shown = selected;
                style(choice.button, selected != 0, selected == 2);
            }
        }
        refreshScore();
        refreshProject();
        if (undoRandom != null) {
            boolean available = app.canUndoRandomize();
            undoRandom.setEnabled(available);
            undoRandom.setAlpha(available ? 1 : .48f);
        }
        int state = app.running ? 1 : 0;
        if (runStyle != state) {
            runStyle = state;
            run.setText(app.running ? "PAUSE" : "RUN");
            style(run, false, true);
        }
        int analysisState = app.analysisVisible() ? 1 : 0;
        if (analysisStyle != analysisState) {
            analysisStyle = analysisState;
            style(analysis, analysisState == 1, false);
        }
        status();
    }

    void status() {
        String text = app.status;
        if (!app.fileNotice.isEmpty()) text = app.fileNotice;
        if (!app.statusError && app.recordClipSlot >= 0) text = app.clipStatus();
        if (app.recording.active()) text = app.recording.status();
        if (!text.contentEquals(readout.getText())) readout.setText(text);
        readout.setTextColor(app.statusError ? DANGER : DIM);
    }

    private static final class Fader {
        final SeekBar slider;
        final TextView title, label;
        final int low;
        final IntSupplier read;
        final IntFunction<String> format;
        int shown = Integer.MIN_VALUE;

        Fader(SeekBar slider, TextView title, TextView label, int low, IntSupplier read, IntFunction<String> format) {
            this.slider = slider;
            this.title = title;
            this.label = label;
            this.low = low;
            this.read = read;
            this.format = format;
        }
    }

    private static final class Choice {
        final Button button;
        final IntSupplier test;
        int shown = -1;

        Choice(Button button, IntSupplier test) { this.button = button; this.test = test; }
    }
}
