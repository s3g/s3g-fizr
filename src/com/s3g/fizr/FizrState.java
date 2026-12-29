package com.s3g.fizr;

import java.util.Arrays;
import java.util.Random;

/** The saved patch. Each matrix element is indexed by destination row, then source column. */
final class FizrState {
    static final int NODES = 8, ROUTES = NODES * NODES, STRIDE = 5;
    static final int MOTION = ROUTES, NODE = MOTION + ROUTES, GLOBAL = NODE + STRIDE * NODES;
    static final int OUT = GLOBAL, REGEN = OUT + 1, DEPTH = OUT + 2, RATE = OUT + 3;
    static final int SHAPE = OUT + 4, HOLD = OUT + 5, RESPONSE = OUT + 6, FAST = OUT + 7;
    static final int PAN_ROTATION = OUT + 8, PAN_MODE = OUT + 9, PAN_SLOT = OUT + 10;
    static final int PAN_END = PAN_SLOT + NODES, MUTE = PAN_END, SOLO = MUTE + NODES;
    static final int FILTER = SOLO + NODES, CUTOFF = FILTER + 1, WET = FILTER + 2, DELAY_SEND = WET + 1;
    static final int VERB_SEND = DELAY_SEND + NODES, DELAY_MS = VERB_SEND + NODES, FEEDBACK = DELAY_MS + 1;
    static final int DELAY_RETURN = FEEDBACK + 1, DECAY = DELAY_RETURN + 1, VERB_TONE = DECAY + 1;
    static final int VERB_RETURN = VERB_TONE + 1, DELAY_TONE = VERB_RETURN + 1;
    static final int CROSSFEED = DELAY_TONE + 1, VERB_TYPE = CROSSFEED + 1, PRE_MS = VERB_TYPE + 1;
    static final int VERB_WIDTH = PRE_MS + 1, INSERT = VERB_WIDTH + 1;
    // Append-only patch layout. Each processor keeps its own three automation lanes per node.
    static final int INSERT_TYPE = 0, INSERT_BYPASS = 1, INSERT_TRIM = 2, INSERT_MACROS = 3;
    static final String[] INSERT_TYPES = {"OFF", "WOOL", "RELAY", "PHASE", "THROAT"};
    static final String[][] INSERT_LABELS = {{}, {"DRIVE", "TONE", "MIX"}, {"THRESH", "RESPONSE", "CHATTER"},
            {"DEPTH", "RATE", "CENTER"}, {"MIX", "VOWEL", "SHIFT"}};
    private static final int[][] INSERT_DEFAULTS = {{}, {28, 50, 65}, {50, 50, 25}, {65, 30, 0}, {65, 50, 0}};
    static final int INSERT_STRIDE = INSERT_MACROS + 3 * (INSERT_TYPES.length - 1), LEGACY_COUNT = INSERT + NODES * INSERT_STRIDE;
    static final int REACT = LEGACY_COUNT, REACT_DEPTH = REACT+1, THRESHOLD = REACT+2, ATTACK_MS = REACT+3, RELEASE_MS = REACT+4;
    static final int DETAIL = RELEASE_MS+1, DETAIL_STRIDE = 14;
    static final int FISSURE_FREE=0, BODY_TYPE=1, RING_TIME=2, HARDNESS=3, SENSITIVITY=4,
            SHIFT_FREE=5, SHIFT_HZ=6, SHIFT_BODY=7, SHIFT_REGEN=8, ARMED=9, LOOKBACK=10, CUT_LENGTH=11, CUT_MIX=12, OVERDUB=13;
    static final int BUS_SEND=DETAIL+NODES*DETAIL_STRIDE, BUS_DEST=BUS_SEND+NODES, BUS_RETURN=BUS_DEST+1,
            BUS_INSERT=BUS_RETURN+1, PUCK_RATE=BUS_INSERT+INSERT_STRIDE, PUCK_VOID=PUCK_RATE+1,
            PUCK_EDGE=PUCK_RATE+2, PUCK_SPACE=PUCK_RATE+3, PUCK_MASK=PUCK_RATE+4, PUCK_TOUCH=PUCK_RATE+5, PUCK_GRAIN=PUCK_TOUCH+1, PUCK_WINDOW=PUCK_GRAIN+1,
            PUCK_CUT_Z=PUCK_WINDOW+1, PUCK_SPLICE_Z=PUCK_WINDOW+2, PUCK_GRAIN_Z=PUCK_WINDOW+3, RELAY_MODE=PUCK_GRAIN_Z+1, RELAY_HOLD=RELAY_MODE+NODES,
            RELAY_HOPS=RELAY_HOLD+NODES, RELAY_DELAY=RELAY_HOPS+1, RADIO=RELAY_DELAY+1, RADIO_STRIDE=6, NATURE=RADIO+NODES*RADIO_STRIDE,
            NATURE_STRIDE=11, EXT=NATURE+NODES*NATURE_STRIDE, EXT_STRIDE=20, BAY=EXT+NODES*EXT_STRIDE, BAY_FX=BAY+2*NODES*INSERT_STRIDE,
            BAY_WIRES=BAY_FX+3*NODES*16, REACTIVE_BUS=BAY_WIRES+4*NODES*3, REACTIVE_SLOTS=REACTIVE_BUS+4, GRAIN_SLOTS=REACTIVE_SLOTS+NODES*3*4, GRAIN_STRIDE=16,
            WEAVE_RETURN=GRAIN_SLOTS+NODES*3*GRAIN_STRIDE, COUNT=WEAVE_RETURN+5;
    static final int REFLEX=0, RECOVER=1, FATIGUE=2, RECOVERY=3, DEBRIS=4, PACKET_LENGTH=5, WORD=6, REPEAT=7,
            DIV_THRESHOLD=8, DIVIDE=9, HOLDOFF=10, WIDTH=11, CAPTURE_RANGE=12, PULL=13, TUNER_HOLD=14, DRIFT=15,
            IMPRINT=16, IMPRINT_DECAY=17, SPREAD=18, ERASE=19;
    static final String[] EXTRA_LABELS={"REFLEX","RECOVER","FATIGUE","RECOVERY","DEBRIS","PACKET LENGTH","WORD","REPEAT",
            "THRESHOLD","DIVIDE","HOLDOFF","WIDTH","CAPTURE RANGE","PULL","HOLD","DRIFT","IMPRINT","DECAY","SPREAD","ERASE"};
    static final String[] WORDS={"NOISE","ALTERNATE","PAIR","NIBBLE","SPARSE","DENSE","SYNC","SCATTER"};
    static final int[] EXTRA_DEFAULTS={0,45,0,50,50,85,0,0,22,3,25,12,45,68,260,18,65,62,35,0};
    static final int[][] ENGINE_FIELDS={{},{FATIGUE,RECOVERY,DEBRIS},{REFLEX,RECOVER},{},{PACKET_LENGTH,WORD,REPEAT},
            {},{},{},{},{DIV_THRESHOLD,DIVIDE,HOLDOFF,WIDTH},{CAPTURE_RANGE,PULL,TUNER_HOLD,DRIFT},{IMPRINT,IMPRINT_DECAY,SPREAD,ERASE}};
    static int ext(int n,int field) { return EXT+n*EXT_STRIDE+field; }
    static int nature(int n,int field) { return NATURE+n*NATURE_STRIDE+field; }
    static final int[] NATURE_DEFAULTS={0,0,0, 48,53,65,42, 48,46,25,52};
    static final int PICKUP=4, VLF=5, BLEED=6, DAWN=7, HISS=8, DIVIDER=9, TUNER=10, REMANENCE=11;
    static final String[][] RADIO_LABELS={{"BUZZ","PACKETS"},{"SFERICS","DISPERSION"},{"SPREAD","FADING"}};
    static final int[] RADIO_DEFAULTS={48,55,32,56,45,52};
    static int radio(int n,int field) { return RADIO+n*RADIO_STRIDE+field; }
    static int detail(int node,int field) { return DETAIL+node*DETAIL_STRIDE+field; }
    static double shiftHz(int dial) { return Math.copySign(6000*Math.expm1(Math.abs(dial)*.022)/Math.expm1(6.6),dial); }
    static final String[] REACTIONS={"OFF","FOLLOW","AVOID","EDGE"};
    static final String[] STRUCTURES={"ISLANDS","PAIRS","HUB","CLUSTERS"};
    static final int KIND = 0, LEVEL = 1, DRIVE = 2, TUNE = 3, MATERIAL = 4;
    static final int PHASE = ROUTES, METER = PHASE + 1, MASTER = METER + NODES, RELAY_LIGHTS = MASTER + 2, BAY_GUARD = RELAY_LIGHTS + NODES, REACTIVE_METER = BAY_GUARD + NODES, READOUT = REACTIVE_METER + 1 + NODES*3;
    static final String[] ENGINES = {"CIRCUIT", "FISSURE", "SHIFT", "RING", "PICKUP", "VLF", "BLEED", "DAWN", "HISS", "DIVIDER", "TUNER", "REMANENCE"};
    static final String[] SHAPES = {"OFF", "FLOW", "CHASE", "SCATTER"};
    static final String[] RESPONSES = {"LEVEL", "SWING", "GATE"};
    final int[] value = new int[COUNT];

