package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import java.util.Arrays;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrFractureRelay {
    private static final int LEFT=160, RIGHT=932, TOP=71, ROW=52, SAMPLES=96;
    private static final String[] RESPONSES={"GAP","CATCH","FOLD","PASS"};
    private static final int[] DELAYS={8,15,30,60,90,120,180,240};
    private final FizrActivity app;
    private final FizrPatchView view;
    private final Paint ink=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int[] rowForPointer=new int[32], durations=new int[NODES];
    private final boolean[] playingPointer=new boolean[32];
    private final float[][] levels=new float[NODES][SAMPLES];
    private int nextSample;

    FizrFractureRelay(FizrActivity app,FizrPatchView view) {
        this.app=app; this.view=view;
        ink.setTypeface(mono(app,false));
        Arrays.fill(rowForPointer,-1);
        Arrays.fill(durations,60);
    }

    int active() {
        int mask=0;
        for (int n : rowForPointer) if (n>=0) mask |= 1<<n;
        return mask;
    }

    int duration(int node) { return durations[node]; }

    void sampleMeters() {
        for (int n=0;n<NODES;n++)
            levels[n][nextSample]=Math.min(1f,(float)Math.sqrt(Math.max(0,app.telemetry[METER+n])*2f));
        nextSample=(nextSample+1)%SAMPLES;
    }

    private void text(Canvas c,String s,float x,float y,int size,int color) {
        ink.setColor(color); ink.setTextSize(size); c.drawText(s,x,y,ink);
    }
    private void line(Canvas c,float x,float y,float x2,float y2,int color,float width) {
        ink.setColor(color); ink.setStrokeWidth(width); c.drawLine(x,y,x2,y2,ink);
    }

    void draw(Canvas c) {
        int hops=app.displayedValue(RELAY_HOPS);
        text(c,"FRACTURE RELAY",25,35,21,TEXT);
        text(c,hops==0 ? "TRAVEL  LOCAL" : "TRAVEL  "+hops+(hops==1 ? " HOP" : " HOPS"),530,34,17,POS);
        text(c,"HOP  "+app.displayedValue(RELAY_DELAY)+" ms",775,34,17,hops==0 ? DIM : POS);
        line(c,530,44,693,44,LINE,1); line(c,775,44,923,44,LINE,1);
        int held=active();
        for (int n=0;n<NODES;n++) {
            int center=TOP+n*ROW+ROW/2;
            int arrival=Math.round(app.telemetry[RELAY_LIGHTS+n]);
            boolean down=(held&(1<<n))!=0;
            int color=arrival<0 ? NEG : POS;
            text(c,String.valueOf(n+1),25,center+6,17,arrival!=0 || down ? color : DIM);
            text(c,RESPONSES[app.displayedValue(RELAY_MODE+n)],62,center+6,16,TEXT);
            line(c,61,center+13,124,center+13,LINE,1);
            line(c,LEFT,center,RIGHT,center,LINE,1);
            for (int i=0;i<SAMPLES;i++) {
                float x=LEFT+(RIGHT-LEFT)*i/(float)(SAMPLES-1);
                float height=15*levels[n][(nextSample+i)%SAMPLES];
                if (height>.5f) line(c,x,center-height,x,center+height,DIM,1);
            }
            if (arrival!=0 || down) {
                int ms=down ? durations[n] : Math.abs(arrival);
                float x=LEFT+(RIGHT-LEFT)*(float)(Math.log(ms/8.0)/Math.log(30));
                text(c,ms+" ms",Math.max(LEFT,Math.min(RIGHT-48,x+6)),center-6,12,color);
                line(c,x,center-16,x,center+16,color,2);
                if (arrival<0) line(c,x-4,center-4,x,center,color,2);
            }
        }
        text(c,"TAP RESPONSE",25,522,13,DIM);
        text(c,"8 ms",LEFT,522,14,DIM);
        text(c,hops==0 ? "TOUCH A TRACE  /  HOLD TO SUSTAIN" : "TAP TO HOP  /  HOLD TO LOOP",373,522,14,DIM);
        text(c,"240 ms",873,522,14,DIM);
    }

    private int row(float y) {
        return y>=TOP && y<TOP+NODES*ROW ? (int)((y-TOP)/ROW) : -1;
    }
    private int length(float x) {
        float fraction=Math.max(0f,Math.min(1f,(x-LEFT)/(RIGHT-LEFT)));
        return (int)Math.round(8*Math.pow(30,fraction));
    }

    private void enter(int n,float x) {
        durations[n]=length(x);
        app.relayHit(n,durations[n]);
    }

    private void move(int id,float x,float y) {
        int dest=x>=LEFT && x<=RIGHT ? row(y) : -1;
        int previous=rowForPointer[id];
        if (dest==previous) return;
        rowForPointer[id]=dest;
        if (dest<0) return;
        // A fast vertical stroke may cross several rows between touch samples.
        int step=previous>dest ? -1 : 1;
        for (int n=previous<0 ? dest : previous+step;;n+=step) {
            enter(n,x);
            if (n==dest) break;
        }
    }

    private void header(float x) {
        if (x>=510 && x<735) {
            if (app.setParameter(RELAY_HOPS,(app.displayedValue(RELAY_HOPS)+1)%4)) app.patchChanged(true);
        } else if (x>=748 && app.displayedValue(RELAY_HOPS)>0) {
            int at=app.displayedValue(RELAY_DELAY), next=DELAYS[0];
            for (int d : DELAYS) if (d>at) { next=d; break; }
            if (app.setParameter(RELAY_DELAY,next)) app.patchChanged(true);
        }
    }
    private void gates(int before,boolean commit) {
        int after=active();
        boolean changed=false;
        for (int n=0;n<NODES;n++) if (((before^after)&(1<<n))!=0)
            changed |= app.setParameter(RELAY_HOLD+n,(after>>n)&1);
        if (changed) app.patchChanged(commit);
        else if (commit) app.savePatch();
    }
    boolean touch(MotionEvent e,float left,float top,float scale) {
        int action=e.getActionMasked(), which=e.getActionIndex();
        if (action==MotionEvent.ACTION_CANCEL) { finish(); return true; }
        int before=active();
        if (action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_POINTER_DOWN) {
            int id=e.getPointerId(which);
            float x=(e.getX(which)-left)/scale, y=(e.getY(which)-top)/scale;
            int n=row(y);
            if (y>=0 && y<57) header(x);
            else if (n>=0 && x>=25 && x<LEFT) {
                int param=RELAY_MODE+n;
                if (app.setParameter(param,(app.displayedValue(param)+1)%4)) app.patchChanged(true);
            } else if (n>=0 && x>=LEFT && x<=RIGHT) {
                app.touchMatrix();
                playingPointer[id]=true;
            }
        }
        for (int h=0;h<=e.getHistorySize();h++) {
            boolean current=h==e.getHistorySize();
            for (int i=0;i<e.getPointerCount();i++) {
                int id=e.getPointerId(i);
                if (!playingPointer[id]) continue;
                float x=current ? e.getX(i) : e.getHistoricalX(i,h);
                float y=current ? e.getY(i) : e.getHistoricalY(i,h);
                move(id,(x-left)/scale,(y-top)/scale);
            }
        }
        boolean lift=action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_POINTER_UP;
        if (lift) {
            int id=e.getPointerId(which);
            playingPointer[id]=false; rowForPointer[id]=-1;
        }
        gates(before,lift && before!=0 && active()==0);
        if (view.getParent()!=null) view.getParent().requestDisallowInterceptTouchEvent(active()!=0);
        view.invalidate();
        return true;
    }

    void finish() {
        int before=active();
        Arrays.fill(playingPointer,false); Arrays.fill(rowForPointer,-1);
        gates(before,before!=0);
        if (before!=0 && view.getParent()!=null) view.getParent().requestDisallowInterceptTouchEvent(false);
        view.invalidate();
    }
}
