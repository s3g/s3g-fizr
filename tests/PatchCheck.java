package com.s3g.fizr;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.Random;

import static com.s3g.fizr.FizrState.*;

public final class PatchCheck {
    private static void checkNetworkTools() throws IOException {
        FizrState p=new FizrState();
        p.set(node(3,TUNE),88);
        String old=String.join(",",Arrays.copyOf(p.encode().split(","),LEGACY_COUNT+1));
        if(!Arrays.equals(decode(old).value,p.value)) throw new AssertionError("Previous project defaults");
        p.set(baySlot(7,2),BAY_FREQ_SHIFT);p.set(bayFx(7,2)+13,-500);p.set(bayWire(4,1),18);
        String previous=String.join(",",Arrays.copyOf(p.encode().split(","),REACTIVE_BUS+1));
        if(!Arrays.equals(decode(previous).value,p.value)) throw new AssertionError("Existing patchbay project migration");
        p.set(baySlot(7,2),BAY_REACTIVE);p.set(reactiveSlot(7,2)+3,87);
        p.set(BUS_INSERT,BUS_REACTIVE);p.set(REACTIVE_BUS+1,36);
        String v41=String.join(",",Arrays.copyOf(p.encode().split(","),GRAIN_SLOTS+1));
        if(!Arrays.equals(p.value,decode(v41).value)) throw new AssertionError("test.41 granular defaults");
        p.set(baySlot(0,0),BAY_GRAINS); p.set(grainSlot(0,0)+2,-17);
        p.set(baySlot(7,2),BAY_PULSAR); p.set(grainSlot(7,2)+12,4);
        int grainSize=grainSlot(0,0), pulseForm=grainSlot(7,2)+9, pulseSize=pulseForm+1;
        p.set(grainSize,2000); p.set(pulseSize,2000); p.set(pulseForm,-10);
        float[] granularPatch=new float[COUNT];
        p.pack(granularPatch);
        if(granularPatch[grainSize]!=2000 || granularPatch[pulseSize]!=2000 || Math.abs(granularPatch[pulseForm]+.1f)>.00001f)
            throw new AssertionError("Two-second window settings lost on the way to DSP");
        p.set(BUS_INSERT,BUS_WEAVE); p.set(WEAVE_RETURN,1425);
        if(!Arrays.equals(p.value,decode(p.encode()).value)) throw new AssertionError("Granular patch recall");
        FizrState before=p.copy();
        p.structure(2,3,100);
        if(p.value[route(1,3)]==0 || p.value[route(5,7)]!=0 || !Arrays.equals(
                Arrays.copyOfRange(before.value,MOTION,COUNT),Arrays.copyOfRange(p.value,MOTION,COUNT)))
            throw new AssertionError("Hub changed a sound or missed its target");
        FizrClip clip=new FizrClip(); FizrClipUndo undo=new FizrClipUndo();
        if(!undo.hit(clip,FizrClip.STRIKE_EVENT,0,1) || !undo.hit(clip,FizrClip.STRIKE_EVENT,0,4)
                || !undo.undo(clip,p)) throw new AssertionError("Hit undo");
        undo.hit(clip,FizrClip.FRACTURE_EVENT,1024,64);undo.hit(clip,FizrClip.CUT_EVENT,2048,130);
        clip.record(detail(7,SHIFT_HZ),42,-1,-100,-145);
        int burst = 238015; // Last legacy Burst recipe in saved clips.
        if (FizrClip.event(burst + 1) || !FizrClip.event(8192) || FizrClip.event(8191))
            throw new AssertionError("Burst event limits");
        undo.hit(clip, burst, 4095, 3);
        undo.hit(clip, burst, 4095, 4);
        if (!undo.undo(clip, p) || clip.lanes.get(burst).get(4095) != 3)
            throw new AssertionError("Burst target undo");
        FizrScore score=new FizrScore(); score.scenes[0]=p; score.clips[0][0]=clip;
        ByteArrayOutputStream bytes=new ByteArrayOutputStream();
        new FizrProject(p,score,0,0,0,0,false,false,false,false).write(bytes);
        FizrProject reopened=FizrProject.read(new ByteArrayInputStream(bytes.toByteArray()));
        if(!Arrays.equals(reopened.patch.value,p.value) || !Arrays.equals(reopened.score.scenes[0].value,p.value))
            throw new AssertionError("Reactive phase controls lost on reload");
        FizrClip restored=reopened.score.clips[0][0];
        if(!restored.encode().equals(clip.encode()) || restored.hits()!=4 || restored.controlCount()!=1)
            throw new AssertionError("Clip events lost in project");
        float[] packet=new float[FizrClip.PACKED_SIZE];restored.pack(packet);
        int last=2+(int)(packet[1]-1)*3;
        if(packet[last]!=burst || packet[last+1]!=4095 || packet[last+2]!=3
                || packet[last-3]!=FizrClip.CUT_EVENT || packet[last-1]!=130) throw new AssertionError("Cut mask packing");
    }

