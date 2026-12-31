#pragma once
#include "bay.h"
#include "sound_fields.h"
#include "thor_schema.h"
#include <random>
namespace desktop {
// Desktop adapter for Thor's FizrPatchProfile and FizrInsertRandomizer. All work runs on the editor thread.
struct PatchRoll {
    using Values = std::array<int, fizr::Parameters>;
    Values value;
    std::mt19937 &generator;
    int profile;
    int next(int limit) { return std::uniform_int_distribution<int>(0, limit - 1)(generator); }
    bool coin() { return next(2) != 0; }
    void set(int id, int v) { value[id] = std::clamp(v, thor::minimum[id], thor::maximum[id]); }
    int draw(int a, int b) { return std::min(a, b) + next(std::abs(a - b) + 1); }
    int band(int a, int b, int c, int d) {
        return profile == 2 ? draw(a, b) : profile == 1 ? draw(b, c) : draw(c, d);
    }
    int bipolar(int n) { return coin() ? n : -n; }
    int node(int n, int f) { return fizr::NodeOffset + n * fizr::NodeStride + f; }
    int route(int d, int s) { return d * 8 + s; }
    void setRoute(int id, int g, int m) {
        set(id, g);
        set(fizr::MotionOffset + id, m);
    }
    static constexpr int preferred[3][4] = {{4, 9, 1, 8}, {4, 5, 10, 2}, {6, 7, 11, 5}};
    inline static const std::vector<int> TRANSIENT = {5, 6, 7, 4};
    inline static const std::vector<int> TONAL = {3, 9, 7, 8};
    inline static const std::vector<int> TEXTURE = {2, 4, 1, 9};
    inline static const std::vector<int> SPACE = {5, 6, 7};
    inline static const std::vector<int> COLOUR = {4, 1, 3, 9, 8};

    // Min/max pairs follow the panel's parameter order. Keep regeneration and wet levels moderate.
    inline static const std::vector<std::vector<int>> ranges = {
        {},
        {12, 38, 28, 72, 24, 52},                // Wool
        {12, 32, 36, 75, 8, 30},                 // Relay
        {32, 70, 12, 48, -40, 40},               // Phase
        {26, 56, 18, 84, -32, 32},               // Throat
        {45, 310, 12, 34, 36, 74, 22, 45},       // Echo
        {70, 450, 80, 430, 30, 70, 20, 44},      // Comb
        {4, 19, 14, 125, 23, 65, 8, 30, 24, 52}, // Modulated delay
        {-50, 50, -75, 75, 22, 48},              // Frequency shifter
        {22, 68, 38, 77, 16, 55, 34, 75}         // Reactive phase
    };

    void generateBay(int selected, int rows, int cables) {
        std::array<int, 8> order{};
        std::array<int, 8> depth{};
        for (int n = 0; n < 8; n++) {
            order[n] = n;
            for (int s = 0; s < 3; s++)
                set(bay::slot(n, s), 0);
            for (int j = 0; j < 4; j++)
                set(bay::wire(n * 4 + j), 0);
        }
        std::swap(order[0], order[selected]);
        for (int i = 0; i < rows; i++) {
            if (i > 0) {
                // Prefer nodes already contributing to this patch, but any node is eligible.
                int total = 0, choice = i;
                for (int k = i; k < 8; k++) {
                    int weight = 12 + value[node(order[k], 1)];
                    total += weight;
                    if (next(total) < weight)
                        choice = k;
                }
                std::swap(order[i], order[choice]);
            }
            int n = order[i];
            depth[n] = (i == 0 ? 2 : 1) + (next(3) == 0 ? 1 : 0);
            fillRow(n, depth[n]);
        }

        int remaining = cables;
        for (int i = 1; i < rows; i++) {
            // The first cable always leaves the selected node. Later sources precede their destinations.
            if (i > 1 && next(rows - i) >= remaining)
                continue;
            int dest = order[i], source = order[0], total = 0;
            for (int k = 0; k < i; k++) {
                int weight = 15 + std::abs(value[route(dest, order[k])]);
                total += weight;
                if (next(total) < weight)
                    source = order[k];
            }
            int jack = bay::wire(dest * 4 + next(depth[dest]));
            int tap = draw(1, depth[source]);
            set(jack, 1 + source * 4 + tap);
            set(jack + 1, draw(16, 34));
            set(jack + 2, 0); // Add to the engine feeding this row.
            remaining--;
        }
    }

