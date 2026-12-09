package com.s3g.fizr;

import android.content.Context;
import android.view.FocusFinder;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Locale;
import java.util.function.IntConsumer;
import java.util.function.IntFunction;
import java.util.function.IntSupplier;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPanel extends LinearLayout {
    private static final String[] PAGES = {"PATCH", "NODE", "MOTION", "MIX"};
    private final FizrActivity app;
    private final LinearLayout body;
    private final TextView readout;
    private final Button[] tabs = new Button[PAGES.length];
    private final Button run;
    private final ArrayList<Fader> controls = new ArrayList<>();
    private final ArrayList<Choice> choices = new ArrayList<>();
    private TextView heading;
    private int page, runStyle = -1;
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
        addView(footer);
        show(initialPage);
    }

    void show(int next) {
        endAdjustment();
        page = next;
        app.page = next;
        controls.clear();
        choices.clear();
        body.removeAllViews();
        heading = null;
        for (int i = 0; i < tabs.length; i++) tab(tabs[i], i == page);
        if (page == 0) patchPage();
        else if (page == 1) nodePage();
        else if (page == 2) motionPage();
        else mixPage();
        refresh();
    }

    private void patchPage() {
        LinearLayout views = row();
        choice(views, "GRID", () -> app.setWires(false), () -> app.wires ? 0 : 1);
        choice(views, "WIRES", () -> app.setWires(true), () -> app.wires ? 1 : 0);
        body.addView(views);
        section();
        LinearLayout tools = row();
        choice(tools, "PAINT", () -> app.setTools(false, app.editMotion), () -> app.trim ? 0 : 1);
        choice(tools, "TRIM", () -> app.setTools(true, app.editMotion), () -> app.trim ? 1 : 0);
        choice(tools, "GAIN", () -> app.setTools(app.trim, false), () -> app.editMotion ? 0 : 1);
        choice(tools, "WEIGHT", () -> app.setTools(app.trim, true), () -> app.editMotion ? 1 : 0);
        body.addView(tools);
        LinearLayout gain = row();
        fader(gain, "GAIN", -100, 100, () -> app.patch.value[app.route],
                value -> app.edit(app.route, value, false), FizrState::signed);
        fader(gain, "MOTION WEIGHT", -100, 100, () -> app.patch.value[MOTION + app.route],
                value -> app.edit(MOTION + app.route, value, false), FizrState::signed);
        body.addView(gain);
        LinearLayout brush = row();
        fader(brush, "BRUSH", -100, 100, () -> app.brush, app::setBrush,
                value -> value == 0 ? "ERASE" : FizrState.signed(value));
        LinearLayout actions = column(getContext());
        LinearLayout keys = row();
        share(keys, key(getContext(), "FLIP", () -> {
            int parameter = app.route + (app.editMotion ? MOTION : 0);
            app.edit(parameter, -app.patch.value[parameter], true);
        }), 42);
        share(keys, key(getContext(), "CLEAR", () -> app.edit(app.route + (app.editMotion ? MOTION : 0), 0, true)), 42);
        actions.addView(keys);
        LayoutParams place = new LayoutParams(0, -2, 1);
        place.leftMargin = dp(getContext(), 10);
        place.topMargin = dp(getContext(), 16);
        brush.addView(actions, place);
        body.addView(brush);
    }

    private void nodePage() {
        nodeRow();
        section();
        LinearLayout types = row();
        for (int i = 0; i < ENGINES.length; i++) {
            final int type = i;
            choice(types, ENGINES[i], () -> app.edit(node(app.node, KIND), type, true),
                    () -> app.patch.value[node(app.node, KIND)] == type ? 1 : 0);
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
                    () -> app.patch.value[SHAPE] == shape ? 1 : 0);
        }
        body.addView(modes);
        LinearLayout timings = row();
        parameter(timings, "DEPTH", () -> DEPTH);
        fader(timings, "RATE", 0, 100, () -> app.patch.value[RATE], rate -> app.edit(RATE, rate, false),
                rate -> String.format(Locale.US, "%.2f Hz", .03125 * Math.pow(2, 8.0 * rate / 100)));
        body.addView(timings);
        LinearLayout performance = row();
        choice(performance, "HOLD", () -> app.edit(HOLD, 1 - app.patch.value[HOLD], true), () -> app.patch.value[HOLD]);
        fader(performance, "ROUTE WEIGHT", -100, 100, () -> app.patch.value[MOTION + app.route],
                value -> app.edit(MOTION + app.route, value, false), FizrState::signed);
        body.addView(performance);
    }

    private void mixPage() {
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
        fader(row, name, min, 100, () -> app.patch.value[parameter.getAsInt()],
                value -> app.edit(parameter.getAsInt(), value, false), min < 0 ? FizrState::signed : value -> value + "%");
    }

    private void fader(LinearLayout row, String name, int low, int high, IntSupplier read, IntConsumer edit,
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
        controls.add(new Fader(fader, value, low, read, format));
        fader.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean user) {
                if (!user) return;
                edit.accept(low + progress);
                value.setText(format.apply(low + progress));
                if (!bar.isPressed()) app.savePatch();
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) { app.savePatch(); }
        });
    }

    private void choice(LinearLayout row, String name, Runnable action, IntSupplier test) {
        Button button = key(getContext(), name, action);
        choices.add(new Choice(button, test));
        share(row, button, 43);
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
            tabs[page].requestFocus();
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
            int value = control.read.getAsInt();
            if (value != control.shown) {
                control.shown = value;
                control.slider.setProgress(value - control.low);
                control.label.setText(control.format.apply(value));
            }
        }
        for (Choice choice : choices) {
            int selected = choice.test.getAsInt();
            if (selected != choice.shown) {
                choice.shown = selected;
                style(choice.button, selected == 1, false);
            }
        }
        int state = app.running ? 1 : 0;
        if (runStyle != state) {
            runStyle = state;
            run.setText(app.running ? "PAUSE" : "RUN");
            style(run, false, true);
        }
        status();
    }

    void status() {
        readout.setText(app.status);
        readout.setTextColor(app.statusError ? DANGER : DIM);
    }

    private static final class Fader {
        final SeekBar slider;
        final TextView label;
        final int low;
        final IntSupplier read;
        final IntFunction<String> format;
        int shown = Integer.MIN_VALUE;

        Fader(SeekBar slider, TextView label, int low, IntSupplier read, IntFunction<String> format) {
            this.slider = slider;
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