    private static void checkSoundCopy() {
        for (int engine=0; engine<ENGINES.length; engine++) for (int link=0; link<=1; link++) {
            FizrState original=new FizrState();
            for (int id=0;id<COUNT;id++) original.set(id,minimum(id));
            int src=7,dst=0;
            original.set(node(src,KIND),engine);
            original.set(node(src,TUNE),-75);
            original.set(node(src,DRIVE),98);
            original.set(node(src,MATERIAL),54);
            for(int i=0;i<DETAIL_STRIDE;i++) original.set(detail(src,i),maximum(detail(src,i)));
            original.set(detail(src,FISSURE_FREE),link);
            original.set(detail(src,SHIFT_FREE),link);
            for(int i=0;i<RADIO_STRIDE;i++) original.set(radio(src,i),32+i);
            for(int i=0;i<NATURE_STRIDE;i++) original.set(nature(src,i),62+i);
            for(int field:ENGINE_FIELDS[engine]) original.set(ext(src,field),Math.max(1,maximum(ext(src,field))/2));
            FizrNodeSound sound=new FizrNodeSound(src,id->original.value[id]);
            FizrState expected=original.copy();
            expected.set(node(dst,KIND),engine);
            for(int i=DRIVE;i<=MATERIAL;i++) expected.set(node(dst,i),original.value[node(src,i)]);
            if(engine>=1 && engine<=3) {
                for(int i=engine==1?FISSURE_FREE:SHIFT_FREE; i<=(engine==1?SENSITIVITY:SHIFT_REGEN); i++)
                    expected.set(detail(dst,i),original.value[detail(src,i)]);
            }
            if(engine>=PICKUP && engine<=BLEED) {
                for(int i=2*(engine-PICKUP);i<2*(engine-PICKUP)+2;i++) expected.set(radio(dst,i),original.value[radio(src,i)]);
                expected.set(nature(dst,engine-PICKUP),original.value[nature(src,engine-PICKUP)]);
            } else if(engine==DAWN || engine==HISS) {
                int start=engine==DAWN?3:7;
                for(int i=start;i<start+4;i++) expected.set(nature(dst,i),original.value[nature(src,i)]);
            }
            for(int field:ENGINE_FIELDS[engine]) expected.set(ext(dst,field),original.value[ext(src,field)]);
            FizrState exact=original.copy();
            sound.paste(dst,0,null,exact::set);
            if(!Arrays.equals(exact.value,expected.value)) throw new AssertionError("Wrong exact copy "+ENGINES[engine]);
            for(int range:new int[]{1,8,25}) {
                FizrState varied=original.copy();
                sound.paste(dst,range,new Random(1045),varied::set);
                for(int id=0;id<COUNT;id++) {
                    if(varied.value[id]==expected.value[id]) continue;
                    boolean adjustable=id==node(dst,DRIVE) || id==node(dst,MATERIAL)
                            || id==node(dst,TUNE) && !((engine==2 || engine==3) && link==1);
                    if(engine==1 && link==1) adjustable|=id>=detail(dst,RING_TIME) && id<=detail(dst,SENSITIVITY);
                    if((engine==2 || engine==3) && link==1) adjustable|=id>=detail(dst,SHIFT_HZ) && id<=detail(dst,SHIFT_REGEN);
                    if(id>=RADIO) adjustable=expected.value[id]!=original.value[id];
                    if(id==ext(dst,WORD) || id==ext(dst,DIVIDE)) adjustable=false;
                    if(!adjustable || Math.abs(varied.value[id]-expected.value[id])>(maximum(id)-minimum(id))*range/100)
                        throw new AssertionError("Variation outside sound or range: "+ENGINES[engine]+" "+id);
                }
                if(Arrays.equals(varied.value,expected.value)) throw new AssertionError("No variation "+ENGINES[engine]);
                sound.paste(dst,0,null,varied::set);
                if(!Arrays.equals(varied.value,expected.value)) throw new AssertionError("Source snapshot drifted");
                if(sound.paste(src,range,new Random(0),varied::set)) throw new AssertionError("Self-paste");
            }
        }
    }

    private static void checkInsertRolls(String audioFile) throws IOException {
        int typesSeen = 0;
        boolean thirdSlot = false, upward = false, downward = false;
        FizrInsertRandomizer roller = new FizrInsertRandomizer();
        try (java.io.PrintWriter audio = new java.io.PrintWriter(audioFile, "UTF-8")) {
            for (int seed = 0; seed < 256; seed++) {
                int selected = seed % NODES;
                FizrState patch = new FizrFactory(seed % FizrFactory.NAMES.length).patch;
                FizrState original = patch.copy();
                roller.roll(patch, selected, new Random(seed));
                int wet = 0, wireCount = 0;
                boolean[][] reachable = new boolean[NODES][NODES];
                for (int n = 0; n < NODES; n++) {
                    int depth = 0, used = 0, incoming = 0;
                    for (int s = 0; s < 3; s++) {
                        int slot = baySlot(n,s), type = patch.value[slot];
                        if (type == 0) continue;
                        if (s != depth || (used & (1 << type)) != 0 || patch.value[slot+INSERT_BYPASS] != 0
                                || patch.value[slot+INSERT_TRIM] > 0) throw new AssertionError("Invalid insert chain");
                        used |= 1 << type;
                        depth++;
                    }
                    typesSeen |= used;
                    if (depth > 0) wet++;
                    if (depth == 3) thirdSlot = true;
                    if (n == selected && depth < 2) throw new AssertionError("Missing selected chain");
                    for (int j = 0; j < 4; j++) {
                        int wire = bayWire(n,j), from = patch.value[wire]-1;
                        if (from < 0) continue;
                        int src = from/4, tap = from%4;
                        if (src == n || tap == 0 || patch.value[baySlot(src,tap-1)] == 0 || j >= depth
                                || patch.value[wire+1] < 16 || patch.value[wire+1] > 34 || patch.value[wire+2] != 0)
                            throw new AssertionError("Invalid generated cable");
                        reachable[src][n] = true;
                        upward |= src > n; downward |= src < n;
                        wireCount++; incoming++;
                    }
                    if (incoming > 1) throw new AssertionError("Too many feeds");
                }
                if (wet < 4 || wet > 6 || wireCount < 2 || wireCount > 4) throw new AssertionError("Bay density");
                for (int k = 0; k < NODES; k++) for (int a = 0; a < NODES; a++) for (int b = 0; b < NODES; b++)
                    reachable[a][b] |= reachable[a][k] && reachable[k][b];
                for (int n = 0; n < NODES; n++) if (reachable[n][n]) throw new AssertionError("Insert cycle");
                for (int id = 0; id < COUNT; id++) {
                    boolean bay = (id >= INSERT && id < LEGACY_COUNT) || (id >= BAY && id < REACTIVE_BUS) || id >= REACTIVE_SLOTS;
                    if (!bay && original.value[id] != patch.value[id]) throw new AssertionError("Touched non-insert control");
                }
                if (!Arrays.equals(patch.value, decode(patch.encode()).value)) throw new AssertionError("Insert recall");
                if (seed < 8) {
                    float[] packed = new float[COUNT];
                    patch.pack(packed);
                    for (float v : packed) audio.print(v+" ");
                    audio.println();
                }
                FizrState rerolled = patch.copy();
                roller.roll(patch, selected, new Random(seed+11));
                if (!roller.undo(patch) || !Arrays.equals(patch.value, rerolled.value)) throw new AssertionError("Reroll undo");
                FizrState repeat = original.copy();
                roller.roll(repeat, selected, new Random(seed));
                if (!Arrays.equals(repeat.value, patch.value) || roller.undo(patch)) throw new AssertionError("Seed or patch ownership");
                if (!roller.undo(repeat) || !Arrays.equals(repeat.value, original.value) || roller.canUndo(repeat))
                    throw new AssertionError("Restore original insert patch");
            }
        }
        if (typesSeen != (1 << BAY_TYPES.length)-2 || !thirdSlot || !upward || !downward)
            throw new AssertionError("Insert roll diversity");
        FizrState patch = new FizrState();
        roller.roll(patch, 3, new Random(42));
        int slot = baySlot(3,0), type = patch.value[slot];
        patch.set(slot+INSERT_TRIM, -17); patch.set(OUT, 21);
        roller.undo(patch);
        if (patch.value[slot] != type || patch.value[slot+INSERT_TRIM] != -17 || patch.value[OUT] != 21)
            throw new AssertionError("Undo clobbered subsequent edits");
    }