    void granularAccent(int n, int type) {
        set(bay::slot(n, 0), type);
        int base = bay::field(n, 0, type);
        if (type == 10) {
            set(base, draw(42, 130));
            set(base + 1, draw(12, 27));
            set(base + 4, draw(75, 250));
            set(base + 5, draw(14, 46));
            set(base + 7, 0);
        } else {
            set(base, draw(37, 68));
            set(base + 1, draw(37, 59));
            set(base + 4, draw(0, 3));
            set(base + 5, draw(0, 18));
        }
        set(base + 3, draw(38, 62));
    }

    void fillRow(int n, int depth) {
        const std::vector<int> *pool;
        switch (value[node(n, 0)]) {
        case 1:
        case 4:
        case 9:
            pool = &TRANSIENT;
            break; // Fissure and pulse engines
        case 2:
        case 3:
        case 6:
        case 10:
            pool = &TONAL;
            break; // Shift, Ring and carriers
        default:
            pool = &TEXTURE;
        }
        int used = 0;
        for (int s = 0; s < depth; s++) {
            int type = 0, choices = 0;
            for (int candidate : *pool) {
                if ((used & (1 << candidate)) != 0)
                    continue;
                choices++;
                if (next(choices) == 0)
                    type = candidate;
            }
            used |= 1 << type;
            int slot = bay::slot(n, s);
            set(slot, type);
            set(slot + 1, 0);
            set(slot + 2, draw(-3, 0));
            int first = bay::field(n, s, type);
            const auto &range = ranges[type];
            for (int i = 0; i < int(range.size()); i += 2)
                set(first + i / 2, draw(range[i], range[i + 1]));
            pool = type >= 5 && type <= 7 ? &COLOUR : &SPACE;
        }
    }

    void whole() {
        // Keep at least one autonomous radio source. Vary its node and the supporting voices.
        int first = next(8), used = 0;
        for (int i = 0; i < 8; i++) {
            int n = (first + i) % 8;
            int kind = i == 0 ? preferred[profile][0] : chooseEngine(used);
            used |= 1 << kind;
            sound(n, kind);
        }
        matrix();
        movement();
        returns();
        int rows = profile == 2 ? draw(2, 3) : profile == 1 ? draw(4, 5) : 6;
        int cables = profile == 2 ? 1 : profile == 1 ? 2 : draw(3, 4);
        generateBay(first, rows, cables);
        for (int n = 0; n < 8; n++)
            for (int s = 0; s < 3; s++)
                tuneInsert(n, s);
        if (next(3) == 0) {
            if (profile == 2) {
                set(fizr::BusInsert, 6);
                set(fizr::WeaveReturn, draw(600, 1600));
                set(fizr::WeaveReturn + 3, draw(18, 55));
            } else
                granularAccent(first, profile == 0 ? 11 : 10);
        }
        return;
    }

    int chooseEngine(int used) {
        int choice = 0, total = 0;
        for (int kind = 0; kind < 12; kind++) {
            if ((used & (1 << kind)) != 0)
                continue;
            int weight = 1;
            for (int favored : preferred[profile])
                if (kind == favored)
                    weight = 5;
            total += weight;
            if (next(total) < weight)
                choice = kind;
        }
        return choice;
    }