    FizrState() {
        Arrays.fill(value, MOTION, NODE, 62);
        for (int index = 0; index < NODES; index++) {
            value[route(index, index)] = 76;
            value[route(index, (index + NODES - 1) % NODES)] = (index & 1) == 0 ? 23 : -23;
            value[node(index, KIND)] = index % 4; // Keep the original starter network.
            System.arraycopy(EXTRA_DEFAULTS,0,value,ext(index,0),EXT_STRIDE);
            System.arraycopy(RADIO_DEFAULTS,0,value,radio(index,0),RADIO_STRIDE);
            System.arraycopy(NATURE_DEFAULTS,0,value,nature(index,0),NATURE_STRIDE);
            for(int s=0;s<3;s++) {
                System.arraycopy(REACTIVE_DEFAULT,0,value,reactiveSlot(index,s),4);
                System.arraycopy(GRAIN_DEFAULT,0,value,grainSlot(index,s),GRAIN_STRIDE);
                System.arraycopy(FX_DEFAULT,0,value,bayFx(index,s),16);
                if(s>0) for(int k=1;k<INSERT_TYPES.length;k++)
                    System.arraycopy(INSERT_DEFAULTS[k],0,value,baySlot(index,s)+INSERT_MACROS+3*(k-1),3);
            }
            for(int jack=0;jack<4;jack++) value[bayWire(index,jack)+1]=50;
            value[node(index, LEVEL)] = 66;
            value[node(index, DRIVE)] = 49;
            value[node(index, TUNE)] = (index - 4) * 9;
            value[node(index, MATERIAL)] = 52;
            for (int type = 1; type < INSERT_TYPES.length; type++)
                System.arraycopy(INSERT_DEFAULTS[type], 0, value, insertMacro(index, type, 0), 3);
        }
        for (int n=0; n<NODES; n++) {
            value[detail(n,RING_TIME)]=410; value[detail(n,HARDNESS)]=55; value[detail(n,SENSITIVITY)]=50;
            value[detail(n,SHIFT_BODY)]=42; value[detail(n,SHIFT_REGEN)]=45;
            value[detail(n,LOOKBACK)]=450; value[detail(n,CUT_LENGTH)]=180; value[detail(n,CUT_MIX)]=80;
        }
        for (int n=0; n<NODES; ++n) value[RELAY_MODE+n]=n%3;
        value[RELAY_HOPS]=1; value[RELAY_DELAY]=60;
        value[REACT_DEPTH]=65; value[THRESHOLD]=25; value[ATTACK_MS]=12; value[RELEASE_MS]=180;
        for (int type=1; type<INSERT_TYPES.length; type++)
            System.arraycopy(INSERT_DEFAULTS[type],0,value,BUS_INSERT+INSERT_MACROS+3*(type-1),3);
        System.arraycopy(REACTIVE_DEFAULT,0,value,REACTIVE_BUS,4);
        System.arraycopy(WEAVE_DEFAULT,0,value,WEAVE_RETURN,5);
        value[BUS_INSERT]=4;
        value[PUCK_RATE]=65; value[PUCK_VOID]=70; value[PUCK_EDGE]=65; value[PUCK_SPACE]=65;
        value[PUCK_MASK]=(1 << NODES)-1; value[PUCK_GRAIN]=60; value[PUCK_WINDOW]=50;
        value[DELAY_MS] = 320;
        value[FEEDBACK] = 42;
        value[DELAY_RETURN] = 40;
        value[DELAY_TONE] = 58;
        value[CROSSFEED] = 70;
        value[DECAY] = 1350;
        value[VERB_TONE] = 55;
        value[VERB_RETURN] = 45;
        value[VERB_TYPE] = 1;
        value[VERB_WIDTH] = 80;
        value[CUTOFF] = 65;
        value[WET] = 100;
        value[OUT] = 33;
        value[REGEN] = 61;
        value[DEPTH] = 43;
        value[RATE] = 44;
        value[SHAPE] = 1;
        value[PAN_MODE] = 1;
        for (int i = 0; i < NODES; i++) value[PAN_SLOT + i] = i;
    }