    private static void checkWholePatchProfiles(String dump) throws IOException {
        FizrState current = new FizrFactory(1).patch;
        current.set(OUT,49); current.set(MUTE+2,1); current.set(SOLO+5,1);
        String before = current.encode();
        try (java.io.PrintWriter out = new java.io.PrintWriter(dump,"UTF-8")) {
            for (int seed=0;seed<128;seed++) {
                for (FizrPatchProfile profile : FizrPatchProfile.values()) {
                    boolean low=profile==FizrPatchProfile.LOW, high=profile==FizrPatchProfile.HIGH;
                    FizrState p=profile.generate(current,new Random(seed));
                    if (p.value[OUT]!=49 || !Arrays.equals(Arrays.copyOfRange(p.value,MUTE,FILTER),
                            Arrays.copyOfRange(current.value,MUTE,FILTER)) || !before.equals(current.encode()))
                        throw new AssertionError("Overwrote monitor settings or input patch");
                    double hz=(p.value[FAST]==0?.03125:.25)*Math.pow(2,8*p.value[RATE]*.01);
                    if (!(low ? hz>.05 && hz<.41 : high ? hz>5 && hz<32 : hz>=.5 && hz<4))
                        throw new AssertionError("Motion rate for "+profile+": "+hz);
                    int kinds=0, wetRows=0, cables=0;
                    for (int n=0;n<NODES;n++) {
                        int cross=0;
                        for(int source=0;source<NODES;source++) {
                            int id=route(n,source);
                            if (p.value[id]!=0 && source!=n) cross++;
                            if ((p.value[id]==0)!=(p.value[MOTION+id]==0)) throw new AssertionError("Weight on disconnected route");
                        }
                        if (p.value[route(n,(n+NODES-1)%NODES)]==0 || p.value[route(n,n)]<=0
                                || !(low ? cross==1 : high ? cross>=4 && cross<=5 : cross>=2 && cross<=3))
                            throw new AssertionError("Routing density for "+profile);
                        kinds |= 1 << p.value[node(n,KIND)];
                        if (p.value[baySlot(n,0)]!=0) wetRows++;
                        for (int j=0;j<4;j++) if(p.value[bayWire(n,j)]!=0) cables++;
                    }
                    if(Integer.bitCount(kinds)!=8 || !(low ? wetRows<=3 && cables==1 : high ?
                            wetRows==6 && cables>=3 : wetRows>=4 && wetRows<=5 && cables==2))
                        throw new AssertionError("Node sounds or insert density for "+profile);
                    if (!Arrays.equals(p.value,decode(p.encode()).value)
                            || !Arrays.equals(p.value,profile.generate(current,new Random(seed)).value))
                        throw new AssertionError("Recall or reproducibility for "+profile);
                    if(seed<4) {
                        // Audition the full instrument at its ordinary main level.
                        p.keepMonitorSettings(new FizrState());
                        float[] packed=new float[COUNT]; p.pack(packed);
                        for(float f:packed) out.print(f+" ");
                        out.println();
                    }
                }
            }
        }
        System.out.println("Whole patch profiles · 384 seeded builds, motion ranges, connected routes, monitor settings and recall");
    }

    private static void checkFactory(String dump) throws IOException {
        FizrScore score=new FizrScore();
        score.scenes[1]=new FizrState();
        score.names[1]="Keep me";
        score.ensureSlot(7);
        score.scenes[7]=new FizrState();
        String saved=score.scenes[1].encode();
        for(String label:BAY_TYPES) if(label.length()>5) throw new AssertionError("Long patchbay label: "+label);
        try(java.io.PrintWriter out=new java.io.PrintWriter(dump,"UTF-8")) {
            out.println(FizrFactory.NAMES.length+" "+COUNT);
            for(int i=0;i<FizrFactory.NAMES.length;i++) {
                int slot=FizrFactory.add(score,i,0);
                if(slot==0 || slot==1 || slot==7) throw new AssertionError("Overwrote occupied or editing slot");
                FizrState p=score.scenes[slot]; FizrClip c=score.clips[slot][0];
                if(!Arrays.equals(p.value,decode(p.encode()).value) || !c.encode().equals(FizrClip.decode(c.encode()).encode())
                        || !c.enabled || c.pointCount()==0) throw new AssertionError("Factory scene recall");
                float[] patch=new float[COUNT], clip=new float[FizrClip.PACKED_SIZE];
                int modules=0,cables=0;
                for(int n=0;n<NODES;n++) {
                    for(int s=0;s<3;s++) if(p.value[baySlot(n,s)]!=0) modules++;
                    for(int j=0;j<4;j++) if(p.value[bayWire(n,j)]!=0 && p.value[bayWire(n,j)+1]>0) cables++;
                }
                if(p.value[BUS_INSERT]==BUS_REACTIVE) {
                    if(p.value[BUS_DEST]!=0 || p.value[BUS_SEND+1]==0 || p.value[route(1,0)]==0 || c.hits()!=1)
                        throw new AssertionError("Reactive return scene needs a closed path and one seed");
                } else if(modules<2 || cables<1) throw new AssertionError("Unpatched factory scene "+FizrFactory.NAMES[i]);
                p.pack(patch); c.pack(clip);
                for(float f:patch) out.print(f+" ");
                for(int k=0;k<2+(int)clip[1]*3;k++) out.print(clip[k]+" ");
                out.println();
            }
            int again=FizrFactory.add(score,0,0);
            score.scenes[again].set(ext(1,DIVIDE),13);
            if(score.scenes[2].value[ext(1,DIVIDE)]!=3 || !saved.equals(score.scenes[1].encode())
                    || score.scenes[0]!=null) throw new AssertionError("Factory copy isolation");
        }
        FizrState p=new FizrState(); p.set(nature(7,10),74); p.set(node(7,KIND),HISS);
        String previous=String.join(",",Arrays.copyOf(p.encode().split(","),EXT+1));
        if(!Arrays.equals(p.value,decode(previous).value)) throw new AssertionError("Previous radio project migration");
    }

