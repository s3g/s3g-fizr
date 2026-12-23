package com.s3g.fizr;

import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.RelativeSizeSpan;
import android.view.FocusFinder;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.Locale;
import java.util.concurrent.ThreadLocalRandom;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

// Upper-screen sound browser/editor. Browsing is local; only LOAD edits the patch.
final class FizrSoundEditor extends LinearLayout {
    private static final int[][] FAMILIES={{0,1,2,3,DIVIDER,REMANENCE},{PICKUP,BLEED,TUNER},{VLF,DAWN,HISS}};
    private static final String[] GROUPS={"NETWORK","ELECTRICAL","NATURAL RADIO"};
    private static final String[] DESCRIPTIONS={"Resonant feedback circuit","Struck and fractured resonant body",
            "Single-sideband frequency shift","Ring modulation and sidebands","Mains buzz, packet chatter and arcing",
            "Sferics, tweeks and falling whistlers","Beating carriers and receiver overload",
            "Overlapping trains of rising chirps","Drifting bands of auroral noise","Count wire peaks into spaced pulses",
            "Tune and lock onto an incoming carrier","Imprint incoming bands and strike their afterimage"};
    private static final FizrState DEFAULTS=new FizrState();
    private final FizrActivity app;
    private final Button back, clip, stopRec;
    private final TextView heading, hint;
    private final LinearLayout main, details, footer;
    private final ArrayList<Runnable> commonUpdates=new ArrayList<>(), detailUpdates=new ArrayList<>();
    private final ScrollView scroll;
    private int target, candidate, family, shownKind=-1, shownLink=-1, hatX, hatY;
    private boolean browsing;
    private SeekBar adjusting;
    private FizrNodeSound copySound;
    private FizrState copyPatch;
    private int copyScene, copyPlayingSlot;
    private Button copyKey;
    private SeekBar selected, firstField;
    void focusEntry() {
        if (copySound!=null) {back.requestFocusFromTouch();return;}
        if (!browsing) {
            if (selected==null || !selected.isShown()) selectField(firstField);
            if (selected!=null) selected.requestFocusFromTouch();
        } else for (Button b:options) if (b.isSelected()) {b.requestFocusFromTouch();break;}
    }
    private void back() {
        if (adjusting!=null) { adjust(null); return; }
        if (copySound!=null) { closeCopy(); refresh(); copyKey.requestFocusFromTouch(); return; }
        app.closeSoundEditor();
    }
    private void adjust(SeekBar next) {
        adjusting=next;
        if (selected!=null) paintField(selected);
        if (copySound==null && !browsing && shownKind>=0) setHeading(shownKind);
    }
    private Button load;
    private String title="";
    private SeekBar tuning;
    private final ArrayList<Button> options=new ArrayList<>();

    FizrSoundEditor(FizrActivity owner, boolean browser) {
        super(owner);
        app=owner;
        setOrientation(VERTICAL);
        setBackgroundColor(BACK);
        setPadding(px(18), px(8), px(18), px(8));
        setClickable(true);
        LinearLayout header=new LinearLayout(app) {
            @Override protected void onMeasure(int widthSpec,int heightSpec) {
                int slot=Math.max(px(64),MeasureSpec.getSize(widthSpec)/6);
                for(int i=1;i<getChildCount();i++) getChildAt(i).getLayoutParams().width=slot;
                super.onMeasure(widthSpec,heightSpec);
            }
        };
        header.setGravity(Gravity.CENTER_VERTICAL);
        heading=label(app,"",TEXT,17);
        heading.setEllipsize(android.text.TextUtils.TruncateAt.END);
        header.addView(heading,new LayoutParams(0,-1,1));
        stopRec=key(app,"STOP REC",()->{if(app.recordClipSlot>=0) app.toggleClipRecord();});
        action(stopRec,RECORD,BACK);
        clip=key(app,"CONTROL CLIP",app::toggleSoundClip);
        back=key(app,"BACK",this::back);
        for(Button key:new Button[]{stopRec,clip,back}) {
            LayoutParams slot=new LayoutParams(px(80),-1);
            slot.leftMargin=px(5);
            header.addView(key,slot);
        }
        addView(header,-1,px(46));
        View divider=new View(app);
        divider.setBackgroundColor(LINE);
        addView(divider,-1,PopupInk.hairline(app));
        scroll=new ScrollView(app);
        scroll.setVerticalScrollBarEnabled(false);
        main=column(app);
        scroll.addView(main);
        addView(scroll,new LayoutParams(-1,0,1));
        details=column(app);
        hint=label(app,"",DIM,12);
        addView(hint,-1,px(22));
        footer=row(this);
        open(browser);
    }