    void randomize(Random random) {
        Arrays.fill(value, 0, MOTION, 0);
        Arrays.fill(value, MOTION, NODE, 0);
        int engineOffset = random.nextInt(ENGINES.length);
        for (int dest = 0; dest < NODES; dest++) {
            int diagonal = route(dest, dest);
            value[diagonal] = 54 + random.nextInt(30);
            value[MOTION + diagonal] = random.nextInt(91) - 45;

            // Keep a ring of connections so a strike at any node can reach the full patch.
            int sources = (1 << dest) | (1 << ((dest + NODES - 1) % NODES));
            randomRoute(random, route(dest, (dest + NODES - 1) % NODES));
            int extra = random.nextInt(3);
            for (int n = 0; n < extra; n++) {
                int src;
                do { src = random.nextInt(NODES); } while ((sources & (1 << src)) != 0);
                sources |= 1 << src;
                randomRoute(random, route(dest, src));
            }

            value[node(dest, KIND)] = (dest + engineOffset) % ENGINES.length;
            value[node(dest, LEVEL)] = 48 + random.nextInt(24);
            value[node(dest, DRIVE)] = 33 + random.nextInt(34);
            value[node(dest, TUNE)] = random.nextInt(151) - 75;
            value[node(dest, MATERIAL)] = 20 + random.nextInt(61);
        }
    }