    private static void checkFullClip() {
        FizrClip clip = new FizrClip();
        int nextControl = 0;
        for (int i = 0; i < FizrClip.POINTS / 2; i++) {
            if (nextControl == OUT) nextControl++;
            clip.record(nextControl++, 1, -1, 0, 1);
        }
        String full = clip.encode();
        clip.record(nextControl, 30, -1, 0, 12);
        if (!clip.encode().equals(full)) throw new AssertionError("Full clip changed on a new lane");
        clip.record(0, 0, -1, 1, 2);
        clip.record(nextControl, 0, -1, 0, 3);
        clip.record(nextControl, 1, 0, 3, 4);
        if (clip.pointCount() != FizrClip.POINTS || clip.lanes.get(nextControl).size() != 1
                || clip.lanes.get(nextControl).get(0) != 3)
            throw new AssertionError("Full clip lost a recorded endpoint");
        clip.pack(new float[FizrClip.PACKED_SIZE]);
    }

    public static void main(String[] args) throws IOException {
        if(args.length>0) checkFactory(args[0]);
        if(args.length>1) checkInsertRolls(args[1]);
        if(args.length>2) checkWholePatchProfiles(args[2]);
        checkSoundCopy();
        checkFullClip();
        FizrState held = new FizrState();
        held.set(PUCK_MASK, 75);
        held.set(PUCK_EDGE, 18);
        held.set(PUCK_TOUCH, 7);
        held.set(PUCK_WINDOW,83);
        held.set(PUCK_GRAIN_Z,39);
        FizrState recalled = decode(held.encode());
        if (recalled.value[PUCK_TOUCH] != 0 || recalled.value[PUCK_MASK] != 75 || recalled.value[PUCK_EDGE] != 18)
            throw new AssertionError("Puck recall");
        if (recalled.value[PUCK_WINDOW]!=83 || recalled.value[PUCK_GRAIN_Z]!=39) throw new AssertionError("Puck XYZ recall");
        FizrState twoPucks=decode(String.join(",",Arrays.copyOf(held.encode().split(","),PUCK_WINDOW+1)));
        if(twoPucks.value[PUCK_GRAIN]!=held.value[PUCK_GRAIN] || twoPucks.value[PUCK_WINDOW]!=50 || twoPucks.value[PUCK_GRAIN_Z]!=0)
            throw new AssertionError("Two-puck project migration");
        FizrState spliceOnly = decode(String.join(",", Arrays.copyOf(held.encode().split(","), PUCK_GRAIN+1)));
        if (spliceOnly.value[PUCK_GRAIN]!=0 || spliceOnly.value[PUCK_MASK]!=75)
            throw new AssertionError("Previous puck scenes keep splice sound and mask");
        if (new FizrState().value[PUCK_GRAIN]!=60) throw new AssertionError("New scene grain amount");
        FizrState prior = decode(String.join(",", Arrays.copyOf(held.encode().split(","), PUCK_RATE+1)));
        if (prior.value[PUCK_MASK] != 255 || prior.value[PUCK_TOUCH] != 0) throw new AssertionError("Legacy cut mask");
        FizrState previousBuild=decode(String.join(",", Arrays.copyOf(held.encode().split(","),RELAY_MODE+1)));
        if (previousBuild.value[PUCK_GRAIN_Z]!=39 || previousBuild.value[RELAY_HOPS]!=1)
            throw new AssertionError("test.22 scene migration");
        held.set(RELAY_MODE+1,3); held.set(RELAY_HOLD+1,1); held.set(RELAY_HOPS,3); held.set(RELAY_DELAY,120);
        FizrState savedRelay=decode(held.encode());
        if (savedRelay.value[RELAY_MODE+1]!=3 || savedRelay.value[RELAY_HOLD+1]!=0
                || savedRelay.value[RELAY_HOPS]!=3 || savedRelay.value[RELAY_DELAY]!=120)
            throw new AssertionError("Relay scene recall");
        FizrClip relayClip=new FizrClip();
        relayClip.hit(FizrClip.RELAY_BASE+240,100,72,null);
        if (FizrClip.decode(relayClip.encode()).lanes.get(FizrClip.RELAY_BASE+240).get(100)!=72)
            throw new AssertionError("Relay clip event round trip");
        FizrState priorRelay = decode(String.join(",", Arrays.copyOf(held.encode().split(","), RADIO+1)));
        if (priorRelay.value[RELAY_DELAY] != 120 || priorRelay.value[radio(7,5)] != RADIO_DEFAULTS[5])
            throw new AssertionError("test.24 project migration");
        for (int n=0; n<NODES; n++) {
            held.set(node(n,KIND), PICKUP+n%3);
            for (int f=0; f<RADIO_STRIDE; f++) held.set(radio(n,f), 11*n+f);
        }
        FizrState priorRadio=decode(String.join(",",Arrays.copyOf(held.encode().split(","),NATURE+1)));
        if(priorRadio.value[radio(7,5)]!=82 || priorRadio.value[node(5,KIND)]!=BLEED || priorRadio.value[nature(5,2)]!=0)
            throw new AssertionError("test.25 radio migration");
        held.set(node(6,KIND),DAWN); held.set(node(7,KIND),HISS); held.set(nature(7,10),86);
        FizrScore radioScore = new FizrScore();
        radioScore.scenes[0] = held.copy();
        radioScore.clips[0][0] = new FizrClip();
        radioScore.clips[0][0].record(radio(7,5), 128, -1, 82, 23);
        ByteArrayOutputStream radioBytes = new ByteArrayOutputStream();
        new FizrProject(held,radioScore,0,0,0,0,false,false,false,false).write(radioBytes);
        FizrProject restoredRadio = FizrProject.read(new ByteArrayInputStream(radioBytes.toByteArray()));
        if (!restoredRadio.patch.encode().equals(held.encode()) ||
                !restoredRadio.score.scenes[0].encode().equals(held.encode()) ||
                restoredRadio.score.clips[0][0].lanes.get(radio(7,5)).get(128) != 23)
            throw new AssertionError("Radio patch, scene and clip round trip");
        checkNetworkTools();
        FizrState patch = new FizrState();
        int slot = FizrState.route(6, 2);
        patch.set(slot, -74);
        patch.set(FizrState.MOTION + slot, 31);
        patch.set(FizrState.node(6, FizrState.KIND), 3);
        patch.set(FizrState.HOLD, 1);
        FizrState recall = FizrState.decode(patch.encode());
        if (!Arrays.equals(recall.value, patch.value)) throw new AssertionError("Patch recall");
        float[] frame = new float[FizrState.COUNT];
        recall.pack(frame);
        if (Math.abs(frame[slot] + .74f) > .00001f
                || Math.abs(frame[FizrState.MOTION + slot] - .31f) > .00001f
                || frame[FizrState.node(6, FizrState.KIND)] != 3
                || frame[FizrState.HOLD] != 1) throw new AssertionError("Audio parameters");
        if (!Arrays.equals(FizrState.decode(patch.encode().replace(",-74,", ",broken,")).value, new FizrState().value)) {
            throw new AssertionError("Invalid saved patch did not restore defaults");
        }
        int insertNode = NODES - 1;
        patch.set(insert(insertNode, INSERT_TYPE), 4);
        patch.set(insertMacro(insertNode, 4, 2), -64);
        patch.set(insert(insertNode, INSERT_TRIM), -7);
        patch.set(insertMacro(insertNode, 1, 0), 36);
        patch.pack(frame);
        FizrState unpacked = new FizrState();
        unpacked.unpack(frame);
        if (!Arrays.equals(unpacked.value, patch.value) || frame[insert(insertNode, INSERT_TYPE)] != 4
                || frame[insert(insertNode, INSERT_TRIM)] != -7 || Math.abs(frame[insertMacro(insertNode, 4, 2)] + .64f) > .00001f)
            throw new AssertionError("Insert macro packing, type or trim");
        FizrState old = decode(String.join(",", Arrays.copyOf(patch.encode().split(","), INSERT + 1)));
        if (!Arrays.equals(Arrays.copyOf(old.value, INSERT), Arrays.copyOf(patch.value, INSERT))
                || !Arrays.equals(Arrays.copyOfRange(old.value, INSERT, COUNT), Arrays.copyOfRange(new FizrState().value, INSERT, COUNT)))
            throw new AssertionError("Prior scenes must keep exact controls and start with dry inserts");
        FizrState v31=decode(String.join(",",Arrays.copyOf(patch.encode().split(","),BAY+1)));
        if(v31.value[baySlot(insertNode,0)]!=4 || v31.value[baySlot(insertNode,1)]!=0
                || v31.value[bayWire(insertNode,2)]!=0) throw new AssertionError("Slot A migration");
        FizrState bay=v31.copy();
        bay.set(baySlot(6,2),8); bay.set(bayFx(6,2)+13,-343); bay.set(bayFx(6,2)+14,-48);
        bay.set(bayWire(0,3),32); bay.set(bayWire(0,3)+1,75); bay.set(bayWire(0,3)+2,1);
        float[] exported=new float[COUNT]; bay.pack(exported); FizrState loaded=new FizrState(); loaded.unpack(exported);
        if(COUNT>=FizrClip.STRIKE_EVENT || !Arrays.equals(bay.value,loaded.value)
                || !Arrays.equals(bay.value,decode(bay.encode()).value)) throw new AssertionError("Patchbay round trip");
        projectRoundTrip(bay);
        randomization(patch);
        sceneScore(patch);
        largeLibrary();
        FizrState settings = new FizrState();
        String[] previous = Arrays.copyOf(settings.encode().split(","), DELAY_TONE + 1);
        previous[DECAY + 1] = "55";
        previous[VERB_TONE + 1] = "80";
        previous[FEEDBACK + 1] = "100";
        FizrState migrated = FizrState.decode(String.join(",", previous));
        FizrClip oldClip = FizrClip.decode("4000,1;" + DECAY + ",0,55;" + VERB_TONE + ",20,80");
        if (oldClip.lanes.get(DECAY).get(0) != migrated.value[DECAY] || migrated.value[DECAY] < 800
                || oldClip.lanes.get(VERB_TONE).get(20) != 20 || migrated.value[FEEDBACK] != 88)
            throw new AssertionError("test.7 send migration");
        if (!oldClip.encode().equals(FizrClip.decode(oldClip.encode()).encode()))
            throw new AssertionError("Send clip migrated twice");
        controlClip();
        undoTake();
        projectRoundTrip(patch);
        panState(patch);
        sequenceSpectrum();
        stereoScope();
        System.out.println("Patch round trip · signed route and motion weight, node mode, malformed input");
    }

