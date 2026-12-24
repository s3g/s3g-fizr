package com.s3g.fizr;

import android.os.Handler;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import static android.view.KeyEvent.*;
import static com.s3g.fizr.FizrState.*;

final class FizrController {
    private static final int PAINT = 1, INVERT = 2, ERASE = 4;
    private final FizrActivity app;
    private final Handler ui;
    private final Runnable update = this::adjust;
    private int heldPaint, hatX, hatY;
    private float trimSpeed, gainSpeed, weightSpeed;
    private float trimFraction, gainFraction, weightFraction;
    private boolean adjusting, needsSave;
    private long lastTick;

    FizrController(FizrActivity app, Handler ui) {
        this.app = app;
        this.ui = ui;
    }

    boolean key(KeyEvent event) {
        int code = event.getKeyCode();
        boolean down = event.getAction() == ACTION_DOWN;
        boolean first = down && event.getRepeatCount() == 0;
        if (app.soundClipControls()) return false;
        if (code == KEYCODE_BUTTON_R2) {
            if (first) app.toggleMatrixFocus();
            return true;
        }
        // L3 has no FIZR action. Consume it so Android does not retry it as DPAD_CENTER.
        if (code == KEYCODE_BUTTON_THUMBL) return true;
        if (app.insertBay!=null && app.matrixFocus) {
            if (app.controlClipPage) return false;
            switch(code) {
                case KEYCODE_DPAD_LEFT: case KEYCODE_DPAD_RIGHT: case KEYCODE_DPAD_UP: case KEYCODE_DPAD_DOWN:
                    if(down) {
                        int n=app.node+(code==KEYCODE_DPAD_UP?-1:code==KEYCODE_DPAD_DOWN?1:0);
                        int s=app.baySlot+(code==KEYCODE_DPAD_LEFT?-1:code==KEYCODE_DPAD_RIGHT?1:0);
                        app.insertBay.cancelAction();
                        app.baySelect(Math.max(0,Math.min(7,n)),Math.max(0,Math.min(2,s)),-1);
                    }
                    return true;
                case KEYCODE_BUTTON_A:
                    if(first) app.toggleMatrixFocus();
                    return true;
                case KEYCODE_BUTTON_X: case KEYCODE_BUTTON_Y: case KEYCODE_BUTTON_THUMBR: return true;
            }
        }
        if (code == KEYCODE_BUTTON_THUMBR) {
            if (first) app.centerPad();
            return true;
        }
        if (!app.matrixFocus || (app.relaySurface && !app.mixerOpen)) return false;
        if (app.meterSurface || app.mixerOpen) {
            if (down && (code == KEYCODE_DPAD_LEFT || code == KEYCODE_DPAD_RIGHT)) {
                if (app.mixerOpen && app.mixSends)
                    app.selectSend(app.sendFocus + (code == KEYCODE_DPAD_RIGHT ? 1 : -1));
                else if (app.mixerOpen) app.selectNode(Math.max(0, Math.min(NODES - 1, app.node + (code == KEYCODE_DPAD_RIGHT ? 1 : -1))));
                else app.setMeterPage(app.meterPage + (code == KEYCODE_DPAD_RIGHT ? 1 : -1));
            } else if (app.mixerOpen && first && code == KEYCODE_BUTTON_B) app.setMixerOpen(false);
            else if (app.mixerOpen && down && (code == KEYCODE_DPAD_UP || code == KEYCODE_DPAD_DOWN)) {
                int param = app.mixSends ? FizrUpperMix.sendParameter(app.sendFocus) : node(app.node, LEVEL);
                app.edit(param, app.touchValue(param) + (code == KEYCODE_DPAD_UP ? 1 : -1), true);
            }
            return code == KEYCODE_BUTTON_A || code == KEYCODE_BUTTON_B || code == KEYCODE_BUTTON_X || code == KEYCODE_BUTTON_Y
                    || code == KEYCODE_DPAD_UP || code == KEYCODE_DPAD_DOWN || code == KEYCODE_DPAD_LEFT || code == KEYCODE_DPAD_RIGHT;
        }
        int paint;
        switch (code) {
            case KEYCODE_DPAD_LEFT: case KEYCODE_DPAD_RIGHT:
            case KEYCODE_DPAD_UP: case KEYCODE_DPAD_DOWN:
                if (down) move(code);
                return true;
            case KEYCODE_BUTTON_Y:
                if (first) app.setEditMotion(!app.editMotion);
                return true;
            case KEYCODE_BUTTON_A: paint = PAINT; break;
            case KEYCODE_BUTTON_B: paint = INVERT; break;
            case KEYCODE_BUTTON_X: paint = ERASE; break;
            default: return false;
        }
        if (first) {
            heldPaint |= paint;
            stamp(paint);
        } else if (event.getAction() == ACTION_UP) {
            heldPaint &= ~paint;
        }
        return true;
    }