    void matrix() {
        std::fill_n(value.begin(), fizr::NodeOffset, 0);
        for (int dest = 0; dest < 8; dest++) {
            int previous = (dest + 8 - 1) % 8;
            setRoute(route(dest, dest), band(49, 61, 71, 82), bipolar(band(14, 34, 58, 78)));
            int count = profile == 2 ? 1 : profile == 1 ? draw(2, 3) : draw(4, 5);
            int used = 1 << dest;
            // A ring gives every strike a path through the instrument, even on the sparsest roll.
            for (int k = 0; k < count; k++) {
                int source = previous;
                if (k > 0)
                    do {
                        source = next(8);
                    } while ((used & (1 << source)) != 0);
                used |= 1 << source;
                setRoute(route(dest, source), bipolar(band(18, 32, 45, 59)), bipolar(band(28, 50, 73, 97)));
            }
        }
        set(fizr::Regen, band(47, 60, 71, 83));
    }

    void movement() {
        set(fizr::Shape, profile == 2 ? draw(1, 2) : profile == 0 ? draw(2, 3) : draw(1, 3));
        set(fizr::Depth, band(25, 45, 72, 96));
        set(fizr::Fast, profile == 0 ? 1 : 0);
        set(fizr::Rate, profile == 2 ? draw(10, 46) : profile == 1 ? draw(50, 86) : draw(55, 87));
        set(fizr::Response, profile == 0 ? 2 : profile == 2 ? 0 : draw(0, 1));
        set(fizr::React, profile == 0 ? 3 : draw(1, 2));
        set(fizr::ReactDepth, band(10, 22, 33, 46));
        set(fizr::Threshold, draw(9, 24));
        set(fizr::AttackMs, band(140, 63, 17, 3));
        set(fizr::ReleaseMs, band(970, 470, 160, 34));
        set(fizr::RelayHops, profile == 2 ? 1 : profile == 1 ? 2 : 3);
        std::array<int, 3> delays =
            profile == 2 ? std::array<int, 3>{120, 180, 240}
                         : profile == 1 ? std::array<int, 3>{30, 60, 90} : std::array<int, 3>{8, 15, 30};
        set(fizr::RelayDelay, delays[next(3)]);
        for (int n = 0; n < 8; n++) {
            // Slow relays catch or pass a gesture. Quick relays cut, catch or fold it.
            set(fizr::RelayMode + n, profile == 2 ? (coin() ? 1 : 3) : draw(0, profile == 0 ? 2 : 3));
        }
    }

    void sound(int n, int kind) {
        set(node(n, 0), kind);
        set(node(n, 1), draw(48, 72));
        set(node(n, 2), band(27, 43, 60, 79));
        set(node(n, 3), bipolar(band(6, 26, 54, 84)));
        set(node(n, 4), draw(25, 79));
        if (kind == 1) {
            set(fizr::detail(n, fizr::FissureFree), 1);
            set(fizr::detail(n, fizr::BodyType), next(2));
            set(fizr::detail(n, fizr::RingTime), band(830, 410, 150, 43));
            set(fizr::detail(n, fizr::Hardness), band(18, 37, 62, 85));
            set(fizr::detail(n, fizr::Sensitivity), draw(45, 75));
        }
        if (kind == 2 || kind == 3) {
            set(fizr::detail(n, fizr::ShiftFree), 1);
            set(fizr::detail(n, fizr::ShiftHz), bipolar(band(12, 76, 142, 205)));
            set(fizr::detail(n, fizr::ShiftBody), draw(28, 70));
            set(fizr::detail(n, fizr::ShiftRegen), band(13, 27, 40, 54));
        }
        if (kind >= 4 && kind <= 6) {
            int offset = kind - 4;
            set(fizr::radioControl(n, offset * 2), band(22, 40, 62, 86));
            set(fizr::radioControl(n, offset * 2 + 1), draw(36, 76));
            set(fizr::natureControl(n, offset), band(12, 31, 52, 75));
        } else if (kind == 7 || kind == 8) {
            int start = kind == 7 ? 3 : 7;
            for (int i = 0; i < 4; i++)
                set(fizr::natureControl(n, start + i), draw(21, 78));
        }
        for (int i = 0; i < extraRanges[kind].second; ++i) {
            int field = extraRanges[kind].first + i;
            int setting;
            switch (field) {
            case 5:
                setting = band(240, 118, 46, 9);
                break;
            case 6:
                setting = next(8);
                break;
            case 9:
                setting = band(11, 7, 4, 2);
                break;
            case 10:
                setting = band(150, 72, 29, 6);
                break;
            case 11:
                setting = band(106, 48, 20, 4);
                break;
            case 14:
                setting = band(1100, 490, 170, 48);
                break;
            case 19:
                setting = draw(0, 16);
                break;
            default:
                setting = band(16, 35, 57, 79);
            }
            set(fizr::extraControl(n, field), setting);
        }
    }

