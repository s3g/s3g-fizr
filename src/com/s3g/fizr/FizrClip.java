package com.s3g.fizr;

import java.util.Map;
import java.util.TreeMap;

final class FizrClip {
    static final int TICKS = 4096, POINTS = 2048, PACKED_SIZE = 2 + POINTS * 3;
    static final int MIN_LENGTH = 250, MAX_LENGTH = 30000, DEFAULT_LENGTH = 4000;
    final TreeMap<Integer, TreeMap<Integer, Integer>> lanes = new TreeMap<>();
    // Separate stable event IDs share the clip timeline and undo storage, never the patch array.
    static final int STRIKE_EVENT=4096, FRACTURE_EVENT=4097, CUT_EVENT=4098, MAX_HITS=512;
    static final int RELAY_BASE=4200, RELAY_MIN_MS=8, RELAY_MAX_MS=240;
    // IDs 8192..238015 are hit trains recorded by earlier builds.
    static boolean event(int id) {
        return (id>=RELAY_BASE+RELAY_MIN_MS && id<=RELAY_BASE+RELAY_MAX_MS) || id >= STRIKE_EVENT && id <= CUT_EVENT || id >= 8192 && id < 238016;
    }

    boolean hit(int id,int tick,int mask,LaneBackup backup) {
        if (!event(id) || tick<0 || tick>=TICKS || mask<=0 || mask>255) return false;
        TreeMap<Integer,Integer> lane=lanes.get(id);
        int previous=lane==null ? 0 : lane.getOrDefault(tick,0);
        if ((previous|mask)==previous) return false;
        if (previous==0 && (hits()>=MAX_HITS || pointCount()>=POINTS)) return false;
        if (backup!=null) backup.remember(id,lane);
        lanes.computeIfAbsent(id,ignored->new TreeMap<>()).put(tick,previous|mask);
        return true;
    }
    int hits() {
        int count=0;
        for(TreeMap<Integer,Integer> lane:lanes.tailMap(STRIKE_EVENT).values()) count+=lane.size();
        return count;
    }
    int controlCount() { return lanes.headMap(STRIKE_EVENT).size(); }
    int length = DEFAULT_LENGTH;
    boolean enabled = true;

    interface LaneBackup { void remember(int parameter, TreeMap<Integer, Integer> previous); }

    void record(int param, int tick, int previousTick, int previous, int value) {
        record(param, tick, previousTick, previous, value, null);
    }

    void record(int param, int tick, int previousTick, int previous, int value, LaneBackup backup) {
        TreeMap<Integer, Integer> original = lanes.get(param);
        // Each continuous lane keeps its endpoints. At capacity, a new lane can
        // require more endpoints than thinning can ever recover.
        if ((original == null || original.size() < 2) && pointCount() > POINTS - 3) {
            TreeMap<Integer, Integer> trial = original == null ? new TreeMap<>() : new TreeMap<>(original);
            writePoint(trial, tick, previousTick, previous, value);
            int minimum = Math.min(2, trial.size());
            for (Map.Entry<Integer, TreeMap<Integer, Integer>> entry : lanes.entrySet()) {
                if (entry.getKey() == param) continue;
                int size = entry.getValue().size();
                minimum += event(entry.getKey()) ? size : Math.min(2, size);
            }
            if (minimum > POINTS) return;
        }
        if (backup != null) backup.remember(param, original);
        TreeMap<Integer, Integer> lane = lanes.computeIfAbsent(param, ignored -> new TreeMap<>());
        writePoint(lane, tick, previousTick, previous, value);
        while (pointCount() > POINTS) thin(param, tick, backup);
    }

    private static void writePoint(TreeMap<Integer, Integer> lane, int tick, int previousTick, int previous, int value) {
        if (previousTick < 0 || lane.isEmpty()) {
            lane.clear();
            lane.put(0, previous);
            if (tick > 0) lane.put(tick - 1, previous);
        } else if (tick > previousTick) {
            lane.subMap(previousTick, false, tick, true).clear();
        } else if (tick < previousTick) {
            lane.tailMap(previousTick, false).clear();
            lane.headMap(tick, true).clear();
        }
        lane.put(tick, value);
    }