    void structure(int shape, int hub, int amount) {
        for (int dst=0; dst<NODES; dst++) for (int src=0; src<NODES; src++) {
            int target=src==dst ? 65 : 0;
            if (dst!=src) {
                if (shape==1 && (src^1)==dst) target=(src&1)==0 ? 64 : -43;
                if (shape==2 && (src==hub || dst==hub)) target=((src+dst)&1)==0 ? 52 : -52;
                if (shape==3 && (src/4==dst/4 && (src+1)%4==dst%4)) target=64;
                if (shape==3 && ((src==3 && dst==4)||(src==7 && dst==0))) target=-23;
            }
            int i=route(dst,src);
            value[i]+=Math.round((target-value[i])*amount*.01f);
        }
    }

    private void randomRoute(Random random, int route) {
        value[route] = (random.nextBoolean() ? 1 : -1) * (16 + random.nextInt(36));
        value[MOTION + route] = random.nextInt(181) - 90;
    }

    static int route(int destination, int source) { return destination * NODES + source; }
    static int node(int index, int field) { return NODE + index * STRIDE + field; }

    static int insert(int node, int field) { return INSERT + node * INSERT_STRIDE + field; }
    static int insertMacro(int node, int type, int macro) { return insert(node, INSERT_MACROS + 3 * (type - 1) + macro); }

