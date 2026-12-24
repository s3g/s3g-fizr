package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import static com.s3g.fizr.FizrStyle.*;
import static com.s3g.fizr.FizrState.*;

/** Upper surface. Each boundary is the preceding module's output and the next module's input. */
final class FizrInsertBay extends LinearLayout {
    private enum Action { EDIT, COPY, ROW, SWAP }
    private final FizrActivity app;
    private final TextView hint;
    private final Field field;
    private final Button[] types=new Button[BAY_TYPES.length];
    private Action operation=Action.EDIT;
    private int source=-1, originNode, originSlot;
    private int[][] copied;
    private int lastKind=-1;

    FizrInsertBay(FizrActivity app) {
        super(app); this.app=app;
        setOrientation(VERTICAL); setBackgroundColor(BACK);
        int pad=dp(app,8); setPadding(pad,pad,pad,pad);
        LinearLayout tools=new LinearLayout(app); addView(tools);
        addKey(tools,"BACK",app::exitBay);
        addKey(tools,"COPY SLOT",()->begin(Action.COPY));
        addKey(tools,"COPY ROW",()->begin(Action.ROW));
        addKey(tools,"SWAP",()->begin(Action.SWAP));
        addKey(tools,"DONE",this::cancelAction);
        field=new Field(); addView(field,new LayoutParams(-1,0,1));
        hint=label(app,"",DIM,13); addView(hint,new LayoutParams(-1,dp(app,27)));
        LinearLayout palette=new LinearLayout(app); addView(palette);
        for(int k=0;k<types.length;k++) {
            final int type=k;
            types[k]=addKey(palette,BAY_TYPES[k],()->{
                cancelAction();
                if(app.bayJack>=0) app.baySelect(app.node,Math.min(app.bayJack,2),-1);
                app.edit(baySlot(app.node,app.baySlot),type,true);
                refresh();
            });
            if(k==BAY_REACTIVE) types[k].setContentDescription("Reactive phase");
            if(k==BAY_THROAT) types[k].setContentDescription("Throat");
            if(k==BAY_MOD_DELAY) types[k].setContentDescription("Modulated delay");
            if(k==BAY_FREQ_SHIFT) types[k].setContentDescription("Frequency shifter");
        }
        refresh();
    }
    private Button addKey(LinearLayout row,String title,Runnable task) {
        Button b=key(app,title,task);
        tab(b,false); row.addView(b,new LayoutParams(0,dp(app,42),1));
        return b;
    }
    private boolean guardFlag(int port,int firstBit) {
        return (((int)app.telemetry[BAY_GUARD+port/4]) & (firstBit<<(port%4)))!=0;
    }
    void refresh() {
        if(app.bayJack<0) source=-1;
        int kind=app.displayedValue(baySlot(app.node,app.baySlot));
        if(lastKind!=kind) {
            for(int i=0;i<types.length;i++) tab(types[i],i==kind);
            lastKind=kind;
        }
        int guarded=-1;
        for(int n=0;n<NODES;n++) {
            int muted=((int)app.telemetry[BAY_GUARD+n])&15;
            if(muted!=0) { guarded=4*n+Integer.numberOfTrailingZeros(muted); break; }
        }
        int selected=app.bayJack<0?-1:app.node*4+app.bayJack;
        String prompt;
        if(operation!=Action.EDIT) prompt=(operation==Action.ROW?"COPY ROW":operation==Action.SWAP?"SWAP":"COPY SLOT")
                +"  ·  TAP DESTINATION   /   DONE TO FINISH";
        else if(selected>=0 && guardFlag(selected,1))
            prompt="LOOP MUTED  ·  "+inputName(app.node,app.bayJack)+"  ·  SET CABLE LEVEL TO 0 TO REARM";
        else if(source>=0 && source==selected && guardFlag(source,16))
            prompt="LOCAL INPUT KEPT  ·  TAP DESTINATION TO PATCH FROM HERE";
        else if(source>=0) prompt="FROM "+portName(source)+"   ·   TAP DESTINATION JACK   /   DONE TO CANCEL";
        else if(app.bayJack>=0) {
            int addr=bayWire(app.node,app.bayJack), src=app.displayedValue(addr);
            prompt=(src==0?"LOCAL":portName(src-1))+"  →  "+inputName(app.node,app.bayJack)+(guardFlag(selected,16)?"   ·   LOCAL INPUT KEPT":"   ·   CABLE CONTROLS BELOW");
        } else if(guarded>=0) prompt="LOOP MUTED  ·  "+inputName(guarded/4,guarded%4)+"  ·  SELECT JACK TO REARM";
        else prompt="N"+(app.node+1)+" · SLOT "+(char)('A'+app.baySlot)+"    TAP MODULE TO EDIT   /   TAP TWO JACKS TO PATCH";
        if(!prompt.contentEquals(hint.getText())) hint.setText(prompt);
        field.invalidate();
    }
    private static String portName(int jack) {
        int j=jack%4;
        return "N"+(jack/4+1)+" "+(j==0?"ENGINE":String.valueOf((char)('A'+j-1)))+" OUT";
    }
    private static String inputName(int n,int j) {
        return "N"+(n+1)+" "+(j==3?"RETURN":(char)('A'+j)+" IN");
    }
    boolean cancelAction() {
        boolean pending=source>=0 || operation!=Action.EDIT;
        source=-1; operation=Action.EDIT; copied=null; refresh(); return pending;
    }
    private void begin(Action op) {
        if(!app.topologyEditable()) return;
        if(op==operation) { cancelAction(); return; }
        source=-1; operation=op; originNode=app.node; originSlot=app.baySlot;
        copied=new int[op==Action.ROW?3:1][];
        for(int i=0;i<copied.length;i++) copied[i]=snapshot(originNode,op==Action.ROW?i:originSlot);
        refresh();
    }
    private int[] snapshot(int n,int s) {
        int[] v=new int[INSERT_STRIDE+16+4];
        for(int i=0;i<4;i++) v[INSERT_STRIDE+16+i]=app.displayedValue(reactiveSlot(n,s)+i);
        for(int i=0;i<INSERT_STRIDE+16;i++) v[i]=app.displayedValue(i<INSERT_STRIDE ? baySlot(n,s)+i : bayFx(n,s)+i-INSERT_STRIDE);
        return v;
    }
    private void paste(int n,int s,int[] v) {
        System.arraycopy(v,0,app.patch.value,baySlot(n,s),INSERT_STRIDE);
        System.arraycopy(v,INSERT_STRIDE,app.patch.value,bayFx(n,s),16);
        System.arraycopy(v,INSERT_STRIDE+16,app.patch.value,reactiveSlot(n,s),4);
    }
    private void module(int n,int s) {
        source=-1;
        if(operation!=Action.EDIT && app.topologyEditable()) {
            if(operation==Action.ROW) {
                if(n!=originNode) for(int i=0;i<3;i++) paste(n,i,copied[i]);
            } else if(originNode!=n || originSlot!=s) {
                if(operation==Action.SWAP) paste(originNode,originSlot,snapshot(n,s));
                paste(n,s,copied[0]);
            }
            app.patchChanged(true);
            if(operation==Action.SWAP) cancelAction();
        }
        app.baySelect(n,s,-1);
    }
    private void jack(int port) {
        if(operation!=Action.EDIT) cancelAction();
        int n=port/4,j=port%4;
        if(source>=0 && source!=port && app.topologyEditable()) app.editBayWire(bayWire(n,j),source+1);
        else if(source==port) source=-1;
        else source=port;
        app.baySelect(n,Math.min(j,2),j);
    }

