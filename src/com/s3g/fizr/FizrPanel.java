package com.s3g.fizr;

import android.content.Context;
import android.view.FocusFinder;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Locale;
import java.util.function.BooleanSupplier;
import java.util.function.IntConsumer;
import java.util.function.IntFunction;
import java.util.function.IntSupplier;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPanel extends LinearLayout {
    private static final FizrState DEFAULTS = new FizrState();
    static final int SCENES_PAGE = 3, SETUP_PAGE = 4, MIX_PAGE = 5, FX_PAGE = 6;
    private static final String[] PAGES = {"PATCH", "NODES", "MOTION", "SCENES", "SETUP", "MIX", "FX"};
    private final FizrActivity app;
    private final LinearLayout body;
    private final ScrollView scroll;
    private final TextView readout;
    private enum Setup { HOME, FILES, SETTINGS, OUTPUT, RECORD }
    private Setup setup = Setup.HOME;
    private final Button[] tabs = new Button[PAGES.length];
    private final Button run;
    private Button stopTake;
    private final Button[] surfaceTabs = new Button[4];
    private final TextView contextTitle;
    private final LinearLayout nodeTools;
    private final Button controlClip, stopClip;
    private final String[] lastFader = new String[PAGES.length];
    private ProgressBar clipProgress;
    private Button clipUndo, clipRewind;
    private final Button[] clipTabs = new Button[FizrScore.CLIPS_PER_SCENE];
    private Button linkFolder, saveCurrent, saveProject, openProject, copyTakes, webTransfer, wave, upperVideo, bothVideo;
    private TextView folderStatus;
    private final TextView[] outputReadouts = new TextView[5];
    private final ArrayList<Fader> controls = new ArrayList<>();
    private final ArrayList<Choice> choices = new ArrayList<>();
    private Button undoRandom, motionHold;
    private final Button[] sceneButtons = new Button[FizrScore.PAGE_SIZE];
    private Button sceneSave, sceneDuplicate;
    private Fader clipLength;
    private Button clipRecord, clipToggle, clipClear;
    private SeekBar motionRateControl;
    private int motionRange = -1;
    private static final String[] FX_SECTIONS = {"FILTER", "DELAY", "REVERB", "OUTPUT"};
    private int fxSection;
    private int nodeTab, patchTab, motionTab, structureKind, structureAmount=100;
    private final ArrayList<Runnable> variantUpdates = new ArrayList<>();
    private boolean rebuilding, refreshing;
    private Button insertBypass;
    private int grainPage;
    private Button undoStructure;
    private int shownNode;
    private TextView soundName;
    private Button previousPage, nextPage;
    private TextView pageNumber;
    private Button muteControl, soloControl, helperControl;
    private Fader filterFrequency, filterBlend;
    private int page, runStyle = -1, surfaceStyle = -2;
    private SeekBar adjusting;

    FizrPanel(Context context, FizrActivity activity, int initialPage) {
        super(context);
        app = activity;
        setOrientation(VERTICAL);
        setBackgroundColor(BACK);
        setPadding(dp(context, 18), dp(context, 6), dp(context, 18), dp(context, 6));
        LinearLayout header = row();
        header.setPadding(0, dp(context, 2), 0, 0);
        for (int i = 0; i < tabs.length; i++) {
            final int selected = i;
            Button tab = key(context, PAGES[i], () -> {
                if (page == selected && app.controlClipPage) closeControlClip();
                else if (selected == MIX_PAGE) openMixer();
                else if (page != selected) show(selected);
            });
            tabs[i] = tab;
            share(header, tab, ACTION_HEIGHT);
        }
        addView(header);

        LinearLayout surfaces = row();
        String[] names = {"GRID", "WIRES", "METERS", "RELAY"};
        for (int i = 0; i < names.length; i++) {
            final int surface = i;
            surfaceTabs[i] = key(context, names[i], () -> app.selectSurface(surface));
            share(surfaces, surfaceTabs[i], ACTION_HEIGHT);
        }
        LayoutParams surfaceRow = new LayoutParams(-1, -2);
        surfaceRow.topMargin = 2 * dp(context, 2);
        addView(surfaces, surfaceRow);
        LinearLayout contextRow = row();
        contextTitle = label(context, "", TEXT, 12);
        contextTitle.setEllipsize(android.text.TextUtils.TruncateAt.END);
        contextRow.addView(contextTitle, new LayoutParams(0, -1, 1));
        nodeTools = row();
        contextRow.addView(nodeTools, new LayoutParams(0, -1, 2));
        stopClip = key(context, "STOP REC", app::toggleClipRecord);
        action(stopClip, RECORD, BACK);
        contextRow.addView(stopClip, new LayoutParams(dp(context, 77), -1));
        addView(contextRow, new LayoutParams(-1, dp(context, 42)));

        scroll = new ScrollView(context);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setFillViewport(true);
        body = column(context);
        scroll.addView(body, new ScrollView.LayoutParams(-1, -2));
        addView(scroll, new LayoutParams(-1, 0, 1));

        readout = label(context, "", DIM, 12);
        addView(readout, new LayoutParams(-1, dp(context, 26)));
        rule(this, 4);
        LinearLayout footer = row();
        run = key(context, "RUN", app::toggle);
        share(footer, run, ACTION_HEIGHT);
        share(footer, key(context, "STRIKE", () -> app.strike(false)), ACTION_HEIGHT);
        Button fracture = key(context, "FRACTURE", () -> app.strike(true));
        fracture.setOnLongClickListener(v -> { app.selectSurface(3); return true; });
        share(footer, fracture, ACTION_HEIGHT);
        Button panic = key(context, "PANIC", app::panic);
        share(footer, panic, ACTION_HEIGHT);
        controlClip = key(context, "CONTROL CLIP", this::openControlClip);
        share(footer, controlClip, ACTION_HEIGHT);
        action(panic, PANEL, DANGER);
        addView(footer);
        show(initialPage);
        focusControls(!app.matrixFocus);
    }

    void show(int next) {
        endAdjustment();
        if(page!=next && page==1 && nodeTab==2) nodeTab=0;
        page = next;
        if(page==1) nodeTab=app.insertBay!=null ? 2 : 0;
        if (next != app.page) app.controlClipPage = false;
        if (next != SETUP_PAGE && !app.controlClipPage) setup = Setup.HOME;
        app.setPanelPage(next);
        buildPage();
    }

    private void buildPage() {
        if (rebuilding) return;
        rebuilding = true;
        try {
            populatePage();
        } finally {
            rebuilding = false;
        }
        refresh();
    }

    private void populatePage() {
        controls.clear();
        choices.clear();
        variantUpdates.clear();
        insertBypass = null;
        nodeTools.removeAllViews();
        soundName=null;
        undoStructure=null;
        nodeTools.setVisibility(page <= 2 || app.controlClipPage ? VISIBLE : GONE);
        body.removeAllViews();
        scroll.scrollTo(0, 0);
        clipProgress = null;
        clipUndo = clipRewind = null;
        undoRandom = motionHold = null;
        sceneSave = sceneDuplicate = null;
        clipLength = null;
        clipRecord = clipToggle = clipClear = null;
        motionRateControl = null;
        Arrays.fill(sceneButtons, null);
        muteControl = soloControl = helperControl = null;
        filterFrequency = filterBlend = null;
        linkFolder = saveCurrent = saveProject = openProject = copyTakes = webTransfer = wave = upperVideo = bothVideo = stopTake = null;
        folderStatus = null;
        Arrays.fill(outputReadouts, null);
        for (int i = 0; i < tabs.length; i++) tab(tabs[i], i == page);
        if (app.controlClipPage) clipPage();
        else if (page == 0) patchPage();
        else if (page == 1) nodePage();
        else if (page == 2) motionPage();
        else if (page == MIX_PAGE) mixPage();
        else if (page == FX_PAGE) fxPage();
        else if (page == SETUP_PAGE) setupPage();
        else scenePage();
    }

    // Automation can switch variants mid-drag. Keep the page and its shared controls attached.
    private void showWhen(View view, BooleanSupplier condition) {
        Runnable update = () -> {
            int visibility = condition.getAsBoolean() ? VISIBLE : GONE;
            if (view.getVisibility() != visibility) {
                if (visibility == GONE && adjusting != null && view instanceof ViewGroup
                        && ((ViewGroup) view).findFocus() == adjusting) endAdjustment();
                view.setVisibility(visibility);
            }
        };
        update.run();
        variantUpdates.add(update);
    }

    private void subTab(String name,int index,int selected,IntConsumer change) {
        viewTab(nodeTools,name,()->{
            if(index==selected) return;
            endAdjustment(); change.accept(index); buildPage();
        },()->index==selected ? 1 : 0);
    }

    private void patchPage() {
        subTab("ROUTES",0,patchTab,i->patchTab=i);
        subTab("STRUCTURE",1,patchTab,i->patchTab=i);
        subTab("RETURN",2,patchTab,i->patchTab=i);
        if(patchTab==1) { structurePage(); return; }
        if(patchTab==2) { returnPage(); return; }
        LinearLayout tools = row();
        viewTab(tools, "BRUSH", () -> app.setPadEditsRoute(false), () -> app.padEditsRoute ? 0 : 1);
        viewTab(tools, "ROUTE", () -> app.setPadEditsRoute(true), () -> app.padEditsRoute ? 1 : 0);
        viewTab(tools, "GAIN", () -> app.setEditMotion(false), () -> app.editMotion ? 0 : 1);
        viewTab(tools, "MOD", () -> app.setEditMotion(true), () -> app.editMotion ? 1 : 0);
        addBody(tools);
        LinearLayout gain = row();
        targetFader(gain, false);
        targetFader(gain, true);
        addBody(gain);
        LinearLayout network = row();
        share(network, key(getContext(), "RND", this::randomMenu), ACTION_HEIGHT);
        undoRandom = key(getContext(), "UNDO RND", app::undoRandomize);
        share(network, undoRandom, ACTION_HEIGHT);
        parameter(network, "REGEN", () -> REGEN);
        addBody(network);
        LinearLayout keys = row();
        share(keys, key(getContext(), "FLIP", () -> setTarget(app.editMotion, -targetValue(app.editMotion), true)), ACTION_HEIGHT);
        share(keys, key(getContext(), "CLEAR", () -> setTarget(app.editMotion, 0, true)), ACTION_HEIGHT);
        Fader fade = fader(keys, "ROUTE FADE", 0, FizrActivity.MAX_ROUTE_FADE_MS, () -> app.routeFadeMs,
                app::setRouteFadeMs, () -> FizrActivity.DEFAULT_ROUTE_FADE_MS, value -> value + " ms");
        fade.slider.setKeyProgressIncrement(5);
        addBody(keys);
    }

    private void randomMenu() {
        FizrDialog dialog = new FizrDialog(app,"RANDOMIZE PATCH");
        for (FizrPatchProfile profile : new FizrPatchProfile[]{FizrPatchProfile.HIGH,FizrPatchProfile.MID,FizrPatchProfile.LOW}) {
            Button entry = key(app,profile.label,()->{
                dialog.dismiss();
                app.randomizeInstrument(profile);
            });
            listRow(entry,false);
            dialog.body.addView(entry);
        }
        dialog.actionButton("CANCEL",false,dialog::dismiss);
        dialog.actionButton("ROUTES + NODES",false,()->{ dialog.dismiss(); app.randomizeRoutes(); });
        dialog.show();
    }

    private void structurePage() {
        LinearLayout shapes=row();
        for(int i=0;i<STRUCTURES.length;i++) {
            final int type=i;
            choice(shapes,STRUCTURES[i],()->{structureKind=type;refresh();},()->structureKind==type?1:0);
        }
        addBody(shapes);
        nodeRow();
        LinearLayout options=row();
        fader(options,"AMOUNT",0,100,()->structureAmount,v->structureAmount=v,()->100,v->v+"%");
        share(options,key(getContext(),"APPLY",()->app.applyStructure(structureKind,structureAmount)),ACTION_HEIGHT);
        undoStructure=key(getContext(),"UNDO",app::undoStructure);
        share(options,undoStructure,ACTION_HEIGHT);
        addBody(options);
    }

    boolean showingReturn() { return page==0 && patchTab==2 && !app.controlClipPage; }

    private void reactiveControl(LinearLayout row,int base,int field) {
        int id=base+field;
        Fader f=fader(row,REACTIVE_LABELS[field],0,100,()->app.displayedValue(id),
                v->app.edit(id,v,false),()->DEFAULTS.value[id],v->reactiveValue(field,v));
        f.base=()->app.patch.value[id]; f.slider.setKeyProgressIncrement(1);
    }

    private void returnPage() {
        nodeRow();
        LinearLayout routing = row();
        parameter(routing, "NODE SEND", () -> BUS_SEND + app.node);
        Fader destination = fader(routing, "RETURN TO", 0, NODES - 1, () -> app.displayedValue(BUS_DEST),
                v -> app.edit(BUS_DEST, v, false), () -> 0, v -> "NODE " + (v + 1));
        destination.slider.setKeyProgressIncrement(1);
        parameter(routing, "RETURN GAIN", () -> BUS_RETURN);
        addBody(routing);
        LinearLayout processors=row();
        for(int i=0;i<INSERT_TYPES.length;i++) {
            final int type=i;
            choice(processors,type==0?"DRY":INSERT_TYPES[i],()->app.edit(BUS_INSERT,type,true),()->app.displayedValue(BUS_INSERT)==type?1:0);
        }
        choice(processors,"RPHAS",()->app.edit(BUS_INSERT,BUS_REACTIVE,true),()->app.displayedValue(BUS_INSERT)==BUS_REACTIVE?1:0);
        choice(processors,"WEAVE",()->app.edit(BUS_INSERT,BUS_WEAVE,true),()->app.displayedValue(BUS_INSERT)==BUS_WEAVE?1:0);
        addBody(processors);
        Button hold=switchKey(routing,"HOLD",()->app.edit(WEAVE_RETURN+4,1-app.displayedValue(WEAVE_RETURN+4),true),
                ()->app.displayedValue(WEAVE_RETURN+4));
        showWhen(hold,()->app.displayedValue(BUS_INSERT)==BUS_WEAVE);
        LinearLayout weave=row();
        for(int i=0;i<4;i++) {
            final int field=i;
            liveControl(weave,WEAVE_LABELS[i],WEAVE_RETURN+i,v->field==0?v+" ms":field==1?v+"×":v+"%");
        }
        showWhen(weave,()->app.displayedValue(BUS_INSERT)==BUS_WEAVE);
        addBody(weave);
        LinearLayout response=row();
        for(int i=0;i<4;i++) reactiveControl(response,REACTIVE_BUS,i);
        showWhen(response,()->app.displayedValue(BUS_INSERT)==BUS_REACTIVE);
        addBody(response);
        for (int processor = 1; processor < INSERT_TYPES.length; processor++) {
            final int type = processor;
            LinearLayout macros=row();
            for(int i=0;i<3;i++) {
                final int id=BUS_INSERT+INSERT_MACROS+3*(type-1)+i;
                parameter(macros,INSERT_LABELS[type][i],()->id);
            }
            showWhen(macros, () -> app.displayedValue(BUS_INSERT) == type);
            addBody(macros);
        }
    }

    private int targetValue(boolean mod) {
        if (app.padEditsRoute) return app.displayedValue(app.route + (mod ? MOTION : 0));
        return mod ? app.brushWeight : app.brushGain;
    }

    private void setTarget(boolean mod, int value, boolean save) {
        if (app.padEditsRoute) app.edit(app.route + (mod ? MOTION : 0), value, save);
        else {
            app.setBrush(mod ? app.brushGain : value, mod ? value : app.brushWeight);
            if (save) app.savePatch();
        }
    }

    private void targetFader(LinearLayout row, boolean mod) {
        IntSupplier index = () -> app.route + (mod ? MOTION : 0);
        Fader control = fader(row, mod ? "MOD" : "GAIN", -100, 100, () -> targetValue(mod),
                value -> setTarget(mod, value, false),
                () -> app.padEditsRoute ? DEFAULTS.value[index.getAsInt()]
                        : mod ? FizrActivity.DEFAULT_BRUSH_MOD : FizrActivity.DEFAULT_BRUSH_GAIN, FizrState::signed);
        control.base = () -> app.padEditsRoute ? app.patch.value[index.getAsInt()] : targetValue(mod);
    }

    private void nodePage() {
        shownNode = app.node;
        if(nodeTab!=2 || !app.choosingInsert) nodeRow();
        subTab("SOUND",0,nodeTab,i->{app.closeInsertBay(); app.closeSoundEditor(); nodeTab=i;});
        subTab("INSERT",2,nodeTab,i->{app.closeSoundEditor(); nodeTab=i; app.openInsertBay();});
        rule(body,4);
        if(nodeTab==2) { insertPage(); return; }
        soundName=label(getContext(),"",TEXT,20);
        addBody(soundName,new LayoutParams(-1,dp(getContext(),36)));
        LinearLayout actions=row();
        share(actions,key(getContext(),"EDIT N"+(app.node+1),()->app.openSoundEditor(false)),ACTION_HEIGHT);
        share(actions,key(getContext(),"BROWSE SOUNDS",()->app.openSoundEditor(true)),ACTION_HEIGHT);
        addBody(actions);
    }

    void exitBay() { nodeTab=0; app.closeInsertBay(); show(page); }
    void baySelectionChanged() { grainPage=0; endAdjustment(); buildPage(); }

    private void chooseInsert(int n,int s) {
        share(nodeTools,key(getContext(),"BACK",()->app.baySelect(n,s,-1)),ACTION_HEIGHT);
        int[] order={BAY_WOOL,BAY_RELAY,BAY_THROAT, BAY_PHASE,BAY_REACTIVE,BAY_FREQ_SHIFT,
                     BAY_ECHO,BAY_COMB,BAY_MOD_DELAY, BAY_GRAINS,BAY_PULSAR,0};
        for(int i=0;i<order.length;i+=3) {
            LinearLayout line=row();
            for(int j=0;j<3;j++) {
                final int type=order[i+j];
                choice(line,BAY_NAMES[type],()->{
                    app.edit(baySlot(n,s),type,true);
                    app.baySelect(n,s,-1);
                },()->app.displayedValue(baySlot(n,s))==type?1:0).setContentDescription("Choose insert "+BAY_NAMES[type]);
            }
            addBody(line);
        }
    }
    private void liveControl(LinearLayout row,String label,int id,IntFunction<String> format) {
        Fader f=fader(row,label,minimum(id),maximum(id),()->app.displayedValue(id),v->app.edit(id,v,false),
                ()->DEFAULTS.value[id],format);
        f.base=()->app.patch.value[id]; f.slider.setKeyProgressIncrement(1);
    }
    private static String grainValue(int field,int value) {
        switch(field) {
            case 0: case 4: case 10: return value+" ms";
            case 1: return value+" Hz";
            case 2: return value+" st";
            case 6: case 14: return GRAIN_WINDOWS[value];
            case 7: return value==0?"LIVE":"HOLD";
            case 8: case 9:
                double hz=(field==8?.5:1)*Math.pow(2,10*value*.01);
                return String.format(Locale.US,hz<10?"%.2f Hz":"%.0f Hz",hz);
            case 12: return PULSE_BURSTS[value];
            default: return value+"%";
        }
    }
    private void granularEditor(int n,int s,int kind) {
        int slot=baySlot(n,s);
        LinearLayout pages=row();
        String[] names=kind==BAY_GRAINS?new String[]{"GRAIN","SOURCE"}:new String[]{"PULSE","PATTERN"};
        for(int page=0;page<2;page++) {
            final int index=page;
            viewTab(pages,names[page],()->{ grainPage=index; refresh(); },()->grainPage==index?1:0);
        }
        liveControl(pages,"TRIM",slot+INSERT_TRIM,v->v+" dB");
        showWhen(pages,()->app.displayedValue(slot)==kind); addBody(pages);
        for(int page=0;page<2;page++) {
            final int index=page;
            LinearLayout values=row();
            for(int k=0;k<4;k++) {
                final int field=(kind==BAY_PULSAR?8:0)+page*4+k;
                liveControl(values,GRAIN_LABELS[field],grainSlot(n,s)+field,v->grainValue(field,v));
            }
            showWhen(values,()->app.displayedValue(slot)==kind && grainPage==index); addBody(values);
        }
    }

    private void insertPage() {
        int n=shownNode, s=app.baySlot;
        if(app.choosingInsert) { chooseInsert(n,s); return; }
        if(app.bayJack>=0) {
            int wire=bayWire(n,app.bayJack);
            LinearLayout links=row();
            viewTab(links,"MODULE",()->app.baySelect(n,Math.min(app.bayJack,2),-1),()->0);
            switchKey(links,"ADD",()->app.editBayWire(wire+2,0),()->1-app.displayedValue(wire+2));
            switchKey(links,"REPLACE",()->app.editBayWire(wire+2,1),()->app.displayedValue(wire+2));
            share(links,key(getContext(),"UNPATCH",()->app.editBayWire(wire,0)),ACTION_HEIGHT);
            addBody(links);
            LinearLayout gain=row(); parameter(gain,"CABLE LEVEL",()->wire+1); addBody(gain);
            return;
        }
        int slot=baySlot(n,s), bypass=slot+INSERT_BYPASS;
        LinearLayout selectors=row();
        for(int j=0;j<3;j++) {
            final int next=j;
            viewTab(selectors,"SLOT "+(char)('A'+j),()->app.baySelect(n,next,-1,true),()->app.baySlot==next?1:0);
        }
        share(selectors,key(getContext(),"CHANGE",()->{
            if(app.insertBay!=null) app.insertBay.cancelAction();
            app.choosingInsert=true; buildPage();
        }),ACTION_HEIGHT);
        insertBypass=switchKey(selectors,"BYPASS",()->app.edit(bypass,1-app.displayedValue(bypass),true),()->app.displayedValue(bypass));
        addBody(selectors);
        granularEditor(n,s,BAY_GRAINS); granularEditor(n,s,BAY_PULSAR);
        for(int type=1;type<BAY_GRAINS;type++) {
            final int kind=type;
            boolean classic=type<INSERT_TYPES.length;
            String[] names=type==BAY_REACTIVE?REACTIVE_LABELS:classic?INSERT_LABELS[type]:FX_LABELS[type-5];
            LinearLayout first=row(),second=row();
            for(int i=0;i<names.length;i++) {
                LinearLayout target=i<(names.length+1)/2?first:second;
                if(type==BAY_REACTIVE) { reactiveControl(target,reactiveSlot(n,s),i); continue; }
                final int id=bayControlBase(n,s,type)+i;
                if(classic) parameter(target,names[i],()->id);
                else {
                    final String unit=FX_UNITS[type-5][i];
                    Fader f=fader(target,names[i],minimum(id),maximum(id),()->app.displayedValue(id),v->app.edit(id,v,false),
                            ()->DEFAULTS.value[id],v->unit.equals(" cHz") ? String.format(Locale.US,"%.2f Hz",v*.01) : v+unit);
                    f.base=()->app.patch.value[id]; f.slider.setKeyProgressIncrement(1);
                }
            }
            int trim=slot+INSERT_TRIM;
            Fader f=fader(second,"TRIM",minimum(trim),maximum(trim),()->app.displayedValue(trim),v->app.edit(trim,v,false),
                    ()->DEFAULTS.value[trim],v->v+" dB");
            f.base=()->app.patch.value[trim]; f.slider.setKeyProgressIncrement(1);
            showWhen(first,()->app.displayedValue(slot)==kind); showWhen(second,()->app.displayedValue(slot)==kind);
            addBody(first); addBody(second);
        }
    }

    private void motionPage() {
        subTab("FIELD",0,motionTab,i->motionTab=i); subTab("REACT",1,motionTab,i->motionTab=i);
        if(motionTab==1) {
            LinearLayout modes=row(), levels=row(), times=row();
            for(int i=0;i<REACTIONS.length;i++) {
                final int mode=i;
                choice(modes,REACTIONS[i],()->app.edit(REACT,mode,true),()->app.displayedValue(REACT)==mode?1:0);
            }
            parameter(levels,"DEPTH",()->REACT_DEPTH); parameter(levels,"THRESHOLD",()->THRESHOLD);
            effectParameter(times,"ATTACK",ATTACK_MS,true); effectParameter(times,"RELEASE",RELEASE_MS,true);
            addBody(modes); addBody(levels); addBody(times); return;
        }
        LinearLayout modes = row();
        for (int i = 0; i < SHAPES.length; i++) {
            final int shape = i;
            choice(modes, SHAPES[i], () -> app.edit(SHAPE, shape, true),
                    () -> app.displayedValue(SHAPE) == shape ? 1 : 0);
        }
        addBody(modes);
        LinearLayout responses = row();
        for (int i = 0; i < RESPONSES.length; i++) {
            final int response = i;
            choice(responses, RESPONSES[i], () -> app.edit(RESPONSE, response, true),
                    () -> app.displayedValue(RESPONSE) == response ? 1 : 0);
        }
        choice(responses, "RATE ×1", () -> app.edit(FAST, 0, true), () -> app.displayedValue(FAST) == 0 ? 1 : 0);
        choice(responses, "RATE ×8", () -> app.edit(FAST, 1, true), () -> app.displayedValue(FAST));
        addBody(responses);
        LinearLayout timings = row();
        parameter(timings, "DEPTH", () -> DEPTH);
        motionRateControl = fader(timings, "RATE", 0, 100, () -> app.displayedValue(RATE), rate -> app.edit(RATE, rate, false), () -> DEFAULTS.value[RATE],
                this::motionRate).slider;
        addBody(timings);
        LinearLayout performance = row();
        motionHold = switchKey(performance, "HOLD", () -> app.edit(HOLD, 1 - app.displayedValue(HOLD), true), () -> app.displayedValue(HOLD));
        parameter(performance, "ROUTE MOD", () -> MOTION + app.route);
        addBody(performance);
    }

    private String motionRate(int rate) {
        double base = app.displayedValue(FAST) == 0 ? .03125 : .25;
        return String.format(Locale.US, "%.2f Hz", base * Math.pow(2, 8.0 * rate / 100));
    }

    private void mixPage() {
        LinearLayout modes = row();
        viewTab(modes, "MIXER", this::openMixer, () -> app.mixPanPage || app.mixSends ? 0 : 1);
        viewTab(modes, "SENDS", () -> openStrips(true), () -> app.mixSends ? 1 : 0);
        viewTab(modes, "PAN", this::openPan, () -> app.mixPanPage ? 1 : 0);
        addBody(modes);
        rule(body, 4);
        if (app.mixPanPage) {
            LinearLayout options = row();
            choice(options, "LINEAR", () -> app.edit(PAN_MODE, 0, true), () -> app.displayedValue(PAN_MODE) == 0 ? 1 : 0);
            choice(options, "RING", () -> app.edit(PAN_MODE, 1, true), () -> app.displayedValue(PAN_MODE));
            share(options, key(getContext(), "RESET RING", app::resetPan), ACTION_HEIGHT);
            addBody(options);
            LinearLayout angles = row();
            SeekBar rotation = fader(angles, "ROTATION", 0, 359, () -> app.displayedValue(PAN_ROTATION),
                    app::rotatePan, () -> DEFAULTS.value[PAN_ROTATION], value -> value + "°").slider;
            rotation.setKeyProgressIncrement(1);
            addBody(angles);
            return;
        }
        nodeRow();
        LinearLayout selected = row();
        if (app.mixSends) {
            parameter(selected, "DELAY SEND", () -> DELAY_SEND + app.node);
            parameter(selected, "REVERB SEND", () -> VERB_SEND + app.node);
            addBody(selected);
            return;
        }
        parameter(selected, "NODE LEVEL", () -> node(app.node, LEVEL));
        parameter(selected, "OUTPUT", () -> OUT);
        addBody(selected);
        LinearLayout listen = row();
        muteControl = switchKey(listen, "M OFF", () -> toggleNode(MUTE), () -> app.displayedValue(MUTE + app.node));
        soloControl = switchKey(listen, "S OFF", () -> toggleNode(SOLO), () -> app.displayedValue(SOLO + app.node));
        addBody(listen);
    }

    private void toggleNode(int group) {
        int param = group + app.node;
        app.edit(param, 1 - app.displayedValue(param), true);
    }

    private void openMixer() { openStrips(false); }

    void openStrips(boolean sends) {
        if (page == MIX_PAGE && app.mixerOpen && app.mixSends == sends) return;
        app.setMixPanPage(false);
        app.mixSends = sends;
        if (sends) app.sendFocus = app.node * 2 + (app.sendFocus & 1);
        show(MIX_PAGE);
        app.setMixerOpen(true);
    }

    void openPan() {
        if (app.panVisible()) return;
        app.setMixPanPage(true);
        app.mixSends = false;
        if (app.meterSurface || app.relaySurface) app.selectSurface(app.wires ? 1 : 0);
        show(MIX_PAGE);
    }

    private void fxPage() {
        LinearLayout sections = row();
        for (int i = 0; i < FX_SECTIONS.length; i++) {
            final int index = i;
            viewTab(sections, FX_SECTIONS[i], () -> {
                if (fxSection != index) { fxSection = index; show(page); }
            }, () -> fxSection == index ? 1 : 0);
        }
        addBody(sections);
        if (fxSection == 3) { outputPage(); return; }
        if (fxSection == 1 || fxSection == 2) {
            LinearLayout settings = row();
            LinearLayout detail = row();
            if (fxSection == 1) {
                effectParameter(settings, "TIME", DELAY_MS, true);
                effectParameter(settings, "FEEDBACK", FEEDBACK, false);
                parameter(settings, "RETURN", () -> DELAY_RETURN);
                parameter(detail, "TONE", () -> DELAY_TONE);
                parameter(detail, "CROSSFEED", () -> CROSSFEED);
            } else {
                LinearLayout type = row();
                choice(type, "PLATE", () -> app.edit(VERB_TYPE, 0, true), () -> app.displayedValue(VERB_TYPE) == 0 ? 1 : 0);
                choice(type, "ROOM", () -> app.edit(VERB_TYPE, 1, true), () -> app.displayedValue(VERB_TYPE));
                addBody(type);
                effectParameter(settings, "DECAY", DECAY, true);
                effectParameter(settings, "PRE-DELAY", PRE_MS, true);
                parameter(settings, "RETURN", () -> VERB_RETURN);
                parameter(detail, "TONE", () -> VERB_TONE);
                parameter(detail, "WIDTH", () -> VERB_WIDTH);
            }
            addBody(settings);
            addBody(detail);
            return;
        }
        LinearLayout types = row();
        String[] names = {"OFF", "LOW PASS", "HIGH PASS"};
        for (int i = 0; i < names.length; i++) {
            final int type = i;
            choice(types, names[i], () -> app.edit(FILTER, type, true), () -> app.displayedValue(FILTER) == type ? 1 : 0);
        }
        addBody(types);
        LinearLayout tone = row();
        filterFrequency = fader(tone, "CUTOFF", 0, 100, () -> app.displayedValue(CUTOFF), v -> app.edit(CUTOFF, v, false),
                () -> DEFAULTS.value[CUTOFF], v -> Math.round(35 * Math.pow(2, .09 * v)) + " Hz");
        filterFrequency.base = () -> app.patch.value[CUTOFF];
        filterBlend = fader(tone, "MIX", 0, 100, () -> app.displayedValue(WET), v -> app.edit(WET, v, false),
                () -> DEFAULTS.value[WET], v -> v + "%");
        filterBlend.base = () -> app.patch.value[WET];
        addBody(tone);
    }

    private void effectParameter(LinearLayout row, String name, int param, boolean milliseconds) {
        Fader control = fader(row, name, minimum(param), maximum(param), () -> app.displayedValue(param),
                v -> app.edit(param, v, false), () -> DEFAULTS.value[param], v -> v + (milliseconds ? " ms" : "%"));
        control.slider.setKeyProgressIncrement(1);
        control.base = () -> app.patch.value[param];
    }

    private void outputPage() {
        LinearLayout levels = row();
        parameter(levels, "MAIN", () -> OUT);
        outputCard(levels, 0, "SAMPLE RATE");
        outputCard(levels, 1, "AUDIO");
        addBody(levels);
        LinearLayout meters = row();
        outputCard(meters, 2, "PEAK");
        outputCard(meters, 3, "LIMITER");
        outputCard(meters, 4, "XRUN");
        addBody(meters);
        refreshOutput();
    }

    private void outputCard(LinearLayout row, int index, String name) {
        LinearLayout card = column(getContext());
        card.setBackground(block(getContext(), PANEL, LINE));
        card.setPadding(dp(getContext(), 8), dp(getContext(), 4), dp(getContext(), 8), dp(getContext(), 4));
        card.addView(label(getContext(), name, DIM, 12), new LayoutParams(-1, 0, 1));
        outputReadouts[index] = label(getContext(), "", TEXT, 16);
        card.addView(outputReadouts[index], new LayoutParams(-1, 0, 2));
        share(row, card, 58);
    }

    void refreshOutput() {
        if (outputReadouts[0] == null) return;
        int rate = app.audioRate();
        String[] values = {rate > 0 ? String.format(Locale.US, "%.1f kHz", rate * .001f) : "—",
                app.running ? "RUNNING" : "PAUSED", app.outputActive() && app.telemetry[MASTER] > .001f
                ? String.format(Locale.US, "%.1f dBFS", 20 * Math.log10(app.telemetry[MASTER])) : "−∞ dBFS",
                String.format(Locale.US, "%.1f dB", app.outputActive() ? -20 * Math.log10(Math.max(.001f, app.telemetry[MASTER+1])) + 0.0 : 0),
                Integer.toString(app.audioXruns())};
        for (int i=0; i<values.length; i++) if (!values[i].contentEquals(outputReadouts[i].getText())) outputReadouts[i].setText(values[i]);
    }

    boolean backFromDetail() {
        if (app.controlClipPage) { closeControlClip(); return true; }
        if (app.mixerOpen) { app.setMixerOpen(false); return true; }
        if(page==0 && patchTab!=0) {patchTab=0; show(page); return true;}
        if(page==1 && nodeTab!=0) {exitBay(); return true;}
        if(page==2 && motionTab!=0) {motionTab=0; show(page); return true;}
        if (page == FX_PAGE && fxSection != 0) { fxSection = 0; show(page); return true; }
        if (page != SETUP_PAGE || setup == Setup.HOME) return false;
        selectSetup(Setup.HOME);
        return true;
    }

    boolean detailOpen() { return page==0 && patchTab!=0 || page==1 && nodeTab!=0 || page==2 && motionTab!=0 || app.mixerOpen || page == FX_PAGE && fxSection != 0 || app.controlClipPage || page == SETUP_PAGE && setup != Setup.HOME; }

    private void selectSetup(Setup next) {
        Setup previous = setup;
        setup = next;
        show(SETUP_PAGE);
        if (!app.matrixFocus && next == Setup.HOME) {
            LinearLayout sections = (LinearLayout) body.getChildAt(0);
            sections.getChildAt(previous == Setup.RECORD ? 3 : previous == Setup.OUTPUT ? 2 : previous == Setup.SETTINGS ? 1 : 0).requestFocusFromTouch();
        }
    }

    private void setupPage() {
        LinearLayout sections = row();
        Button files = key(getContext(), setup == Setup.FILES ? "BACK" : "FILES",
                () -> selectSetup(setup == Setup.FILES ? Setup.HOME : Setup.FILES));
        Button record = key(getContext(), setup == Setup.RECORD ? "BACK" : "RECORD",
                () -> selectSetup(setup == Setup.RECORD ? Setup.HOME : Setup.RECORD));
        share(sections, files, ACTION_HEIGHT);
        Button settings = key(getContext(), setup == Setup.SETTINGS ? "BACK" : "SETTINGS",
                () -> selectSetup(setup == Setup.SETTINGS ? Setup.HOME : Setup.SETTINGS));
        share(sections, settings, ACTION_HEIGHT);
        Button output = key(getContext(), setup == Setup.OUTPUT ? "BACK" : "OUTPUT",
                () -> selectSetup(setup == Setup.OUTPUT ? Setup.HOME : Setup.OUTPUT));
        share(sections, output, ACTION_HEIGHT);
        share(sections, record, ACTION_HEIGHT);
        settings.setVisibility(setup == Setup.HOME || setup == Setup.SETTINGS ? VISIBLE : INVISIBLE);
        files.setVisibility(setup == Setup.HOME || setup == Setup.FILES ? VISIBLE : INVISIBLE);
        output.setVisibility(setup == Setup.HOME || setup == Setup.OUTPUT ? VISIBLE : INVISIBLE);
        record.setVisibility(setup == Setup.HOME || setup == Setup.RECORD ? VISIBLE : INVISIBLE);
        addBody(sections);
        if (!app.matrixFocus && setup != Setup.HOME)
            (setup == Setup.FILES ? files : setup == Setup.SETTINGS ? settings : setup == Setup.OUTPUT ? output : record).requestFocusFromTouch();
        if (setup == Setup.OUTPUT) { outputPage(); return; }
        if (setup == Setup.SETTINGS) {
            LinearLayout display = row();
            helperControl = switchKey(display, "HELPER TEXT ON", app::toggleHelpers, () -> app.helpers ? 1 : 0);
            addBody(display);
            return;
        }
        folderStatus = label(getContext(), "", DIM, 12);
        folderStatus.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);
        addBody(folderStatus, new LayoutParams(-1, dp(getContext(), 26)));
        if (setup == Setup.HOME) return;
        if (setup == Setup.RECORD) {
            recordingOptions();
            return;
        }
        LinearLayout storage = row();
        linkFolder = key(getContext(), "APP FOLDER", app.files::chooseFolder);
        saveCurrent = key(getContext(), "SAVE CURRENT", app.files::saveCurrent);
        saveProject = key(getContext(), "SAVE AS", app.files::saveProject);
        openProject = key(getContext(), "LOAD PROJECT", app.files::openProject);
        share(storage, linkFolder, ACTION_HEIGHT);
        share(storage, saveCurrent, ACTION_HEIGHT);
        share(storage, saveProject, ACTION_HEIGHT);
        share(storage, openProject, ACTION_HEIGHT);
        addBody(storage);
        LinearLayout exports = row();
        copyTakes = key(getContext(), "COPY TAKES", app.recording::copyPending);
        webTransfer = key(getContext(), "WI-FI SHARE", app.files::webTransfer);
        share(exports, copyTakes, ACTION_HEIGHT);
        share(exports, webTransfer, ACTION_HEIGHT);
        share(exports, key(getContext(), "USB FINDER", app.files::usbFinder), ACTION_HEIGHT);
        addBody(exports);
    }

    private void recordingOptions() {
        LinearLayout takes = row();
        wave = key(getContext(), "STEREO WAV", () -> app.recording.start(FizrRecording.WAV));
        upperVideo = key(getContext(), "UPPER MP4", () -> app.recording.start(FizrRecording.UPPER));
        bothVideo = key(getContext(), "BOTH MP4", () -> app.recording.start(FizrRecording.BOTH));
        share(takes, wave, ACTION_HEIGHT);
        share(takes, upperVideo, ACTION_HEIGHT);
        share(takes, bothVideo, ACTION_HEIGHT);
        addBody(takes);
        stopTake = key(getContext(), "STOP TAKE", app.recording::stop);
        action(stopTake, RECORD, BACK);
        addBody(stopTake);
    }

    private void refreshProject() {
        if (folderStatus == null) return;
        boolean active = app.recording.active(), busy = app.files.busy();
        int pending = app.recording.pendingCount();
        String current = app.files.currentProjectName();
        String location = !current.isEmpty() ? "CURRENT  /  " + current
                : app.files.linked() ? "s3g FIZR  /  PROJECTS + RECORDINGS" : "CHOOSE DOCUMENTS TO SHARE FILES";
        if (!location.contentEquals(folderStatus.getText())) folderStatus.setText(location);
        if (linkFolder != null) {
            available(linkFolder, !busy && !active);
            available(saveCurrent, !busy);
            available(saveProject, !busy);
            available(openProject, !busy);
            buttonText(copyTakes, pending == 0 ? "COPY TAKES" : "COPY TAKES (" + pending + ")");
            available(copyTakes, !busy && pending > 0);
            buttonText(webTransfer, app.files.webTransferStarting() ? "STARTING..." :
                    app.files.webTransferActive() ? "WI-FI ON" : "WI-FI SHARE");
            available(webTransfer, !app.files.webTransferStarting());
        }
        if (wave != null) {
            stopTake.setVisibility(active ? VISIBLE : GONE);
            buttonText(stopTake, app.recording.finishing() ? "SAVING" : "STOP TAKE");
            available(stopTake, active && !app.recording.finishing());
            available(wave, !active);
            available(upperVideo, !active);
            available(bothVideo, !active && app.captureLower() != null);
        }
    }

    private void scenePage() {
        LinearLayout modes = row();
        viewTab(modes, "LIVE", app::closeSequenceEditor, () -> app.sequenceEditorOpen() ? 0 : 1);
        viewTab(modes, "SEQUENCE", app::openSequenceEditor, () -> app.sequenceEditorOpen() ? 1 : 0);
        addBody(modes);
        liveScenes(modes);
    }

    private void liveScenes(LinearLayout actions) {
        sceneSave = key(getContext(), "SAVE", () -> { if (app.score.scenes[app.sceneSlot] == null) FizrScenes.name(app, app.sceneSlot, true); else app.saveScene(); });
        sceneDuplicate = key(getContext(), "DUPLICATE", app::duplicateScene);
        share(actions, sceneSave, ACTION_HEIGHT);
        share(actions, sceneDuplicate, ACTION_HEIGHT);
        LinearLayout grid = row();
        LinearLayout pads = column(getContext());
        grid.addView(pads, new LayoutParams(0, -2, 1));
        for (int start = 0; start < FizrScore.PAGE_SIZE; start += 4) {
            LinearLayout slots = row();
            for (int i = start; i < start + 4; i++) {
                final int index = i;
                Button pad = stateKey(slots, "", () -> app.chooseScene(sceneIndex(index)),
                        () -> (app.sceneSlot == sceneIndex(index) ? 1 : 0)
                              | (app.score.scenes[sceneIndex(index)] == null ? 0 : 2), Role.SCENE, ACTION_HEIGHT);
                pad.setOnLongClickListener(v -> {
                    int slot = sceneIndex(index);
                    if (app.score.scenes[slot] == null) return false;
                    FizrScenes.manage(app, slot);
                    return true;
                });
                sceneButtons[i] = pad;
            }
            LayoutParams line = new LayoutParams(-1, -2);
            if (start != 0) line.topMargin = dp(getContext(), GAP);
            pads.addView(slots, line);
        }
        LinearLayout pager = column(getContext());
        LayoutParams rail = new LayoutParams(dp(getContext(), 51), -1);
        rail.leftMargin = dp(getContext(), GAP);
        grid.addView(pager, rail);
        previousPage = sceneArrow(pager, "‹", "Previous page of scenes", -1);
        pageNumber = label(getContext(), "", DIM, 10);
        pageNumber.setGravity(Gravity.CENTER);
        pager.addView(pageNumber, new LayoutParams(-1, dp(getContext(), 16)));
        nextPage = sceneArrow(pager, "›", "Next page of scenes", 1);
        addBody(grid);
        LinearLayout organize = row();
        LinearLayout files = row();
        share(files, key(getContext(), "SAVE AS", () -> FizrScenes.name(app, app.score.firstEmpty(), true)), ACTION_HEIGHT);
        share(files, key(getContext(), "LIBRARY", () -> FizrScenes.library(app)), ACTION_HEIGHT);
        share(organize, files, ACTION_HEIGHT);
        SeekBar fade = fader(organize, "RECALL FADE", 0, FizrScore.FADE_MAX,
                () -> app.score.liveFade, app::setLiveFade, () -> FizrScore.DEFAULT_FADE, FizrPanel::fadeText).slider;
        fade.setKeyProgressIncrement(1);
        addBody(organize);
    }

    private boolean clipEditorPage() { return page <= 2 || page == MIX_PAGE || page == FX_PAGE && fxSection != 3; }

    void focusClipAction() {
        (clipRecord!=null && clipRecord.isEnabled() ? clipRecord : controlClip).requestFocusFromTouch();
    }

    void openControlClip() {
        if (app.controlClipPage) {
            closeControlClip();
            return;
        }
        endAdjustment();
        if (clipEditorPage()) { app.clipEditPage = page; app.clipEditMixer = app.mixerOpen; }
        app.controlClipPage = true;
        buildPage();
        if (!app.matrixFocus) controlClip.requestFocusFromTouch();
        app.soundClipChanged();
    }

    void closeControlClip() {
        endAdjustment();
        app.controlClipPage = false;
        buildPage();
        if (!app.matrixFocus) controlClip.requestFocusFromTouch();
        app.soundClipChanged();
    }

    private void editClipControls() {
        if (clipEditorPage()) {
            closeControlClip();
            return;
        }
        app.controlClipPage = false;
        int target = app.clipEditPage;
        if (target == FX_PAGE && fxSection == 3) fxSection = 0;
        show(target);
        if (app.clipEditMixer && target == MIX_PAGE) app.setMixerOpen(true);
        if (app.matrixFocus) return;
        String saved = lastFader[target];
        for (Fader control : controls) {
            if (control.slider.isShown() && control.title.getText().toString().equals(saved)) {
                control.slider.requestFocusFromTouch();
                return;
            }
        }
        tabs[target].requestFocusFromTouch();
    }

    private void clipPage() {
        for (int i = 0; i < clipTabs.length; i++) {
            final int index = i;
            clipTabs[i] = viewTab(nodeTools, "CLIP " + (i+1), () -> app.selectClip(index),
                    () -> app.score.selectedClipIndex[app.sceneSlot] == index ? 1 : 0);
        }
        LinearLayout timings = row();
        clipLength = fader(timings, "CLIP LENGTH", FizrClip.MIN_LENGTH, FizrClip.MAX_LENGTH,
                () -> app.selectedClip().length, app::setClipLength, () -> FizrClip.DEFAULT_LENGTH, value -> String.format(Locale.US, "%.2f s", value / 1000.0));
        clipLength.slider.setKeyProgressIncrement(100);
        addBody(timings);
        LinearLayout clipActions = row();
        clipRecord = stateKey(clipActions, "RECORD", () -> {
            boolean starting = app.recordClipSlot < 0;
            app.toggleClipRecord();
            if (starting && app.recordClipSlot >= 0 && clipEditorPage()) closeControlClip();
        }, () -> app.recordClipSlot >= 0 ? 1 : 0, Role.RECORDING, ACTION_HEIGHT);
        clipToggle = switchKey(clipActions, "CLIP ON", app::toggleClipEnabled, () -> app.selectedClip().enabled ? 1 : 0);
        clipClear = key(getContext(), "CLEAR CLIP", app::clearClip);
        share(clipActions, clipClear, ACTION_HEIGHT);
        addBody(clipActions);
        LinearLayout actions = row();
        share(actions, key(getContext(), "EDIT CONTROLS", this::editClipControls), ACTION_HEIGHT);
        clipUndo = key(getContext(), "UNDO GESTURE", app::undoClipGesture);
        clipRewind = key(getContext(), "↤ REWIND", app::rewindClip);
        share(actions, clipUndo, ACTION_HEIGHT);
        share(actions, clipRewind, ACTION_HEIGHT);
        addBody(actions);
        clipProgress = new ProgressBar(getContext(), null, android.R.attr.progressBarStyleHorizontal);
        clipProgress.setMax(FizrClip.TICKS - 1);
        clipProgress.setProgressTintList(android.content.res.ColorStateList.valueOf(HIT));
        clipProgress.setContentDescription("Control clip playhead");
        addBody(clipProgress, new LayoutParams(-1, dp(getContext(), 12)));
    }

    private static String fadeText(int value) {
        return value == 0 ? "0 ms · CUT" : FizrScore.milliseconds(value) + " ms";
    }

    private void refreshScore() {
        if (sceneSave != null) {
            boolean saved = app.score.scenes[app.sceneSlot] != null;
            buttonText(sceneSave, saved ? "UPDATE" : "SAVE");
            available(sceneDuplicate, saved);
            int pages = app.score.scenes.length / FizrScore.PAGE_SIZE;
            available(previousPage, app.scenePage > 0);
            available(nextPage, app.scenePage + 1 < pages);
            String pageLabel = (app.scenePage + 1) + "/" + pages;
            if (!pageLabel.contentEquals(pageNumber.getText())) pageNumber.setText(pageLabel);
            for (int i = 0; i < sceneButtons.length; i++) {
                int slot = sceneIndex(i);
                buttonText(sceneButtons[i], app.score.scenes[slot] == null ? number(slot) + "  —" : app.score.title(slot));
            }
        }
        if (clipRecord != null) {
            boolean saved = app.score.scenes[app.sceneSlot] != null;
            boolean recording = app.recordClipSlot >= 0;
            boolean hasClip = saved && !app.selectedClip().lanes.isEmpty();
            buttonText(clipRecord, recording ? "STOP REC" : "RECORD");
            buttonText(clipToggle, app.selectedClip().enabled ? "CLIP ON" : "CLIP OFF");
            for (Button tab : clipTabs) available(tab, saved && !recording);
            available(clipRecord, saved);
            available(clipToggle, hasClip && !recording);
            available(clipClear, hasClip && !recording);
            available(clipUndo, recording);
            available(clipRewind, !recording && app.clipPosition() >= 0);
            available(clipLength.slider, saved && !recording);
        }
    }

    private static void available(View button, boolean enabled) {
        if (button.isEnabled() == enabled) return;
        button.setEnabled(enabled);
        button.setFocusable(enabled);
        if (!(button instanceof Button)) button.setAlpha(enabled ? 1f : .48f);
    }

    private static void buttonText(Button button, String text) {
        if (!text.contentEquals(button.getText())) button.setText(text);
    }

    private static String number(int index) { return index < 9 ? "0" + (index + 1) : Integer.toString(index + 1); }

    private void nodeRow() {
        LinearLayout nodes = row();
        for (int i = 0; i < NODES; i++) {
            final int node = i;
            viewTab(nodes, Integer.toString(i + 1), () -> app.selectNode(node), () -> app.node == node ? 1 : 0);
        }
        addBody(nodes);
    }

    private void addBody(View view) { addBody(view, new LayoutParams(-1, -2)); }

    private void addBody(View view, LayoutParams size) {
        size.topMargin = dp(getContext(), GAP);
        body.addView(view, size);
    }

    private void rule(LinearLayout layout, int margin) {
        View line = new View(getContext());
        line.setBackgroundColor(LINE);
        LayoutParams size = new LayoutParams(-1, Math.max(1, dp(getContext(), .6f)));
        size.topMargin = dp(getContext(), margin);
        layout.addView(line, size);
    }

    private void parameter(LinearLayout row, String name, IntSupplier parameter) {
        int min = minimum(parameter.getAsInt());
        Fader control = fader(row, name, min, 100, () -> app.displayedValue(parameter.getAsInt()),
                value -> app.edit(parameter.getAsInt(), value, false), () -> DEFAULTS.value[parameter.getAsInt()], min < 0 ? FizrState::signed : value -> value + "%");
        control.base = () -> app.patch.value[parameter.getAsInt()];
    }

    private Fader fader(LinearLayout row, String name, int low, int high, IntSupplier read, IntConsumer edit,
                       IntSupplier defaultValue, IntFunction<String> format) {
        Context c = getContext();
        LinearLayout column = column(c);
        column.setBackground(block(c, PANEL, LINE));
        column.setPadding(dp(c, 6), dp(c, 2), dp(c, 6), 0);
        LinearLayout title = column(c);
        title.setPaddingRelative(dp(c, 2), dp(c, 2), dp(c, 2), 0);
        TextView label = label(c, name, DIM, 12);
        label.setEllipsize(android.text.TextUtils.TruncateAt.END);
        label.setTypeface(mono(c, true));
        title.addView(label, new LayoutParams(-1, 0, 1));
        TextView value = label(c, "", TEXT, 16);
        value.setEllipsize(android.text.TextUtils.TruncateAt.END);
        value.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        title.addView(value, new LayoutParams(-1, 0, 1.25f));
        column.addView(title, new LayoutParams(-1, dp(c, 36)));
        SeekBar fader = slider(c, high - low);
        fader.setContentDescription(name);
        fader.setKeyProgressIncrement(2);
        column.addView(fader, new LayoutParams(-1, dp(c, 20)));
        LayoutParams place = new LayoutParams(0, -2, 1);
        if (row.getChildCount() != 0) place.leftMargin = dp(c, GAP);
        row.addView(column, place);
        Fader control = new Fader(fader, label, value, low, read, format);
        BoxTouch tap = new BoxTouch(column);
        View.OnTouchListener touch = (view, event) -> {
            if (event.getActionMasked() != MotionEvent.ACTION_DOWN) return tap.event(event);
            if (!fader.isEnabled()) return false;
            int route = app.route, node = app.node, scene = app.sceneSlot, step = app.editStep;
            FizrState patch = app.patch;
            FizrScore score = app.score;
            boolean routeTarget = app.padEditsRoute;
            tap.begin(event, column, 0, () -> column.isShown() && fader.isEnabled()
                            && route == app.route && node == app.node && scene == app.sceneSlot && step == app.editStep
                            && patch == app.patch && score == app.score && routeTarget == app.padEditsRoute,
                    () -> {
                        edit.accept(defaultValue.getAsInt());
                        app.savePatch();
                        refresh();
                    }, sample -> {
                        if (view == fader) {
                            fader.onTouchEvent(sample);
                        } else {
                            // Anywhere on the card acts at the same horizontal point on the rail.
                            MotionEvent railEvent = MotionEvent.obtain(sample);
                            railEvent.setLocation(sample.getX() - fader.getLeft(), fader.getHeight() * .5f);
                            fader.onTouchEvent(railEvent);
                            railEvent.recycle();
                        }
                    });
            return true;
        };
        column.setOnTouchListener(touch);
        fader.setOnTouchListener(touch);
        controls.add(control);
        fader.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean user) {
                if (!user || rebuilding || !bar.isShown()) return;
                edit.accept(low + progress);
                value.setText(format.apply(low + progress));
                if (!bar.isPressed()) app.savePatch();
            }
            @Override public void onStartTrackingTouch(SeekBar bar) { lastFader[page] = name; }
            @Override public void onStopTrackingTouch(SeekBar bar) {
                app.savePatch();
                refresh();
            }
        });
        return control;
    }

    private Button stateKey(LinearLayout row, String label, Runnable action, IntSupplier state, Role role, int height) {
        Button b = key(getContext(), label, action);
        choices.add(new Choice(b, state, role));
        share(row, b, height);
        return b;
    }

    private int sceneIndex(int pad) { return app.scenePage * FizrScore.PAGE_SIZE + pad; }

    private Button sceneArrow(LinearLayout pager, String text, String description, int delta) {
        Button arrow = key(getContext(), text, () -> {
            app.scenePage = Math.max(0, Math.min(app.score.scenes.length / FizrScore.PAGE_SIZE - 1, app.scenePage + delta));
            refresh();
        });
        arrow.setContentDescription(description);
        pager.addView(arrow, new LayoutParams(-1, 0, 1));
        return arrow;
    }

    private Button choice(LinearLayout row, String name, Runnable action, IntSupplier test) {
        return stateKey(row, name, action, test, Role.FIELD, ACTION_HEIGHT);
    }

    private Button viewTab(LinearLayout row, String name, Runnable action, IntSupplier test) {
        return stateKey(row, name, action, test, Role.TAB, ACTION_HEIGHT);
    }

    private Button switchKey(LinearLayout row, String name, Runnable action, IntSupplier test) {
        return stateKey(row, name, action, test, Role.SWITCH, ACTION_HEIGHT);
    }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        return row;
    }

    private void share(LinearLayout row, View view, int height) {
        LayoutParams size = new LayoutParams(0, dp(getContext(), height), 1);
        if (row.getChildCount() != 0) size.leftMargin = dp(getContext(), 5);
        row.addView(view, size);
    }

    boolean navigate(KeyEvent event) {
        int key = event.getKeyCode();
        boolean activate = key == KeyEvent.KEYCODE_BUTTON_SELECT || key == KeyEvent.KEYCODE_DPAD_CENTER
                || key == KeyEvent.KEYCODE_BUTTON_A;
        int direction;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_LEFT: direction = View.FOCUS_LEFT; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: direction = View.FOCUS_RIGHT; break;
            case KeyEvent.KEYCODE_DPAD_UP: direction = View.FOCUS_UP; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: direction = View.FOCUS_DOWN; break;
            default:
                if (!activate) return false;
                direction = 0;
        }
        if (event.getAction() != KeyEvent.ACTION_DOWN) return true;
        View current = findFocus();
        if (current == null || current == this) {
            tabs[page].requestFocusFromTouch();
            return true;
        }
        if (activate) {
            if (!current.isEnabled()) return true;
            if (event.getRepeatCount() != 0) return true;
            boolean wasAdjusting = current == adjusting;
            endAdjustment();
            if (current instanceof SeekBar && !wasAdjusting) {
                adjusting = (SeekBar) current;
                for (Fader control : controls) {
                    if (control.slider == current) lastFader[page] = control.title.getText().toString();
                }
                adjusting.setBackground(block(getContext(), PANEL, HIT));
            } else if (!(current instanceof SeekBar)) current.performClick();
        } else if (current == adjusting) {
            int increment = adjusting.getKeyProgressIncrement();
            boolean coarse = direction == View.FOCUS_UP || direction == View.FOCUS_DOWN;
            adjusting.setKeyProgressIncrement(coarse ? increment * 10 : increment);
            int step = direction == View.FOCUS_UP || direction == View.FOCUS_RIGHT
                    ? KeyEvent.KEYCODE_DPAD_RIGHT : KeyEvent.KEYCODE_DPAD_LEFT;
            adjusting.onKeyDown(step, new KeyEvent(KeyEvent.ACTION_DOWN, step));
            adjusting.setKeyProgressIncrement(increment);
        } else {
            endAdjustment();
            View next = FocusFinder.getInstance().findNextFocus(this, current, direction);
            if (next != null && next.isEnabled()) next.requestFocusFromTouch();
        }
        return true;
    }

    void focusControls(boolean enabled) {
        endAdjustment();
        setDescendantFocusability(enabled ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (enabled) {
            tabs[page].requestFocusFromTouch();
        } else {
            View focused = findFocus();
            if (focused != null) focused.clearFocus();
        }
    }


    private void endAdjustment() {
        if (adjusting == null) return;
        adjusting.setBackground(null);
        adjusting = null;
    }

    void refresh() {
        if (rebuilding || refreshing) return;
        if (!app.controlClipPage && page == 1 && shownNode != app.node) {
            endAdjustment();
            buildPage();
            return;
        }
        refreshing = true;
        try {
            refreshControls();
        } finally {
            refreshing = false;
        }
    }

    private void refreshControls() {
        if (soundName!=null) {
            String engine=ENGINES[app.displayedValue(node(shownNode,KIND))];
            if (!engine.contentEquals(soundName.getText())) soundName.setText(engine);
        }
        boolean clip = app.controlClipPage;
        for (Runnable update : variantUpdates) update.run();
        if (insertBypass != null) available(insertBypass, app.displayedValue(baySlot(shownNode, app.baySlot)) != 0);
        boolean contextVisible = clip || clipEditorPage() || page == SCENES_PAGE;
        stopClip.setVisibility(!clip && clipEditorPage() && app.recordClipSlot >= 0 ? VISIBLE : GONE);
        buttonText(controlClip, clip ? "BACK" : app.recordClipSlot >= 0 ? "BACK TO CLIP" : "CONTROL CLIP");
        if (contextVisible) {
            String focus = app.matrixFocus ? "MATRIX" : "PANEL";
            String route = (app.route % NODES + 1) + " → " + (app.route / NODES + 1);
            String target = clip || page == SCENES_PAGE ? (clip ? "CLIP · SCENE " : "SCENE ") + number(app.sceneSlot)
                    : page == FX_PAGE ? FX_SECTIONS[fxSection] : page == 1 || page == MIX_PAGE ? "NODE " + (app.node + 1) : "ROUTE " + route;
            if (!clip && page == 0) {
                if (patchTab == 2) target = "SEND · NODE " + (app.node + 1);
                else if (patchTab == 1) target = structureKind == 2 ? "HUB · NODE " + (app.node + 1) : "STRUCTURE";
                else if (!app.padEditsRoute) target = "BRUSH";
            }
            if (!clip && page==1 && nodeTab==2 && app.bayJack<0) {
                int kind=app.displayedValue(baySlot(app.node,app.baySlot));
                target="N"+(app.node+1)+" "+(char)('A'+app.baySlot)+" · "+(app.choosingInsert?"CHOOSE INSERT":BAY_NAMES[kind].toUpperCase(Locale.US));
            }
            if (app.recordClipSlot >= 0) target += " · REC";
            String title = clip ? "SC " + number(app.sceneSlot) + " · " + app.selectedClip().controlCount() + " PARAMS"
                    : page==1 && nodeTab==2 ? target : focus + " / " + target;
            if (!title.contentEquals(contextTitle.getText())) contextTitle.setText(title);
            contextTitle.setTextColor(app.recordClipSlot >= 0 ? DANGER : TEXT);
        } else if (!contextVisible) {
            String title = page == SETUP_PAGE && setup != Setup.HOME ? "SETUP / " + setup.name() : PAGES[page];
            if (!title.contentEquals(contextTitle.getText())) contextTitle.setText(title);
            contextTitle.setTextColor(TEXT);
        }
        for (Fader control : controls) {
            if (control.slider.isPressed()) continue;
            int value = control.read.getAsInt();
            boolean changed = value != control.shown;
            if (changed) {
                control.shown = value;
                control.slider.setProgress(value - control.low);
            }
            int base = control.base == null ? value : control.base.getAsInt();
            if (changed || base != control.shownBase
                    || (control.slider == motionRateControl && motionRange != app.displayedValue(FAST))) {
                control.shownBase = base;
                control.label.setTextColor(base == value ? TEXT : 0xff8ee6ce);
                control.label.setText(control.format.apply(value)
                        + (base == value ? "" : " / BASE " + control.format.apply(base)));
            }
        }
        motionRange = app.displayedValue(FAST);
        for (Choice choice : choices) {
            int selected = choice.test.getAsInt();
            if (selected != choice.shown) {
                choice.shown = selected;
                Button b = choice.button;
                boolean on = selected != 0;
                switch (choice.role) {
                    case TAB:
                        tab(b, on);
                        break;
                    case SCENE:
                        sceneSlot(b, (selected & 1) != 0, (selected & 2) != 0);
                        break;
                    case RECORDING:
                        action(b, on ? RECORD : PANEL, on ? BACK : TEXT);
                        b.setSelected(on);
                        break;
                    case SWITCH:
                        if (b == helperControl) {
                            b.setBackground(PopupInk.field(getContext()));
                            b.setSelected(on);
                            b.setTextColor(on ? HIT : DIM);
                            buttonText(b, on ? "HELPER TEXT ON" : "HELPER TEXT OFF");
                        } else toggle(b, on, b == muteControl ? RECORD : HIT);
                        if (b == muteControl) buttonText(b, on ? "M ON" : "M OFF");
                        if (b == soloControl) buttonText(b, on ? "S ON" : "S OFF");
                        if (b == motionHold) buttonText(b, on ? "HOLD ON" : "HOLD OFF");
                        break;
                    case FIELD:
                        option(b, on);
                        break;
                }
            }
        }
        refreshScore();
        refreshProject();
        if (undoRandom != null) {
            boolean available = app.canUndoRandomize();
            available(undoRandom, available);
        }
        if(undoStructure!=null) available(undoStructure,app.canUndoStructure());
        int state = app.running ? 1 : 0;
        if (runStyle != state) {
            runStyle = state;
            run.setText(app.running ? "Ⅱ PAUSE" : "▶ RUN");
            transport(run, app.running);
        }
        app.refreshSequenceEditor();
        int surface = app.mixerOpen || app.sequenceEditorOpen() ? -1 : app.surfaceIndex();
        if (surface != surfaceStyle) {
            surfaceStyle = surface;
            for (int i = 0; i < surfaceTabs.length; i++) tab(surfaceTabs[i], i == surface);
        }
        if (filterFrequency != null) {
            boolean enabled = app.displayedValue(FILTER) != 0;
            available(filterFrequency.slider, enabled);
            available(filterBlend.slider, enabled);
        }
        status();
    }

    void status() {
        String text = app.status;
        int sounding = app.playingStep;
        if (app.isSequencing() && sounding >= 0 && sounding < app.score.length)
            text = (app.sequencePaused ? "PAUSED " : "") + "STEP " + number(sounding) + "/" + number(app.score.length)
                    + " · " + app.score.title(app.playingSlot);
        if (!app.fileNotice.isEmpty()) text = app.fileNotice;
        if (!app.statusError && (app.recordClipSlot >= 0 || clipProgress != null)) text = app.clipStatus();
        if (clipProgress != null) clipProgress.setProgress(Math.max(0, app.clipPosition()));
        if (app.recording.active()) text = app.recording.status();
        if (!text.contentEquals(readout.getText())) readout.setText(text);
        readout.setTextColor(app.statusError || app.recordClipSlot >= 0 || app.recording.active() ? DANGER : DIM);
    }

    private static final class Fader {
        final SeekBar slider;
        final TextView title, label;
        final int low;
        final IntSupplier read;
        final IntFunction<String> format;
        IntSupplier base;
        int shown = Integer.MIN_VALUE, shownBase = Integer.MIN_VALUE;

        Fader(SeekBar slider, TextView title, TextView label, int low, IntSupplier read, IntFunction<String> format) {
            this.slider = slider;
            this.title = title;
            this.label = label;
            this.low = low;
            this.read = read;
            this.format = format;
        }
    }

    private enum Role { TAB, SCENE, RECORDING, SWITCH, FIELD }

    private static final class Choice {
        final Button button;
        final IntSupplier test;
        int shown = -1;

        final Role role;

        Choice(Button button, IntSupplier test, Role role) {
            this.role = role;
            this.button = button;
            this.test = test;
        }
    }
}