    void tuneInsert(int n, int s) {
        int type = value[bay::slot(n, s)];
        if (type == 0)
            return;
        int first = bay::field(n, s, type);
        switch (type) {
        case 2:
            set(first, band(5, 15, 27, 36));
            set(first + 1, band(12, 32, 57, 83));
            set(first + 2, band(0, 9, 23, 43));
            break;
        case 3:
            set(first + 1, band(8, 26, 49, 78));
            break;
        case 9:
            set(first + 2, band(76, 47, 22, 8));
            set(first + 3, band(73, 49, 25, 10));
            break;
        case 5:
            set(first, band(530, 245, 104, 25));
            break;
        case 6:
            set(first + 1, band(670, 350, 168, 48));
            break;
        case 7:
            set(first + 1, band(13, 49, 128, 295));
            break;
        default:
            break;
        }
    }

    void returns() {
        set(fizr::DelayMs, band(670, 320, 125, 32));
        set(fizr::Feedback, draw(18, 43));
        set(fizr::DelayReturn, draw(24, 43));
        set(fizr::DelayTone, draw(36, 71));
        set(fizr::Crossfeed, draw(30, 78));
        set(fizr::Decay, band(2900, 1480, 750, 280));
        set(fizr::VerbType, next(2));
        set(fizr::VerbReturn, draw(20, 40));
        set(fizr::VerbTone, draw(34, 72));
        set(fizr::VerbWidth, draw(52, 92));
        set(fizr::PanRotation, next(360));

        int dest = next(8);
        set(fizr::BusDest, dest);
        set(fizr::BusReturn, bipolar(band(12, 21, 29, 37)));
        int effect = profile == 2 ? 3 : profile == 0 ? 1 : 4;
        set(fizr::BusInsert, effect);
        int macros = fizr::BusInsert + 3 + 3 * (effect - 1);
        for (int i = 0; i < 3; i++)
            set(macros + i, draw(23, 63));
        for (int n = 0; n < 8; n++) {
            // Stagger send pairs so there are dry voices alongside the two time effects.
            int offset = (n + 8 - dest) % 8;
            if (offset % 3 == 1)
                set(fizr::DelaySend + n, draw(18, 47));
            if (offset % 3 == 2)
                set(fizr::VerbSend + n, draw(20, 45));
            if (offset == 1 || offset == 4)
                set(fizr::BusSend + n, draw(22, 45));
        }
    }

    void routes() {
        std::fill_n(value.begin(), fizr::NodeOffset, 0);
        int offset = next(12);
        for (int d = 0; d < 8; ++d) {
            setRoute(d * 8 + d, draw(54, 83), draw(-45, 45));
            int src = (d + 7) % 8, used = (1 << d) | (1 << src), extra = next(3);
            for (int k = 0; k <= extra; ++k) {
                if (k) {
                    do {
                        src = next(8);
                    } while (used & (1 << src));
                    used |= 1 << src;
                }
                setRoute(d * 8 + src, bipolar(draw(16, 51)), draw(-90, 90));
            }
            set(node(d, 0), (d + offset) % 12);
            set(node(d, 1), draw(48, 71));
            set(node(d, 2), draw(33, 66));
            set(node(d, 3), draw(-75, 75));
            set(node(d, 4), draw(20, 80));
        }
    }
};
} // namespace desktop
