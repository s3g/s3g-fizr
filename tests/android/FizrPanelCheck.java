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
import android.widget.ScrollView;
import java.io.File;
import java.io.FileOutputStream;

/** Exercises the two physical panels using a separate test application and project store. */
public final class FizrPanelCheck extends Instrumentation {
    private FizrActivity app;
    private FizrPanel panel;
    private View upper;
    private int spectrumXruns;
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
            networkPages();
            fractureRelay();
            clipChangingEditors();
            heldRelayLoop();
            press("SCENES");
            final int[] previous=new int[2];
            ui(()->{previous[0]=app.sceneSlot;previous[1]=app.score.firstEmpty();});
            press("LIBRARY"); dialogClick("SCENE LIBRARY","FACTORY");
            View[] factoryWindow=new View[1];
            ui(()->{
                for(View window:android.view.inspector.WindowInspector.getGlobalWindowViews())
                    if(window.isShown() && containsTitle(window,"ADD FACTORY SCENES")) factoryWindow[0]=window;
                check(factoryWindow[0]!=null,"Factory scene chooser missing");
            });
            image("factory-scenes",factoryWindow[0]);
            dialogClick("ADD FACTORY SCENES","ADD ALL");
            ui(()->check(app.sceneSlot==previous[0],"Factory import switched the sounding scene"));
            int slot=previous[1]+(previous[0]==previous[1]?1:0);
            dialogClick("SCENE LIBRARY",(slot+1)+"   Packet Division");
            dialogClick("Packet Division","RECALL");
            ui(()->check(app.sceneSlot==slot && app.selectedClip().enabled &&
                    app.displayedValue(FizrState.node(1,FizrState.KIND))==FizrState.DIVIDER
                    && app.displayedValue(FizrState.baySlot(1,0))==FizrState.BAY_ECHO
                    && app.displayedValue(FizrState.bayWire(2,1))==5,"Factory recall failed"));
            checkTransportTails();
            checkInsertLoopGuard();
            int xruns=checkFullInsertBay();
            report.putString("stream", "PASS: spectral meter XRUN delta "+spectrumXruns+"; 24 active insert slots on Thor, XRUN delta "+xruns+"; Run/Pause delay, Room and Plate captures, twelve engine editors, factory scene import and recall, sound copying and variation, panels, clips, held relay loops and release, held recording from tick zero, multi-touch sweeps and automated slider drags");
            finish(Activity.RESULT_OK, report);
        } catch (Throwable failure) {
            report.putString("stream", android.util.Log.getStackTraceString(failure));
            finish(Activity.RESULT_CANCELED, report);
        }
    }

    private void checkInsertLoopGuard() {
        ui(()->{
            app.panic();
            FizrState p=new FizrState();
            p.set(FizrState.OUT,10);
            app.loadProject(new FizrProject(p,new FizrScore(),0,0,0,0,false,false,false,false));
        });
        press("NODES"); press("INSERT");
        tapBay(0,1,true); tapBay(0,0,true); press("REPLACE");
        ui(()->{ if(!app.running) app.toggle(); });
        SystemClock.sleep(500); idle();
        ui(()->check(app.running && (int)app.telemetry[FizrState.BAY_GUARD]==16,"Loaded direct loop lost its local input"));
        press("UNPATCH"); SystemClock.sleep(250); idle();
        ui(()->{check(app.running && (int)app.telemetry[FizrState.BAY_GUARD]==0,"Unpatch did not release loop guard"); app.toggle();});
    }

    private int checkFullInsertBay() {
        ui(()->{
            if(app.running) app.toggle();
            app.patch=new FizrState();
            for(int n=0;n<8;n++) for(int s=0;s<3;s++) {
                app.patch.set(FizrState.baySlot(n,s),(n+s)%2==0?FizrState.BAY_GRAINS:FizrState.BAY_PULSAR);
                int wire=FizrState.bayWire(n,s);
                app.patch.set(wire,1+((n+7)%8)*4+s+1);
                app.patch.set(wire+1,25);
            }
            app.patch.set(FizrState.BUS_INSERT,FizrState.BUS_WEAVE);
            app.patch.set(FizrState.BUS_SEND,32); app.patch.set(FizrState.BUS_RETURN,24);
            app.patch.set(FizrState.OUT,18);
            app.patchChanged(true); app.toggle(); app.strike(false);
        });
        SystemClock.sleep(500);
        int[] before={0},after={0};
        ui(()->{check(app.running && app.audioRate()>0,"Full patchbay audio stream"); before[0]=app.audioXruns();});
        SystemClock.sleep(3000);
        ui(()->{after[0]=app.audioXruns(); if(app.running) app.toggle();});
        return after[0]-before[0];
    }

    // Read the existing recorder tap after the actual footer pause and a UI
    // patch publication. The clip opens the return; the stored patch closes it.
    private void checkTransportTails() throws ReflectiveOperationException {
        java.lang.reflect.Field field=FizrActivity.class.getDeclaredField("audio");
        field.setAccessible(true);
        FizrAudio audio=(FizrAudio)field.get(app);
        for(int effect=0;effect<4;effect++) {
            final int chosen=effect; // dry reference, delay, Room, Plate
            ui(app::panic);
            SystemClock.sleep(80);
            ui(()->{
                FizrState p=new FizrState();
                java.util.Arrays.fill(p.value,0,FizrState.NODE,0);
                for(int n=0;n<FizrState.NODES;n++) p.set(FizrState.node(n,FizrState.LEVEL),0);
                p.set(FizrState.node(0,FizrState.KIND),FizrState.HISS);
                p.set(FizrState.node(0,FizrState.LEVEL),90);
                p.set(FizrState.OUT,74); p.set(FizrState.DELAY_MS,650); p.set(FizrState.FEEDBACK,45);
                p.set(FizrState.VERB_TYPE,chosen==2?1:0); p.set(FizrState.DECAY,5200);
                p.set(FizrState.VERB_RETURN,0); p.set(FizrState.DELAY_RETURN,0);
                int fxReturn=chosen==1?FizrState.DELAY_RETURN:FizrState.VERB_RETURN;
                if(chosen>0) p.set(chosen==1?FizrState.DELAY_SEND:FizrState.VERB_SEND,100);
                FizrScore score=new FizrScore(); score.scenes[0]=p.copy();
                score.clips[0][0].record(fxReturn,0,-1,100,100);
                app.loadProject(new FizrProject(p,score,0,0,0,0,false,false,false,false));
            });
            press("▶ RUN"); SystemClock.sleep(350);
            ui(()->{
                control("Ⅱ PAUSE").performClick();
                app.edit(FizrState.REGEN,49,true);
            });
            SystemClock.sleep(240);
            short[] pcm=new short[2048];
            long[] metadata=new long[2];
            int peak=0,frames=0;
            audio.captureAudio(true);
            try {
                long until=SystemClock.uptimeMillis()+750;
                while(SystemClock.uptimeMillis()<until) {
                    int count;
                    while((count=audio.readCapture(pcm,metadata))>0) {
                        frames+=count;
                        for(int i=0;i<2*count;i++) peak=Math.max(peak,Math.abs((int)pcm[i]));
                    }
                    SystemClock.sleep(10);
                }
            } finally { audio.captureAudio(false); }
            check(frames>0 && (effect==0?peak<=1:peak>4),"Pause return "+effect+" frames="+frames+" peak="+peak);
        }
        ui(app::panic);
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

    private static void visibleButtons(View view, StringBuilder list) {
        if (view.getVisibility() != View.VISIBLE) return;
        if (view instanceof Button) list.append(((Button)view).getText()).append(" | ");
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup)view;
            for (int i = 0; i < group.getChildCount(); i++) visibleButtons(group.getChildAt(i), list);
        }
    }

    private View control(String name) {
        View view = find(panel, name);
        if (view == null) {
            StringBuilder visible = new StringBuilder();
            visibleButtons(panel, visible);
            throw new AssertionError("Missing " + name + ". Visible buttons: " + visible);
        }
        return view;
    }

    private void press(String name) {
        ui(() -> { View v=control(name); check(v.isEnabled(), "Disabled " + name); v.performClick(); });
        idle();
        ui(() -> checkLowerFit(name));
    }

    private void checkLowerFit(String action) {
        for (int i = 0; i < panel.getChildCount(); i++) {
            View view = panel.getChildAt(i);
            if (!(view instanceof ScrollView)) continue;
            ScrollView viewport = (ScrollView) view;
            check(!viewport.canScrollVertically(1) && !viewport.canScrollVertically(-1),
                    action + " leaves the lower page scrollable (" + viewport.getChildAt(0).getHeight()
                            + " px of content, " + viewport.getHeight() + " px available)");
            return;
        }
        throw new AssertionError("Lower console viewport missing");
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
        upperTouch(down, action, actionIndex, null, contacts);
    }

    private void upperTouch(long down, int action, int actionIndex, float[] major, int... contacts) {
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
            coords[i].touchMajor = major==null ? 0 : major[i];
            coords[i].pressure = coords[i].size = 1;
        }
        MotionEvent e = MotionEvent.obtain(down, SystemClock.uptimeMillis(),
                action | (actionIndex << MotionEvent.ACTION_POINTER_INDEX_SHIFT), count, ids, coords,
                0, 0, 1, 1, 0, 0, android.view.InputDevice.SOURCE_TOUCHSCREEN, 0);
        upper.dispatchTouchEvent(e);
        e.recycle();
    }

    private void fractureRelay() {
        press("RELAY");
        long down=SystemClock.uptimeMillis();
        upperTap(91,96); // edit node 1 response
        upperTap(570,28); // one hop -> two
        upperTap(820,28); // 60 -> 90 ms
        ui(() -> {
            check(app.patch.value[FizrState.RELAY_MODE]==1 && app.patch.value[FizrState.RELAY_HOPS]==2
                    && app.patch.value[FizrState.RELAY_DELAY]==90,"Relay settings");
            mixerTouch(down,MotionEvent.ACTION_DOWN,0,1,256,95);
            mixerTouch(down,MotionEvent.ACTION_POINTER_DOWN,1,1,256,95,7,780,200);
            check(app.patch.value[FizrState.RELAY_HOLD]==1 && app.patch.value[FizrState.RELAY_HOLD+2]==1,"Independent held traces");
        });
        press("CONTROL CLIP");
        press("RECORD");
        ui(() -> {
            FizrClip c=app.selectedClip();
            int origins=0;
            for (int id:c.lanes.keySet()) if (id>=4208 && id<=4440) origins |= c.lanes.get(id).getOrDefault(0,0);
            check(origins==5 && c.lanes.get(FizrState.RELAY_HOLD+2).get(0)==1,"Missing held relay at tick zero");
            mixerTouch(down,MotionEvent.ACTION_MOVE,0,7,780,200,1,400,365);
            check(app.patch.value[FizrState.RELAY_HOLD]==0 && app.patch.value[FizrState.RELAY_HOLD+5]==1,"Swept trace ownership");
        });
        ui(() -> {
            // Re-enter upper-screen focus while two traces are held. The canvas
            // supplies its own feedback; the Android focus tint would cover it.
            if (app.matrixFocus) app.toggleMatrixFocus();
            app.toggleMatrixFocus();
            check(app.matrixFocus, "Relay did not gain upper-screen focus");
            Bitmap frame = bitmap(upper);
            try {
                check(frame.getPixel(4, 4) == FizrStyle.BACK, "Focus tint obscures Fracture Relay");
            } finally {
                frame.recycle();
            }
        });
        image("fracture-relay",upper);
        ui(() -> {
            mixerTouch(down,MotionEvent.ACTION_POINTER_UP,1,7,780,200,1,400,365);
            mixerTouch(down,MotionEvent.ACTION_UP,0,7,780,200);
            check(app.patch.value[FizrState.RELAY_HOLD+2]==0 && app.patch.value[FizrState.RELAY_HOLD+5]==0,"Released gates stuck");
            int origins=0;
            for (int id:app.selectedClip().lanes.keySet()) if (id>=4208 && id<=4440)
                for (int mask:app.selectedClip().lanes.get(id).values()) origins |= mask;
            check((origins & 63)==63,"Rapid sweep skipped trace entries");
        });
        press("STOP REC");
        press("GRID");
    }

    private void heldRelayLoop() {
        ui(() -> {
            if (app.selectedClip().enabled) app.toggleClipEnabled();
            app.selectSurface(3);
            java.util.Arrays.fill(app.patch.value,0,FizrState.ROUTES,0);
            for (int n=0;n<4;n++) app.patch.set(FizrState.route(n+1,n),75);
            app.patch.set(FizrState.route(2,4),-75);
            app.patch.set(FizrState.RELAY_HOPS,1);
            app.patch.set(FizrState.RELAY_DELAY,120);
            app.patchChanged(false);
        });
        long down=SystemClock.uptimeMillis();
        ui(() -> mixerTouch(down,MotionEvent.ACTION_DOWN,0,1,256,95));
        boolean[] lit={false};
        boolean prior=false;
        int arrivals=0;
        while (SystemClock.uptimeMillis()-down<3000 && arrivals<2) {
            ui(() -> lit[0]=app.telemetry[FizrState.RELAY_LIGHTS+4]<0);
            if (lit[0] && !prior) arrivals++;
            prior=lit[0];
            SystemClock.sleep(15);
        }
        ui(() -> mixerTouch(down,MotionEvent.ACTION_UP,0,1,256,95));
        check(arrivals==2,"Held row never circled back to node 5");
        SystemClock.sleep(250);
        for (int i=0;i<12;i++) {
            ui(() -> {
                for (int n=0;n<FizrState.NODES;n++)
                    check(app.telemetry[FizrState.RELAY_LIGHTS+n]==0,"Relay still hopping after lift");
            });
            SystemClock.sleep(30);
        }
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

    private void tapBay(int n,int boundary,boolean jack) {
        ui(()->{
            View v=app.insertBay.getChildAt(1);
            float x=v.getWidth()*(.215f+.235f*(boundary+(jack?0:.5f)));
            float y=v.getHeight()*(n+1.06f)/8.65f;
            tap(v,x,y,SystemClock.uptimeMillis());
        });
        idle();
    }
    private void chooseInsert(String name) {
        if(!app.choosingInsert) press("CHANGE");
        press("Choose insert "+name);
    }

    private void checkBaySurface() {
        final int[] before=app.patch.value.clone();
        upperPress("RND BAY");
        ui(()->check(app.patch.value[FizrState.baySlot(app.node,0)]!=0 && find(upper,"UNDO RND").isEnabled()
                && app.baySlot==0 && app.bayJack<0,"Roll did not select the first generated effect"));
        upperPress("UNDO RND");
        ui(()->check(java.util.Arrays.equals(before,app.patch.value) && !find(upper,"UNDO RND").isEnabled(),"Roll undo"));

        tapBay(app.node,0,false);
        ui(()->check(app.choosingInsert && control("Pulsar").isShown(),"Empty slot opens lower chooser"));
        image("insert-chooser",panel);
        chooseInsert("Grains"); press("SOURCE");
        ui(()->check(control("SPRAY").isEnabled() && control("FREEZE").isShown(),"Grains source page"));
        press("GRAIN"); image("grain-insert",panel);
        chooseInsert("Pulsar"); press("PATTERN");
        ui(()->check(control("OMIT").isEnabled() && control("SKEW").isShown(),"Pulsar pattern page"));
        chooseInsert("Reactive Phase"); ui(()->check(control("CENTER").isEnabled() && control("FALL").isEnabled(),"Reactive node insert editor"));
        chooseInsert("Mod Delay"); ui(()->check(control("DEPTH").isEnabled(),"Modulated delay label"));
        chooseInsert("Freq Shift"); ui(()->check(control("FINE").isEnabled(),"Frequency shifter label"));
        chooseInsert("Relay"); press("SLOT B"); chooseInsert("Echo");
        ui(()->check(control("TIME").isEnabled() && app.displayedValue(FizrState.baySlot(app.node,app.baySlot))==FizrState.BAY_ECHO,"Slot B echo editor"));
        upperPress("COPY SLOT"); tapBay(4,2,false); upperPress("DONE");
        ui(()->check(app.patch.value[FizrState.baySlot(4,2)]==5,"Copy to different node and slot"));
        upperPress("SWAP"); tapBay(4,0,false);
        ui(()->check(app.patch.value[FizrState.baySlot(4,0)]==5 && app.patch.value[FizrState.baySlot(4,2)]==0,"Swap"));
        upperPress("COPY ROW"); tapBay(5,1,false); upperPress("DONE");
        ui(()->check(app.patch.value[FizrState.baySlot(5,0)]==5,"Copy row"));
        tapBay(4,0,false); chooseInsert("Comb");
        tapBay(2,1,true); tapBay(4,0,true);
        ui(()->check(app.patch.value[FizrState.bayWire(4,0)]==10 && control("CABLE LEVEL").isEnabled(),"Tap-to-patch"));
        press("REPLACE");
        ui(()->check(app.patch.value[FizrState.bayWire(4,0)+2]==1,"Cable mode"));
        press("MODULE"); image("insert-bay",upper); image("node-insert",panel);
        tapBay(4,0,true); press("UNPATCH");
        ui(()->check(app.patch.value[FizrState.bayWire(4,0)]==0,"Unpatch"));
        tapBay(2,0,false); chooseInsert("Off"); press("SLOT B"); chooseInsert("Off");
        tapBay(4,0,false); chooseInsert("Off"); tapBay(5,0,false); chooseInsert("Off"); tapBay(2,0,false);
    }

    private void networkPages() {
        press("MOTION"); press("REACT"); press("EDGE");
        ui(()->check(app.patch.value[FizrState.REACT]==3 && control("RELEASE").isEnabled(),"React page"));
        press("FIELD");
        press("PATCH"); press("ROUTES");
        String beforeRoll=app.patch.encode();
        press("RND"); dialogClick("RANDOMIZE PATCH","CANCEL");
        ui(()->check(beforeRoll.equals(app.patch.encode()),"Opening random profiles edited patch"));
        for(FizrPatchProfile profile:FizrPatchProfile.values()) {
            press("RND"); dialogClick("RANDOMIZE PATCH",profile.label);
            ui(()->check(!beforeRoll.equals(app.patch.encode()) && app.canUndoRandomize(),"Profile selection"));
            press("UNDO RND");
            ui(()->check(beforeRoll.equals(app.patch.encode()),"Undo whole instrument"));
        }
        press("RND"); dialogClick("RANDOMIZE PATCH","ROUTES + NODES"); press("UNDO RND");
        press("STRUCTURE"); press("HUB"); press("3"); press("APPLY");
        ui(()->check(app.patch.value[FizrState.route(5,2)]!=0 && control("UNDO").isEnabled(),"Hub action"));
        press("UNDO"); press("RETURN");
        press("WEAVE");
        ui(()->check(control("OVERLAP").isEnabled() && control("HOLD").isShown(),"Weave return controls"));
        image("weave-return",panel);
        press("RPHAS");
        ui(()->check(app.reactiveReturnVisible() && control("RISE").isEnabled() && control("DEPTH").isEnabled(),"Reactive internal return editor"));
        for (String effect : new String[]{"DRY", "WOOL", "RELAY", "PHASE", "THROAT"}) press(effect);
        ui(() -> {
            Rect send = bounds(control("NODE SEND")), to = bounds(control("RETURN TO")), gain = bounds(control("RETURN GAIN"));
            check(send.top == to.top && to.top == gain.top && send.right < to.left && to.right < gain.left,
                    "Return routing must read from source send to destination to gain");
            check(control("VOWEL").isEnabled(), "Internal return lost processor controls");
        });
        image("internal-return", panel);
        press("ROUTES"); press("NODES"); press("SOUND"); press("2");
        int original=app.patch.value[FizrState.node(1,FizrState.KIND)];
        press("BROWSE SOUNDS"); upperPress("NATURAL RADIO"); upperPress("DAWN");
        ui(()->check(app.patch.value[FizrState.node(1,FizrState.KIND)]==original,"Browsing wrote to a node"));
        image("sound-browser",upper);
        upperPress("COPY TO…");
        upperPress("PASTE to node 6");
        ui(()->check(app.patch.value[FizrState.node(5,FizrState.KIND)]==original,"Copied pending browser choice"));
        upperPress("DONE");
        ui(()->check(find(upper,"Load DAWN on node 2")!=null,"Lost browser choice after copy"));
        upperPress("BACK");
        press("BROWSE SOUNDS");
        ui(()->{
            app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_BUTTON_R1));
            check(find(upper,"PICKUP").isFocused(),"Family shortcut lost the browser cursor");
            app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_DPAD_DOWN));
            check(find(upper,"BLEED").isSelected(),"D-pad did not select a sound");
            app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_BUTTON_A));
            check(app.patch.value[FizrState.node(1,FizrState.KIND)]==FizrState.BLEED,"A did not load highlighted sound");
        });
        for (int k=0;k<FizrState.ENGINES.length;k++) {
            final int type=k;
            press("BROWSE SOUNDS");
            upperPress(k<=3 || k==FizrState.DIVIDER || k==FizrState.REMANENCE?"NETWORK":k==FizrState.PICKUP || k==FizrState.BLEED || k==FizrState.TUNER?"ELECTRICAL":"NATURAL RADIO");
            upperPress(FizrState.ENGINES[k]); upperPress("LOAD");
            ui(()->check(find(upper,"LEVEL")==null && find(upper,"LOAD")==null,"Load must return to the performance surface"));
            press("EDIT N2");
            ui(()->check(app.patch.value[FizrState.node(1,FizrState.KIND)]==type,"Wrong node assignment"));
            if(k==FizrState.DIVIDER) image("divider",upper);
            if(k>=1 && k<=3) {
                upperPress("INDEPENDENT");
                ui(()->{
                    View level=find(upper,"LEVEL");
                    android.view.ViewParent parent=level.getParent();
                    while(parent!=null && !(parent instanceof android.widget.ScrollView)) parent=parent.getParent();
                    check(parent!=null,"Engine editor viewport");
                    android.widget.ScrollView viewport=(android.widget.ScrollView)parent;
                    check(!viewport.canScrollVertically(1) && !viewport.canScrollVertically(-1),
                            FizrState.ENGINES[type]+" Independent requires scrolling");
                    if(type==1) {
                        check(bounds(find(upper,"INDEPENDENT")).top==bounds(find(upper,"PLATE")).top,"Fissure choice pairs");
                        check(bounds(find(upper,"DEBRIS")).bottom<=bounds(viewport).bottom,"Fissure bottom row clipped");
                    }
                });
            }
            if(k==1) {upperPress("PLATE"); ui(()->check(find(upper,"DECAY")!=null,"Missing decay"));}
            if(k==2) ui(()->check(find(upper,"SHIFT") instanceof SeekBar && find(upper,"LOCAL REGEN")!=null,"Shift details"));
            for(int field:FizrState.ENGINE_FIELDS[k]) ui(()->{
                SeekBar rail=(SeekBar)find(upper,FizrState.EXTRA_LABELS[field]);
                check(rail!=null,"Missing "+FizrState.EXTRA_LABELS[field]);
                rail.onKeyDown(KeyEvent.KEYCODE_DPAD_RIGHT,new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_DPAD_RIGHT));
                check(app.patch.value[FizrState.ext(1,field)]==FizrState.EXTRA_DEFAULTS[field]+1,"Engine parameter write");
            });
            if(k>=FizrState.PICKUP && k<=FizrState.HISS) {
                String name=k==FizrState.PICKUP?"ARC":k==FizrState.VLF?"TWEEK":k==FizrState.BLEED?"OVERLOAD":k==FizrState.DAWN?"TRAIN":"DRIFT";
                int field=k<=FizrState.BLEED?k-FizrState.PICKUP:k==FizrState.DAWN?5:10;
                ui(()->{
                    SeekBar slider=(SeekBar)find(upper,name);
                    check(slider!=null && slider.isShown(),"Missing "+name);
                    int before=slider.getProgress();
                    slider.onKeyDown(KeyEvent.KEYCODE_DPAD_RIGHT,new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_DPAD_RIGHT));
                    check(app.patch.value[FizrState.nature(1,field)]>before,"Edit lost "+name);
                });
            }
            if(k==FizrState.DAWN) {
                ui(()->{
                    Rect back=bounds(find(upper,"BACK")), clip=bounds(find(upper,"CONTROL CLIP"));
                    check(clip.right<back.left && clip.width()==back.width(),"Editor header action slots");
                    check(bounds(find(upper,"DRIVE")).width()==bounds(find(upper,"RISE")).width(),"Engine column widths");
                    app.edit(FizrState.nature(1,5),83,true);
                    find(upper,"TRAIN").requestFocusFromTouch();
                });
                upperPress("RESET");
                ui(()->{
                    int field=FizrState.nature(1,5);
                    check(app.patch.value[field]==FizrState.NATURE_DEFAULTS[5],"Reset did not follow active field");
                    find(upper,"TRAIN").requestFocusFromTouch();
                    for(int key:new int[]{KeyEvent.KEYCODE_BUTTON_SELECT,KeyEvent.KEYCODE_DPAD_RIGHT,KeyEvent.KEYCODE_DPAD_UP,
                            KeyEvent.KEYCODE_BUTTON_SELECT}) {
                        app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN,key));
                    }
                    check(app.patch.value[field]==FizrState.NATURE_DEFAULTS[5]+11,"Fine/coarse controller editing, got "+app.patch.value[field]+", expected "+(FizrState.NATURE_DEFAULTS[5]+11));
                    app.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_BUTTON_Y));
                    check(app.patch.value[field]==FizrState.NATURE_DEFAULTS[5],"Y did not restore the selected field");
                });
                press("3");
                ui(()->check(find(upper,"LEVEL")!=null && find(upper,"TRAIN")==null,"Retargeted editor kept old engine"));
                press("2");
                ui(()->check(find(upper,"TRAIN")!=null,"Returning to node lost engine editor"));
                image("sound-editor",upper);
                upperPress("COPY TO…");
                upperPress("PASTE to node 7");
                upperPress("PASTE WITH VARIATION to node 8");
                ui(()->{
                    check(!find(upper,"PASTE to node 2").isEnabled(),"Source is writable");
                    check(app.patch.value[FizrState.nature(1,5)]==app.patch.value[FizrState.nature(6,5)],"Missing copied TRAIN");
                    check(app.patch.value[FizrState.node(7,FizrState.KIND)]==type,"Variation changed engine");
                    check(Math.abs(app.patch.value[FizrState.nature(1,5)]-app.patch.value[FizrState.nature(7,5)])<=8,"Variation range");
                });
                image("sound-copy",upper);
                upperPress("DONE");
            }
            upperPress("BACK");
        }
        ui(()->check(find(panel,"MEMORY")==null,"Retired Memory page is visible"));
        ui(()->{if(app.score.scenes[app.sceneSlot]==null) app.saveScene();});
        press("SOUND"); press("EDIT N2");
        upperPress("CONTROL CLIP");
        press("RECORD");
        ui(()->check(!app.controlClipPage && app.recordClipSlot>=0 && find(upper,"IMPRINT")!=null,"Recording lost editor"));
        upperPress("STOP REC");
        ui(()->check(app.recordClipSlot<0 && find(upper,"IMPRINT")!=null,"Stop recording lost editor"));
        upperPress("BACK");
        press("CONTROL CLIP"); press("RECORD"); press("STRIKE"); press("FRACTURE"); press("STOP REC");
        ui(()->{FizrClip clip=app.selectedClip();check(clip.lanes.containsKey(FizrClip.STRIKE_EVENT)
            && clip.lanes.containsKey(FizrClip.FRACTURE_EVENT),"Missing clip events");});
    }

    // Send events through the hierarchy so Android owns the same touch target as on Thor.
    private void panelTouch(long down, int action, float x, float y) {
        MotionEvent event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, x, y, 0);
        try { panel.dispatchTouchEvent(event); } finally { event.recycle(); }
    }

    private void checkLowerFaderTarget() {
        final int param=FizrState.FEEDBACK;
        final int[] saved={app.patch.value[param],app.patch.value[FizrState.DELAY_MS],app.patch.value[FizrState.DELAY_RETURN]};
        ui(()->{
            SeekBar rail=(SeekBar)control("FEEDBACK");
            Rect card=bounds((View)rail.getParent()), root=bounds(panel);
            card.offset(-root.left,-root.top);
            long down=SystemClock.uptimeMillis();
            // Start in the left padding above the name, then drag across into the next card.
            panelTouch(down, MotionEvent.ACTION_DOWN,card.left+1,card.top+1);
            panelTouch(down, MotionEvent.ACTION_MOVE,card.right-1,card.top+1);
            check(rail.isPressed() && app.patch.value[param]==88,"Top of parameter box missed the drag");
            panelTouch(down, MotionEvent.ACTION_UP,card.right+12,card.top+1);
            check(!rail.isPressed() && app.patch.value[FizrState.DELAY_MS]==saved[1]
                    && app.patch.value[FizrState.DELAY_RETURN]==saved[2],"Fader drag escaped its card");
            // Tap the value above the rail. The bottom-left pixel of the card is also usable.
            View value=((ViewGroup)((ViewGroup)rail.getParent()).getChildAt(0)).getChildAt(1);
            float y=bounds(value).centerY()-root.top;
            down=SystemClock.uptimeMillis();
            panelTouch(down,MotionEvent.ACTION_DOWN,card.centerX(),y);
            panelTouch(down,MotionEvent.ACTION_UP,card.centerX(),y);
        });
        SystemClock.sleep(android.view.ViewConfiguration.getDoubleTapTimeout()+60);
        ui(()->{
            check(Math.abs(app.patch.value[param]-44)<=1,"Tap on value missed the center of the fader");
            SeekBar rail=(SeekBar)control("FEEDBACK");
            Rect card=bounds((View)rail.getParent()), root=bounds(panel);
            float x=card.left-root.left+1,y=card.bottom-root.top-1;
            for(int i=0;i<2;i++) {
                long down=SystemClock.uptimeMillis();
                panelTouch(down,MotionEvent.ACTION_DOWN,x,y);
                panelTouch(down,MotionEvent.ACTION_UP,x,y);
            }
            check(app.patch.value[param]==new FizrState().value[param],"Double-tap on padding missed reset");
            app.edit(param,saved[0],true);
        });
    }

    private void clipChangingEditors() {
        if (app.running) press("Ⅱ PAUSE");
        press("PATCH"); press("RETURN"); press("THROAT");
        ui(() -> {
            // A real Control Clip alternates the Return processor and the selected node's engine and insert.
            int slot = app.score.firstEmpty();
            app.storeScene(slot, "Changing editors");
            app.clearClip();
            FizrClip clip = app.selectedClip();
            for (int id : new int[]{FizrState.BUS_INSERT, FizrState.node(app.node, FizrState.KIND),
                    FizrState.insert(app.node, FizrState.INSERT_TYPE)}) {
                boolean engine = id == FizrState.node(app.node, FizrState.KIND);
                int first = engine ? 1 : 4, second = engine ? 2 : 1;
                clip.record(id, 0, -1, first, first);
                clip.record(id, FizrClip.TICKS / 2, 0, first, second);
            }
            app.edit(FizrState.detail(app.node, FizrState.FISSURE_FREE), 1, true);
            app.edit(FizrState.detail(app.node, FizrState.SHIFT_FREE), 1, true);
            app.setClipLength(600);
            app.toggle();
            app.rewindClip();
        });
        final View[] original = new View[1];
        final float[] coords = new float[2];
        long down = SystemClock.uptimeMillis();
        ui(() -> {
            original[0] = control("NODE SEND");
            Rect slider = bounds(original[0]), root = bounds(panel);
            coords[0] = slider.centerX() - root.left;
            coords[1] = bounds((View)original[0].getParent()).top + 4 - root.top;
            panelTouch(down, MotionEvent.ACTION_DOWN, coords[0], coords[1]);
            panelTouch(down, MotionEvent.ACTION_MOVE, coords[0] + 65, coords[1]);
            check(original[0].isPressed(), "Test drag did not engage send fader");
        });
        try {
            awaitAlternation("VOWEL", "DRIVE", "NODE SEND", original[0]);
            ui(() -> {
                int send = FizrState.BUS_SEND + app.node;
                int before = app.patch.value[send];
                check(original[0].isPressed(), "Return automation interrupted the active drag");
                coords[0] -= 65;
                panelTouch(down, MotionEvent.ACTION_MOVE, coords[0], coords[1]);
                check(app.patch.value[send] < before, "The held fader stopped writing after the effect changed");
            });
        } finally {
            ui(() -> panelTouch(down, MotionEvent.ACTION_UP, coords[0], coords[1]));
        }
        press("NODES"); press("SOUND"); press("EDIT N"+(app.node+1));
        final View[] level={null};
        long upperDown=SystemClock.uptimeMillis();
        ui(()->{
            level[0]=find(upper,"LEVEL");
            upperSlide(level[0],upperDown,MotionEvent.ACTION_DOWN,.32f);
            upperSlide(level[0],upperDown,MotionEvent.ACTION_MOVE,.68f);
            check(level[0].isPressed(),"Upper slider did not start a drag");
        });
        try {
            awaitAlternation(upper,"TUNE","SHIFT","LEVEL",level[0]);
            ui(()->{
                int id=FizrState.node(app.node,FizrState.LEVEL);
                int previous=app.patch.value[id];
                upperSlide(level[0],upperDown,MotionEvent.ACTION_MOVE,.28f);
                check(level[0].isPressed() && app.patch.value[id]<previous,"Changing engines interrupted upper slider");
            });
        } finally {
            ui(()->upperSlide(level[0],upperDown,MotionEvent.ACTION_UP,.28f));
        }
        awaitAlternation(upper,"DECAY","LOCAL REGEN","COLOR",null);
        upperPress("BACK"); press("INSERT");
        awaitAlternation("VOWEL", "DRIVE", "BYPASS", null);
        press("Ⅱ PAUSE");
    }

    private void upperSlide(View rail,long down,int action,float pos) {
        Rect bounds=bounds(rail), root=bounds(upper);
        MotionEvent event=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,
                bounds.left-root.left+pos*bounds.width(),bounds.centerY()-root.top,0);
        try { upper.dispatchTouchEvent(event); } finally { event.recycle(); }
    }

    private void awaitAlternation(String a, String b, String shared, View initial) {
        awaitAlternation(panel,a,b,shared,initial);
    }
    private void awaitAlternation(View root,String a,String b,String shared,View initial) {
        final View[] common = {initial};
        final int[] changes = {0}, last = {-1};
        long timeout = SystemClock.uptimeMillis() + 4000;
        while (changes[0] < 4 && SystemClock.uptimeMillis() < timeout) {
            ui(() -> {
                if (common[0] == null) common[0] = find(root,shared);
                check(common[0] != null && common[0] == find(root,shared), "Automation detached " + shared);
                // Some engine buttons share names with parameters. Only count a visible slider.
                int id = railVisible(root, a) ? 0 : railVisible(root, b) ? 1 : -1;
                if (id >= 0 && id != last[0]) { last[0] = id; changes[0]++; }
            });
            SystemClock.sleep(35);
        }
        check(changes[0] >= 4, "Clip did not cycle " + a + " / " + b);
    }

    private static boolean railVisible(View v, String name) {
        if (v.getVisibility() != View.VISIBLE) return false;
        if (v instanceof SeekBar) return name.contentEquals(v.getContentDescription());
        if (v instanceof ViewGroup) {
            ViewGroup group = (ViewGroup)v;
            for (int i = 0; i < group.getChildCount(); i++) if (railVisible(group.getChildAt(i), name)) return true;
        }
        return false;
    }

    private void panels() {
        press("PATCH");
        press("ROUTES");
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
        press("INSERT"); press("3"); chooseInsert("Throat");
        ui(() -> check(control("VOWEL").isEnabled() && control("SHIFT") instanceof SeekBar, "Throat editing"));
        ui(() -> {
            View trim = control("TRIM");
            Rect visible = new Rect();
            check(trim.getLocalVisibleRect(visible) && visible.height() == trim.getHeight(), "Insert trim below the fold");
        });
        image("node-insert",panel);
        press("BYPASS");
        press("4");
        ui(() -> check(app.displayedValue(FizrState.baySlot(app.node,app.baySlot))==0 && !control("BYPASS").isEnabled(), "Insert editor followed node"));
        press("3");
        ui(() -> check(app.displayedValue(FizrState.baySlot(app.node,app.baySlot))==FizrState.BAY_THROAT && app.patch.value[FizrState.insert(2,FizrState.INSERT_BYPASS)] == 1,
                "Insert or bypass lost when returning to node"));
        press("BYPASS"); chooseInsert("Off");
        checkBaySurface(); press("SOUND"); press("EDIT N"+(app.node+1));
        ui(() -> {
            app.edit(FizrState.node(app.node,FizrState.LEVEL),19,true);
            View rail = find(upper,"LEVEL");
            long t = SystemClock.uptimeMillis();
            tap(rail,rail.getWidth()*.3f,rail.getHeight()*.5f,t);
            tap(rail,rail.getWidth()*.3f,rail.getHeight()*.5f,t+100);
            check(app.patch.value[FizrState.node(app.node,FizrState.LEVEL)] == 66,"Double-tap rail reset");
        });
        ui(() -> {
            View rail = find(upper,"LEVEL");
            tap(rail, rail.getWidth() * .82f, rail.getHeight() / 2f, SystemClock.uptimeMillis());
        });
        SystemClock.sleep(android.view.ViewConfiguration.getDoubleTapTimeout() + 80);
        idle();
        ui(() -> check(app.patch.value[FizrState.node(app.node,FizrState.LEVEL)] > 70, "Single-tap rail edit"));
        upperPress("BACK");
        ui(()->{
            app.toggleMatrixFocus();
            check(control("NODES").isFocused(),"Panel focus");
            panel.navigate(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT));
            check(control("MOTION").isFocused() && control("NODES").isSelected(),"Moving focus lost tab selection");
            app.toggleMatrixFocus();
        });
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
                        "Back button left edge: "+Integer.toHexString(frame.getPixel(1560,41))+" / "+Integer.toHexString(frame.getPixel(1559,41))+" graph="+upper.getWidth()+"x"+upper.getHeight());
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
        upperTap(524,50);
        ui(() -> check(app.meterPage == FizrActivity.LEVEL_METERS, "Level meter tab"));
        ui(() -> { app.edit(FizrState.OUT,30,true); app.strike(false); });
        SystemClock.sleep(450);
        image("node-meters",upper);
        upperTap(672,50);
        ui(() -> check(app.meterPage == FizrActivity.SPECTRUM_METERS, "Node spectrum tab"));
        int[] spectrumStart = new int[1];
        ui(() -> { app.strike(false); spectrumStart[0] = app.audioXruns(); });
        SystemClock.sleep(2200);
        ui(() -> { check(app.running && app.audioRate()>0,"Spectrum needs active audio");
            spectrumXruns = app.audioXruns() - spectrumStart[0]; });
        image("node-spectrum",upper);
        upperTap(830,50);
        ui(() -> check(app.meterPage == FizrActivity.MIX_METERS, "Mix meter tab"));
        ui(() -> { app.edit(FizrState.OUT,30,true); app.strike(false); });
        SystemClock.sleep(3200);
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
        checkLowerFaderTarget();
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
        ui(() -> {
            Rect save = bounds(control("SAVE AS")), library = bounds(control("LIBRARY"));
            Rect fade = bounds((View)control("RECALL FADE").getParent());
            check(save.top == library.top && save.centerY() >= fade.top && save.centerY() < fade.bottom
                    && library.right < fade.left, "Scene filing and recall fade belong on one row");
        });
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
        press("CONTROL CLIP"); press("CLIP 4");
        ui(() -> {
            check(app.score.selectedClipIndex[app.sceneSlot]==3 && app.selectedClip().controlCount()==0,"Clip 4 selection");
            check(containsTitle(panel, String.format(java.util.Locale.US,"SC %02d · 0 PARAMS",app.sceneSlot+1)), "Empty clip parameter count");
        });
        press("CLIP 2"); press("BACK");
        press("MIX"); press("CONTROL CLIP");
        ui(() -> check(app.mixerOpen && app.controlClipPage && control("MIX").isSelected(), "Clip controls replaced Mix"));
        press("RECORD"); press("BACK TO CLIP");
        ui(() -> check(app.mixerOpen && app.controlClipPage && app.recordClipSlot == app.sceneSlot, "Recording lost upper mixer"));
        recordMixerFaders();
        press("STRIKE"); press("FRACTURE");
        ui(() -> {
            int count=app.selectedClip().controlCount();
            check(count==2 && app.selectedClip().hits()==2 && containsTitle(panel, String.format(java.util.Locale.US,"SC %02d · %d PARAMS",app.sceneSlot+1,count)),"Recording parameter count");
            check(!control("CLIP 4").isEnabled(),"Clip target moved during recording");
        });
        image("mix-clip-upper",upper); image("mix-clip-lower",panel);
        press("STOP REC");
        ui(() -> check(app.mixerOpen && app.recordClipSlot < 0, "Stopping the clip hid the upper mixer"));
        ui(() -> check(control("CLIP 2").isSelected() && control("CLIP 4").isEnabled(), "Saved Clip 2 selection"));
        image("clips",panel);
        press("BACK");
        press("FX"); press("CONTROL CLIP"); press("RECORD");
        ui(() -> { check(app.recordClipSlot == app.sceneSlot,"FX record did not return to editor");
                   app.edit(FizrState.CUTOFF, 31, true); });
        press("NODES"); press("SOUND"); press("8"); press("BROWSE SOUNDS");
        upperPress("NATURAL RADIO"); upperPress("HISS"); upperPress("LOAD"); press("EDIT N8");
        final View[] heldEditor={null};
        ui(()->heldEditor[0]=find(upper,"DRIFT"));
        upperPress("BACK TO CLIP");
        ui(()->check(app.controlClipPage && find(upper,"DRIFT")==heldEditor[0],"Clip replaced the sound editor"));
        upperPress("EDIT CONTROLS");
        ui(()->check(!app.controlClipPage && find(upper,"DRIFT")==heldEditor[0],"Lost engine on return from clip"));
        ui(()->{
            SeekBar rail=(SeekBar)find(upper,"DRIFT");
            rail.onKeyDown(KeyEvent.KEYCODE_DPAD_RIGHT,new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_DPAD_RIGHT));
            check(app.selectedClip().lanes.containsKey(FizrState.nature(7,10)),"Upper radio slider missing from recording");
        });
        upperPress("BACK"); press("INSERT"); chooseInsert("Throat");
        ui(() -> app.edit(FizrState.insertMacro(7,4,1), 83,true));
        ui(() -> check(app.selectedClip().lanes.containsKey(FizrState.insertMacro(7,4,1)), "Node 8 vowel recording"));
        press("SOUND"); press("FX"); press("DELAY");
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