    private static void sequenceSpectrum() {
        FizrSpectrum spectrum = new FizrSpectrum();
        for (int rate : new int[]{48000, 96000}) {
            int count = rate == 48000 ? 2048 : 4096;
            float[] stereo = new float[count * 2];
            float frequency = 2_343.75f;
            for (int i = 0; i < count; i++) {
                float sample = .16f * (float) Math.sin(2 * Math.PI * frequency * i / rate);
                stereo[i * 2] = sample;
                stereo[i * 2 + 1] = -sample / 2;
            }
            spectrum.analyze(stereo, count, rate);
            int band = 0;
            for (int i = 1; i < FizrSpectrum.BANDS; i++) {
                if (spectrum.levels[i] > spectrum.levels[band]) band = i;
            }
            double center = FizrSpectrum.LOW_HZ * Math.pow(FizrSpectrum.highHz(rate) / FizrSpectrum.LOW_HZ,
                    (band + .5) / FizrSpectrum.BANDS);
            if (Math.abs(center - frequency) > frequency * .05 || Math.abs(spectrum.levels[band] - 200) > 3
                    || Math.abs(.16f - spectrum.leftPeak) > .0001f || Math.abs(.08f - spectrum.rightPeak) > .0001f) {
                throw new AssertionError("Stereo analysis did not preserve tone or separate peaks at " + rate);
            }
            for (int i=0; i<count; i++) stereo[2*i+1] = stereo[2*i];
            spectrum.analyze(stereo,count,rate);
            if (spectrum.leftPeak != spectrum.rightPeak || spectrum.levels[band] < 200) throw new AssertionError("mono");
            for (int i=0; i<count; i++) stereo[2*i+1] = -stereo[2*i];
            spectrum.analyze(stereo,count,rate);
            if (spectrum.levels[band]<200)
                throw new AssertionError("opposite polarity sonogram");

            float[] nodes=new float[count*8];
            for (int i=0;i<count;i++) for (int n=0;n<8;n++)
                nodes[8*i+n] = (float)(.5*Math.sin(2*Math.PI*(12+17*n)*i/count));
            spectrum.analyzeNodes(nodes,count,rate);
            for (int n=0;n<8;n++) {
                if(spectrum.peakCount[n]!=1 || Math.abs(spectrum.peakHz[n][0]-(12+17*n)*(double)rate/count)>1
                    || Math.abs(spectrum.peakDb[n][0]+6.02)>.05) throw new AssertionError("node peak "+n);
            }
            Arrays.fill(nodes,0);
            for (int i=0;i<count;i++) for(int j=1;j<=10;j++)
                nodes[i*8+7]+=(float)(.5/j*Math.cos(2*Math.PI*j*24*i/count));
            spectrum.analyzeNodes(nodes,count,rate);
            if(spectrum.peakCount[7]!=8 || spectrum.peakCount[6]!=0 ||
                    Math.abs(spectrum.peakHz[7][7]-8*24.*rate/count)>1) throw new AssertionError("strongest eight");
            Arrays.fill(stereo, 0);
            spectrum.analyze(stereo, count, rate);
            if (spectrum.leftPeak != 0 || spectrum.rightPeak != 0
                    || Arrays.stream(spectrum.levels).anyMatch(value -> value != 0)) throw new AssertionError("Analyzed silence");
        }
        System.out.println("SEQ waterfall · stereo spectrum and independent peaks at 48/96 kHz");
    }

