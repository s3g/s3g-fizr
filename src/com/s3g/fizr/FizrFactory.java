package com.s3g.fizr;

import java.util.Arrays;
import static com.s3g.fizr.FizrState.*;

/** Every add constructs a fresh patch and a matching, editable control clip. */
final class FizrFactory {
    static final String[] NAMES={"Packet Division","Reflex Loop","Twin Faults","Word Exchange","Two Stations","Oxide Print","Hollow Exchange"};
    static final String[] ROUTING={"PICKUP → DIVIDER ÷3 → FISSURE","CIRCUIT ⇄ SHIFT","PICKUP → two FISSURE bodies",
            "Two PICKUP words in stereo","Two BLEED carriers → TUNER","DAWN → REMANENCE","CIRCUIT 1 → CIRCUIT 2 → REACTIVE PHASE → 1"};
    private static final int A=0, B=1, C=2;
    private static final int ENGINE_OUT=0, AFTER_A=1;
    final FizrState patch=new FizrState();
    final FizrClip clip=new FizrClip();

    FizrFactory(int index) {
        Arrays.fill(patch.value,0,NODE,0);
        for(int n=0;n<NODES;n++) patch.set(node(n,LEVEL),0);
        patch.set(SHAPE,0);
        patch.set(REGEN,57);
        switch(index) {
            case 0:
                voice(0,PICKUP,0,-56); voice(1,DIVIDER,64,-30); voice(2,1,78,-24);
                patch.set(radio(0,0),9); patch.set(radio(0,1),83);
                patch.set(ext(0,WORD),4); patch.set(ext(0,REPEAT),82);
                wire(0,1,92); wire(1,2,82); wire(2,2,22);
                patch.set(ext(1,DIV_THRESHOLD),14); patch.set(ext(1,DIVIDE),3);
                // Tap the clean divided edges before their echo so the comb stays articulate.
                insertSlot(1,A,BAY_ECHO,105,23,54,33);
                insertSlot(2,A,BAY_WOOL,23,56,30);
                insertSlot(2,B,BAY_COMB,174,220,48,46);
                cable(1,ENGINE_OUT,2,B,34,false);
                sweep(ext(1,HOLDOFF),12,120); clip.length=3600;
                break;
            case 1:
                voice(0,0,44,-24); voice(1,2,91,25);
                wire(0,0,42); wire(0,1,86); wire(1,0,-58);
                insertSlot(1,A,BAY_FREQ_SHIFT,4,25,44);
                insertSlot(1,B,BAY_MOD_DELAY,6,56,44,19,34);
                insertSlot(0,A,BAY_PHASE,48,18,-22);
                cable(1,AFTER_A,0,A,18,false);
                patch.set(ext(1,REFLEX),85); sweep(ext(1,RECOVER),16,90);
                strikes(0,0,480,1640,2580,3030); break;
            case 2:
                voice(0,PICKUP,0,-60); voice(1,1,59,-42); voice(5,1,59,28);
                wire(0,1,60); wire(0,5,60); patch.set(ext(1,FATIGUE),96);
                patch.set(ext(1,DEBRIS),18); patch.set(ext(5,DEBRIS),88);
                patch.set(detail(5,FISSURE_FREE),1); patch.set(detail(5,BODY_TYPE),1);
                patch.set(detail(5,RING_TIME),690);
                insertSlot(1,A,BAY_COMB,182,270,58,47);
                insertSlot(5,A,BAY_COMB,337,410,37,44);
                insertSlot(5,B,BAY_ECHO,193,30,56,37);
                cable(1,AFTER_A,5,B,27,false);
                sweep(ext(1,RECOVERY),15,68); strikes(1,0,880,1470,3190);
                for(int tick:new int[]{350,1760,2850}) clip.hit(FizrClip.FRACTURE_EVENT,tick,1<<5,null);
                clip.length=5200; break;
            case 3:
                voice(1,PICKUP,89,-32); voice(5,PICKUP,85,20);
                patch.set(radio(1,1),82); patch.set(radio(5,1),77);
                wire(1,5,28); wire(5,1,-16);
                patch.set(ext(1,WORD),2); patch.set(ext(5,WORD),6);
                patch.set(ext(1,REPEAT),100); patch.set(ext(5,REPEAT),86);
                patch.set(radio(1,0),12); patch.set(radio(5,0),8);
                insertSlot(1,A,BAY_RELAY,38,62,10);
                insertSlot(5,A,BAY_MOD_DELAY,12,85,32,12,34);
                // Node 7 is an independent wet return, with a cable replacing its generator.
                patch.set(node(6,LEVEL),53);
                insertSlot(6,A,BAY_ECHO,117,31,46,100);
                cable(1,AFTER_A,6,A,72,true);
                sweep(ext(5,PACKET_LENGTH),16,185); strikes(1,0,520,2060,2640);
                strikes(5,990,1490,3050,3600); break;
            case 4:
                voice(0,BLEED,22,-20); voice(1,BLEED,18,9); voice(2,TUNER,89,26);
                wire(0,2,84); wire(1,2,24); patch.set(ext(2,CAPTURE_RANGE),72);
                insertSlot(0,A,BAY_FREQ_SHIFT,-9,-15,34);
                insertSlot(1,A,BAY_FREQ_SHIFT,7,10,39);
                insertSlot(2,A,BAY_THROAT,42,64,-18);
                cable(1,AFTER_A,2,A,12,false);
                sweep(bayWire(2,A)+1,12,36);
                sweep(route(2,0),84,16); sweep(route(2,1),24,93);
                clip.hit(FizrClip.FRACTURE_EVENT,3200,1<<2,null);
                clip.length=6800; break;
            case 5:
                voice(0,DAWN,27,-28); voice(2,REMANENCE,98,-8);
                wire(0,2,98); patch.set(nature(0,3),92); patch.set(ext(2,IMPRINT),96);
                patch.set(ext(2,IMPRINT_DECAY),86); patch.set(VERB_SEND+2,22);
                insertSlot(2,A,BAY_THROAT,32,38,-24);
                insertSlot(2,B,BAY_MOD_DELAY,18,34,55,17,46);
                insertSlot(2,C,BAY_ECHO,278,34,67,32);
                cable(0,ENGINE_OUT,2,B,18,false);
                strikes(0,0,380,750,1060,1590); strikes(2,1400,2050,2740);
                clip.hit(FizrClip.FRACTURE_EVENT,3250,1<<2,null);
                clip.length=5600; break;
            case 6:
                voice(0,0,76,-58); voice(1,0,76,-19);
                patch.set(node(0,DRIVE),67); patch.set(node(1,DRIVE),63);
                patch.set(node(0,MATERIAL),61); patch.set(node(1,MATERIAL),22);
                // A short propagation time lets several loop resonances compete.
                insertSlot(1,A,BAY_ECHO,8,19,80,70);
                wire(0,1,90); wire(1,1,18); patch.set(REGEN,98);
                patch.set(BUS_SEND+1,93); patch.set(BUS_DEST,0); patch.set(BUS_RETURN,-98);
                patch.set(BUS_INSERT,BUS_REACTIVE);
                patch.set(REACTIVE_BUS,2); patch.set(REACTIVE_BUS+1,100);
                patch.set(REACTIVE_BUS+2,94); patch.set(REACTIVE_BUS+3,72);
                strikes(0,0); clip.length=8000;
                break;
            default: throw new IllegalArgumentException("Unknown factory scene");
        }
    }