    private final class Field extends View {
        final Paint ink=new Paint(Paint.ANTI_ALIAS_FLAG);
        final Path wire=new Path();
        int downPort=-1;
        Field(){ super(app); setContentDescription("Insert patchbay. Eight nodes with three modules and four patch jacks per row."); }
        float x(int j){ return getWidth()*(.215f+j*.235f); }
        float height(){ return getHeight()/8.65f; }
        float y(int n){ return height()*(n+1.06f); }
        void line(Canvas c,float x1,float y1,float x2,float y2,int color) {
            ink.setColor(color); ink.setStyle(Paint.Style.STROKE); ink.setStrokeWidth(Math.max(1,getWidth()*.0012f));
            c.drawLine(x1,y1,x2,y2,ink);
        }
        void title(Canvas c,String name,float x,float y,float size,int color,boolean left) {
            ink.setStyle(Paint.Style.FILL); ink.setColor(color); ink.setTypeface(mono(app,false));
            ink.setTextSize(size); ink.setTextAlign(left?Paint.Align.LEFT:Paint.Align.CENTER);
            c.drawText(name,x,y-(ink.ascent()+ink.descent())*.5f,ink);
        }
        @Override protected void onDraw(Canvas c) {
            float w=getWidth(),h=height(),fs=Math.min(w*.0165f,h*.32f);
            title(c,"ENGINE OUT",w*.015f,h*.27f,fs*.9f,DIM,true);
            for(int j=0;j<3;j++) title(c,"SLOT "+(char)('A'+j),(x(j)+x(j+1))/2,h*.27f,fs*.9f,DIM,false);
            title(c,"RETURN",x(3),h*.27f,fs*.9f,DIM,false);
            for(int n=0;n<8;n++) {
                float cy=y(n); int kind=app.displayedValue(node(n,KIND));
                title(c,(n+1)+" "+ENGINES[kind],w*.015f,cy,fs,n==app.node?HIT:TEXT,true);
                line(c,x(0),cy,x(3),cy,LINE);
                for(int j=0;j<3;j++) {
                    int addr=baySlot(n,j),type=app.displayedValue(addr);
                    float mid=(x(j)+x(j+1))*.5f, half=w*.077f;
                    boolean selected=n==app.node && j==app.baySlot && app.bayJack<0;
                    ink.setStyle(Paint.Style.FILL); ink.setColor(selected?ACTIVE:PANEL);
                    c.drawRect(mid-half,cy-h*.30f,mid+half,cy+h*.30f,ink);
                    ink.setStyle(Paint.Style.STROKE); ink.setColor(selected?HIT:LINE);
                    c.drawRect(mid-half,cy-h*.30f,mid+half,cy+h*.30f,ink);
                    if(type==BAY_REACTIVE && app.displayedValue(addr+1)==0) {
                        float pos=app.phaseMarker(reactiveSlot(n,j),REACTIVE_METER+1+n*3+j);
                        float span=half*.84f,y=cy+h*.23f;
                        line(c,mid-span,y,mid+span,y,LINE);
                        float x=mid-span+2*span*pos;
                        line(c,x,y-h*.045f,x,y+h*.045f,HIT);
                    }
                    title(c,type==0?"+":BAY_TYPES[type],mid,cy,fs,app.displayedValue(addr+1)==1?DIM:TEXT,false);
                }
            }
            for(int p=0;p<32;p++) {
                int src=app.displayedValue(bayWire(p/4,p%4))-1;
                if(src<0) continue;
                float x0=x(src%4),y0=y(src/4),x1=x(p%4),y1=y(p/4);
                ink.setStyle(Paint.Style.STROKE); ink.setStrokeWidth(Math.max(2,w*.002f));
                ink.setColor(guardFlag(p,1)?DANGER:app.node==p/4||app.node==src/4?NEG:LINE);
                float bend=Math.min(w*.05f,h*.8f); wire.reset(); wire.moveTo(x0,y0);
                wire.cubicTo(x0+bend,y0-h*.35f,x1-bend,y1-h*.35f,x1,y1);
                c.drawPath(wire,ink);
            }
            for(int p=0;p<32;p++) {
                float px=x(p%4),py=y(p/4); boolean connected=app.displayedValue(bayWire(p/4,p%4))>0;
                ink.setStyle(Paint.Style.FILL); ink.setColor(source==p?HIT:connected?NEG:BACK);
                c.drawCircle(px,py,h*.12f,ink); ink.setStyle(Paint.Style.STROKE);
                ink.setColor(app.node==p/4&&app.bayJack==p%4?HIT:DIM); c.drawCircle(px,py,h*.12f,ink);
                if(connected && guardFlag(p,1)) {
                    float d=h*.14f;
                    line(c,px-d,py-d,px+d,py+d,DANGER);
                    line(c,px-d,py+d,px+d,py-d,DANGER);
                } else if(connected && guardFlag(p,16)) {
                    ink.setColor(POS); c.drawCircle(px,py,h*.18f,ink);
                }
            }
        }
        int rowAt(float py){ return Math.round(py/height()-1.06f); }
        int portAt(float px,int n) {
            for(int j=0;j<4;j++) if(Math.abs(px-x(j))<getWidth()*.039f) return n*4+j;
            return -1;
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            int n=rowAt(e.getY()); float px=e.getX();
            int port=n>=0&&n<8?portAt(px,n):-1;
            switch(e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: downPort=port; return true;
                case MotionEvent.ACTION_UP:
                    performClick();
                    if(n<0||n>=8) return true;
                    if(downPort>=0 && port>=0 && downPort!=port) { operation=Action.EDIT; source=downPort; jack(port); }
                    else if(port>=0) jack(port);
                    else if(px<x(0)) module(n,app.baySlot);
                    else if(px<x(3)) module(n,Math.min(2,(int)((px-x(0))/(x(1)-x(0)))));
                    downPort=-1; return true;
                case MotionEvent.ACTION_CANCEL: downPort=-1; return true;
                default: return true;
            }
        }
        @Override public boolean performClick(){ super.performClick(); return true; }
    }
}
