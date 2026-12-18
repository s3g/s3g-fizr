package com.s3g.fizr;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.SeekBar;
import java.io.File;
import java.io.FileOutputStream;

/** Exercises the two physical panels using a separate test application and project store. */
public final class FizrPanelCheck extends Instrumentation {
    private FizrActivity app;
    private FizrPanel panel;
    private View upper;
    private final Rect firstRow = new Rect(), footer = new Rect(), clipKey = new Rect(), opener = new Rect();

    @Override public void onCreate(Bundle args) { super.onCreate(args); start(); }

    @Override public void onStart() {
        Bundle report = new Bundle();
        try {
            app = (FizrActivity) startActivitySync(new Intent(getTargetContext(), FizrActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            for (int retry = 0; retry < 50; retry++) {
                idle();
                ui(() -> { panel = (FizrPanel) app.captureLower(); upper = app.captureUpper(); });
                if (panel != null && panel.getWidth() > 0) break;
            }
            check(panel != null && panel.getWidth() > 0, "Thor lower screen missing");
            panels();
            report.putString("stream", "PASS: navigation, layout, focus, fader reset, capture and clip returns");
            finish(Activity.RESULT_OK, report);
        } catch (Throwable failure) {
            report.putString("stream", android.util.Log.getStackTraceString(failure));
            finish(Activity.RESULT_CANCELED, report);
        }
    }

    private void ui(Runnable action) {
        Throwable[] error = {null};
        runOnMainSync(() -> { try { action.run(); } catch (Throwable t) { error[0] = t; } });
        if (error[0] != null) throw new AssertionError(error[0]);
    }

    private void idle() { waitForIdleSync(); SystemClock.sleep(60); waitForIdleSync(); }

    private static void check(boolean ok, String message) { if (!ok) throw new AssertionError(message); }

    private static View find(View v, String name) {
        if (v.getVisibility() != View.VISIBLE) return null;
        if (v instanceof Button && (((Button) v).getText().toString().equalsIgnoreCase(name)
                || name.contentEquals(v.getContentDescription() == null ? "" : v.getContentDescription()))) return v;
        if (v instanceof SeekBar && name.contentEquals(v.getContentDescription())) return v;
        if (v instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) v;
            for (int i = 0; i < group.getChildCount(); i++) {
                View result = find(group.getChildAt(i), name);
                if (result != null) return result;
            }
        }
        return null;
    }

    private View control(String name) {
        View view = find(panel, name);
        check(view != null, "Missing " + name);
        return view;
    }

    private void press(String name) {
        ui(() -> { View v=control(name); check(v.isEnabled(), "Disabled " + name); v.performClick(); });
        idle();
    }

    private static Rect bounds(View v) {
        int[] xy = new int[2];
        v.getLocationOnScreen(xy);
        return new Rect(xy[0], xy[1], xy[0] + v.getWidth(), xy[1] + v.getHeight());
    }

    private static Bitmap bitmap(View v) {
        Bitmap b = Bitmap.createBitmap(v.getWidth(),v.getHeight(),Bitmap.Config.ARGB_8888);
        v.draw(new Canvas(b));
        return b;
    }

    private void image(String name, View v) {
        ui(() -> {
            Bitmap b = bitmap(v);
            try (FileOutputStream out = new FileOutputStream(new File(app.getFilesDir(), name + ".png"))) {
                b.compress(Bitmap.CompressFormat.PNG, 100, out);
            } catch (java.io.IOException e) { throw new AssertionError(e); }
            finally { b.recycle(); }
        });
    }

    private static void tap(View target, float x, float y, long down) {
        for (int action : new int[]{MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP}) {
            MotionEvent e = MotionEvent.obtain(down, down + (action == MotionEvent.ACTION_UP ? 12 : 0), action, x,y,0);
            target.dispatchTouchEvent(e);
            e.recycle();
        }
    }

    private void sameRow(String name) {
        Rect current = bounds(control(name));
        check(current.top == firstRow.top && current.height() == firstRow.height(),
                name + " row " + current + ", expected shared baseline " + firstRow);
        check(footer.equals(bounds(control("▶ RUN"))), "Footer moved for " + name);
    }

    private void upperPress(String name) {
        ui(() -> {
            View b = find(upper, name);
            check(b != null && b.isEnabled(), "Missing upper action " + name);
            b.performClick();
        });
        idle();
    }

    private void upperTap(float x,float y) {
        ui(() -> tap(upper,x*upper.getWidth()/960f,y*upper.getHeight()/540f,SystemClock.uptimeMillis()));
        idle();
    }

    // Triples are Android pointer ID and (x,y) in the upper surface's 960 x 540 coordinates.
    private void mixerTouch(long down, int action, int actionIndex, int... contacts) {
        int count = contacts.length / 3;
        MotionEvent.PointerProperties[] ids = new MotionEvent.PointerProperties[count];
        MotionEvent.PointerCoords[] coords = new MotionEvent.PointerCoords[count];
        for (int i = 0; i < count; i++) {
            ids[i] = new MotionEvent.PointerProperties();
            ids[i].id = contacts[3*i];
            ids[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
            coords[i] = new MotionEvent.PointerCoords();
            coords[i].x = contacts[3*i+1] * upper.getWidth() / 960f;
            coords[i].y = contacts[3*i+2] * upper.getHeight() / 540f;
            coords[i].pressure = coords[i].size = 1;
        }
        MotionEvent e = MotionEvent.obtain(down, SystemClock.uptimeMillis(),
                action | (actionIndex << MotionEvent.ACTION_POINTER_INDEX_SHIFT), count, ids, coords,
                0, 0, 1, 1, 0, 0, android.view.InputDevice.SOURCE_TOUCHSCREEN, 0);
        upper.dispatchTouchEvent(e);
        e.recycle();
    }

    private void recordMixerFaders() {
        int a = FizrState.node(0, FizrState.LEVEL), b = FizrState.node(2, FizrState.LEVEL);
        long down = SystemClock.uptimeMillis();
        ui(() -> {
            mixerTouch(down, MotionEvent.ACTION_DOWN, 0, 5,80,270);
            mixerTouch(down, MotionEvent.ACTION_POINTER_DOWN, 1, 5,80,270, 9,280,310);
            mixerTouch(down, MotionEvent.ACTION_MOVE, 0, 5,280,225, 9,80,370);
            check(app.patch.value[a] == 80 && app.patch.value[b] == 20, "Crossed fingers lost their strips");
            FizrClip clip = app.selectedClip();
            check(clip.lanes.get(a).lastKey().equals(clip.lanes.get(b).lastKey()), "Simultaneous levels recorded on different ticks");
        });
        idle();
        ui(() -> {
            mixerTouch(down, MotionEvent.ACTION_POINTER_UP, 0, 5,280,225, 9,80,370);
            mixerTouch(down, MotionEvent.ACTION_POINTER_DOWN, 1, 9,80,370, 5,880,260);
            mixerTouch(down, MotionEvent.ACTION_MOVE, 0, 9,80,176, 5,880,453);
            check(app.patch.value[a] == 80 && app.patch.value[b] == 100 && app.patch.value[FizrState.OUT] == 10,
                    "Lifting the first finger or reusing its ID moved the wrong fader");
            mixerTouch(down, MotionEvent.ACTION_POINTER_UP, 1, 9,80,176, 5,880,453);
            mixerTouch(down, MotionEvent.ACTION_UP, 0, 9,80,322);
            check(app.patch.value[b] == 40 && !app.selectedClip().lanes.containsKey(FizrState.OUT), "Final lift or MAIN automation");
        });
        press("UNDO GESTURE");
        ui(() -> check(!app.selectedClip().lanes.containsKey(a) && !app.selectedClip().lanes.containsKey(b),
                "Undo split a multi-fader ride"));
        long next = SystemClock.uptimeMillis();
        ui(() -> {
            mixerTouch(next, MotionEvent.ACTION_DOWN, 0, 3,80,300);
            mixerTouch(next, MotionEvent.ACTION_POINTER_DOWN, 1, 3,80,300, 7,80,176);
            mixerTouch(next, MotionEvent.ACTION_POINTER_DOWN, 2, 3,80,300, 7,80,176, 9,280,300);
            mixerTouch(next, MotionEvent.ACTION_MOVE, 0, 3,80,360, 7,80,185, 9,280,225);
            check(app.patch.value[a] == 24 && app.patch.value[b] == 80, "Second finger stole an occupied strip");
            mixerTouch(next, MotionEvent.ACTION_CANCEL, 0, 3,80,360, 7,80,185, 9,280,225);
            mixerTouch(next, MotionEvent.ACTION_DOWN, 0, 4,80,360);
            mixerTouch(next, MotionEvent.ACTION_UP, 0, 4,80,360);
            mixerTouch(next, MotionEvent.ACTION_DOWN, 0, 4,80,360);
            mixerTouch(next, MotionEvent.ACTION_UP, 0, 4,80,360);
            check(app.patch.value[a] == new FizrState().value[a] && app.patch.value[b] == 80, "Cancel or per-strip double-tap reset");
            check(app.selectedClip().lanes.containsKey(a) && app.selectedClip().lanes.containsKey(b), "Missing recorded fader lanes");
        });
    }

    private void ringDrag(float from,float to) {
        ui(() -> {
            long time=SystemClock.uptimeMillis();
            int[] actions={MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP};
            for (int i=0;i<3;i++) {
                double angle=Math.toRadians(i==0 ? from : to);
                float x=(747+121*(float)Math.sin(angle))*upper.getWidth()/960f;
                float y=(258-121*(float)Math.cos(angle))*upper.getHeight()/540f;
                MotionEvent e=MotionEvent.obtain(time,time+i*12,actions[i],x,y,0);
                upper.dispatchTouchEvent(e);
                e.recycle();
            }
        });
        idle();
    }

    private static boolean containsTitle(View v,String title) {
        if (v instanceof android.widget.TextView && title.contentEquals(((android.widget.TextView)v).getText())) return true;
        if(v instanceof ViewGroup) {
            ViewGroup group=(ViewGroup)v;
            for(int i=0;i<group.getChildCount();i++) if(containsTitle(group.getChildAt(i),title)) return true;
        }
        return false;
    }

    private void changeDialogValue(String name) {
        ui(() -> {
            for (View window : android.view.inspector.WindowInspector.getGlobalWindowViews()) {
                if (!window.isShown() || !containsTitle(window, name)) continue;
                View slider = find(window, name);
                if (slider instanceof SeekBar) {
                    tap(slider, slider.getWidth() * .39f, slider.getHeight() / 2f, SystemClock.uptimeMillis());
                    return;
                }
            }
            throw new AssertionError("Missing slider " + name);
        });
        idle();
    }

    private void dialogClick(String heading,String label) {
        idle();
        ui(() -> {
            for(View window : android.view.inspector.WindowInspector.getGlobalWindowViews()) {
                if(window.getVisibility()!=View.VISIBLE || !containsTitle(window,heading)) continue;
                View key=find(window,label);
                if(key!=null && key.isEnabled()) { key.performClick(); return; }
            }
            throw new AssertionError("Missing dialog button " + heading + " / " + label);
        });
        idle();
    }

    private void checkModWireFade() {
        // Sample three positions along the horizontal S1 → D1 wire on the actual upper view.
        int route = FizrState.route(0, 0);
        float saved = app.telemetry[route];
        float scale = Math.min(upper.getWidth() / 960f, upper.getHeight() / 540f);
        float left = (upper.getWidth() - 960 * scale) * .5f;
        int y = Math.round((upper.getHeight() - 540 * scale) * .5f + 57 * scale);
        int[] xs = {175, 275, 375};
        int[] quiet = new int[xs.length], open = new int[xs.length];
        try {
            for (float gain : new float[]{0f, 1f, -1f}) {
                app.telemetry[route] = gain;
                Bitmap frame = bitmap(upper);
                try {
                    for (int i = 0; i < xs.length; ++i) {
                        int red = android.graphics.Color.red(frame.getPixel(Math.round(left + xs[i] * scale), y));
                        if (gain == 0f) {
                            quiet[i] = red;
                            check(red > android.graphics.Color.red(FizrStyle.BACK), "Closed MOD wire disappeared");
                        } else if (gain == 1f) {
                            open[i] = red;
                            check(red > quiet[i] + 50, "MOD wire did not brighten along its length");
                        } else check(red == open[i], "Reversing route polarity changed its brightness");
                    }
                } finally { frame.recycle(); }
            }
        } finally { app.telemetry[route] = saved; }
    }

    private void panels() {
        press("PATCH");
        ui(() -> {
            firstRow.set(bounds(control("BRUSH")));
            footer.set(bounds(control("▶ RUN")));
            clipKey.set(bounds(control("CONTROL CLIP")));
            check(clipKey.top == footer.top && clipKey.bottom == footer.bottom, "Clip shortcut left the transport footer");
            View patch = control("PATCH");
            Bitmap b = bitmap(panel);
            Rect r = bounds(patch), root = bounds(panel);
            check(b.getPixel(r.centerX()-root.left, r.bottom-root.top-1) == FizrStyle.HIT, "Missing selected rail");
            if (panel.getWidth() == 1240) check(r.left == 42 && r.bottom == 116 && footer.bottom == 1066, "Thor native anchors: "+r+" / "+footer);
            Button run = (Button) control("▶ RUN");
            check(run.getCurrentTextColor() == FizrStyle.TEXT && !run.isSelected(), "Stopped transport style");
            b.recycle();
        });
        image("patch",panel); image("grid",upper);
        press("WIRES");
        ui(() -> check(app.wires && control("WIRES").isSelected(),"Wires tab did not activate"));
        ui(() -> { app.edit(FizrState.OUT, 0, true); app.strike(false); });
        for (int poll = 0; poll < 30; poll++) {
            idle();
            boolean[] live = {false};
            ui(() -> {
                for (float sample : app.wireSignals) {
                    if (Math.abs(sample) > .0001f) { live[0] = true; break; }
                }
            });
            if (live[0]) break;
        }
        image("wires",upper);
        press("MOD");
        ui(() -> {
            check(!app.showWireScope() && app.editMotion, "MOD left the audio scope active");
            for (float sample : app.wireSignals) check(sample == 0, "MOD retained GAIN samples");
            checkModWireFade();
        });
        ui(() -> {
            app.edit(FizrState.DEPTH, 100, true);
            app.edit(FizrState.RESPONSE, 1, true);
            app.edit(FizrState.SHAPE, 2, true);
            app.edit(FizrState.MOTION + FizrState.route(1, 1), -90, true);
        });
        idle();
        image("wires-mod",upper);
        ui(() -> {
            app.edit(FizrState.DEPTH, 43, true);
            app.edit(FizrState.RESPONSE, 0, true);
            app.edit(FizrState.SHAPE, 1, true);
            app.edit(FizrState.MOTION + FizrState.route(1, 1), 62, true);
        });
        press("GAIN");
        ui(() -> check(app.showWireScope() && !app.editMotion, "GAIN did not restore the scope"));
        press("Ⅱ PAUSE");
        press("GRID");
        ui(() -> {
            float sx = upper.getWidth()/960f, sy = upper.getHeight()/540f;
            tap(upper, 835*sx, 30*sy, SystemClock.uptimeMillis());
            check(!app.padEditsRoute, "Tab gap consumed tap");
            tap(upper, 850*sx, 30*sy, SystemClock.uptimeMillis());
            check(app.padEditsRoute && control("ROUTE").isSelected(), "Route target differs across panels");
            int cell = FizrState.route(0, 0);
            int before = app.patch.value[cell];
            tap(upper, 80*sx, 82*sy, SystemClock.uptimeMillis());
            check(app.route == cell && app.patch.value[cell] == before, "Route tap painted a value");
            tap(upper, 760*sx, 30*sy, SystemClock.uptimeMillis());
            check(!app.padEditsRoute && control("BRUSH").isSelected(), "Brush target differs across panels");
            tap(upper, 80*sx, 82*sy, SystemClock.uptimeMillis());
            check(app.patch.value[cell] == app.brushGain
                    && app.patch.value[FizrState.MOTION + cell] == app.brushWeight, "Brush did not stamp both values");
        });
        press("NODES");
        ui(() -> sameRow("1"));
        image("node",panel);
        press("INSERT"); press("3"); press("THROAT");
        ui(() -> check(control("VOWEL").isEnabled() && control("SHIFT") instanceof SeekBar, "Throat editing"));
        ui(() -> {
            View trim = control("TRIM");
            Rect visible = new Rect();
            check(trim.getLocalVisibleRect(visible) && visible.height() == trim.getHeight(), "Insert trim below the fold");
        });
        image("node-insert",panel);
        press("BYPASS");
        press("4");
        ui(() -> check(control("OFF").isSelected() && !control("BYPASS").isEnabled(), "Insert editor followed node"));
        press("3");
        ui(() -> check(control("THROAT").isSelected() && app.patch.value[FizrState.insert(2,FizrState.INSERT_BYPASS)] == 1,
                "Insert or bypass lost when returning to node"));
        press("BYPASS"); press("OFF"); press("ENGINE");
        ui(() -> {
            app.edit(FizrState.node(app.node,FizrState.LEVEL),19,true);
            View rail = control("LEVEL");
            long t = SystemClock.uptimeMillis();
            tap(rail,rail.getWidth()*.3f,rail.getHeight()*.5f,t);
            tap(rail,rail.getWidth()*.3f,rail.getHeight()*.5f,t+100);
            check(app.patch.value[FizrState.node(app.node,FizrState.LEVEL)] == 66,"Double-tap rail reset");
            app.toggleMatrixFocus();
            check(control("NODES").isFocused(),"Panel focus");
            panel.navigate(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT));
            check(control("MOTION").isFocused() && control("NODES").isSelected(),"Moving focus lost tab selection");
            app.toggleMatrixFocus();
        });
        ui(() -> {
            View rail = control("LEVEL");
            tap(rail, rail.getWidth() * .82f, rail.getHeight() / 2f, SystemClock.uptimeMillis());
        });
        SystemClock.sleep(android.view.ViewConfiguration.getDoubleTapTimeout() + 80);
        idle();
        ui(() -> check(app.patch.value[FizrState.node(app.node,FizrState.LEVEL)] > 70, "Single-tap rail edit"));
        press("MOTION");
        ui(() -> sameRow("OFF"));
        press("MIX");
        ui(() -> sameRow("MIXER"));
        ui(() -> check(app.mixerOpen, "MIX did not open the upper mixer directly"));
        upperTap(850,45);
        ui(() -> check(!app.mixerOpen, "Mixer Back failed"));
        press("MIX");
        ui(() -> check(app.mixerOpen, "MIX did not reopen the upper mixer"));
        upperTap(54,487);
        ui(() -> {
            Button b = (Button) control("M ON");
            check(app.patch.value[FizrState.MUTE] == 1 && b.isSelected()
                    && b.getCurrentTextColor() == FizrStyle.RECORD, "Mute state on both panels");
            Bitmap frame = bitmap(upper);
            if (frame.getWidth() == 1920 && frame.getHeight() == 1080) {
                check(frame.getPixel(1560, 41) == FizrStyle.PANEL && frame.getPixel(1559, 41) == FizrStyle.BACK,
                        "Back button left edge");
                check(frame.getPixel(1560, 146) == FizrStyle.PANEL && frame.getPixel(1560, 147) == FizrStyle.BACK,
                        "Back button lower edge");
                check(frame.getPixel(71, 921) == FizrStyle.ACTIVE, "Mute active face");
            }
            frame.recycle();
        });
        upperTap(54,487);
        upperTap(101,487);
        ui(() -> check(app.patch.value[FizrState.SOLO]==1,"Solo strip"));
        upperTap(101,487);
        image("mixer",upper);
        press("CONTROL CLIP");
        press("BACK");
        ui(() -> check(app.mixerOpen, "Clip return lost wide mixer"));
        upperTap(700,45);
        ui(() -> check(app.panVisible() && !app.mixerOpen, "Mixer PAN shortcut"));
        ringDrag(22.5f,117.5f);
        ui(() -> check(app.patch.value[FizrState.PAN_ROTATION] == 95, "Ring drag rotation"));
        ringDrag(95,140);
        ui(() -> check(app.patch.value[FizrState.PAN_SLOT] == 1 && app.patch.value[FizrState.PAN_SLOT + 1] == 0,
                "Ring node swap"));

        press("CONTROL CLIP");
        ui(() -> check(app.panVisible() && app.controlClipPage, "Clip controls hid Pan"));
        press("BACK");
        ui(() -> check(app.panVisible() && app.patch.value[FizrState.PAN_ROTATION]==95,"Clip return lost ring"));
        image("pan",upper);
        ui(() -> check(control("PAN").isSelected(),"Control Clip did not return to Mix / Pan"));
        press("METERS");
        ui(() -> check(footer.equals(bounds(control("▶ RUN"))),"Meters moved footer"));
        int route = app.route;
        press("MOTION");
        press("MIX");
        ui(() -> check(app.mixerOpen && !app.mixPanPage, "MIX kept the previous Pan subpage"));
        press("MOTION");
        ui(() -> check(app.meterSurface && app.route==route, "Motion lost selected surface or route"));
        upperTap(672,50);
        ui(() -> check(!app.meterMix, "Nodes meter tab"));
        image("node-meters",upper);
        upperTap(830,50);
        ui(() -> { app.edit(FizrState.OUT,12,true); app.strike(false); });
        SystemClock.sleep(1300);
        image("analysis",upper);
        press("Ⅱ PAUSE");
        press("MIX"); press("SENDS"); press("4");
        ui(() -> {
            check(control("DELAY SEND").isEnabled() && control("REVERB SEND").isEnabled(), "Missing per-node sends");
            app.edit(FizrState.DELAY_SEND + app.node, 55, true);
            check(app.patch.value[FizrState.DELAY_SEND + 3] == 55 && app.patch.value[FizrState.DELAY_SEND] == 0,
                    "Send targeted the wrong strip");
        });
        long sendsDown = SystemClock.uptimeMillis();
        ui(() -> {
            int oldLevel = app.patch.value[FizrState.node(0, FizrState.LEVEL)];
            mixerTouch(sendsDown, MotionEvent.ACTION_DOWN, 0, 2,55,350);
            mixerTouch(sendsDown, MotionEvent.ACTION_POINTER_DOWN, 1, 2,55,350, 7,102,220);
            mixerTouch(sendsDown, MotionEvent.ACTION_MOVE, 0, 2,102,234, 7,55,408);
            mixerTouch(sendsDown, MotionEvent.ACTION_POINTER_UP, 1, 2,102,234, 7,55,408);
            mixerTouch(sendsDown, MotionEvent.ACTION_UP, 0, 2,102,234);
            check(app.patch.value[FizrState.DELAY_SEND] == 80 && app.patch.value[FizrState.VERB_SEND] == 20
                    && oldLevel == app.patch.value[FizrState.node(0, FizrState.LEVEL)], "Paired sends lost pointer ownership");
        });
        upperTap(540,46);
        ui(() -> check(!app.mixSends && app.mixerOpen, "Upper mixer shortcut"));
        upperTap(540,46);
        ui(() -> check(app.mixSends && app.mixerOpen, "Upper sends shortcut"));
        press("4"); image("sends",panel); image("upper-sends",upper);
        press("FX"); press("DELAY");
        image("delay",panel);
        ui(() -> check(((SeekBar) control("TIME")).getMax() == 1999 && control("FEEDBACK").isEnabled(), "Delay time range"));
        press("REVERB");
        press("PLATE");
        ui(() -> check(app.patch.value[FizrState.VERB_TYPE] == 0 && ((SeekBar)control("DECAY")).getMax() == 7880
                && control("PRE-DELAY").isEnabled() && control("WIDTH").isEnabled(), "Plate controls"));
        image("reverb",panel);
        press("ROOM");
        press("FILTER"); press("LOW PASS");
        ui(() -> check(app.patch.value[FizrState.FILTER]==1 && control("CUTOFF").isEnabled(),"Filter effect"));
        image("fx",panel);
        press("OUTPUT");
        ui(() -> check(control("MAIN").isEnabled(), "FX output"));
        press("FILTER");
        press("SCENES");
        press("SAVE"); dialogClick("SAVE SCENE","SAVE");
        press("DUPLICATE");
        String[] names = {"Scatter", "Fissure", "Pulse", "Orbit", "Fracture", "Drift", "Glass"};
        for (String name : names) {
            press("DUPLICATE");
            ui(() -> app.renameScene(app.sceneSlot, name));
        }
        ui(() -> check(app.sceneSlot == 8 && app.scenePage == 1, "Ninth scene did not open page two"));
        press("Previous page of scenes");
        ui(() -> check(app.sceneSlot == 8 && app.scenePage == 0, "Paging changed the sounding scene"));
        press("Next page of scenes");
        press("SEQUENCE"); upperPress("ADD SCENE"); dialogClick("ADD SCENE","9   Glass");
        ui(() -> check(app.score.sceneAt[0] == 8, "Sequence assignment from second page"));
        upperPress("REMOVE STEP"); upperPress("CLOSE VIEW");
        press("Previous page of scenes");
        press("Scene 1 copy");
        image("scenes", panel);
        press("LIBRARY"); dialogClick("SCENE LIBRARY","2   Scene 1 copy"); dialogClick("Scene 1 copy","RENAME"); dialogClick("RENAME SCENE","RENAME"); dialogClick("SCENE LIBRARY","BACK");
        press("SEQUENCE");
        press("CONTROL CLIP");
        ui(() -> check(app.sequenceEditorOpen() && app.controlClipPage, "Clip controls hid Sequence"));
        press("BACK");
        ui(() -> check(app.sequenceEditorOpen(), "Clip Back lost Sequence"));
        upperPress("ADD SCENE"); dialogClick("ADD SCENE","1   Scene 1");
        upperPress("ADD SCENE"); dialogClick("ADD SCENE","2   Scene 1 copy");
        upperPress("Step rate"); changeDialogValue("STEP RATE"); dialogClick("STEP RATE","DONE");
        upperPress("Step fade 2");
        changeDialogValue("STEP FADE");
        dialogClick("STEP FADE","DONE");
        int[] movedFade = {0};
        ui(() -> { movedFade[0] = app.score.fadeAt[1]; check(movedFade[0] != app.score.liveFade, "Fade gesture missed"); });
        upperPress("Move step 2 up");
        ui(() -> check(app.score.sceneAt[0] == 1 && app.score.fadeAt[0] == movedFade[0] && app.editStep == 0, "Move row and selection"));
        upperPress("Assign scene to step 2");
        dialogClick("ASSIGN SCENE", "1   Scene 1");
        upperPress("Select step 2");
        upperPress("Play");
        upperPress("Pause");
        int[] held = {-1};
        ui(() -> held[0] = app.playingStep);
        SystemClock.sleep(1150);
        ui(() -> check(app.sequencePaused && app.playingStep == held[0] && held[0] >= 0, "Pause lost playhead"));
        image("sequence",upper);
        ui(() -> {
            int originalSlot = app.playingSlot;
            app.assignStep(held[0], 1 - originalSlot);
            check(app.playingSlot == originalSlot, "Editing changed the paused scene readout");
            app.assignStep(held[0], originalSlot);
            app.chooseStep(1);
        });
        upperPress("CLOSE VIEW");
        ui(() -> check(app.meterSurface && app.isSequencing() && app.sequencePaused, "Closing changed transport or surface"));
        press("SEQUENCE"); upperPress("Play"); upperPress("Rewind");
        ui(() -> check(!app.sequencePaused && app.playingStep == 0 && app.editStep == 1, "Rewind moved edit selection"));
        upperPress("CLOSE VIEW");
        ui(() -> check(app.isSequencing() && !app.sequencePaused && app.meterSurface, "Close View stopped playback"));
        press("SEQUENCE"); upperPress("Stop"); upperPress("REMOVE STEP");
        ui(() -> check(app.running && !app.isSequencing() && app.score.length == 1, "Stop or remove failed"));
        ui(() -> {
            app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_B));
            app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BUTTON_B));
            check(!app.sequenceEditorOpen(), "B did not close upper editor");
        });
        press("CONTROL CLIP"); image("clips",panel); press("BACK");
        press("MIX"); press("CONTROL CLIP");
        ui(() -> check(app.mixerOpen && app.controlClipPage && control("MIX").isSelected(), "Clip controls replaced Mix"));
        press("RECORD"); press("BACK TO CLIP");
        ui(() -> check(app.mixerOpen && app.controlClipPage && app.recordClipSlot == app.sceneSlot, "Recording lost upper mixer"));
        recordMixerFaders();
        image("mix-clip-upper",upper); image("mix-clip-lower",panel);
        press("STOP REC");
        ui(() -> check(app.mixerOpen && app.recordClipSlot < 0, "Stopping the clip hid the upper mixer"));
        press("BACK");
        press("FX"); press("CONTROL CLIP"); press("RECORD");
        ui(() -> { check(app.recordClipSlot == app.sceneSlot,"FX record did not return to editor");
                   app.edit(FizrState.CUTOFF, 31, true); });
        press("NODES"); press("INSERT"); press("8"); press("THROAT");
        ui(() -> app.edit(FizrState.insertMacro(7,4,1), 83,true));
        ui(() -> check(app.selectedClip().lanes.containsKey(FizrState.insertMacro(7,4,1)), "Node 8 vowel recording"));
        press("ENGINE"); press("FX"); press("DELAY");
        ui(() -> app.edit(FizrState.DELAY_MS, 714, true));
        press("MIX"); press("SENDS"); press("7");
        ui(() -> app.edit(FizrState.VERB_SEND + app.node, 66, true));
        press("STOP REC");
        ui(() -> check(app.selectedClip().lanes.containsKey(FizrState.DELAY_MS) &&
                        app.selectedClip().lanes.containsKey(FizrState.VERB_SEND + 6), "Send and delay clip automation"));
        ui(() -> check(app.selectedClip().lanes.containsKey(FizrState.CUTOFF) &&
                        !app.selectedClip().lanes.containsKey(FizrState.PAN_SLOT), "Filter automation polluted pan lanes"));
        press("Ⅱ PAUSE");
        press("MIX"); press("PAN"); press("RESET RING");
        ui(() -> check(app.patch.value[FizrState.PAN_ROTATION] == 0 && app.patch.value[FizrState.PAN_SLOT] == 0,"Reset Ring"));
        press("FX"); press("OUTPUT");
        press("CONTROL CLIP"); press("BACK");
        ui(() -> check(control("MAIN").isEnabled(), "Clip Back lost FX Output"));
        image("output",panel);
        press("SETUP");
        image("setup",panel);
        ui(() -> { sameRow("FILES"); opener.set(bounds(control("FILES"))); });
        press("SETTINGS"); press("HELPER TEXT ON"); press("HELPER TEXT OFF"); press("BACK");
        press("OUTPUT");
        ui(() -> check(control("MAIN").isEnabled(),"Setup output"));
        press("BACK");
        press("FILES");
        ui(() -> {
            check(bounds(control("BACK")).equals(opener),"Files Back moved");
            check(!control("COPY TAKES").isEnabled(), "Empty takes enabled");
        });
        image("projects",panel);
        press("BACK");
        ui(() -> opener.set(bounds(control("RECORD"))));
        press("RECORD");
        ui(() -> check(bounds(control("BACK")).equals(opener),"Record Back moved"));
        press("SETUP");
        ui(() -> check(find(panel,"UPPER MP4")!=null,"Reselecting current tab exited its detail"));
        press("CONTROL CLIP");
        ui(() -> check(clipKey.equals(bounds(control("BACK"))), "Clip Back moved in the footer"));
        press("BACK");
        ui(() -> check(find(panel,"BOTH MP4")!=null && find(panel,"STOP TAKE")==null,"Clip Back lost Setup / Record"));
        press("▶ RUN"); press("STEREO WAV");
        press("PATCH"); press("CONTROL CLIP"); press("BACK");
        ui(() -> check(app.recording.active() && clipKey.equals(bounds(control("CONTROL CLIP"))), "Recording displaced the footer or stopped"));
        press("SETUP"); press("RECORD"); press("STOP TAKE");
        for (int i = 0; i < 40; i++) {
            idle();
            boolean[] done = {false};
            ui(() -> done[0] = !app.recording.active());
            if (done[0]) break;
        }
        ui(() -> check(!app.recording.active() && app.recording.pendingCount() == 1, "Missing WAV after Stop Take"));
        ui(() -> check(panel.backFromDetail() && find(panel,"FILES")!=null,"Setup Back"));
    }
}
