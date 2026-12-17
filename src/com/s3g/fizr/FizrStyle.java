package com.s3g.fizr;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.Color;
import android.graphics.drawable.ClipDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.util.TypedValue;
import android.text.TextUtils;
import android.graphics.drawable.Drawable;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

final class FizrStyle {
    static final int BACK = 0xff131614, PANEL = 0xff1d231e, PLOT = 0xff101411, LINE = 0xff3a453b;
    static final int DIM = 0xffa4b1a5, TEXT = 0xffeaf0e5, HIT = 0xffd8f1a6;
    static final int POS = 0xffefa573, NEG = 0xff80cddb, DANGER = 0xffeb8277;
    static final int ACTIVE = 0xff2f3d2f, RECORD = 0xffffa89b;
    private static final int SCENE_SLOT = 0xff293747, SCENE_CURRENT = 0xff3d5368, SCENE_EMPTY = 0xff202930;
    static final int MENU_HEIGHT = 46;
    static final int ACTION_HEIGHT = 42, GAP = 5;
    private static Typeface regular, medium;

    static final int MOD_POS = 0xffc7a2f0, MOD_NEG = 0xff84ca92;

    static int modulationColor(int value) { return value == 0 ? DIM : value > 0 ? MOD_POS : MOD_NEG; }

    private FizrStyle() {}

    static int dp(Context c, float value) {
        return Math.round(value * c.getResources().getDisplayMetrics().density);
    }

    static Typeface mono(Context context, boolean emphasized) {
        if (regular == null) {
            regular = Typeface.createFromAsset(context.getAssets(), "fonts/IBMPlexMono-Regular.ttf");
            medium = Typeface.createFromAsset(context.getAssets(), "fonts/IBMPlexMono-Medium.ttf");
        }
        return emphasized ? medium : regular;
    }

    static TextView label(Context context, String value, int color, float size) {
        TextView label = new TextView(context);
        label.setTypeface(mono(context, false));
        label.setTextColor(color);
        label.setTextSize(size);
        label.setText(value);
        label.setGravity(Gravity.CENTER_VERTICAL);
        label.setIncludeFontPadding(false);
        label.setSingleLine();
        return label;
    }

    static LinearLayout column(Context c) {
        LinearLayout layout = new LinearLayout(c);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    static Button key(Context c, String label, Runnable action) {
        Button button = button(c, label);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    static Button button(Context c, String label) {
        Button button = new Button(c);
        button.setText(label);
        button.setAllCaps(true);
        button.setIncludeFontPadding(false);
        button.setGravity(Gravity.CENTER);
        button.setTypeface(mono(c, true));
        button.setSingleLine();
        button.setHorizontallyScrolling(false);
        button.setAutoSizeTextTypeUniformWithConfiguration(10, 14, 1, TypedValue.COMPLEX_UNIT_SP);
        button.setStateListAnimator(null);
        button.setBackgroundTintList(null);
        button.setMinimumWidth(0);
        button.setMinWidth(0);
        button.setMinimumHeight(dp(c, ACTION_HEIGHT));
        button.setMinHeight(dp(c, ACTION_HEIGHT));
        button.setPadding(dp(c, 4), dp(c, 1), dp(c, 4), dp(c, 1));
        action(button, PANEL, TEXT);
        return button;
    }

    private static ColorStateList colors(int ink) {
        return new ColorStateList(new int[][]{{-android.R.attr.state_enabled}, {}}, new int[]{DIM, ink});
    }

    static void action(Button button, int face, int ink) {
        Context c = button.getContext();
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, outline(face, HIT, 2 * dp(c, 1)));
        states.addState(new int[]{android.R.attr.state_focused}, block(c, face, HIT));
        states.addState(new int[0], new ColorDrawable(face));
        button.setBackground(states);
        button.setTextColor(colors(ink));
    }

    static void option(Button button, boolean selected) {
        Context c = button.getContext();
        int face = selected ? ACTIVE : PANEL;
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, block(c, ACTIVE, HIT));
        states.addState(new int[]{android.R.attr.state_focused}, block(c, face, HIT));
        states.addState(new int[0], block(c, face, LINE));
        button.setBackground(states);
        button.setTextColor(colors(selected ? HIT : TEXT));
        button.setSelected(selected);
    }

    static void toggle(Button button, boolean on, int accent) {
        action(button, on ? ACTIVE : BACK, on ? accent : DIM);
        button.setSelected(on);
    }

    static void sceneSlot(Button button, boolean selected, boolean saved) {
        action(button, selected ? SCENE_CURRENT : saved ? SCENE_SLOT : SCENE_EMPTY,
                selected ? HIT : saved ? TEXT : DIM);
        button.setSelected(selected);
    }

    static void transportButton(Button button, int color) {
        button.setAutoSizeTextTypeWithDefaults(TextView.AUTO_SIZE_TEXT_TYPE_NONE);
        button.setTextSize(31);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setGravity(Gravity.CENTER);
        button.setIncludeFontPadding(false);
        button.setPadding(0, 0, 0, 0);
        button.setBackgroundTintList(null);

        int focused = android.R.attr.state_focused, pressed = android.R.attr.state_pressed;
        int selected = android.R.attr.state_selected, enabled = android.R.attr.state_enabled;
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{pressed}, new ColorDrawable(color));
        states.addState(new int[]{focused}, outline(transportFill(color, .78f), color, dp(button.getContext(), 1)));
        states.addState(new int[]{selected}, new ColorDrawable(transportFill(color, .88f)));
        states.addState(new int[]{-enabled}, new ColorDrawable(transportFill(color, .16f)));
        states.addState(new int[0], new ColorDrawable(transportFill(color, .42f)));
        button.setBackground(states);

