#pragma once
#include "fizr_engine.h"
#include <string>
namespace desktop::bay {
using namespace fizr;
inline constexpr const char *kinds[] = {"OFF",  "WOOL", "RELAY", "PHASE", "THRT",  "ECHO",
                                        "COMB", "MDLY", "FSHFT", "RPHAS", "GRAIN", "PULSR"};
inline constexpr const char *names[] = {"OFF",        "WOOL",           "RELAY",  "PHASE",
                                        "THROAT",     "ECHO",           "COMB",   "MOD DELAY",
                                        "FREQ SHIFT", "REACTIVE PHASE", "GRAINS", "PULSAR"};
inline constexpr const char *labels[][8] = {
    {},
    {"DRIVE", "TONE", "MIX"},
    {"THRESH", "RESPONSE", "CHATTER"},
    {"DEPTH", "RATE", "CENTER"},
    {"MIX", "VOWEL", "SHIFT"},
    {"TIME", "FEEDBACK", "DAMP", "MIX"},
    {"TUNE", "DECAY", "DAMP", "MIX"},
    {"BASE", "RATE", "DEPTH", "FEEDBACK", "MIX"},
    {"SHIFT", "FINE", "MIX"},
    {"CENTER", "DEPTH", "RISE", "FALL"},
    {"SIZE", "DENSITY", "PITCH", "MIX", "LOOKBACK", "SPRAY", "WINDOW", "FREEZE"},
    {"RATE", "FORM", "SIZE", "MIX", "BURST", "OMIT", "WINDOW", "SKEW"}};
inline constexpr int count[] = {0, 3, 3, 3, 3, 4, 4, 5, 3, 4, 8, 8};
inline int slot(int n, int s) {
    return s ? BayOffset + (2 * n + s - 1) * NodeInsert::Stride : InsertOffset + n * NodeInsert::Stride;
}
inline int wire(int port) { return BayWires + 3 * port; }
inline int field(int n, int s, int kind) {
    int index = n * 3 + s;
    if (kind >= 10)
        return GrainSlots + GrainStride * index + (kind - 10) * 8;
    if (kind == 9)
        return ReactiveSlots + 4 * index;
    if (kind >= 5) {
        constexpr int start[] = {0, 4, 8, 13};
        return BayFx + 16 * index + start[kind - 5];
    }
    return slot(n, s) + NodeInsert::Macros + 3 * (kind - 1);
}
// A manual edit protects the complete processor (including inactive algorithms) or cable.
template <class Values, class Read, class Write>
void undoRoll(const Values &before, const Values &after, Read read, Write write) {
    auto unit = [&](std::initializer_list<std::pair<int, int>> ranges) {
        for (auto [start, length] : ranges)
            for (int id = start; id < start + length; ++id)
                if (read(id) != after[id])
                    return;
        for (auto [start, length] : ranges)
            for (int id = start; id < start + length; ++id)
                if (before[id] != after[id])
                    write(id, before[id]);
    };
    for (int n = 0; n < Nodes; ++n) {
        for (int s = 0; s < 3; ++s) {
            int i = n * 3 + s;
            unit({{slot(n, s), NodeInsert::Stride},
                  {BayFx + 16 * i, 16},
                  {ReactiveSlots + 4 * i, 4},
                  {GrainSlots + GrainStride * i, GrainStride}});
        }
        for (int j = 0; j < 4; ++j)
            unit({{wire(4 * n + j), 3}});
    }
}
inline constexpr const char *weave[] = {"LENGTH", "OVERLAP", "EDGE", "DRIFT", "HOLD"};
inline std::string address(int id) {
    for (int n = 0; n < Nodes; ++n) {
        std::string node = "N" + std::to_string(n + 1) + " ";
        for (int s = 0; s < 3; ++s) {
            std::string prefix = node + char('A' + s) + " ";
            int base = slot(n, s);
            const char *common[] = {"Processor", "Bypass", "Trim"};
            if (id >= base && id < base + 3)
                return prefix + common[id - base];
            for (int k = 1; k <= 11; ++k) {
                int index = id - field(n, s, k);
                if (index >= 0 && index < count[k])
                    return prefix + names[k] + " " + labels[k][index];
            }
        }
        for (int j = 0; j < 4; ++j) {
            int index = id - wire(4 * n + j);
            const char *cable[] = {"Source", "Cable level", "Replace"};
            if (index >= 0 && index < 3)
                return node + (j == 3 ? "Return" : std::string(1, char('A' + j))) + " " + cable[index];
        }
    }
    return {};
}
inline std::string returnName(int id) {
    if (id >= WeaveReturn)
        return std::string("Weave ") + weave[id - WeaveReturn];
    if (id >= ReactiveBus)
        return std::string("Reactive ") + labels[9][id - ReactiveBus];
    if (id >= BusInsert + 3) {
        int i = id - BusInsert - 3;
        return std::string(names[1 + i / 3]) + " " + labels[1 + i / 3][i % 3];
    }
    if (id >= BusInsert) {
        const char *n[] = {"Processor", "Bypass", "Trim"};
        return n[id - BusInsert];
    }
    if (id == BusDest)
        return "Return to node";
    if (id == BusReturn)
        return "Return gain";
    return "N" + std::to_string(1 + id - BusSend) + " send";
}
} // namespace desktop::bay