    int pointCount() {
        int count = 0;
        for (TreeMap<Integer, Integer> lane : lanes.values()) count += lane.size();
        return count;
    }

    private void thin(int edited, int tick, LaneBackup backup) {
        TreeMap<Integer, Integer> dense = null;
        int most = 2, parameter = -1;
        for (Map.Entry<Integer, TreeMap<Integer, Integer>> lane : lanes.entrySet()) {
            if (!event(lane.getKey()) && lane.getValue().size() > most) {
                most = lane.getValue().size();
                dense = lane.getValue();
                parameter = lane.getKey();
            }
        }
        if (dense == null) return;
        if (backup != null) backup.remember(parameter, dense);
        int remove = dense.higherKey(dense.firstKey()), bestSpan = Integer.MAX_VALUE;
        int previous = dense.firstKey();
        for (int point : dense.tailMap(previous, false).keySet()) {
            Integer next = dense.higherKey(point);
            if (next == null) break;
            if (dense != lanes.get(edited) || point != tick) {
                int span = next - previous;
                if (span < bestSpan) {
                    bestSpan = span;
                    remove = point;
                }
            }
            previous = point;
        }
        dense.remove(remove);
    }

    void pack(float[] target) {
        target[0] = length;
        int offset = 2;
        if (enabled) {
            for (Map.Entry<Integer, TreeMap<Integer, Integer>> lane : lanes.entrySet()) {
                int param = lane.getKey();
                for (Map.Entry<Integer, Integer> point : lane.getValue().entrySet()) {
                    target[offset++] = param;
                    target[offset++] = point.getKey();
                    target[offset++] = !event(param) && FizrState.maximum(param) == 100 ? point.getValue() * .01f : point.getValue();
                }
            }
        }
        target[1] = (offset - 2) / 3;
    }

    String encode() {
        StringBuilder data = new StringBuilder().append(length).append(',').append(enabled ? 1 : 0).append(",3");
        for (Map.Entry<Integer, TreeMap<Integer, Integer>> lane : lanes.entrySet()) {
            for (Map.Entry<Integer, Integer> point : lane.getValue().entrySet()) {
                data.append(';').append(lane.getKey()).append(',').append(point.getKey()).append(',').append(point.getValue());
            }
        }
        return data.toString();
    }

    static FizrClip decode(String data) {
        FizrClip clip = new FizrClip();
        String[] records = data.split(";", -1);
        if (records.length > POINTS + 1) return clip;
        String[] settings = records[0].split(",", -1);
        boolean legacy = settings.length == 2;
        if (!legacy && (settings.length != 3 || (!settings[2].equals("2") && !settings[2].equals("3")))) return clip;
        try {
            clip.length = Math.max(MIN_LENGTH, Math.min(MAX_LENGTH, Integer.parseInt(settings[0])));
            clip.enabled = !settings[1].equals("0");
            for (int i = 1; i < records.length; i++) {
                String[] point = records[i].split(",", -1);
                if (point.length != 3) continue;
                int param = Integer.parseInt(point[0]), tick = Integer.parseInt(point[1]);
                if (!legacy && settings[2].equals("3") && event(param)) {
                    clip.hit(param,tick,Integer.parseInt(point[2]),null);
                    continue;
                }
                if (param < 0 || param >= FizrState.COUNT || param == FizrState.OUT || tick < 0 || tick >= TICKS) continue;
                int raw = Integer.parseInt(point[2]);
                if (legacy) raw = FizrState.migrateSend(param, raw);
                int value = Math.max(FizrState.minimum(param), Math.min(FizrState.maximum(param), raw));
                clip.lanes.computeIfAbsent(param, ignored -> new TreeMap<>()).put(tick, value);
            }
            return clip;
        } catch (NumberFormatException badRecord) {
            return new FizrClip();
        }
    }
}
