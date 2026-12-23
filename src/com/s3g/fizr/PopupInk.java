package com.s3g.fizr;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.widget.Button;
import android.widget.SeekBar;
import android.view.View;
import android.graphics.drawable.ClipDrawable;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.graphics.Typeface;

/** Compact windows use the Thor mixer line weight. Drawables never set touch geometry. */
final class PopupInk {
    static final int BACK = 0xff131614, LINE = 0xff384239, ACCENT = 0xffd8f1a6;
    private static final int PRESSED = 0xff28332a, CURRENT = 0xff1c241e, FOCUS = 0xff8ee6ce;
    private PopupInk() {}

    static LinearLayout sharingDetails(Context c, Typeface font, String address, String code) {
        LinearLayout details = new LinearLayout(c);
        details.setOrientation(LinearLayout.VERTICAL);
        TextView url = new TextView(c);
        url.setTypeface(font);
        url.setTextSize(16);
        url.setTextColor(0xffeaf0e5);
        url.setText(address);
        url.setTextIsSelectable(true);
        TextView pairing = new TextView(c);
        pairing.setTypeface(font);
        pairing.setTextSize(16);
        pairing.setTextColor(ACCENT);
        pairing.setText("PAIRING CODE    " + code);
        pairing.setTextIsSelectable(true);
        details.addView(url);
        details.addView(pairing);
        return details;
    }

    static LinearLayout parameterBox(TextView title, View value, SeekBar slider) {
        Context c = title.getContext();
        float density = c.getResources().getDisplayMetrics().density;
        LinearLayout card = new LinearLayout(c);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setAddStatesFromChildren(true);
        StateListDrawable face = new StateListDrawable();
        face.addState(new int[]{android.R.attr.state_focused}, outline(c, 0xff1d231e, ACCENT));
        face.addState(new int[0], outline(c, 0xff1d231e, 0xff3a453b));
        card.setBackground(face);
        int inset = Math.round(9 * density);
        card.setPadding(inset, Math.round(7 * density), inset, 0);
        title.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        title.setTextSize(11);
        title.setAllCaps(true);
        title.setIncludeFontPadding(false);
        card.addView(title, new LinearLayout.LayoutParams(-1, -2));
        if (value instanceof TextView) {
            ((TextView) value).setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            ((TextView) value).setIncludeFontPadding(false);
        }
        value.setMinimumHeight(Math.round(40 * density));
        card.addView(value, new LinearLayout.LayoutParams(-1, -2));
        LayerDrawable track = new LayerDrawable(new Drawable[]{new ColorDrawable(LINE),
                new ClipDrawable(new ColorDrawable(ACCENT), Gravity.START, ClipDrawable.HORIZONTAL)});
        track.setId(0, android.R.id.background);
        track.setId(1, android.R.id.progress);
        for (int i = 0; i < 2; i++) {
            track.setLayerHeight(i, Math.round(2 * density));
            track.setLayerGravity(i, Gravity.CENTER_VERTICAL | Gravity.FILL_HORIZONTAL);
        }
        slider.setProgressTintList(null);
        slider.setProgressBackgroundTintList(null);
        slider.setProgressDrawable(track);
        GradientDrawable thumb = new GradientDrawable();
        thumb.setColor(ACCENT);
        thumb.setSize(Math.round(4 * density), Math.round(19 * density));
        slider.setThumbTintList(null);
        slider.setThumb(thumb);
        slider.setSplitTrack(false);
        int railInset = Math.round(3 * density);
        slider.setPadding(railInset, 0, railInset, 0);
        slider.setBackground(null);
        card.addView(slider, new LinearLayout.LayoutParams(-1, Math.round(40 * density)));
        return card;
    }

    static int hairline(Context c) {
        return Math.max(1, Math.round(.65f * c.getResources().getDisplayMetrics().density));
    }

    private static GradientDrawable outline(Context c, int fill, int edge) {
        GradientDrawable ink = new GradientDrawable();
        ink.setColor(fill);
        ink.setStroke(hairline(c), edge);
        return ink;
    }

    static Drawable frame(Context c) { return outline(c, BACK, LINE); }

    private static Drawable underline(Context c, int color, boolean shortMark) {
        LayerDrawable layers = new LayerDrawable(new Drawable[]{new ColorDrawable(0), new ColorDrawable(color)});
        layers.setLayerHeight(1, hairline(c));
        if (shortMark) layers.setLayerWidth(1, Math.round(24 * c.getResources().getDisplayMetrics().density));
        layers.setLayerGravity(1, Gravity.BOTTOM | (shortMark ? Gravity.CENTER_HORIZONTAL : Gravity.FILL_HORIZONTAL));
        return layers;
    }

    private static StateListDrawable interactive(Context c) {
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{-android.R.attr.state_enabled}, new ColorDrawable(0));
        states.addState(new int[]{android.R.attr.state_pressed}, new ColorDrawable(PRESSED));
        states.addState(new int[]{android.R.attr.state_focused}, outline(c, BACK, FOCUS));
        return states;
    }

    static Drawable field(Context c) {
        StateListDrawable states = interactive(c);
        states.addState(new int[0], underline(c, LINE, false));
        return states;
    }

    static Drawable row(Context c) {
        StateListDrawable states = interactive(c);
        // A ListView draws its keyboard cursor with state_selected, separately from its check mark.
        states.addState(new int[]{android.R.attr.state_selected}, outline(c, CURRENT, FOCUS));
        states.addState(new int[]{android.R.attr.state_checked}, new ColorDrawable(CURRENT));
        states.addState(new int[]{android.R.attr.state_activated}, new ColorDrawable(CURRENT));
        states.addState(new int[0], new ColorDrawable(0));
        return states;
    }

    static void action(Button button, boolean primary) {
        Context c = button.getContext();
        StateListDrawable states = interactive(c);
        states.addState(new int[0], primary ? underline(c, ACCENT, true) : new ColorDrawable(0));
        button.setBackgroundTintList(null);
        button.setStateListAnimator(null);
        button.setBackground(states);
        button.setTextColor(new ColorStateList(new int[][]{{-android.R.attr.state_enabled}, {}},
                new int[]{0xff889389, primary ? ACCENT : 0xffeaf0e5}));
    }
}