    static final String[] BAY_TYPES={"OFF","WOOL","RELAY","PHASE","THRT","ECHO","COMB","MDLY","FSHFT","RPHAS","GRAIN","PULSR"};
    static final int BAY_WOOL=1, BAY_RELAY=2, BAY_PHASE=3, BAY_THROAT=4, BAY_ECHO=5, BAY_COMB=6,
            BAY_MOD_DELAY=7, BAY_FREQ_SHIFT=8, BAY_REACTIVE=9, BAY_GRAINS=10, BAY_PULSAR=11;
    static final int BUS_REACTIVE=5, BUS_WEAVE=6;
    static final String[] BAY_NAMES={"Off","Wool","Relay","Phase","Throat","Echo","Comb","Mod Delay","Freq Shift","Reactive Phase","Grains","Pulsar"};
    static final String[] GRAIN_LABELS={"SIZE","DENSITY","PITCH","MIX","LOOKBACK","SPRAY","WINDOW","FREEZE",
            "RATE","FORM","SIZE","MIX","BURST","OMIT","WINDOW","SKEW"};
    static final String[] WEAVE_LABELS={"LENGTH","OVERLAP","EDGE","DRIFT","HOLD"};
    static final int[] GRAIN_MIN={8,1,-24,0,2,0,0,0, 0,-10,1,0,0,0,0,5};
    static final int[] GRAIN_MAX={2000,60,24,100,900,100,3,1, 100,100,2000,100,4,100,3,95};
    static final int[] GRAIN_DEFAULT={85,18,0,54,110,20,0,0, 40,49,75,62,0,0,0,50};
    static final int[] WEAVE_MIN={100,1,0,0,0}, WEAVE_MAX={2400,4,100,100,1}, WEAVE_DEFAULT={850,3,65,42,0};
    static final String[] GRAIN_WINDOWS={"ROUND","BELL","TRI","PLATEAU"};
    static final String[] PULSE_BURSTS={"CONT","2:1","3:1","1:1","2:2"};
    static int grainSlot(int n,int s) { return GRAIN_SLOTS+(n*3+s)*GRAIN_STRIDE; }
    static final String[] REACTIVE_LABELS={"CENTER","DEPTH","RISE","FALL"};
    static final int[] REACTIVE_DEFAULT={40,75,42,54};
    static int reactiveSlot(int n,int s) { return REACTIVE_SLOTS+4*(n*3+s); }
    static String reactiveValue(int field,int dial) {
        double t=dial*.01;
        if(field==0) return Math.round(70*Math.pow(2,4.25*t))+" Hz";
        if(field==1) return dial+"%";
        return Math.round((field==2?4:35)*Math.pow(2,7*t))+" ms";
    }
    static final String[][] FX_LABELS={{"TIME","FEEDBACK","DAMP","MIX"},{"TUNE","DECAY","DAMP","MIX"},
            {"BASE","RATE","DEPTH","FEEDBACK","MIX"},{"SHIFT","FINE","MIX"}};
    static final String[][] FX_UNITS={{" ms","%","%","%"},{" Hz"," ms","%","%"},{" ms"," cHz","%","%","%"},{" Hz"," cHz","%"}};
    static final int[] FX_START={0,4,8,13};
    static final int[] FX_MIN={1,0,0,0, 25,15,0,0, 1,1,0,0,0, -1800,-99,0};
    static final int[] FX_MAX={1000,92,100,100, 1600,2500,100,100, 40,800,100,88,100, 1800,99,100};
    static final int[] FX_DEFAULT={150,38,48,50, 140,350,40,60, 8,65,42,15,50, 12,0,75};
    static int baySlot(int n,int s) { return s==0 ? insert(n,0) : BAY+(n*2+s-1)*INSERT_STRIDE; }
    static int bayFx(int n,int s) { return BAY_FX+(n*3+s)*16; }
    static int bayControlBase(int n,int s,int type) {
        if(type>=BAY_GRAINS) return grainSlot(n,s)+(type==BAY_PULSAR?8:0);
        if(type==BAY_REACTIVE) return reactiveSlot(n,s);
        if(type>=BAY_ECHO) return bayFx(n,s)+FX_START[type-BAY_ECHO];
        return baySlot(n,s)+INSERT_MACROS+3*(type-1);
    }
    // One additional input per jack. A source is encoded as 1 + node*4 + tap; zero disconnects.
    static int bayWire(int n,int jack) { return BAY_WIRES+(n*4+jack)*3; }
    static int minimum(int index) {
        if(index>=WEAVE_RETURN) return WEAVE_MIN[index-WEAVE_RETURN];
        if(index>=GRAIN_SLOTS) return GRAIN_MIN[(index-GRAIN_SLOTS)%GRAIN_STRIDE];
        if(index>=REACTIVE_BUS) return 0;
        if(index>=BAY_WIRES) return 0;
        if(index>=BAY_FX) return FX_MIN[(index-BAY_FX)%16];
        if(index>=BAY) return minimum(INSERT+(index-BAY)%INSERT_STRIDE);
        if (index>=EXT) switch ((index-EXT)%EXT_STRIDE) {
            case PACKET_LENGTH: case DIVIDE: case WIDTH: return 1;
            default: return 0;
        }
        if (index==RELAY_DELAY) return 8;
        if (index>=PUCK_RATE) return 0;
        if (index>=BUS_INSERT) return minimum(INSERT+index-BUS_INSERT);
        if (index>=REACT) {
            if (index==BUS_RETURN) return -100;
            if (index==ATTACK_MS || index==RELEASE_MS) return 1;
            if (index>=DETAIL && index<BUS_SEND) switch ((index-DETAIL)%DETAIL_STRIDE) {
                case SHIFT_HZ: return -300;
                case RING_TIME: return 20;
                case LOOKBACK: case CUT_LENGTH: return 10;
            }
            return 0;
        }
        if (index >= INSERT) {
            int field = (index - INSERT) % INSERT_STRIDE;
            if (field == INSERT_TRIM) return -24;
            return field == insertMacro(0, 3, 2) - INSERT || field == insertMacro(0, 4, 2) - INSERT ? -100 : 0;
        }
        if (index == DECAY) return 120;
        if (index == DELAY_MS) return 1;
        return index < NODE || (index < GLOBAL && (index - NODE) % STRIDE == TUNE) ? -100 : 0;
    }