    void open(boolean browser) {
        if (copySound!=null) closeCopy();
        adjust(null);
        selected=firstField=null;
        target=app.node;
        browsing=browser;
        candidate=app.displayedValue(node(target,KIND));
        family=0;
        for(int i=0;i<FAMILIES.length;i++) for(int k:FAMILIES[i]) if(k==candidate) family=i;
        main.removeAllViews(); footer.removeAllViews(); details.removeAllViews();
        commonUpdates.clear(); detailUpdates.clear(); options.clear(); shownKind=shownLink=-1;
        tuning=null;
        scroll.scrollTo(0,0);
        if(browser) {
            buildBrowser();
        } else {
            LinearLayout strip=row(main);
            firstField=knob(strip,"LEVEL",node(target,LEVEL),commonUpdates);
            knob(strip,"DRIVE",node(target,DRIVE),commonUpdates);
            tuning=knob(strip,"TUNE",node(target,TUNE),commonUpdates);
            knob(strip,"COLOR",node(target,MATERIAL),commonUpdates);
            main.addView(details);
            addKey(footer,key(app,"PLAY / PAUSE",app::toggle));
            addKey(footer,key(app,"STRIKE",()->app.strike(false)));
            addKey(footer,key(app,"RESET",this::resetSelected));
            addCopyKey();
        }
        refresh();
        focusEntry();
    }

