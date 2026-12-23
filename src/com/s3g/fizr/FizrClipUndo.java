package com.s3g.fizr;

import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.Map;
import java.util.TreeMap;

final class FizrClipUndo {
    private static final class Gesture {
        final Map<Integer, TreeMap<Integer, Integer>> lanes = new HashMap<>();
        final Map<Integer, Integer> controls = new HashMap<>();

        void remember(int parameter, TreeMap<Integer, Integer> previous) {
            if (!lanes.containsKey(parameter)) lanes.put(parameter, previous == null ? null : new TreeMap<>(previous));
        }
    }

    private final ArrayDeque<Gesture> history = new ArrayDeque<>();
    private Gesture current;

    void record(FizrClip clip, int parameter, int tick, int lastTick, int previous, int original, int value) {
        if (current == null) current = new Gesture();
        current.controls.putIfAbsent(parameter, original);
        clip.record(parameter, tick, lastTick, previous, value, current::remember);
    }

    boolean hit(FizrClip clip,int event,int tick,int mask) {
        finishGesture();
        Gesture gesture=new Gesture();
        if (!clip.hit(event,tick,mask,gesture::remember)) return false;
        history.push(gesture);
        return true;
    }

    boolean relay(FizrClip clip,int event,int tick,int mask) {
        if (current == null) current = new Gesture();
        return clip.hit(event,tick,mask,current::remember);
    }

    void finishGesture() {
        if (current == null) return;
        history.push(current);
        current = null;
    }

    boolean undo(FizrClip clip, FizrState patch) {
        finishGesture();
        Gesture previous = history.poll();
        if (previous == null) return false;
        for (Map.Entry<Integer, TreeMap<Integer, Integer>> lane : previous.lanes.entrySet()) {
            if (lane.getValue() == null) clip.lanes.remove(lane.getKey());
            else clip.lanes.put(lane.getKey(), lane.getValue());
        }
        for (Map.Entry<Integer, Integer> control : previous.controls.entrySet()) {
            patch.set(control.getKey(), control.getValue());
        }
        return true;
    }

    void clear() {
        current = null;
        history.clear();
    }
}