    static int maximum(int index) {
        if(index>=WEAVE_RETURN) return WEAVE_MAX[index-WEAVE_RETURN];
        if(index>=GRAIN_SLOTS) return GRAIN_MAX[(index-GRAIN_SLOTS)%GRAIN_STRIDE];
        if(index>=REACTIVE_BUS) return 100;
        if(index>=BAY_WIRES) return wireMaximum((index-BAY_WIRES)%3);
        if(index>=BAY_FX) return FX_MAX[(index-BAY_FX)%16];
        if(index>=BAY) return maximum(INSERT+(index-BAY)%INSERT_STRIDE);
        if(index==BUS_INSERT) return BUS_WEAVE;
        if (index>=EXT) switch ((index-EXT)%EXT_STRIDE) {
            case PACKET_LENGTH: return 500;
            case WORD: return WORDS.length-1;
            case DIVIDE: return 16;
            case HOLDOFF: return 400;
            case WIDTH: return 160;
            case TUNER_HOLD: return 1600;
            default: return 100;
        }
        if (index>=RADIO) return 100;
        if (index==RELAY_DELAY) return 240;
        if (index==RELAY_HOPS) return 3;
        if (index>=RELAY_HOLD) return 1;
        if (index>=RELAY_MODE) return 3;
        if (index>=PUCK_RATE) return index==PUCK_MASK ? 255 : index==PUCK_TOUCH ? 7 : 100;
        if (index>=BUS_INSERT) return maximum(INSERT+index-BUS_INSERT);
        if (index>=REACT) {
            if (index==REACT) return 3;
            if (index==ATTACK_MS) return 250;
            if (index==RELEASE_MS) return 1500;
            if (index==BUS_DEST) return NODES-1;
            if (index>=DETAIL && index<BUS_SEND) switch ((index-DETAIL)%DETAIL_STRIDE) {
                case FISSURE_FREE: case BODY_TYPE: case SHIFT_FREE: case ARMED: return 1;
                case SHIFT_HZ: return 300;
                case RING_TIME: case LOOKBACK: return 2000;
                case CUT_LENGTH: return 1500;
            }
            return 100;
        }
        if (index >= INSERT) {
            switch ((index - INSERT) % INSERT_STRIDE) {
                case INSERT_TYPE: return BAY_TYPES.length - 1;
                case INSERT_BYPASS: return 1;
                case INSERT_TRIM: return 6;
                default: return 100;
            }
        }
        if (index == DECAY) return 8000;
        if (index == FEEDBACK) return 88;
        if (index == VERB_TYPE) return 1;
        if (index == DELAY_MS) return 2000;
        if (index == SHAPE) return SHAPES.length - 1;
        if (index == RESPONSE) return RESPONSES.length - 1;
        if (index == HOLD || index == FAST || index == PAN_MODE) return 1;
        if (index == PAN_ROTATION) return 359;
        if (index >= PAN_SLOT && index < PAN_END) return NODES - 1;
        if (index >= MUTE && index < FILTER) return 1;
        if (index == FILTER) return 2;
        if (index >= NODE && index < GLOBAL && (index - NODE) % STRIDE == KIND) return ENGINES.length - 1;
        return 100;
    }