    private int px(int value) { return dp(app,value); }
    private LinearLayout row(LinearLayout parent) {
        LinearLayout line=new LinearLayout(app);
        line.setBaselineAligned(false);
        line.setGravity(Gravity.CENTER_VERTICAL);
        LayoutParams size=new LayoutParams(-1,-2);
        size.topMargin=px(5);
        parent.addView(line,size);
        return line;
    }
    private void addKey(LinearLayout line,Button key) {
        LayoutParams size=new LayoutParams(0,px(44),1);
        if(line.getChildCount()>0) size.leftMargin=px(5);
        line.addView(key,size);
    }
    private void buildBrowser() {
        main.removeAllViews(); footer.removeAllViews(); options.clear();
        LinearLayout categories=row(main);
        for(int i=0;i<GROUPS.length;i++) {
            final int group=i;
            Button b=key(app,GROUPS[i],()->chooseFamily(group));
            tab(b,group==family);
            addKey(categories,b);
        }
        for(int k:FAMILIES[family]) {
            String name=ENGINES[k], description=DESCRIPTIONS[k];
            Button entry=key(app,name,()->{candidate=k;selection();focusEntry();});
            FizrStyle.listRow(entry,k==candidate);
            entry.setContentDescription(name);
            entry.setSingleLine(false);
            entry.setMaxLines(2);
            SpannableString caption=new SpannableString(name+"\n"+description);
            caption.setSpan(new RelativeSizeSpan(.82f),name.length()+1,caption.length(),Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            entry.setText(caption);
            options.add(entry);
            LayoutParams size=new LayoutParams(-1,px(54));
            size.topMargin=px(3);
            main.addView(entry,size);
        }
        load=key(app,"LOAD",()->{
            if (target!=app.node) {open(true);return;}
            app.edit(node(target,KIND),candidate,true);
            app.closeSoundEditor();
        });
        addKey(footer,load);
        addCopyKey();
        selection();
    }
    private void chooseFamily(int group) {
        if (family==group) return;
        family=group;
        candidate=FAMILIES[group][0];
        buildBrowser();
        focusEntry();
    }
    private void addCopyKey() {
        copyKey=key(app,"COPY TO…",this::showCopy);
        addKey(footer,copyKey);
    }
    private void showCopy() {
        if (target!=app.node) {open(browsing);return;}
        adjust(null);
        copyPatch=app.patch;
        copyScene=app.sceneSlot;
        copyPlayingSlot=app.playingSlot;
        copySound=new FizrNodeSound(target,app::displayedValue);
        title="COPY TO   /   NODE "+(target+1)+"   /   "+ENGINES[copySound.kind];
        heading.setText(title);
        back.setText("DONE");
        footer.setVisibility(GONE);
        LinearLayout body=column(app);
        TextView status=label(app,"Choose a destination node",DIM,14);
        for (boolean vary:new boolean[]{false,true}) {
            String name=vary ? "PASTE WITH VARIATION" : "PASTE";
            body.addView(label(app,name,DIM,13),-1,px(30));
            LinearLayout line=row(body);
            for (int i=0;i<NODES;i++) {
                final int dest=i;
                Button key=key(app,String.valueOf(i+1),()->{
                    if (!copyCurrent()) {open(browsing);return;}
                    int percent=vary ? app.soundVariationPercent : 0;
                    boolean changed=copySound.paste(dest,percent,ThreadLocalRandom.current(),app::setParameter);
                    if (changed) app.patchChanged(true);
                    status.setText("NODE "+(dest+1)+"   /   "+(changed
                            ? (vary ? "Variation pasted   ·   "+percent+"%" : "Sound pasted") : "Already matches"));
                });
                key.setContentDescription(name+" to node "+(i+1));
                key.setEnabled(i!=target);
                if (i==target) key.setAlpha(.45f);
                addKey(line,key);
            }
        }
        SeekBar range=slider(app,FizrNodeSound.MAX_RANGE-1);
        range.setContentDescription("Variation range");
        range.setKeyProgressIncrement(1);
        range.setProgress(app.soundVariationPercent-1);
        TextView readout=label(app,app.soundVariationPercent+"%",TEXT,18);
        range.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar bar,int pos,boolean user) {
                app.soundVariationPercent=pos+1;
                readout.setText(app.soundVariationPercent+"%");
            }
            public void onStartTrackingTouch(SeekBar bar) {}
            public void onStopTrackingTouch(SeekBar bar) {}
        });
        LinearLayout card=PopupInk.parameterBox(label(app,"VARIATION RANGE",DIM,12),readout,range);
        bindReset(card,range,()->range.setProgress(FizrNodeSound.DEFAULT_RANGE-1));
        LayoutParams inset=new LayoutParams(-1,-2);
        inset.topMargin=px(10);
        body.addView(card,inset);
        body.addView(status,-1,px(34));
        scroll.removeView(main);
        scroll.addView(body);
        scroll.scrollTo(0,0);
        back.requestFocusFromTouch();
        updateActions();
    }
    private boolean copyCurrent() {
        return copySound!=null && target==app.node && copyPatch==app.patch
                && copyScene==app.sceneSlot && copyPlayingSlot==app.playingSlot;
    }
    private void closeCopy() {
        adjusting=null;
        copySound=null;
        copyPatch=null;
        scroll.removeAllViews();
        scroll.addView(main);
        scroll.scrollTo(0,0);
        footer.setVisibility(VISIBLE);
        back.setText("BACK");
        setHeading(app.displayedValue(node(target,KIND)));
    }
    private void selection() {
        for(int i=0;i<options.size();i++) {
            Button entry=options.get(i);
            boolean chosen=FAMILIES[family][i]==candidate;
            entry.setSelected(chosen);
            entry.setActivated(chosen);
            entry.setTextColor(chosen?HIT:TEXT);
        }
        load.setContentDescription("Load "+ENGINES[candidate]+" on node "+(target+1));
    }

    private void buildDetails(int k,int independent) {
        details.removeAllViews(); detailUpdates.clear();
        if(k>=1 && k<=3) {
            int id=detail(target,k==1?FISSURE_FREE:SHIFT_FREE);
            LinearLayout choices=row(details);
            addSwitchPair(choices,"LINKED","INDEPENDENT",id);
            if(independent==0) { extraControls(k); return; }
            if(k==1) {
                addSwitchPair(choices,"HINGE","PLATE",detail(target,BODY_TYPE));
                LinearLayout strip=row(details);
                detailKnob(strip,"DECAY",RING_TIME);
                detailKnob(strip,"HARDNESS",HARDNESS);
                detailKnob(strip,"SENSITIVITY",SENSITIVITY);
                fillRow(strip);
            } else {
                LinearLayout strip=row(details);
                detailKnob(strip,k==2?"SHIFT":"CARRIER",SHIFT_HZ);
                detailKnob(strip,"BODY",SHIFT_BODY);
                detailKnob(strip,"LOCAL REGEN",SHIFT_REGEN);
                fillRow(strip);
            }
        } else if(k>=PICKUP && k<=HISS) {
            LinearLayout strip=row(details);
            if(k<=BLEED) {
                int pair=2*(k-PICKUP);
                for(int i=0;i<2;i++) knob(strip,RADIO_LABELS[k-PICKUP][i],radio(target,pair+i),detailUpdates);
                knob(strip,k==PICKUP?"ARC":k==VLF?"TWEEK":"OVERLOAD",nature(target,k-PICKUP),detailUpdates);
                fillRow(strip);
            } else {
                String[] names=k==DAWN ? new String[]{"ACTIVITY","RISE","TRAIN","SCATTER"}
                                        : new String[]{"WIDTH","SWELL","GRIT","DRIFT"};
                for(int i=0;i<4;i++) knob(strip,names[i],nature(target,(k==DAWN?3:7)+i),detailUpdates);
            }
        }
        extraControls(k);
    }
    private void extraControls(int kind) {
        int[] fields=ENGINE_FIELDS[kind];
        if(fields.length==0) return;
        LinearLayout line=row(details);
        for(int field:fields) knob(line,EXTRA_LABELS[field],ext(target,field),detailUpdates);
        fillRow(line);
    }
    private void fillRow(LinearLayout strip) {
        while(strip.getChildCount()<4) {
            LayoutParams blank=new LayoutParams(0,1,1);
            blank.leftMargin=px(5);
            strip.addView(new View(app),blank);
        }
    }
    private void detailKnob(LinearLayout line,String name,int field) {
        knob(line,name,detail(target,field),detailUpdates);
    }
    private void addSwitchPair(LinearLayout choices,String first,String second,int id) {
        LinearLayout line=new LinearLayout(app);
        LayoutParams group=new LayoutParams(0,-2,1);
        if(choices.getChildCount()>0) group.leftMargin=px(16);
        choices.addView(line,group);
        for(int i=0;i<2;i++) {
            final int v=i;
            Button b=key(app,i==0?first:second,()->{app.edit(id,v,true);refresh();});
            addKey(line,b); option(b,app.displayedValue(id)==v);
            detailUpdates.add(()->{
                boolean selected=app.displayedValue(id)==v;
                if(b.isSelected()!=selected) option(b,selected);
            });
        }
    }
    private String format(int id,int value) {
        if(id>=EXT) switch((id-EXT)%EXT_STRIDE) {
            case WORD: return WORDS[value];
            case DIVIDE: return "÷"+value;
            case WIDTH: case HOLDOFF: case PACKET_LENGTH: case TUNER_HOLD: return value+" ms";
        }
        if(id==detail(target,SHIFT_HZ)) return String.format(Locale.US,"%+.2f Hz",shiftHz(value));
        if(id==detail(target,RING_TIME)) return value+" ms";
        return value+"%";
    }
    private int cardHeight() { return px(shownLink==1?72:89); }
    private SeekBar knob(LinearLayout line,String name,int id,ArrayList<Runnable> updates) {
        TextView label=label(app,name,DIM,11), value=label(app,"",TEXT,16);
        int min=minimum(id);
        SeekBar rail=slider(app,maximum(id)-min);
        rail.setContentDescription(name);
        rail.setKeyProgressIncrement(id==detail(target,RING_TIME)?5:1);
        LinearLayout card=PopupInk.parameterBox(label,value,rail);
        card.setPadding(px(9),px(4),px(9),px(2));
        card.setGravity(Gravity.CENTER_VERTICAL);
        value.setMinimumHeight(0);
        rail.getLayoutParams().height=px(24);
        rail.setTag(id);
        rail.setDefaultFocusHighlightEnabled(false);
        rail.setOnFocusChangeListener((v,focus)->{if(focus) selectField(rail);});
        LayoutParams size=new LayoutParams(0,cardHeight(),1);
        if(line.getChildCount()>0) size.leftMargin=px(5);
        line.addView(card,size);
        Runnable update=new Runnable(){
            int last=Integer.MIN_VALUE, base=Integer.MIN_VALUE;
            public void run(){
                int live=app.displayedValue(id), stored=app.patch.value[id];
                if(rail.isPressed() || (live==last && stored==base)) return;
                last=live; base=stored; rail.setProgress(live-min);
                value.setText(format(id,live)+(stored==live?"":" / "+format(id,stored)));
                value.setTextColor(stored==live?TEXT:0xff8ee6ce);
            }
        };
        updates.add(update);
        rail.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onProgressChanged(SeekBar bar,int pos,boolean user) {
                if(!user || app.node!=target || !bar.isShown()) return;
                app.edit(id,min+pos,!bar.isPressed());
                value.setText(format(id,min+pos));
            }
            public void onStartTrackingTouch(SeekBar bar) {}
            public void onStopTrackingTouch(SeekBar bar) { app.savePatch(); update.run(); }
        });
        bindReset(card,rail,()->{app.edit(id,DEFAULTS.value[id],true);refresh();});
        return rail;
    }
    private void bindReset(LinearLayout card,SeekBar rail,Runnable reset) {
        BoxTouch taps=new BoxTouch(card);
        View.OnTouchListener touch=(view,e)->{
            if(e.getActionMasked()!=MotionEvent.ACTION_DOWN) return taps.event(e);
            if (rail.getTag() instanceof Integer) selectField(rail);
            FizrState patch=app.patch;
            float origin=e.getRawX();
            int start=rail.getProgress();
            boolean[] moved={false};
            taps.begin(e,card,0,()->app.node==target && app.patch==patch && card.isShown(),reset,event->{
                if (view==rail || !(rail.getTag() instanceof Integer)) {view.onTouchEvent(event);return;}
                int action=event.getActionMasked();
                if (action==MotionEvent.ACTION_MOVE || action==MotionEvent.ACTION_UP && event.getRawX()!=origin) {
                    int delta=Math.round((event.getRawX()-origin)*rail.getMax()/Math.max(1,rail.getWidth()));
                    int id=(Integer)rail.getTag();
                    moved[0]|=delta!=0;
                    app.edit(id,minimum(id)+start+delta,false);
                }
                if ((action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) && moved[0] && app.node==target && app.patch==patch)
                    app.savePatch();
            });
            return true;
        };
        rail.setOnTouchListener(touch); card.setOnTouchListener(touch);
    }

    private void selectField(SeekBar rail) {
        if (adjusting!=null && adjusting!=rail) adjust(null);
        SeekBar old=selected;
        selected=rail;
        if (old!=null && old!=rail) paintField(old);
        if (rail!=null) paintField(rail);
    }
    private void paintField(SeekBar rail) {
        if (!(rail.getParent() instanceof LinearLayout)) return;
        ((View)rail.getParent()).setBackground(block(app,rail==adjusting?ACTIVE:PANEL,rail==selected?HIT:LINE));
    }
    private void resetSelected() {
        if (selected==null || !selected.isShown() || target!=app.node) return;
        int id=(Integer)selected.getTag();
        app.edit(id,DEFAULTS.value[id],true);
        refresh();
    }
    private void updateActions() {
        boolean edit=!browsing && copySound==null;
        clip.setVisibility(edit?VISIBLE:GONE);
        stopRec.setVisibility(edit && app.recordClipSlot>=0?VISIBLE:GONE);
        String clipName=app.controlClipPage?"EDIT CONTROLS":app.recordClipSlot>=0?"BACK TO CLIP":"CONTROL CLIP";
        if(!clipName.contentEquals(clip.getText())) clip.setText(clipName);
        hint.setVisibility(app.helpers && copySound==null?VISIBLE:GONE);
        String help=browsing?"L/R bumpers select family  ·  D-pad selects  ·  A loads":
                "D-pad selects  ·  Select adjusts  ·  X strikes  ·  Y resets";
        if (!help.contentEquals(hint.getText())) hint.setText(help);
    }

    void refresh() {
        if(app.node!=target || (copySound!=null && !copyCurrent())) {open(browsing);return;}
        updateActions();
        if(copySound!=null) return;
        int k=app.displayedValue(node(target,KIND));
        if(browsing) {
            if(shownKind!=k) setHeading(k);
            shownKind=k; return;
        }
        int linked=k>=1 && k<=3 ? app.displayedValue(detail(target,k==1?FISSURE_FREE:SHIFT_FREE)) : 0;
        if(shownKind!=k || shownLink!=linked) {
            shownKind=k; shownLink=linked;
            setHeading(k);
            ((View)tuning.getParent()).setVisibility((k==2||k==3)&&linked!=0?INVISIBLE:VISIBLE);
            if(adjusting!=null && (adjusting==tuning && !tuning.isShown() || details.findFocus()==adjusting))
                adjust(null);
            // The common strip survives detail rebuilds and must resize with the same grid.
            LinearLayout common=(LinearLayout)main.getChildAt(0);
            for(int i=0;i<common.getChildCount();i++) {
                View card=common.getChildAt(i);
                LayoutParams size=(LayoutParams)card.getLayoutParams();
                if(size.height!=cardHeight()) { size.height=cardHeight(); card.setLayoutParams(size); }
            }
            buildDetails(k,linked);
            if (selected==null || selected!=firstField && !selected.isShown()) selectField(firstField);
        }
        for(Runnable update:commonUpdates) update.run();
        for(Runnable update:detailUpdates) update.run();
    }
    private void setHeading(int k) {
        String next=(browsing?"SOUND BROWSER    ·    ":"")+"N"+(target+1)+"    ·    "+ENGINES[k];
        if(adjusting!=null) next+="   /   ADJUST "+adjusting.getContentDescription();
        if(!next.equals(title)) { heading.setText(next); title=next; }
    }
    private void move(int direction) {
        if (adjusting!=null) {
            int inc=adjusting.getKeyProgressIncrement();
            if(direction==FOCUS_UP || direction==FOCUS_DOWN) inc*=10;
            if(direction==FOCUS_LEFT || direction==FOCUS_DOWN) inc=-inc;
            if(!(adjusting.getTag() instanceof Integer)) { adjusting.setProgress(adjusting.getProgress()+inc); return; }
            int id=(Integer)adjusting.getTag();
            app.edit(id,app.touchValue(id)+inc,true);
            refresh();
            return;
        }
        View focus=findFocus();
        int entry=options.indexOf(focus);
        if (browsing && copySound==null && entry>=0 && (direction==FOCUS_UP || direction==FOCUS_DOWN)) {
            int destination=entry+(direction==FOCUS_UP?-1:1);
            if (destination>=0 && destination<options.size()) {
                candidate=FAMILIES[family][destination];
                selection();
                options.get(destination).requestFocusFromTouch();
                return;
            }
        }
        View next=FocusFinder.getInstance().findNextFocus(this,focus,direction);
        if(next!=null) {
            next.requestFocusFromTouch();
            int index=options.indexOf(next);
            if (browsing && copySound==null && index>=0) {
                candidate=FAMILIES[family][index];
                selection();
            }
        }
    }
    boolean keyEvent(KeyEvent e) {
        int k=e.getKeyCode();
        if(k==KeyEvent.KEYCODE_BACK || k==KeyEvent.KEYCODE_BUTTON_B) {
            if(e.getAction()==KeyEvent.ACTION_UP && !e.isCanceled()) back();
            return true;
        }
        if (!browsing && copySound==null && (k==KeyEvent.KEYCODE_BUTTON_X || k==KeyEvent.KEYCODE_BUTTON_Y)) {
            if (e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0) {
                if (k==KeyEvent.KEYCODE_BUTTON_X) app.strike(false); else resetSelected();
            }
            return true;
        }
        if(k==KeyEvent.KEYCODE_BUTTON_START || k==KeyEvent.KEYCODE_BUTTON_L1 || k==KeyEvent.KEYCODE_BUTTON_R1) {
            if(e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0) {
                if(k==KeyEvent.KEYCODE_BUTTON_START) app.toggle();
                else if (browsing && copySound==null)
                    chooseFamily(Math.floorMod(family+(k==KeyEvent.KEYCODE_BUTTON_R1?1:-1),GROUPS.length));
                else app.strike(k==KeyEvent.KEYCODE_BUTTON_R1);
            }
            return true;
        }
        if(e.getAction()==KeyEvent.ACTION_DOWN) {
            View focus=findFocus();
            switch(k) {
                case KeyEvent.KEYCODE_DPAD_LEFT: move(FOCUS_LEFT);break;
                case KeyEvent.KEYCODE_DPAD_RIGHT: move(FOCUS_RIGHT);break;
                case KeyEvent.KEYCODE_DPAD_UP: move(FOCUS_UP);break;
                case KeyEvent.KEYCODE_DPAD_DOWN: move(FOCUS_DOWN);break;
                case KeyEvent.KEYCODE_BUTTON_SELECT: case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_ENTER:
                    if(e.getRepeatCount()==0 && focus instanceof SeekBar) adjust(adjusting==focus?null:(SeekBar)focus);
                    else if (e.getRepeatCount()==0 && browsing && copySound==null && options.contains(focus)) {
                        candidate=FAMILIES[family][options.indexOf(focus)];
                        load.performClick();
                    } else if(focus!=null && e.getRepeatCount()==0) focus.performClick();
                    break;
                default: return false;
            }
        }
        return true;
    }
    boolean motion(MotionEvent e) {
        int x=Math.round(e.getAxisValue(MotionEvent.AXIS_HAT_X)), y=Math.round(e.getAxisValue(MotionEvent.AXIS_HAT_Y));
        if(x!=0 && x!=hatX) move(x>0?FOCUS_RIGHT:FOCUS_LEFT);
        if(y!=0 && y!=hatY) move(y>0?FOCUS_DOWN:FOCUS_UP);
        hatX=x;hatY=y;
        return true;
    }
}
