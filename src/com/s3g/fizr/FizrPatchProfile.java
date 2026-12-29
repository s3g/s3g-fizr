package com.s3g.fizr;

import java.util.Random;

import static com.s3g.fizr.FizrState.*;

/** Whole-instrument rolls. The motion field, node articulation and delay times share a time scale. */
enum FizrPatchProfile {
    LOW("LOW / SLOW", new int[]{BLEED, DAWN, REMANENCE, VLF}),
    MID("MID / MODERATE", new int[]{PICKUP, VLF, TUNER, 2}),
    HIGH("HIGH / QUICK", new int[]{PICKUP, DIVIDER, 1, HISS});

    final String label;
    private final int[] preferred;
    FizrPatchProfile(String label, int[] preferred) {
        this.label = label;
        this.preferred = preferred;
    }

    FizrState generate(FizrState current, Random r) {
        FizrState p = new FizrState();
        p.keepMonitorSettings(current);
        // Keep at least one autonomous radio source. Vary its node and the supporting voices.
        int first = r.nextInt(NODES), used = 0;
        for (int i = 0; i < NODES; i++) {
            int n = (first+i)%NODES;
            int kind = i == 0 ? preferred[0] : chooseEngine(used,r);
            used |= 1 << kind;
            sound(p,n,kind,r);
        }
        matrix(p,r);
        movement(p,r);
        returns(p,r);
        int rows = this == LOW ? draw(r,2,3) : this == MID ? draw(r,4,5) : 6;
        int cables = this == LOW ? 1 : this == MID ? 2 : draw(r,3,4);
        FizrInsertRandomizer.generate(p,first,r,rows,cables);
        for (int n=0; n<NODES; n++) for (int s=0; s<3; s++) tuneInsert(p,n,s,r);
        if(r.nextInt(3)==0) {
            if(this==LOW) {
                p.set(BUS_INSERT,BUS_WEAVE);
                p.set(WEAVE_RETURN,draw(r,600,1600));
                p.set(WEAVE_RETURN+3,draw(r,18,55));
            } else FizrInsertRandomizer.granularAccent(p,first,this==HIGH?BAY_PULSAR:BAY_GRAINS,r);
        }
        return p;
    }

    private int chooseEngine(int used, Random r) {
        int choice = 0, total = 0;
        for (int kind=0; kind<ENGINES.length; kind++) {
            if ((used & (1 << kind)) != 0) continue;
            int weight = 1;
            for (int favored : preferred) if (kind == favored) weight = 5;
            total += weight;
            if (r.nextInt(total) < weight) choice = kind;
        }
        return choice;
    }

    private void matrix(FizrState p, Random r) {
        java.util.Arrays.fill(p.value,0,NODE,0);
        for (int dest=0; dest<NODES; dest++) {
            int previous = (dest+NODES-1)%NODES;
            p.setRoute(route(dest,dest), band(r,49,61,71,82), signed(r,band(r,14,34,58,78)));
            int count = this == LOW ? 1 : this == MID ? draw(r,2,3) : draw(r,4,5);
            int used = 1 << dest;
            // A ring gives every strike a path through the instrument, even on the sparsest roll.
            for (int k=0; k<count; k++) {
                int source = previous;
                if (k>0) do { source = r.nextInt(NODES); } while ((used & (1 << source)) != 0);
                used |= 1 << source;
                p.setRoute(route(dest,source), signed(r,band(r,18,32,45,59)),
                        signed(r,band(r,28,50,73,97)));
            }
        }
        p.set(REGEN,band(r,47,60,71,83));
    }

    private void movement(FizrState p, Random r) {
        p.set(SHAPE, this == LOW ? draw(r,1,2) : this == HIGH ? draw(r,2,3) : draw(r,1,3));
        p.set(DEPTH,band(r,25,45,72,96));
        p.set(FAST,this == HIGH ? 1 : 0);
        p.set(RATE,this == LOW ? draw(r,10,46) : this == MID ? draw(r,50,86) : draw(r,55,87));
        p.set(RESPONSE, this == HIGH ? 2 : this == LOW ? 0 : draw(r,0,1));
        p.set(REACT,this == HIGH ? 3 : draw(r,1,2));
        p.set(REACT_DEPTH,band(r,10,22,33,46));
        p.set(THRESHOLD,draw(r,9,24));
        p.set(ATTACK_MS,band(r,140,63,17,3));
        p.set(RELEASE_MS,band(r,970,470,160,34));
        p.set(RELAY_HOPS,this == LOW ? 1 : this == MID ? 2 : 3);
        int[] delays = this == LOW ? new int[]{120,180,240} : this == MID ? new int[]{30,60,90} : new int[]{8,15,30};
        p.set(RELAY_DELAY,delays[r.nextInt(delays.length)]);
        for (int n=0; n<NODES; n++) {
            // Slow relays catch or pass a gesture. Quick relays cut, catch or fold it.
            p.set(RELAY_MODE+n,this == LOW ? (r.nextBoolean()?1:3) : draw(r,0,this == HIGH ? 2 : 3));
        }
    }