    private void move(int direction) {
        int x = app.route % NODES, y = app.route / NODES;
        switch (direction) {
            case KEYCODE_DPAD_LEFT:  x = Math.max(0, x - 1); break;
            case KEYCODE_DPAD_RIGHT: x = Math.min(NODES - 1, x + 1); break;
            case KEYCODE_DPAD_UP:    y = Math.max(0, y - 1); break;
            case KEYCODE_DPAD_DOWN:  y = Math.min(NODES - 1, y + 1); break;
            default: return;
        }
        int route = route(y, x);
        if (route == app.route) return;
        trimFraction = 0;
        app.selectRoute(route);
        if (heldPaint != 0) stamp(heldPaint);
    }

    private void stamp(int paint) {
        boolean erase = (paint & ERASE) != 0;
        int gain = (paint & INVERT) != 0 ? -app.brushGain : app.brushGain;
        trimFraction = 0;
        if (app.setRouteValues(app.route, erase ? 0 : gain, erase ? 0 : app.brushWeight)) app.patchChanged(true);
    }

    boolean motion(MotionEvent event, FizrPanel panel) {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK) || event.getActionMasked() != MotionEvent.ACTION_MOVE) {
            return false;
        }
        int x = Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_X));
        int y = Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_Y));
        if (x != hatX && x != 0) hat(x < 0 ? KEYCODE_DPAD_LEFT : KEYCODE_DPAD_RIGHT, panel);
        if (y != hatY && y != 0) hat(y < 0 ? KEYCODE_DPAD_UP : KEYCODE_DPAD_DOWN, panel);
        hatX = x;
        hatY = y;
        if (!app.matrixFocus || app.soundClipControls()) return true;

        if (app.insertBay!=null || app.meterSurface || app.mixerOpen || app.relaySurface) return true;
        trimSpeed = velocity(-event.getAxisValue(MotionEvent.AXIS_Y));
        boolean showPad = !app.panVisible();
        gainSpeed = showPad ? velocity(event.getAxisValue(MotionEvent.AXIS_Z)) : 0;
        weightSpeed = showPad ? velocity(-event.getAxisValue(MotionEvent.AXIS_RZ)) : 0;
        if (trimSpeed == 0) trimFraction = 0;
        if (gainSpeed == 0) gainFraction = 0;
        if (weightSpeed == 0) weightFraction = 0;
        if (trimSpeed == 0 && gainSpeed == 0 && weightSpeed == 0) {
            finishAdjustment();
        } else if (!adjusting) {
            adjusting = true;
            lastTick = SystemClock.uptimeMillis();
            ui.postDelayed(update, 16);
        }
        return true;
    }

    private void hat(int direction, FizrPanel panel) {
        if (app.matrixFocus && !app.soundClipControls()) key(new KeyEvent(ACTION_DOWN, direction));
        else if (panel != null) panel.navigate(new KeyEvent(ACTION_DOWN, direction));
    }

    private static float velocity(float axis) {
        float amount = Math.min(1, (Math.abs(axis) - .20f) / .80f);
        return amount <= 0 ? 0 : Math.copySign(14f * amount + 106f * amount * amount * amount, axis);
    }

    private void adjust() {
        long now = SystemClock.uptimeMillis();
        float seconds = Math.min(50, now - lastTick) * .001f;
        lastTick = now;
        trimFraction += trimSpeed * seconds;
        gainFraction += gainSpeed * seconds;
        weightFraction += weightSpeed * seconds;
        int trim = (int) trimFraction, gain = (int) gainFraction, weight = (int) weightFraction;
        trimFraction -= trim;
        gainFraction -= gain;
        weightFraction -= weight;
        boolean patchEdited = false;
        if (trim != 0) {
            int parameter = app.activeParameter();
            patchEdited = app.setParameter(parameter, app.touchValue(parameter) + trim);
        }
        if (!app.analysisVisible() && (gain != 0 || weight != 0)) {
            if (app.padEditsRoute) {
                int route = app.route;
                if (gain != 0) patchEdited |= app.setParameter(route, app.touchValue(route) + gain);
                if (weight != 0) patchEdited |= app.setParameter(MOTION + route, app.touchValue(MOTION + route) + weight);
            } else {
                needsSave |= app.setBrush(app.brushGain + gain, app.brushWeight + weight);
            }
        }
        if (patchEdited) {
            needsSave = true;
            app.patchChanged(false);
        }
        ui.postDelayed(update, 16);
    }

    void finishAdjustment() {
        ui.removeCallbacks(update);
        adjusting = false;
        trimSpeed = gainSpeed = weightSpeed = 0;
        trimFraction = gainFraction = weightFraction = 0;
        if (needsSave) app.savePatch();
        needsSave = false;
    }

    void reset() {
        finishAdjustment();
        heldPaint = 0;
    }
}
