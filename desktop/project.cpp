#include "project.h"
#include "thor_schema.h"
#include <charconv>
#include <stdexcept>

namespace desktop {
using namespace fizr;
using Text = std::string_view;
static_assert(std::size(thor::defaults) == Parameters);
static void require(bool ok, const char *error) {
    if (!ok)
        throw std::invalid_argument(error);
}
uint32_t read32(const uint8_t *p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void append32(Bytes &out, uint32_t v) {
    for (int shift : {24, 16, 8, 0})
        out.push_back(uint8_t(v >> shift));
}
static uint32_t checksum(const uint8_t *p, size_t n) {
    static const auto table = [] {
        std::array<uint32_t, 256> a{};
        for (unsigned i = 0; i < a.size(); ++i) {
            unsigned v = i;
            for (int b = 0; b < 8; ++b)
                v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
            a[i] = v;
        }
        return a;
    }();
    uint32_t crc = ~0u;
    while (n--)
        crc = (crc >> 8) ^ table[(crc ^ *p++) & 255];
    return ~crc;
}
static auto fields(Text text, char separator, size_t limit) {
    std::vector<Text> result;
    for (;;) {
        require(result.size() < limit, "Too many project fields");
        size_t end = text.find(separator);
        result.push_back(text.substr(0, end));
        if (end == Text::npos)
            return result;
        text.remove_prefix(end + 1);
    }
}
static int integer(Text s) {
    int v = 0;
    auto parsed = std::from_chars(s.data(), s.data() + s.size(), v);
    require(parsed.ec == std::errc() && parsed.ptr == s.data() + s.size(), "Invalid numeric field");
    return v;
}
static float packed(int id, int raw) {
    int v = std::clamp(raw, thor::minimum[id], thor::maximum[id]);
    return thor::maximum[id] == 100 ? v * .01f : float(v);
}
static int migrateSend(int id, int v) {
    if (id == Feedback)
        return int(std::round(v * .92));
    if (id == VerbTone)
        return 100 - std::clamp(v, 0, 100);
    if (id == Decay)
        return int(std::round(38 * std::log(.001) / std::log(.45 + .0052 * std::clamp(v, 0, 100))));
    return v;
}
static Patch patch(Text text) {
    auto f = fields(text, ',', Parameters + 1);
    int count = int(f.size()) - 1;
    constexpr int layouts[] = {Parameters,   GrainSlots, ReactiveBus, BayOffset, ExtraOffset, NatureOffset,
                               RadioOffset,  RelayMode,  PuckWindow,  PuckGrain, PuckRate,    React,
                               InsertOffset, DelayTone,  DelaySend,   Mute,      PanRotation, Response};
    require(f[0] == "1" && std::find(std::begin(layouts), std::end(layouts), count) != std::end(layouts),
            "Unknown patch layout");
    Patch p{};
    for (int i = 0; i < Parameters; ++i) {
        int v = i < count ? integer(f[i + 1]) : thor::defaults[i];
        p[i] = packed(i, count == DelayTone && i < count ? migrateSend(i, v) : v);
    }
    p[PuckTouch] = 0;
    std::fill(p.begin() + RelayHold, p.begin() + RelayHops, 0.f);
    if (count == PuckGrain)
        p[PuckGrain] = 0;
    if (count < Mute)
        p[PanMode] = 0;
    unsigned occupied = 0;
    for (int i = 0; i < Nodes; ++i)
        occupied |= 1u << int(p[PanSlot + i]);
    if (occupied != 255) {
        p[PanRotation] = 0;
        for (int i = 0; i < Nodes; ++i)
            p[PanSlot + i] = float(i);
    }
    return p;
}
static std::string title(Text encoded) {
    const Text alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    unsigned bits = 0, shift = 0;
    for (char c : encoded) {
        if (c == '=')
            break;
        auto index = alphabet.find(c);
        require(index != Text::npos, "Invalid scene name");
        bits = (bits << 6) | unsigned(index);
        shift += 6;
        if (shift >= 8) {
            shift -= 8;
            out.push_back(char(bits >> shift));
        }
    }
    return out;
}
int Take::size() const {
    int count = 0;
    for (const auto &p : lanes)
        count += int(p.second.size());
    return count;
}
bool Take::hit(int id, int tick, int mask) {
    auto found = lanes.find(id);
    if (found != lanes.end() && found->second.count(tick)) {
        found->second[tick] |= mask;
        return true;
    }
    int hits = 0;
    for (auto it = lanes.lower_bound(StrikeEvent); it != lanes.end(); ++it)
        hits += int(it->second.size());
    if (hits >= 512 || size() >= ClipPoints)
        return false;
    lanes[id][tick] = mask;
    return true;
}
bool Take::record(int id, int tick, int last, int before, int value) {
    auto &lane = lanes[id];
    auto updated = lane;
    if (last < 0 || lane.empty()) {
        updated.clear();
        updated[0] = before;
        if (tick > 0)
            updated[tick - 1] = before;
    } else if (last < tick) {
        updated.erase(updated.upper_bound(last), updated.upper_bound(tick));
    } else if (last > tick) {
        updated.erase(updated.upper_bound(last), updated.end());
        updated.erase(updated.begin(), updated.upper_bound(tick));
    }
    updated[tick] = value;
    int count = size() - int(lane.size()) + int(updated.size());
    int minimum = std::min(2, int(updated.size()));
    for (const auto &entry : lanes)
        if (entry.first != id)
            minimum +=
                clipEvent(entry.first) ? int(entry.second.size()) : std::min(2, int(entry.second.size()));
    if (minimum > ClipPoints) {
        if (lane.empty())
            lanes.erase(id);
        return false;
    }
    lane.swap(updated);
    while (count-- > ClipPoints) {
        auto dense = lanes.end();
        for (auto it = lanes.begin(); it != lanes.end(); ++it)
            if (!clipEvent(it->first) && it->second.size() > 2 &&
                (dense == lanes.end() || it->second.size() > dense->second.size()))
                dense = it;
        auto &points = dense->second;
        auto best = std::next(points.begin());
        int span = ClipTicks * 3;
        for (auto it = best; std::next(it) != points.end(); ++it) {
            int cost = std::next(it)->first - std::prev(it)->first +
                       (dense->first == id && it->first == tick ? ClipTicks : 0);
            if (cost < span) {
                span = cost;
                best = it;
            }
        }
        points.erase(best);
    }
    return true;
}
std::shared_ptr<const ControlClip> Take::compile(int variant, unsigned version) const {
    ClipPacket packet{};
    packet[0] = float(length);
    int at = 2;
    if (enabled)
        for (const auto &[id, lane] : lanes)
            for (const auto &[tick, value] : lane) {
                packet[at++] = float(id);
                packet[at++] = float(tick);
                packet[at++] = clipEvent(id) ? float(value) : packed(id, value);
            }
    packet[1] = float((at - 2) / 3);
    auto out = std::make_shared<ControlClip>();
    out->load(packet, version, variant);
    return out;
}
static auto clip(Text text, int variant, Take &take) {
    auto records = fields(text, ';', ClipPoints + 1);
    auto settings = fields(records[0], ',', 3);
    bool legacy = settings.size() == 2;
    require(legacy || (settings.size() == 3 && (settings[2] == "2" || settings[2] == "3")),
            "Unknown clip format");
    take.length = std::clamp(integer(settings[0]), 250, 30000);
    take.enabled = integer(settings[1]) != 0;
    for (size_t i = 1; i < records.size(); ++i) {
        auto point = fields(records[i], ',', 3);
        require(point.size() == 3, "Incomplete clip point");
        int id = integer(point[0]), tick = integer(point[1]), value = integer(point[2]);
        require(tick >= 0 && tick < ClipTicks, "Invalid clip time");
        if (id == Level)
            continue;
        if (!legacy && settings[2] == "3" && clipEvent(id)) {
            require(value > 0 && value <= 255, "Invalid clip hit");
            take.lanes[id][tick] = value;
        } else {
            require(id >= 0 && id < Parameters, "Unknown clip control");
            take.lanes[id][tick] =
                std::clamp(legacy ? migrateSend(id, value) : value, thor::minimum[id], thor::maximum[id]);
        }
    }
    return take.compile(variant, 1);
}
int fadeMilliseconds(int raw) {
    int v = std::clamp(raw, 0, 1000);
    return v <= 125 ? v : v <= 500 ? 125 + (v - 125) * 5 : 2000 + (v - 500) * 16;
}
std::shared_ptr<Project> parseProject(Bytes data) {
    require(data.size() >= 17 && data.size() <= MaxProject && read32(data.data()) == 0x46495a52,
            "Unknown FIZR file");
    auto version = read32(data.data() + 4);
    require(version >= 1 && version <= 12, "Unsupported Thor project version");
    size_t n = read32(data.data() + 8);
    require(n == data.size() - 16 && read32(data.data() + 12 + n) == checksum(data.data() + 12, n),
            "Damaged FIZR project");
    auto rows = fields(Text(reinterpret_cast<const char *>(data.data() + 12), n), '\n', 3);
    require(rows.size() == 3, "Missing project data");
    auto p = std::make_shared<Project>();
    p->working = patch(rows[0]);
    auto controls = fields(rows[2], ',', 8);
    require(controls.size() == 8, "Missing editor controls");
    p->active = integer(controls[0]);
    p->brushGain = std::clamp(integer(controls[1]), -100, 100);
    p->brushMod = std::clamp(integer(controls[2]), -100, 100);
    p->route = std::clamp(integer(controls[3]), 0, Routes - 1);
    p->wires = controls[4] == "1";
    p->trim = controls[5] == "1";
    p->mod = controls[6] == "1";
    p->padEditsRoute = controls[7] == "1";
    // Stream the scene directory: empty slots in sparse projects cost no allocations.
    Text score = rows[1];
    bool finished = false;
    auto next = [&]() {
        require(!finished, "Incomplete scene directory");
        size_t pos = score.find('|');
        Text value = score.substr(0, pos);
        if (pos == Text::npos)
            finished = true;
        else
            score.remove_prefix(pos + 1);
        return value;
    };
    int fmt = integer(next());
    require(fmt >= 1 && fmt <= 6, "Unknown scene format");
    p->sequence.hertz = float(.03125 * std::exp2(std::clamp(integer(next()), 0, 880) / 80.0));
    p->fadeMs = fmt >= 2 ? fadeMilliseconds(integer(next())) : 100;
    int count = fmt >= 5 ? integer(next()) : 8;
    require(count >= 1 && size_t(count) <= rows[1].size(), "Invalid scene count");
    p->slotCount = count;
    for (int slot = 0; slot < count; ++slot) {
        Text record = next();
        if (record.empty())
            continue;
        auto f = fields(record, '~', 7);
        Scene scene{};
        scene.patch = patch(f[0]);
        scene.name = "Scene " + std::to_string(slot + 1);
        if (fmt == 6) {
            require(f.size() == 6 || f.size() == 7, "Incomplete clip bank");
            scene.selected = integer(f[1]);
            require(scene.selected >= 0 && scene.selected < 4, "Invalid clip slot");
            for (int i = 0; i < 4; ++i)
                scene.clips[i] = clip(f[2 + i], i, scene.takes[i]);
            if (f.size() == 7)
                scene.name = title(f[6]);
        } else {
            if (fmt >= 3 && f.size() > 1)
                scene.clips[0] = clip(f[1], 0, scene.takes[0]);
            if (fmt >= 4 && f.size() > 2)
                scene.name = title(f[2]);
        }
        p->scenes.emplace(slot, std::move(scene));
    }
    while (!finished) {
        auto f = fields(next(), ',', 2);
        require(f.size() == 2 && p->sequence.length < SceneSteps, "Invalid scene sequence");
        int id = integer(f[0]);
        auto it = p->scenes.find(id);
        require(it != p->scenes.end(), "Missing scene in sequence");
        p->sequence.steps[p->sequence.length++] = {it->second.patch, fadeMilliseconds(integer(f[1])), id};
    }
    if (!p->scenes.count(p->active))
        p->active = -1;
    p->source = std::move(data);
    return p;
}
int fadeControl(int ms) {
    return std::clamp(ms <= 125    ? ms
                      : ms <= 2000 ? 125 + (ms - 125 + 2) / 5
                                   : 500 + (ms - 2000 + 8) / 16,
                      0, 1000);
}
int rateControl(float hz) { return std::clamp(int(std::lround(80 * std::log2(hz / .03125))), 0, 880); }

static std::string encodedName(const std::string &name) {
    constexpr char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    unsigned bits = 0, pending = 0;
    for (unsigned char c : name) {
        bits = bits << 8 | c;
        pending += 8;
        while (pending >= 6) {
            pending -= 6;
            out += chars[(bits >> pending) & 63];
        }
    }
    if (pending)
        out += chars[(bits << (6 - pending)) & 63];
    return out;
}
Bytes encodeProject(const Project &project) {
    std::string payload;
    auto field = [&](char delimiter, int v) {
        payload += delimiter;
        payload += std::to_string(v);
    };
    auto writePatch = [&](const Patch &p) {
        payload += '1';
        for (int id = 0; id < Parameters; ++id) {
            const bool transient = id == PuckTouch || (id >= RelayHold && id < RelayHops);
            field(',', transient ? 0 : int(std::lround(p[id] * (thor::maximum[id] == 100 ? 100.f : 1.f))));
        }
    };
    writePatch(project.working);
    payload += "\n6";
    field('|', rateControl(project.sequence.hertz));
    field('|', fadeControl(project.fadeMs));
    const int slots = project.scenes.empty()
                          ? project.slotCount
                          : std::max(project.slotCount, project.scenes.rbegin()->first + 1);
    field('|', slots);
    for (int i = 0; i < slots; ++i) {
        payload += '|';
        auto found = project.scenes.find(i);
        if (found == project.scenes.end())
            continue;
        const auto &s = found->second;
        writePatch(s.patch);
        field('~', s.selected);
        for (const auto &t : s.takes) {
            field('~', t.length);
            field(',', t.enabled);
            payload += ",3";
            for (const auto &[id, points] : t.lanes)
                for (auto [tick, value] : points) {
                    field(';', id);
                    field(',', tick);
                    field(',', value);
                }
        }
        payload += '~';
        payload += encodedName(s.name);
        require(payload.size() <= MaxProject - 16, "Project exceeds Thor file limit");
    }
    for (int i = 0; i < project.sequence.length; ++i) {
        const auto &step = project.sequence.steps[i];
        field('|', step.slot);
        field(',', fadeControl(step.fadeMs));
    }
    field('\n', project.active);
    field(',', project.brushGain);
    field(',', project.brushMod);
    field(',', project.route);
    field(',', project.wires);
    field(',', project.trim);
    field(',', project.mod);
    field(',', project.padEditsRoute);
    require(payload.size() <= MaxProject - 16, "Project exceeds Thor file limit");
    Bytes out;
    append32(out, 0x46495a52);
    append32(out, 12);
    append32(out, uint32_t(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    append32(out, checksum(out.data() + 12, payload.size()));
    return out;
}
const Project &factoryLibrary() {
    static auto scenes = parseProject(Bytes(std::begin(thor::library), std::end(thor::library)));
    return *scenes;
}
std::shared_ptr<Project> starterProject() {
    return parseProject(Bytes(std::begin(thor::starter), std::end(thor::starter)));
}
} // namespace desktop