    private void voice(int n,int kind,int level,int tune) {
        patch.set(node(n,KIND),kind); patch.set(node(n,LEVEL),level); patch.set(node(n,TUNE),tune);
    }
    private void insertSlot(int node,int slot,int type,int... controls) {
        int base=baySlot(node,slot);
        boolean classic=type<BAY_ECHO;
        int count=classic ? INSERT_LABELS[type].length : FX_LABELS[type-BAY_ECHO].length;
        if(controls.length!=count) throw new IllegalArgumentException("Factory insert control count");
        int first=classic ? base+INSERT_MACROS+3*(type-1) : bayFx(node,slot)+FX_START[type-BAY_ECHO];
        patch.set(base,type);
        for(int i=0;i<count;i++) patch.set(first+i,controls[i]);
    }

    private void cable(int source,int tap,int destination,int slot,int level,boolean replace) {
        int id=bayWire(destination,slot);
        patch.set(id,1+source*4+tap);
        patch.set(id+1,level);
        patch.set(id+2,replace?1:0);
    }

    private void wire(int from,int to,int gain) { patch.set(route(to,from),gain); }
    private void strikes(int n,int...ticks) {
        for(int tick:ticks) clip.hit(FizrClip.STRIKE_EVENT,tick,1<<n,null);
    }
    private void sweep(int id,int start,int peak) {
        patch.set(id,start);
        clip.record(id,0,-1,start,start);
        clip.record(id,2048,0,start,peak);
        clip.record(id,FizrClip.TICKS-1,2048,peak,start);
    }
    static int add(FizrScore score,int index,int reservedSlot) {
        int slot=0;
        while(slot==reservedSlot || (slot<score.scenes.length && score.scenes[slot]!=null)) slot++;
        FizrFactory scene=new FizrFactory(index);
        score.ensureSlot(slot);
        score.scenes[slot]=scene.patch; score.names[slot]=NAMES[index]; score.clips[slot]=scene.clip;
        return slot;
    }
}