    private static void stereoScope() {
        for (int rate : new int[]{48000, 96000}) {
            int count = rate == 48000 ? 2048 : 4096;
            float[] stereo = new float[count * 2];
            for (int mode = 0; mode < 4; mode++) {
                FizrStereoScope scope = new FizrStereoScope();
                for (int i = 0; i < count; i++) {
                    float sample = .1f * (float)Math.sin(2 * Math.PI * 440 * i / rate);
                    stereo[i*2] = mode == 3 ? 0 : sample;
                    stereo[i*2+1] = mode == 1 ? -sample : mode == 2 ? 0 : sample;
                }
                scope.add(stereo, count, rate, 1000);
                if (!scope.updatePixels(1000)) throw new AssertionError("Missing stereo plot");
                int center = FizrStereoScope.SIZE / 2, reach = 0;
                for (int i = 0; i < scope.pixels.length; i++) {
                    if (scope.pixels[i] == 0) continue;
                    int x = i % FizrStereoScope.SIZE - center, y = i / FizrStereoScope.SIZE - center;
                    int error = mode == 0 ? x : mode == 1 ? y : mode == 2 ? x-y : x+y;
                    if (Math.abs(error) > 1 || Math.abs(x)+Math.abs(y) > center)
                        throw new AssertionError("Stereo plot orientation or gain for mode " + mode);
                    reach = Math.max(reach, Math.abs(x) + Math.abs(y));
                }
                if (reach < center-3) throw new AssertionError("Quiet trace unreadable");
                if (!scope.updatePixels(1300) || Arrays.stream(scope.pixels).anyMatch(v -> v != 0))
                    throw new AssertionError("Stale trace");
            }
            FizrStereoScope scope = new FizrStereoScope();
            Arrays.fill(stereo,.0002f);
            scope.add(stereo,count,rate,1000);
            scope.updatePixels(1000);
            int centerPixel = scope.pixels.length / 2;
            if (scope.pixels[centerPixel] == 0 || Arrays.stream(scope.pixels).filter(v -> v != 0).count() != 1)
                throw new AssertionError("Quiet inputs exceeded the scope gain cap");
            Arrays.fill(stereo,0);
            for (int i = 1; i <= 3; i++) scope.add(stereo,count,rate,1000 + i*42);
            scope.updatePixels(1126);
            if (Arrays.stream(scope.pixels).anyMatch(v -> v != 0)) throw new AssertionError("Silent scope");
        }
        System.out.println("Stereo XY · mono, opposite polarity, L/R pan, display gain and silence at 48/96 kHz");
    }

    private static void panState(FizrState patch) {
        FizrState pan = patch.copy();
        if (!pan.rotatePan(-90) || pan.value[PAN_ROTATION] != 270 || !pan.swapPan(1, 5)) {
            throw new AssertionError("Ring rotation or swap");
        }
        FizrState recall = decode(pan.encode());
        if (recall.value[PAN_SLOT + 1] != 5 || recall.value[PAN_SLOT + 5] != 1 || !Arrays.equals(pan.value, recall.value)) {
            throw new AssertionError("Pan order persistence");
        }
        String[] fields = patch.encode().split(",");
        FizrState old = decode(String.join(",", Arrays.copyOf(pan.encode().split(","), PAN_END+1)));
        if (old.value[PAN_MODE] != 1 || old.value[PAN_ROTATION] != 270 || old.value[PAN_SLOT+1] != 5
                || old.value[FILTER] != 0 || old.value[MUTE] != 0) throw new AssertionError("Legacy ring or filter migration");
        for (int length : new int[]{RESPONSE, PAN_ROTATION}) {
            String legacy = String.join(",", Arrays.copyOf(fields, length + 1));
            FizrState migrated = decode(legacy);
            if (migrated.value[PAN_MODE] != 0 || migrated.value[0] != patch.value[0] || migrated.value[PAN_SLOT + 7] != 7) {
                throw new AssertionError("Legacy linear pan migration");
            }
        }
    }