    private static int wireMaximum(int field) { return field==0 ? 32 : field==1 ? 100 : 1; }

    boolean set(int index, int next) {
        next = Math.max(minimum(index), Math.min(maximum(index), next));
        if (value[index] == next) return false;
        value[index] = next;
        return true;
    }

    boolean setRoute(int route, int gain, int weight) {
        boolean changed = set(route, gain);
        changed |= set(MOTION + route, weight);
        return changed;
    }

    boolean rotatePan(int degrees) {
        boolean changed = set(PAN_MODE, 1);
        changed |= set(PAN_ROTATION, Math.floorMod(degrees, 360));
        return changed;
    }

    boolean swapPan(int first, int second) {
        if (first == second) return false;
        int slot = value[PAN_SLOT + first];
        value[PAN_SLOT + first] = value[PAN_SLOT + second];
        value[PAN_SLOT + second] = slot;
        set(PAN_MODE, 1);
        return true;
    }

    boolean resetPan() {
        boolean changed = set(PAN_ROTATION, 0);
        for (int i = 0; i < NODES; i++) changed |= set(PAN_SLOT + i, i);
        return changed;
    }

    void keepMonitorSettings(FizrState current) {
        value[OUT] = current.value[OUT];
        System.arraycopy(current.value, MUTE, value, MUTE, 2*NODES);
    }

    FizrState copy() {
        FizrState copy = new FizrState();
        System.arraycopy(value, 0, copy.value, 0, COUNT);
        return copy;
    }

    void pack(float[] output) { pack(output, 0); }

    void pack(float[] output, int offset) {
        for (int i = 0; i < COUNT; i++) {
            output[offset + i] = maximum(i) == 100 ? value[i] * .01f : value[i];
        }
    }

    boolean unpack(float[] controls) {
        boolean changed = false;
        for (int i = 0; i < COUNT; i++) {
            changed |= set(i, Math.round(controls[i] * (maximum(i) == 100 ? 100f : 1f)));
        }
        return changed;
    }

    String encode() {
        StringBuilder result = new StringBuilder("1");
        for (int i=0; i<COUNT; i++) result.append(',').append((i==PUCK_TOUCH || (i>=RELAY_HOLD && i<RELAY_HOPS)) ? 0 : value[i]);
        return result.toString();
    }

    static FizrState decode(String data) {
        FizrState state = new FizrState();
        if (data == null) return state;
        String[] items = data.split(",", -1);
        int size = items.length - 1;
        if ((size != COUNT && size != GRAIN_SLOTS && size != REACTIVE_BUS && size != BAY && size != EXT && size != NATURE && size != RADIO && size != RELAY_MODE && size != PUCK_WINDOW && size != PUCK_GRAIN && size != PUCK_RATE && size != LEGACY_COUNT && size != INSERT && size != DELAY_TONE && size != DELAY_SEND && size != PAN_END && size != PAN_ROTATION && size != RESPONSE) || !items[0].equals("1")) return state;
        try {
            for (int i = 0; i < size; i++) {
                int value = Integer.parseInt(items[i + 1]);
                state.set(i, size == DELAY_TONE ? migrateSend(i, value) : value);
            }
            state.value[PUCK_TOUCH] = 0;
            Arrays.fill(state.value,RELAY_HOLD,RELAY_HOPS,0);
            if (size == PUCK_GRAIN) state.value[PUCK_GRAIN] = 0; // Preserve pre-grain puck performances.
            if (size < PAN_END) state.value[PAN_MODE] = 0;
            int occupied = 0;
            for (int i = 0; i < NODES; i++) occupied |= 1 << state.value[PAN_SLOT + i];
            if (occupied != (1 << NODES) - 1) state.resetPan();
            return state;
        } catch (NumberFormatException failure) {
            return new FizrState();
        }
    }

    static int migrateSend(int param, int value) {
        if (param == FEEDBACK) return Math.round(value * .92f);
        if (param == VERB_TONE) return 100 - value;
        if (param == DECAY) { // Estimate the old four-line network's decay time in milliseconds.
            double gain = .45 + .0052 * Math.max(0, Math.min(100, value));
            return (int) Math.round(38 * Math.log(.001) / Math.log(gain));
        }
        return value;
    }

    static String signed(int value) { return value > 0 ? "+" + value + "%" : value + "%"; }
}
