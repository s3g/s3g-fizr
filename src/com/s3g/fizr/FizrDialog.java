package com.s3g.fizr;

import android.app.Dialog;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import static com.s3g.fizr.FizrStyle.*;

final class FizrDialog extends Dialog {
    private final FizrActivity owner;
    final LinearLayout body;
    final LinearLayout actions;

    FizrDialog(FizrActivity owner, String headline) {
        super(owner);
        this.owner = owner;
        body = column(owner);
        actions = new LinearLayout(owner);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        setTitle(headline);
        LinearLayout panel = new LinearLayout(owner) {
            @Override
            protected void onMeasure(int w, int h) {
                int max = (int) (getResources().getDisplayMetrics().heightPixels * .91f);
                if (MeasureSpec.getMode(h) != MeasureSpec.UNSPECIFIED)
                    max = Math.min(max, MeasureSpec.getSize(h));
                super.onMeasure(w, MeasureSpec.makeMeasureSpec(max, MeasureSpec.AT_MOST));
            }
        };
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackground(block(owner, BACK, LINE));
        int pad = dp(owner, 14);
        panel.setPadding(pad, pad, pad, pad);
        TextView title = label(owner, headline, HIT, 18);
        title.setTypeface(mono(owner, true));
        title.setPadding(0, 0, 0, dp(owner, 10));
        title.setAccessibilityHeading(true);
        panel.addView(title);
        View divider = new View(owner);
        divider.setBackgroundColor(LINE);
        panel.addView(divider, -1, dp(owner, 1));
        ScrollView scroll = new ScrollView(owner);
        body.setPadding(0, dp(owner, 8), 0, dp(owner, 8));
        scroll.addView(body);
        panel.addView(scroll, new LinearLayout.LayoutParams(-1, -2, 1));
        View footerRule = new View(owner);
        footerRule.setBackgroundColor(LINE);
        panel.addView(footerRule, -1, dp(owner, 1));
        actions.setPadding(0, dp(owner, 8), 0, 0);
        panel.addView(actions);
        setContentView(panel);
        Window window = getWindow();
        window.setBackgroundDrawableResource(android.R.color.transparent);
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE
            | WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN);
    }

    void actionButton(String name, boolean primary, Runnable task) {
        Button b = key(owner, name, task);
        menuButton(b, primary);
        LinearLayout.LayoutParams size = new LinearLayout.LayoutParams(0, -2, 1);
        if (actions.getChildCount() > 0) size.setMarginStart(dp(owner, 6));
        actions.addView(b, size);
    }

    @Override
    protected void onStart() {
        super.onStart();
        getWindow().setLayout(
            Math.min(dp(owner, 560), owner.getResources().getDisplayMetrics().widthPixels - dp(owner, 24)), -2);
    }
}