        button.setTextColor(new ColorStateList(new int[][]{{pressed}, {focused}, {selected}, {-enabled}, {}},
                new int[]{BACK, BACK, BACK, color, TEXT}));
    }

    private static int transportFill(int color, float strength) {
        float base = 1 - strength;
        return Color.rgb(
                Math.round(Color.red(PANEL) * base + Color.red(color) * strength),
                Math.round(Color.green(PANEL) * base + Color.green(color) * strength),
                Math.round(Color.blue(PANEL) * base + Color.blue(color) * strength));
    }

    static void transport(Button button, boolean playing) {
        action(button, playing ? ACTIVE : PANEL, playing ? HIT : TEXT);
        button.setSelected(playing);
    }

    static void menuButton(Button b, boolean primary) {
        Context c = b.getContext();
        b.setAutoSizeTextTypeWithDefaults(TextView.AUTO_SIZE_TEXT_TYPE_NONE);
        b.setTextSize(14);
        b.setSingleLine(false);
        b.setMaxLines(2);
        b.setMinHeight(dp(c, MENU_HEIGHT));
        b.setMinimumHeight(dp(c, MENU_HEIGHT));
        b.setPadding(dp(c, 8), dp(c, 6), dp(c, 8), dp(c, 6));
        int face = primary ? HIT : PANEL;
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, block(c, primary ? 0xffbdd190 : ACTIVE, HIT));
        states.addState(new int[]{android.R.attr.state_focused}, block(c, primary ? HIT : ACTIVE, HIT));
        states.addState(new int[0], new ColorDrawable(face));
        b.setBackground(states);
        b.setTextColor(colors(primary ? BACK : TEXT));
    }

    static void listRow(Button b, boolean selected) {
        Context c = b.getContext();
        b.setAllCaps(false);
        b.setAutoSizeTextTypeWithDefaults(TextView.AUTO_SIZE_TEXT_TYPE_NONE);
        b.setTextSize(14);
        b.setTypeface(mono(c, false));
        b.setEllipsize(TextUtils.TruncateAt.END);
        b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        b.setPaddingRelative(dp(c, 12), 0, dp(c, 12), 0);
        b.setMinHeight(dp(c, MENU_HEIGHT));
        b.setMinimumHeight(dp(c, MENU_HEIGHT));
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, new ColorDrawable(ACTIVE));
        states.addState(new int[]{android.R.attr.state_focused}, block(c, selected ? ACTIVE : PANEL, HIT));
        states.addState(new int[]{android.R.attr.state_selected}, block(c, ACTIVE, HIT));
        states.addState(new int[0], new ColorDrawable(PANEL));
        b.setBackground(states);
        b.setTextColor(colors(TEXT));
        b.setSelected(selected);
    }

    private static Drawable rail(Context c, boolean selected, int face) {
        LayerDrawable surface = new LayerDrawable(new Drawable[]{
                new ColorDrawable(face), new ColorDrawable(selected ? HIT : LINE)});
        surface.setLayerGravity(1, Gravity.BOTTOM | Gravity.FILL_HORIZONTAL);
        surface.setLayerHeight(1, dp(c, selected ? 2 : 1));
        return surface;
    }

    static void tab(Button button, boolean selected) {
        Context c = button.getContext();
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, rail(c, selected, ACTIVE));
        states.addState(new int[]{android.R.attr.state_focused}, new LayerDrawable(new Drawable[]{
                rail(c, selected, BACK), block(c, 0x00000000, HIT)}));
        states.addState(new int[0], rail(c, selected, BACK));
        button.setBackground(states);
        button.setTextColor(colors(selected ? HIT : DIM));
        button.setSelected(selected);
    }

    static GradientDrawable block(Context c, int fill, int stroke) {
        return outline(fill, stroke, Math.max(1, dp(c, 1)));
    }

    private static GradientDrawable outline(int fill, int stroke, int width) {
        GradientDrawable background = new GradientDrawable();
        background.setColor(fill);
        background.setStroke(width, stroke);
        return background;
    }

    static SeekBar slider(Context context, int steps) {
        SeekBar bar = new SeekBar(context);
        bar.setMax(steps);
        GradientDrawable thumb = new GradientDrawable();
        thumb.setColor(HIT);
        thumb.setSize(dp(context, 5), dp(context, 19));
        GradientDrawable background = new GradientDrawable();
        background.setColor(LINE);
        background.setSize(dp(context, 1), dp(context, 2));
        GradientDrawable fill = new GradientDrawable();
        fill.setColor(HIT);
        fill.setSize(dp(context, 1), dp(context, 2));
        LayerDrawable track = new LayerDrawable(new android.graphics.drawable.Drawable[]{background,
                new ClipDrawable(fill, Gravity.START, ClipDrawable.HORIZONTAL)});
        track.setId(0, android.R.id.background);
        track.setId(1, android.R.id.progress);
        bar.setProgressDrawable(track);
        bar.setMaxHeight(dp(context, 2));
        bar.setThumb(thumb);
        bar.setThumbOffset(dp(context, 3));
        bar.setPadding(dp(context, 6), 0, dp(context, 6), 0);
        bar.setDefaultFocusHighlightEnabled(true);
        return bar;
    }
}