    private void sound(FizrState p, int n, int kind, Random r) {
        p.set(node(n,KIND),kind);
        p.set(node(n,LEVEL),draw(r,48,72));
        p.set(node(n,DRIVE),band(r,27,43,60,79));
        p.set(node(n,TUNE),signed(r,band(r,6,26,54,84)));
        p.set(node(n,MATERIAL),draw(r,25,79));
        if (kind==1) {
            p.set(detail(n,FISSURE_FREE),1);
            p.set(detail(n,BODY_TYPE),r.nextInt(2));
            p.set(detail(n,RING_TIME),band(r,830,410,150,43));
            p.set(detail(n,HARDNESS),band(r,18,37,62,85));
            p.set(detail(n,SENSITIVITY),draw(r,45,75));
        }
        if (kind==2 || kind==3) {
            p.set(detail(n,SHIFT_FREE),1);
            p.set(detail(n,SHIFT_HZ),signed(r,band(r,12,76,142,205)));
            p.set(detail(n,SHIFT_BODY),draw(r,28,70));
            p.set(detail(n,SHIFT_REGEN),band(r,13,27,40,54));
        }
        if (kind>=PICKUP && kind<=BLEED) {
            int offset = kind-PICKUP;
            p.set(radio(n,offset*2),band(r,22,40,62,86));
            p.set(radio(n,offset*2+1),draw(r,36,76));
            p.set(nature(n,offset),band(r,12,31,52,75));
        } else if (kind==DAWN || kind==HISS) {
            int start = kind==DAWN ? 3 : 7;
            for (int i=0; i<4; i++) p.set(nature(n,start+i),draw(r,21,78));
        }
        for (int field : ENGINE_FIELDS[kind]) {
            int value;
            switch (field) {
                case PACKET_LENGTH: value=band(r,240,118,46,9); break;
                case WORD: value=r.nextInt(WORDS.length); break;
                case DIVIDE: value=band(r,11,7,4,2); break;
                case HOLDOFF: value=band(r,150,72,29,6); break;
                case WIDTH: value=band(r,106,48,20,4); break;
                case TUNER_HOLD: value=band(r,1100,490,170,48); break;
                case ERASE: value=draw(r,0,16); break;
                default: value=band(r,16,35,57,79);
            }
            p.set(ext(n,field),value);
        }
    }

    private void tuneInsert(FizrState p, int n, int s, Random r) {
        int type = p.value[baySlot(n,s)];
        if (type==0) return;
        int first = bayControlBase(n,s,type);
        switch (type) {
            case BAY_RELAY:
                p.set(first,band(r,5,15,27,36));
                p.set(first+1,band(r,12,32,57,83));
                p.set(first+2,band(r,0,9,23,43));
                break;
            case BAY_PHASE: p.set(first+1,band(r,8,26,49,78)); break;
            case BAY_REACTIVE:
                p.set(first+2,band(r,76,47,22,8));
                p.set(first+3,band(r,73,49,25,10));
                break;
            case BAY_ECHO: p.set(first,band(r,530,245,104,25)); break;
            case BAY_COMB: p.set(first+1,band(r,670,350,168,48)); break;
            case BAY_MOD_DELAY: p.set(first+1,band(r,13,49,128,295)); break;
            default: break;
        }
    }

    private void returns(FizrState p, Random r) {
        p.set(DELAY_MS,band(r,670,320,125,32));
        p.set(FEEDBACK,draw(r,18,43));
        p.set(DELAY_RETURN,draw(r,24,43));
        p.set(DELAY_TONE,draw(r,36,71));
        p.set(CROSSFEED,draw(r,30,78));
        p.set(DECAY,band(r,2900,1480,750,280));
        p.set(VERB_TYPE,r.nextInt(2));
        p.set(VERB_RETURN,draw(r,20,40));
        p.set(VERB_TONE,draw(r,34,72));
        p.set(VERB_WIDTH,draw(r,52,92));
        p.set(PAN_ROTATION,r.nextInt(360));

        int dest = r.nextInt(NODES);
        p.set(BUS_DEST,dest);
        p.set(BUS_RETURN,signed(r,band(r,12,21,29,37)));
        int effect = this == LOW ? BAY_PHASE : this == HIGH ? BAY_WOOL : BAY_THROAT;
        p.set(BUS_INSERT,effect);
        int macros = BUS_INSERT+INSERT_MACROS+3*(effect-1);
        for (int i=0;i<3;i++) p.set(macros+i,draw(r,23,63));
        for (int n=0; n<NODES; n++) {
            // Stagger send pairs so there are dry voices alongside the two time effects.
            int offset=(n+NODES-dest)%NODES;
            if (offset%3==1) p.set(DELAY_SEND+n,draw(r,18,47));
            if (offset%3==2) p.set(VERB_SEND+n,draw(r,20,45));
            if (offset==1 || offset==4) p.set(BUS_SEND+n,draw(r,22,45));
        }
    }

    // Adjacent endpoints describe the low, middle and high ranges, including descending times.
    private int band(Random r, int a, int b, int c, int d) {
        if (this==LOW) return draw(r,a,b);
        return this==MID ? draw(r,b,c) : draw(r,c,d);
    }
    private static int draw(Random r,int a,int b) { return Math.min(a,b)+r.nextInt(Math.abs(a-b)+1); }
    private static int signed(Random r,int n) { return r.nextBoolean()?n:-n; }
}