    private static void largeLibrary() throws IOException {
        FizrScore score = new FizrScore();
        for (int i = 0; i < 81; i++) {
            int slot = score.firstEmpty();
            if (slot != i) throw new AssertionError("Free slot on the next page");
            score.ensureSlot(slot);
            score.scenes[slot] = new FizrState();
            score.names[slot] = "Scene " + (slot + 1);
        }
        FizrState last = score.scenes[80];
        last.set(DELAY_SEND + 7, 79);
        last.set(DELAY_MS, 1973);
        score.clips[80][0].record(VERB_SEND + 3, 1024, -1, 0, 45);
        for (int i=1; i<FizrScore.CLIPS_PER_SCENE; i++) {
            FizrClip clip = score.clips[80][i];
            clip.length = 900+i*100;
            clip.record(i, 8, -1, 0, 30+i);
            clip.hit(FizrClip.STRIKE_EVENT, 16, 1<<i, null);
        }
        score.clips[80][2].enabled = false;
        score.selectedClipIndex[80] = 3;
        score.assign(0, 80);
        score.delete(4);
        FizrProject project = new FizrProject(last, score, 80, 0, 0, 0, false, false, false, false);
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        project.write(bytes);
        FizrProject restored = FizrProject.read(new ByteArrayInputStream(bytes.toByteArray()));
        if (restored.scene != 80 || restored.score.sceneAt[0] != 80 || restored.score.firstEmpty() != 4
                || restored.score.scenes[80].value[DELAY_SEND + 7] != 79 || restored.patch.value[DELAY_MS] != 1973
                || !restored.score.clips[80][0].encode().equals(score.clips[80][0].encode()))
            throw new AssertionError("Project lost scene, send or clip beyond first page");
        if (restored.score.selectedClipIndex[80] != 3) throw new AssertionError("Lost clip selection");
        for (int i=0; i<FizrScore.CLIPS_PER_SCENE; i++)
            if (!restored.score.clips[80][i].encode().equals(score.clips[80][i].encode()))
                throw new AssertionError("Lost scene clip " + i);
        restored.score.copyClips(80, 4);
        restored.score.selectedClip(4).lanes.clear();
        if (restored.score.selectedClip(80).controlCount()!=1 || restored.score.selectedClip(80).hits()!=1
                || restored.score.selectedClipIndex[4]!=3) throw new AssertionError("Shared clip copy");
        restored.score.delete(80);
        for (FizrClip clip : restored.score.clips[80])
            if (clip.pointCount()!=0 || restored.score.selectedClipIndex[80]!=0) throw new AssertionError("Stale clip after delete");
        String oldPatch = String.join(",", Arrays.copyOf(last.encode().split(","), DELAY_SEND + 1));
        String legacy = "4|400|100|" + oldPatch + "~4000,1~T2xk" + "||||||||0,100";
        FizrScore old = FizrScore.decode(legacy);
        if (old.length != 1 || !"Old".equals(old.names[0]) || old.scenes[0].value[DELAY_MS] != 320
                || old.scenes[0].value[DELAY_SEND + 7] != 0)
            throw new AssertionError("Eight-slot project migration");
    }

    private static void sceneScore(FizrState patch) {
        FizrScore score = new FizrScore();
        score.scenes[0] = patch.copy();
        score.scenes[3] = patch.copy();
        score.scenes[3].set(0, -37);
        score.scenes[3].set(RESPONSE, 1);
        score.scenes[3].set(FAST, 1);
        score.rate = 640;
        score.liveFade = 225;
        if (!score.assign(0, 0) || !score.assign(1, 3) || score.assign(2, 1)) throw new AssertionError("Sequence scene references");
        if (score.fadeAt[0] != score.liveFade) throw new AssertionError("New scenes do not inherit the crossfade");
        score.fadeAt[1] = 77;
        if (!score.move(1, 0) || score.sceneAt[0] != 3 || score.fadeAt[0] != 77
                || score.move(0, -1) || score.move(1, 2) || !score.move(0, 1))
            throw new AssertionError("Reordering must carry the scene and its entry fade together");
        score.clips[3][0].length = 800;
        score.clips[3][0].record(0, 512, -1, -37, -60);
        score.names[3] = "ø | ~ patch";
        score.scenes[3].set(FILTER, 2);
        score.scenes[3].set(CUTOFF, 38);
        score.scenes[3].set(SOLO+2, 1);
        FizrScore restored = FizrScore.decode(score.encode());
        if (!score.names[3].equals(restored.title(3)) || restored.scenes[3].value[SOLO+2] != 1
                || restored.scenes[3].value[FILTER] != 2 || restored.scenes[3].value[CUTOFF] != 38)
            throw new AssertionError("Named scene mixer and filter recall");
        FizrScore library = FizrScore.decode(score.encode());
        library.delete(3);
        if (library.length != 1 || library.sceneAt[0] == 3 || library.scenes[3] != null
                || !library.clips[3][0].lanes.isEmpty() || library.names[3] != null)
            throw new AssertionError("Deleted scene still referenced");
        if (!restored.encode().equals(score.encode()) || restored.firstEmpty() != 1
                || restored.clips[3][0].length != 800 || restored.clips[3][0].lanes.get(0).get(512) != -60
                || FizrScore.milliseconds(restored.liveFade) != 625) throw new AssertionError("Scene library recall");
        // Build actual older wire formats, independent of the current encoder.
        String previous = "1|640|" + patch.encode() + "|||" + patch.encode() + "|||||0,225|3,77";
        if (FizrScore.decode(previous).length != score.length) throw new AssertionError("Legacy score migration");
        String v5 = "5|640|225|1|" + patch.encode() + "~" + score.clips[3][0].encode() + "~VGVzdA|0,77";
        FizrScore migrated = FizrScore.decode(v5);
        if (!"Test".equals(migrated.title(0)) || migrated.selectedClipIndex[0] != 0
                || !migrated.selectedClip(0).encode().equals(score.clips[3][0].encode())
                || !migrated.clips[0][3].lanes.isEmpty()) throw new AssertionError("Single clip migration");
        float[] audio = new float[FizrScore.PACKED_SIZE];
        restored.pack(audio);
        int second = 2 + 2 + COUNT;
        if (audio[0] != 8f || audio[1] != 2f || audio[second] != 77f || audio[second + 1] != 3f
                || Math.abs(audio[second + 2] + .37f) > .00001f
                || audio[second + 2 + RESPONSE] != 1f || audio[second + 2 + FAST] != 1f) {
            throw new AssertionError("Scene audio command");
        }
        restored.remove(0);
        if (restored.length != 1 || restored.sceneAt[0] != 3 || restored.fadeAt[0] != 77) {
            throw new AssertionError("Sequence step removal");
        }
        System.out.println("Scenes · snapshots, persistent scene references, rate and millisecond fades");
    }

