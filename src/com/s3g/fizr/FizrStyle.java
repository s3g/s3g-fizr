package com.s3g.fizr;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.ClipDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

final class FizrStyle {
    static final int BACK = 0xff131614, PANEL = 0xff1d231e, PLOT = 0xff101411, LINE = 0xff3a453b;
    static final int DIM = 0xffa4b1a5, TEXT = 0xffeaf0e5, HIT = 0xffd8f1a6;
    static final int POS = 0xffefa573, NEG = 0xff80cddb, DANGER = 0xffeb8277;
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
        Button button = new Button(c);
        button.setText(label);
        button.setAllCaps(true);
        button.setTextSize(14);
        button.setTypeface(mono(c, true));
        button.setSingleLine();
        button.setStateListAnimator(null);
        button.setBackgroundTintList(null);
        button.setMinimumWidth(0);
        button.setMinWidth(0);
        button.setMinimumHeight(dp(c, 46));
        button.setMinHeight(dp(c, 46));
        button.setPadding(dp(c, 5), 0, dp(c, 5), 0);
        button.setOnClickListener(v -> action.run());
        style(button, false, false);
        return button;
    }

    static void style(Button b, boolean selected, boolean primary) {
        Context c = b.getContext();
        b.setTextColor(primary ? BACK : selected ? HIT : TEXT);
        StateListDrawable surface = new StateListDrawable();
        surface.addState(new int[]{android.R.attr.state_pressed}, block(c, primary ? 0xffc0d393 : 0xff364235, HIT));
        surface.addState(new int[]{android.R.attr.state_focused}, block(c, primary ? HIT : 0xff303d2f, HIT));
        surface.addState(new int[0], block(c, primary ? HIT : PANEL, selected || primary ? HIT : LINE));
        b.setBackground(surface);
    }

    static void tab(Button button, boolean selected) {
        Context c = button.getContext();
        button.setTextColor(selected ? HIT : DIM);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, block(c, PANEL, HIT));
        states.addState(new int[]{android.R.attr.state_focused}, block(c, BACK, HIT));
        LayerDrawable rail = new LayerDrawable(new android.graphics.drawable.Drawable[]{
                new ColorDrawable(BACK), new ColorDrawable(selected ? HIT : LINE)});
        rail.setLayerGravity(1, Gravity.BOTTOM | Gravity.FILL_HORIZONTAL);
        rail.setLayerHeight(1, dp(c, selected ? 2 : 1));
        states.addState(new int[0], rail);
        button.setBackground(states);
    }

    static GradientDrawable block(Context c, int fill, int stroke) {
        GradientDrawable background = new GradientDrawable();
        background.setColor(fill);
        background.setStroke(Math.max(1, dp(c, 1)), stroke);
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
