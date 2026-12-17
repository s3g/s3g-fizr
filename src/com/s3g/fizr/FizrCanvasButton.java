package com.s3g.fizr;

import android.graphics.Canvas;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;

/** Draws the native panel button at screen resolution inside a scaled performance surface. */
final class FizrCanvasButton {
    private final Button button;
    private int width, height;
    private boolean initialized, selected;
    private final String label;
    private final int accent;

    private FizrCanvasButton(View host, String label, int accent) {
        this.label = label;
        this.accent = accent;
        button = FizrStyle.button(host.getContext(), label);
        button.setLayoutParams(new ViewGroup.LayoutParams(0, 0));
    }

    static FizrCanvasButton command(View host, String label) {
        FizrCanvasButton key = new FizrCanvasButton(host, label, FizrStyle.HIT);
        FizrStyle.menuButton(key.button, false);
        return key;
    }

    static FizrCanvasButton tab(View host, String label) {
        return new FizrCanvasButton(host, label, FizrStyle.HIT);
    }

    static FizrCanvasButton mixerSwitch(View host, String label, int accent) {
        FizrCanvasButton key = new FizrCanvasButton(host, label, accent);
        // Eight node strips share this display. Leave room for the complete ON/OFF label.
        int inset = FizrStyle.dp(host.getContext(), 2);
        key.button.setPadding(inset, 0, inset, 0);
        return key;
    }

    void selectTab(boolean current) {
        if (initialized && selected == current) return;
        selected = current;
        initialized = true;
        FizrStyle.tab(button, current);
    }

    void switchOn(boolean on) {
        if (initialized && selected == on) return;
        initialized = true;
        selected = on;
        button.setText(label + (on ? " ON" : " OFF"));
        FizrStyle.toggle(button, on, accent);
    }

    void draw(Canvas c, float l, float t, float r, float b, float scale, boolean pressed) {
        int w = Math.max(1, Math.round((r - l) * scale));
        int h = Math.max(1, Math.round((b - t) * scale));
        if (button.isPressed() != pressed) button.setPressed(pressed);
        if (width != w || height != h || button.isLayoutRequested()) {
            width = w;
            height = h;
            button.getLayoutParams().width = w;
            button.getLayoutParams().height = h;
            button.measure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(h, View.MeasureSpec.EXACTLY));
            button.layout(0, 0, w, h);
        }
        int save = c.save();
        c.translate(l, t);
        c.scale((r - l) / w, (b - t) / h);
        button.draw(c);
        c.restoreToCount(save);
    }
}