    private static void controlClip() {
        FizrClip clip = new FizrClip();
        clip.length = 1000;
        clip.record(0, 100, -1, 0, 44);
        clip.record(0, 200, 100, 44, 48);
        clip.record(1, 300, -1, 0, -22);
        clip.record(0, 500, -1, 48, -41);
        if (clip.lanes.get(0).containsKey(100) || clip.lanes.get(0).containsKey(200)
                || clip.lanes.get(0).get(500) != -41 || clip.lanes.get(1).get(300) != -22) {
            throw new AssertionError("Replacing a take affected the wrong control");
        }
        clip.record(0, 20, 500, -41, 22);
        if (clip.lanes.get(0).containsKey(0) || clip.lanes.get(0).get(20) != 22) {
            throw new AssertionError("Recording across the loop did not overwrite the old interval");
        }
        float[] audio = new float[FizrClip.PACKED_SIZE];
        FizrClip restored = FizrClip.decode(clip.encode());
        restored.pack(audio);
        if (audio[0] != 1000f || audio[1] != 6f || audio[2] != 0f || audio[3] != 20f) {
            throw new AssertionError("Clip packet did not preserve loop and ordered points");
        }
        System.out.println("Control clips · loop timing, per-control replacement and persistent tracks");
    }

    private static void undoTake() {
        FizrClip clip = new FizrClip();
        FizrState patch = new FizrState();
        FizrClipUndo history = new FizrClipUndo();
        clip.record(0, 30, -1, 76, -18);
        String before = clip.encode();
        history.record(clip, 0, 200, -1, -18, 76, 17);
        patch.set(0, 17);
        history.record(clip, 0, 300, 200, 17, 17, 29);
        patch.set(0, 29);
        history.finishGesture();
        for (int i = 0; i < 1024; i++) {
            int next = (i & 1) == 0 ? 40 : -50;
            history.record(clip, 1, i, -1, patch.value[1], patch.value[1], next);
            patch.set(1, next);
            history.finishGesture();
        }
        int undos = 0;
        while (history.undo(clip, patch)) undos++;
        if (undos != 1025 || !clip.encode().equals(before) || patch.value[0] != 76 || patch.value[1] != 0) {
            throw new AssertionError("Undo did not recover the first recording state");
        }
        System.out.println("Clip undo · multi-point gestures, replacement restoration and deep history");
    }

    private static void projectRoundTrip(FizrState patch) throws IOException {
        FizrScore score = new FizrScore();
        score.scenes[2] = patch.copy();
        score.assign(0, 2);
        score.rate = 440;
        score.clips[2][0].record(3, 300, -1, 0, -17);
        score.clips[2][0].length = 1850;
        score.scenes[2].rotatePan(95);
        FizrProject original = new FizrProject(patch, score, 2, -63, 45, 9, true, false, true, true);
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        original.write(out);
        byte[] bytes = out.toByteArray();
        FizrProject restored = FizrProject.read(new ByteArrayInputStream(bytes));
        if (!restored.patch.encode().equals(patch.encode()) || !restored.score.encode().equals(score.encode())
                || restored.scene != 2 || restored.brushGain != -63 || restored.brushMod != 45 || restored.route != 9
                || !restored.wires || restored.trim || !restored.mod || !restored.padEditsRoute) {
            throw new AssertionError("Project did not restore performance state");
        }
        String oldPatch = String.join(",", Arrays.copyOf(score.scenes[2].encode().split(","), PAN_END+1));
        String[] oldScore = {"3", "440", "100", "", "", oldPatch + "~" + score.clips[2][0].encode(),
                "", "", "", "", "", "2,100"};
        byte[] payload = (oldPatch + "\n" + String.join("|", oldScore) + "\n2,-63,45,9,1,0,1,1")
                .getBytes(java.nio.charset.StandardCharsets.UTF_8);
        java.util.zip.CRC32 checksum = new java.util.zip.CRC32();
        checksum.update(payload);
        java.nio.ByteBuffer legacy = java.nio.ByteBuffer.allocate(16 + payload.length);
        legacy.putInt(0x46495a52).putInt(1).putInt(payload.length).put(payload).putInt((int)checksum.getValue());
        FizrProject migrated = FizrProject.read(new ByteArrayInputStream(legacy.array()));
        if (migrated.scene != 2 || migrated.score.length != 1 || migrated.patch.value[PAN_ROTATION] != 95 ||
                migrated.score.scenes[2].value[PAN_ROTATION] != 95 || migrated.score.scenes[2].value[FILTER] != 0 ||
                !migrated.score.clips[2][0].encode().equals(score.clips[2][0].encode()))
            throw new AssertionError("Prior project lost its ring, sequence or clip");
        bytes[50] ^= 1;
        try {
            FizrProject.read(new ByteArrayInputStream(bytes));
            throw new AssertionError("Project accepted a damaged checksum");
        } catch (IOException expected) { }
        System.out.println("Project · scenes, clips, sequence, pan and corruption detection");
    }

    private static void randomization(FizrState original) {
        FizrState patch = decode(original.encode());
        for (int seed = 0; seed < 128; seed++) {
            patch.randomize(new Random(seed));
            int[] values = patch.value;
            for (int global = GLOBAL; global < COUNT; global++) {
                if (values[global] != original.value[global]) throw new AssertionError("Randomized mix or motion");
            }
            for (int dest = 0; dest < NODES; dest++) {
                int adjacent = route(dest, (dest + NODES - 1) % NODES);
                if (values[route(dest, dest)] <= 0 || values[adjacent] == 0) {
                    throw new AssertionError("Randomized patch must keep a feedback path through every node");
                }
                int crossRoutes = 0;
                for (int source = 0; source < NODES; source++) {
                    int id = route(dest, source);
                    int gain = values[id];
                    if (gain == 0 && values[MOTION + id] != 0) throw new AssertionError("Stray weight");
                    if (dest == source || gain == 0) continue;
                    if (Math.abs(gain) > 51) throw new AssertionError("Excess cross-route gain");
                    crossRoutes++;
                }
                if (crossRoutes < 1 || crossRoutes > 3) throw new AssertionError("Randomized patch density");
            }
        }
        if (!Arrays.equals(patch.value, decode(patch.encode()).value)) throw new AssertionError("Randomized recall");
        System.out.println("Randomize · connected, bounded routes and preserved output and motion settings");
    }
}
