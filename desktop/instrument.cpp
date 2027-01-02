#include "instrument.h"
#include "thor_schema.h"
#include <cstring>
#include <chrono>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#include <fstream>
#include <random>
#ifdef _WIN32
#include <windows.h>
#endif

namespace desktop {
using namespace fizr;
namespace {
constexpr uint32_t Session = 0x465a5031; // FZP1, big endian; Thor bytes follow the desktop controls.
constexpr size_t SessionHeader = (6 + EditCount) * 4;
int raw(const Patch &patch, int id) {
    return int(std::lround(patch[id] * (thor::maximum[id] == 100 ? 100.f : 1.f)));
}
float packed(int id, int value) { return thor::maximum[id] == 100 ? value * .01f : float(value); }
uint64_t token(unsigned revision, int value) { return uint64_t(revision) << 32 | uint32_t(value); }
int signedValue(uint64_t word) { return int(int32_t(uint32_t(word))); }
} // namespace
Instrument::Instrument(const clap_host_t *h) : host(h) {
    for (auto &v : daw) v.store(0);
    for (auto &word : dirty) word.store(0);
    for (auto &m : meters)
        m.store(0);
    for (auto &command : relayHits)
        command.store(0);
    // Fixed windows are initialized before either audio or GUI can access them.
    nodeTap.prepare(48000);
    outputTap.prepare(48000);
    auto p = starterProject();
    workspace = {p->brushGain, p->brushMod, p->route, p->wires, p->trim, p->mod, p->padEditsRoute};
    publish(p, -2, -1, false, p->working);
}
Instrument::~Instrument() { closeEditor(*this); }
void Instrument::publish(std::shared_ptr<const Project> p, int slot, int variant, bool sequence,
                         const Patch &patch, bool liveEdit) {
    nextScene = nextClip = -1;
    launchAck = 0;
    Snapshot next;
    next.liveEdit = liveEdit;
    next.project = p;
    next.slot = slot;
    next.variant = variant;
    sequencePaused = false;
    next.sequence = sequence;
    next.base = patch;
    next.revision = ++revision;
    next.clipOwner = ++nextClipOwner;
    next.program = std::make_shared<SceneProgram>(p->sequence);
    next.programRevision = ++programRevision;
    composeClips(next);
    for (int id : editableIds)
        values[id].store(token(revision, raw(patch, id)));
    exchangeSnapshot(std::move(next));
    edits.fetch_add(1);
}
void Instrument::exchangeSnapshot(Snapshot next) {
    slots[write] = std::move(next);
    shown = write;
    write = middle.exchange(write | 4, std::memory_order_acq_rel) & 3;
}
void Instrument::composeClips(Snapshot &s) {
    int active = s.slot == -2 ? s.project->active : s.slot;
    s.clips.clear();
    for (auto &bank : s.alternate) bank.clear();
    for (const auto &[key, take] : modified)
        s.alternate[key.second][key.first] = take.compile(key.second, ++clipVersion);
    for (const auto &[slot, scene] : s.project->scenes) {
        int variant = slot == active && s.variant >= 0 ? s.variant : scene.selected;
        auto found = modified.find({slot, variant});
        if (found != modified.end())
            s.clips.emplace(slot, s.alternate[variant].at(slot));
        else if (scene.clips[variant])
            s.clips.emplace(slot, scene.clips[variant]);
    }
}
void Instrument::publishClips() {
    if (batchEpoch.load() & 1u) {
        clipUpdatePending = true;
        return;
    }
    clipUpdatePending = false;
    const auto key = takeKey();
    Snapshot next = current();
    next.clips[key.first] = modified.at(key).compile(key.second, ++clipVersion);
    next.alternate[key.second][key.first] = next.clips[key.first];
    exchangeSnapshot(std::move(next));
    notifyChange(false);
}
Instrument::TakeKey Instrument::takeKey() const {
    const auto &s = current();
    int slot = s.slot == -2 ? s.project->active : s.slot;
    auto it = s.project->scenes.find(slot);
    return {slot, s.variant >= 0 ? s.variant : it == s.project->scenes.end() ? 0 : it->second.selected};
}
const Take &Instrument::take() const {
    auto key = takeKey();
    auto found = modified.find(key);
    if (found != modified.end())
        return found->second;
    auto s = current().project->scenes.find(key.first);
    static const Take empty;
    return s == current().project->scenes.end() ? empty : s->second.takes[key.second];
}
void Instrument::backupTake() {
    if (undoKey != takeKey())
        history.clear();
    undoKey = takeKey();
    if (history.size() == 64)
        history.erase(history.begin());
    history.push_back({take(), touched, {}});
}
void Instrument::toggleRecord() {
    if (armed) {
        armed = false;
        touched.clear();
        publishClips();
        return;
    }
    if (current().sequence && takeKey().first >= 0)
        select(takeKey().first, takeKey().second, false, true);
    if (takeKey().first < 0) {
        error = "Choose a scene in Live to record";
        return;
    }
    backupTake();
    Take t = take();
    t.enabled = true;
    modified[takeKey()] = std::move(t);
    touched.clear();
    armed = true;
    history.clear();
    requestClipRestart();
    newGesture = true;
    error.clear();
    if (liveHoldMask) {
        Batch batch(*this);
        unsigned held = liveHoldMask;
        liveHoldMask = 0;
        for (int n = 0; n < Nodes; ++n)
            if (held & (1u << n))
                recordHit(RelayEventBase + relayDuration[n], 1 << n);
        recordHold(held);
        // A take started mid-gesture needs the relay timing that shaped the held hits.
        auto &clip = modified.at(takeKey());
        auto seedControl = [&](int id) {
            if (clip.lanes.count(id))
                return;
            int v = value(id);
            if (!clip.record(id, 0, -1, v, v))
                error = "Clip point limit";
        };
        for (int id = RelayMode; id < RelayHold; ++id)
            seedControl(id);
        seedControl(RelayHops);
        seedControl(RelayDelay);
    }
    if (!running.load())
        setManual(true);
    publishClips();
}
void Instrument::editTake(int length, bool enabled, bool clear) {
    if (takeKey().first < 0 || armed)
        return;
    backupTake();
    Take t = take();
    t.length = std::clamp(length, 250, 30000);
    t.enabled = enabled;
    if (clear)
        t.lanes.clear();
    modified[takeKey()] = std::move(t);
    publishClips();
}
void Instrument::undoTake() {
    if (!canUndo())
        return;
    auto previous = std::move(history.back());
    history.pop_back();
    modified[takeKey()] = std::move(previous.take);
    if (armed)
        touched = std::move(previous.touched);
    for (auto [id, original] : previous.base)
        setValue(revision, id, original);
    if (!previous.base.empty())
        notifyChange(true);
    newGesture = true;
    publishClips();
}
int Instrument::playTick() const {
    const auto owner = current().clipOwner;
    const auto reading = tick.load();
    return unsigned(reading >> 32) == owner ? signedValue(reading) : 0;
}
int Instrument::clipPosition() const {
    if (!running.load() || current().sequence || takeKey().first < 0)
        return -1;
    const auto &clip = take();
    return clip.enabled && (armed || !clip.lanes.empty()) ? playTick() : -1;
}
void Instrument::rewindClip() {
    if (!armed && clipPosition() >= 0)
        requestClipRestart();
}
void Instrument::requestClipRestart() {
    Snapshot next = current();
    next.clipOwner = ++nextClipOwner;
    next.restartClip = true;
    exchangeSnapshot(std::move(next));
    host->request_process(host);
}
void Instrument::recordControl(int id, int before, int v, bool captureUnchanged) {
    if (!armed || id == Level || (!captureUnchanged && v == before))
        return;
    if (newGesture) {
        backupTake();
        newGesture = false;
    }
    Take &t = modified.at(takeKey());
    auto prev = touched.find(id);
    int at = playTick();
    bool first = prev == touched.end();
    if (!t.record(id, at, first ? -1 : prev->second, before, v)) {
        error = "Clip point limit";
        return;
    }
    touched[id] = at;
    publishClips();
}
void Instrument::recordHit(int id, int mask) {
    if (armed && newGesture) {
        backupTake();
        newGesture = false;
    }
    if (armed) {
        if (modified.at(takeKey()).hit(id, playTick(), mask))
            publishClips();
        else
            error = "Clip hit limit";
    }
}
void Instrument::recordHold(unsigned mask) {
    for (int n = 0; n < Nodes; ++n)
        if ((mask ^ liveHoldMask) & (1u << n))
            recordControl(RelayHold + n, (liveHoldMask >> n) & 1, (mask >> n) & 1);
    liveHoldMask = mask;
}
void Instrument::notifyChange(bool params) {
    if (params)
        if (auto *h = static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS)))
            h->rescan(host, CLAP_PARAM_RESCAN_VALUES);
    if (auto *h = static_cast<const clap_host_state_t *>(host->get_extension(host, CLAP_EXT_STATE)))
        h->mark_dirty(host);
    host->request_process(host);
}
void Instrument::select(int slot, int variant, bool sequence, bool preserveRelay) {
    const auto s = current();
    if (variant < -1 || variant > 3 || (slot != -2 && !s.project->scenes.count(slot)))
        return;
    if (slot == s.slot && sequence == s.sequence && variant >= 0) {
        selectClip(variant);
        return;
    }
    if (armed)
        toggleRecord();
    history.clear();
    if (!preserveRelay)
        clearRelay();
    Patch p = slot == -2 ? s.project->working : s.project->scenes.at(slot).patch;
    p[Level] = packed(Level, value(Level));
    if (slot == s.slot && sequence != s.sequence)
        p = workingPatch();
    auto project = s.project;
    int actual = slot == -2 ? project->active : slot;
    if (variant >= 0 && project->scenes.count(actual) && project->scenes.at(actual).selected != variant) {
        auto updated = std::make_shared<Project>(*project);
        updated->scenes.at(actual).selected = variant;
        project = updated;
    }
    publish(project, slot, variant, sequence && project->sequence.length, p);
    notifyChange(true);
}
void Instrument::setManual(bool v) {
    audition.store(v);
    host->request_process(host);
}
void Instrument::pause(bool panic) {
    if (armed)
        toggleRecord();
    if (current().sequence)
        select(current().slot, current().variant, false);
    else
        clearRelay();
    audition.store(false);
    stopRequest.fetch_or(panic ? 3u : 1u);
    host->request_process(host);
}
void Instrument::reseedIfRunning() {
    if (running.load()) {
        rolledRevision = current().revision;
        host->request_process(host);
    }
}
void Instrument::strike(int n, bool fracture) {
    if (n >= 0 && n < Nodes) {
        recordHit(fracture ? FractureEvent : StrikeEvent, 1 << n);
        (fracture ? fractures : strikes).fetch_or(1u << n);
    }
    host->request_process(host);
}
void Instrument::relayTouch(int n, int ms, unsigned others) {
    if (n < 0 || n >= Nodes)
        return;
    relayDuration[n] = std::clamp(ms, RelayMinMs, RelayMaxMs);
    recordHit(RelayEventBase + relayDuration[n], 1 << n);
    recordHold(latchedRelay | others | (1u << n));
    relayMask.store(liveHoldMask);
    relayHits[n].store(std::clamp(ms, RelayMinMs, RelayMaxMs));
    host->request_process(host);
}
void Instrument::clearRelay() {
    latchedRelay = 0;
    releaseRelay();
}
void Instrument::toggleRelayHold(int n, int ms) {
    if (n < 0 || n >= Nodes)
        return;
    latchedRelay ^= 1u << n;
    if (latchedRelay & (1u << n))
        relayTouch(n, ms);
    else
        releaseRelay();
}
int Instrument::value(int id) const {
    return isMacro(id) ? daw[13 + id - MacroBase].load() : signedValue(values[id].load());
}
void Instrument::macro(int id, int v, unsigned rev) {
    int index = id - MacroBase;
    daw[13 + index] = v;
    int dest = targets[daw[5 + index].load()];
    if (dest >= 0) {
        int lo = thor::minimum[dest], hi = thor::maximum[dest];
        setValue(rev, dest, lo + int(std::lround((hi - lo) * v / 100.)));
    }
}
void Instrument::setValue(unsigned rev, int id, int v) {
    if (!editable(id))
        return;
    v = std::clamp(v, thor::minimum[id], thor::maximum[id]);
    uint64_t old = values[id].load();
    while (unsigned(old >> 32) == rev && signedValue(old) != v) {
        if (values[id].compare_exchange_weak(old, token(rev, v))) {
            dirty[id / 32].fetch_or(1u << (id % 32), std::memory_order_release);
            edits.fetch_add(1);
            break;
        }
    }
}
Patch Instrument::sceneCapture() {
    if (readyReadback.load(std::memory_order_acquire) & 4)
        readReadback = readyReadback.exchange(readReadback, std::memory_order_acq_rel) & 3;
    const auto &frame = readbacks[readReadback];
    if (!current().sequence || frame.revision != revision)
        return workingPatch();
    Patch patch = frame.patch;
    patch[Level] = packed(Level, value(Level));
    return patch;
}
bool Instrument::applyHandEdit(int id, int v) {
    if (current().sequence && id != Level) {
        auto patch = sceneCapture();
        if (raw(patch, id) == v)
            return false;
        patch[id] = packed(id, v);
        const auto &s = current();
        publish(s.project, s.slot, s.variant, false, patch, true);
        notifyChange(true);
    } else {
        setValue(revision, id, v);
    }
    return true;
}
void Instrument::gesture(int id, int v, int type, bool captureUnchanged) {
    if (isMacro(id)) {
        if (type == CLAP_EVENT_PARAM_VALUE) macro(id, std::clamp(v, 0, 100), revision);
    } else if (!editable(id))
        return;
    else if (type == CLAP_EVENT_PARAM_VALUE) {
        const int before = value(id);
        const int effective = armed && touched.count(id) ? before : displayValue(id);
        if (!applyHandEdit(id, std::clamp(v, thor::minimum[id], thor::maximum[id])))
            return;
        if (captureUnchanged || before != value(id) || effective != value(id)) {
            recordControl(id, effective, value(id), captureUnchanged);
            if (armed && id != Level && !history.empty())
                history.back().base.emplace(id, before);
        }
    }
    if (type == CLAP_EVENT_PARAM_GESTURE_END && armed && (id < RelayHold || id >= RelayHops))
        touched.erase(id);
    unsigned h = head.load(std::memory_order_relaxed);
    if (h - tail.load(std::memory_order_acquire) < queue.size()) {
        queue[h % queue.size()] = {id, value(id), type, revision};
        head.store(h + 1, std::memory_order_release);
    } else ++lostGestures;
    if (auto *params = static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS)))
        params->request_flush(host);
    host->request_process(host);
}
void Instrument::emit(const clap_output_events_t *out) {
    if (!out)
        return;
    unsigned t = tail.load(std::memory_order_relaxed), h = head.load(std::memory_order_acquire);
    while (t != h) {
        auto e = queue[t % queue.size()];
        bool ok = true;
        if (isMacro(e.id) || e.type != CLAP_EVENT_PARAM_VALUE || e.revision == unsigned(values[e.id].load() >> 32)) {
            if (e.type == CLAP_EVENT_PARAM_VALUE) {
                clap_event_param_value_t v{};
                v.header = {sizeof(v), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE,
                            CLAP_EVENT_IS_LIVE};
                v.param_id = e.id;
                v.note_id = v.port_index = v.channel = v.key = -1;
                v.value = e.value;
                ok = out->try_push(out, &v.header);
            } else {
                clap_event_param_gesture_t g{};
                g.header = {sizeof(g), 0, CLAP_CORE_EVENT_SPACE_ID, uint16_t(e.type), CLAP_EVENT_IS_LIVE};
                g.param_id = e.id;
                ok = out->try_push(out, &g.header);
            }
        }
        if (!ok)
            break;
        ++t;
    }
    tail.store(t, std::memory_order_release);
}
Patch Instrument::workingPatch() const {
    Patch p = current().base;
    for (int id : editableIds)
        p[id] = packed(id, value(id));
    return p;
}
std::shared_ptr<Project> Instrument::materialize() const {
    auto p = std::make_shared<Project>(*current().project);
    p->source.clear();
    p->active = takeKey().first;
    p->working = workingPatch();
    p->brushGain = workspace.gain;
    p->brushMod = workspace.modulation;
    p->route = workspace.route;
    p->wires = workspace.wires;
    p->trim = workspace.trim;
    p->mod = workspace.mod;
    p->padEditsRoute = workspace.routePad;
    for (const auto &[key, t] : modified) {
        auto &s = p->scenes.at(key.first);
        s.takes[key.second] = t;
        s.clips[key.second] = t.compile(key.second, clipVersion);
    }
    if (p->active >= 0)
        p->scenes.at(p->active).selected = takeKey().second;
    return p;
}
Bytes Instrument::portableProject() const { return encodeProject(*materialize()); }

bool Instrument::saveProjectFile(const std::filesystem::path &path) {
    namespace fs = std::filesystem;
    fs::path scratch;
    try {
        auto bytes = portableProject();
        // Create our own sibling directory exclusively. The final replacement stays on one volume.
        auto candidate = path;
        candidate += ".writing-" + std::to_string(std::random_device{}());
        if (!fs::create_directory(candidate))
            throw std::runtime_error("Could not reserve a temporary file");
        scratch = candidate;
        auto temp = scratch / "project";
        std::ofstream out(temp, std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        out.close();
#ifdef _WIN32
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not replace project file");
#else
        fs::rename(temp, path);
#endif
        projectFile = path;
        error.clear();
    } catch (const std::exception &ex) {
        error = ex.what();
    }
    std::error_code ignored;
    if (!scratch.empty()) {
        fs::remove(scratch / "project", ignored);
        fs::remove(scratch, ignored);
    }
    return error.empty();
}
int Instrument::firstEmpty() const {
    int i = 0;
    while (current().project->scenes.count(i))
        ++i;
    return i;
}
void Instrument::requestLaunch(int slot, int variant) {
    finishLaunch();
    if (slot < 0 || !current().project->scenes.count(slot) || variant > 3) return;
    if (!clockReady || !daw[1] || armed || (variant >= 0 && current().sequence)) {
        nextScene = nextClip = -1;
        if (variant < 0) select(slot, -1, false);
        else selectClip(variant);
        return;
    }
    if (variant < 0) {
        nextClip = -1;
        nextScene = slot;
    } else nextClip = variant;
    host->request_process(host);
}
// Render-thread side. All patches and takes have already been compiled. No
// allocation, I/O or dependency on how often a host services UI callbacks.
void Instrument::bindOverride(int slot, int variant) {
    const auto &s = slots[read];
    const auto found = s.project->scenes.find(slot);
    if (variant < 0 || variant >= 4 || found == s.project->scenes.end()) {
        mixer->overrideClip(-1, nullptr);
        return;
    }
    const auto &bank = s.alternate[variant];
    const auto alt = bank.find(slot);
    mixer->overrideClip(slot, alt == bank.end() ? found->second.clips[variant].get() : alt->second.get());
}
void Instrument::launch(int boundary) {
    const int grid = daw[1].load();
    if (grid && !(grid & boundary)) return;
    int scene = nextScene.exchange(-1), variant = nextClip.exchange(-1);
    if (armed || (scene < 0 && variant < 0)) return;
    const auto &s = slots[read];
    int slot = scene >= 0 ? scene : sceneOverride >= 0 ? sceneOverride :
               s.slot == -2 ? s.project->active : s.slot;
    auto found = s.project->scenes.find(slot);
    if (found == s.project->scenes.end()) return;
    if (scene >= 0) {
        sceneOverride = slot;
        mixer->overrideClip(-1, nullptr);
        const auto level = base[Level];
        base = found->second.patch;
        base[Level] = level;
        for (int id : editableIds) {
            uint64_t old = values[id].load();
            if (unsigned(old >> 32) == s.revision)
                values[id].compare_exchange_strong(old, token(s.revision, raw(base,id)));
        }
        if (wasRunning) mixer->recall(base, int(int64_t(rate) * s.project->fadeMs / 1000), slot);
        else { mixer->setPatch(base,slot); mixer->restartClip(); }
        player.rewind();
        relayMask = 0;
    }
    if (variant >= 0) {
        bindOverride(slot, variant);
        if (mixer->leadSlot() == slot) mixer->restartClip();
    }
    // Acknowledge the audible selection without recalling it a second time.
    const unsigned code = (unsigned(slot) << 4) | (sceneOverride >= 0 ? 8u : 0u) | unsigned(variant + 1);
    launchAck.store(token(s.revision, int(code)), std::memory_order_release);
    if (host->request_callback) host->request_callback(host);
}
void Instrument::finishLaunch() {
    auto message = launchAck.exchange(0);
    if (!message || unsigned(message >> 32) != current().revision) return;
    const int slot = unsigned(message) >> 4;
    const int variant = int(message & 7) - 1;
    Snapshot next = current();
    if (!next.project->scenes.count(slot)) return;
    if (message & 8) {
        ++launchGeneration;
        next.slot = slot;
        next.base = next.project->scenes.at(slot).patch;
        next.sequence = false;
        next.variant = -1;
        latchedRelay = 0;
        sequencePaused = false;
    }
    if (variant >= 0) {
        auto p = std::make_shared<Project>(*next.project);
        p->scenes.at(slot).selected = variant;
        next.project = p;
        next.variant = variant;
    }
    history.clear();
    next.restartClip = false;
    next.clipOwner = ++nextClipOwner;
    composeClips(next);
    exchangeSnapshot(std::move(next));
    notifyChange(true);
}
void Instrument::selectClip(int variant) {
    auto key = takeKey();
    if (armed || key.first < 0 || variant < 0 || variant >= 4 || variant == key.second)
        return;
    auto p = std::make_shared<Project>(*current().project);
    p->scenes.at(key.first).selected = variant;
    Snapshot next = current();
    next.project = p;
    next.variant = variant;
    next.restartClip = false;
    next.clipOwner = ++nextClipOwner;
    history.clear();
    composeClips(next);
    exchangeSnapshot(std::move(next));
    notifyChange(false);
}
void Instrument::updateScore(std::shared_ptr<Project> p, int slot, bool recall, bool selectDuringSequence) {
    for (int i = 0; i < p->sequence.length; ++i) {
        auto &step = p->sequence.steps[i];
        step.patch = p->scenes.at(step.slot).patch;
    }
    modified.clear();
    if (recall || (current().sequence && !p->sequence.length)) {
        clearRelay();
        p->active = slot;
        Patch recalled = slot < 0 ? p->working : p->scenes.at(slot).patch;
        recalled[Level] = p->working[Level];
        publish(p, slot < 0 ? -2 : slot, -1, false, recalled);
    } else {
        Snapshot next = current();
        if (selectDuringSequence) {
            p->active = slot;
            next.slot = slot;
            next.restartClip = false;
            next.clipOwner = ++nextClipOwner;
            next.variant = -1;
        }
        next.project = p;
        next.program = std::make_shared<SceneProgram>(p->sequence);
        next.programRevision = ++programRevision;
        composeClips(next);
        exchangeSnapshot(std::move(next));
    }
    notifyChange(recall);
}
bool Instrument::storeScene(int slot, std::string name, Store mode) {
    if (armed || slot < 0 || name.empty())
        return false;
    auto p = materialize();
    auto original = p->scenes.find(p->active);
    if (mode == Store::Duplicate && original == p->scenes.end())
        return false;
    if (p->scenes.count(slot) && (mode != Store::Update || slot != p->active))
        return false;
    const bool copyClips = original != p->scenes.end() && (mode != Store::Update || slot == p->active);
    Scene scene = copyClips ? original->second : Scene{};
    if (mode != Store::Duplicate)
        scene.patch = current().sequence ? sceneCapture() : p->working;
    scene.patch[PuckTouch] = 0;
    std::fill(scene.patch.begin() + RelayHold, scene.patch.begin() + RelayHops, 0.f);
    scene.name = std::move(name);
    p->scenes[slot] = std::move(scene);
    p->slotCount = std::max(p->slotCount, (slot / 8 + 1) * 8);
    bool recall = slot != p->active;
    bool keepPlaying = current().sequence && recall && mode != Store::Duplicate;
    updateScore(p, slot, recall && !keepPlaying, keepPlaying);
    return true;
}
bool Instrument::renameScene(int slot, std::string name) {
    if (armed || name.empty() || !current().project->scenes.count(slot))
        return false;
    auto p = materialize();
    p->scenes.at(slot).name = std::move(name);
    updateScore(p, p->active, false);
    return true;
}
bool Instrument::deleteScene(int slot) {
    if (armed || !current().project->scenes.count(slot))
        return false;
    auto p = materialize();
    p->scenes.erase(slot);
    auto &q = p->sequence;
    auto end = std::remove_if(q.steps.begin(), q.steps.begin() + q.length,
                              [&](const SceneStep &s) { return s.slot == slot; });
    q.length = int(end - q.steps.begin());
    bool active = slot == p->active;
    if (active)
        p->active = -1;
    history.clear();
    updateScore(p, p->active, active);
    return true;
}
int Instrument::addFactory(int index) {
    if (armed)
        return -1;
    auto p = materialize();
    int first = -1, slot = 0;
    for (const auto &[n, scene] : factoryLibrary().scenes) {
        if (index >= 0 && n != index)
            continue;
        while (p->scenes.count(slot))
            ++slot;
        p->scenes.emplace(slot, scene);
        if (first < 0)
            first = slot;
        p->slotCount = std::max(p->slotCount, (slot / 8 + 1) * 8);
    }
    if (first >= 0)
        updateScore(p, p->active, false);
    return first;
}
bool Instrument::sequenceStep(int at, int scene) {
    auto &score = *current().project;
    if (armed || at < 0 || at > score.sequence.length || at >= SceneSteps || !score.scenes.count(scene))
        return false;
    auto p = materialize();
    if (at == p->sequence.length)
        p->sequence.steps[p->sequence.length++].fadeMs = p->fadeMs;
    p->sequence.steps[at].slot = scene;
    updateScore(p, p->active, false);
    return true;
}
void Instrument::removeStep(int at) {
    if (armed || at < 0 || at >= current().project->sequence.length)
        return;
    auto p = materialize();
    auto &q = p->sequence;
    std::move(q.steps.begin() + at + 1, q.steps.begin() + q.length, q.steps.begin() + at);
    --q.length;
    updateScore(p, p->active, false);
}
void Instrument::moveStep(int at, int delta) {
    int n = current().project->sequence.length;
    if (armed || std::abs(delta) != 1 || at < 0 || at >= n || at + delta < 0 || at + delta >= n)
        return;
    auto p = materialize();
    std::swap(p->sequence.steps[at], p->sequence.steps[at + delta]);
    updateScore(p, p->active, false);
}
void Instrument::setRate(int dial) {
    if (armed || rateControl(current().project->sequence.hertz) == dial)
        return;
    auto p = materialize();
    p->sequence.hertz = float(.03125 * std::exp2(std::clamp(dial, 0, 880) / 80.));
    updateScore(p, p->active, false);
}
void Instrument::setFade(int step, int dial) {
    if (armed || step < -1 || step >= current().project->sequence.length)
        return;
    int ms = fadeMilliseconds(dial);
    if ((step < 0 ? current().project->fadeMs : current().project->sequence.steps[step].fadeMs) == ms)
        return;
    auto p = materialize();
    (step < 0 ? p->fadeMs : p->sequence.steps[step].fadeMs) = ms;
    updateScore(p, p->active, false);
}

Bytes Instrument::save() const {
    const Snapshot &s = current();
    Bytes bytes;
    auto project = portableProject();
    // Preserve byte-compatible FZP1/FZP2 sessions for Main Only. FZP3 appends DAW routing.
    bytes.reserve(SessionHeader + project.size() + 16);
    const bool nodes = nodeOutputs.load();
    const int fade = routeFadeMs.load();
    std::array<int, 21> controls{};
    bool extra = false;
    for (unsigned i=0; i<controls.size(); ++i) extra |= (controls[i] = daw[i].load()) != 0;
    const bool extended = fade != 80 || nodes || extra;
    for (uint32_t word : {Session + (extra ? 3u : nodes ? 2u : unsigned(extended)), uint32_t(s.slot), uint32_t(s.variant),
                          uint32_t(s.sequence), uint32_t(EditCount), uint32_t(project.size())})
        append32(bytes, word);
    for (int i : editableIds)
        append32(bytes, uint32_t(value(i)));
    bytes.insert(bytes.end(), project.begin(), project.end());
    if (extended) {
        append32(bytes, fade);
        append32(bytes, 0);
        append32(bytes, 0);
        if (nodes || extra) append32(bytes, nodes);
        if (extra) for (int value : controls) append32(bytes, value);
    }
    return bytes;
}
bool Instrument::load(Bytes bytes) {
    try {
        const uint32_t format = bytes.size() >= 4 ? read32(bytes.data()) : 0;
        const bool extended = format >= Session + 1 && format <= Session + 3;
        std::array<int, 21> controls{};
        const bool wrapped = extended || format == Session;
        bool nodes = wrapped ? false : nodeOutputs.load();
        Bytes extension;
        decltype(modified) takes;
        std::map<int, std::map<int, int>> banks;
        int fade = wrapped ? 80 : routeFadeMs.load();
        int slot = -2, variant = -1;
        bool sequence = false;
        std::array<int, EditCount> saved{};
        unsigned count = 0;
        if (wrapped) {
            if (bytes.size() < 24)
                throw std::runtime_error("Incomplete session");
            count = read32(bytes.data() + 16);
            if (count != EditCount && count != PreviewCount && count != LegacyEditable)
                throw std::runtime_error("Unsupported plug-in parameter layout");
            const size_t header = 24 + 4 * count;
            const size_t sourceSize = read32(bytes.data() + 20);
            if (bytes.size() < header || sourceSize > bytes.size() - header ||
                (!extended && sourceSize != bytes.size() - header))
                throw std::runtime_error("Invalid session size");
            slot = signedValue(read32(bytes.data() + 4));
            variant = signedValue(read32(bytes.data() + 8));
            sequence = read32(bytes.data() + 12) != 0;
            for (unsigned i = 0; i < count; ++i)
                saved[i] = signedValue(read32(bytes.data() + 24 + i * 4));
            if (extended) {
                extension.assign(bytes.begin() + header + sourceSize, bytes.end());
                bytes.resize(header + sourceSize);
            }
            bytes.erase(bytes.begin(), bytes.begin() + header);
        }
        auto project = parseProject(std::move(bytes));
        if ((slot != -2 && !project->scenes.count(slot)) || variant < -1 || variant > 3)
            throw std::runtime_error("Missing scene or clip");
        Patch p = slot == -2 ? project->working : project->scenes.at(slot).patch;
        if (wrapped)
            for (unsigned i = 0; i < count; ++i) {
                int id = editableIds[i];
                if (saved[i] < thor::minimum[id] || saved[i] > thor::maximum[id])
                    throw std::runtime_error("Invalid session control");
                p[id] = packed(id, saved[i]);
            }
        if (extended) {
            size_t pos = 0;
            auto word = [&]() {
                if (extension.size() - pos < 4)
                    throw std::runtime_error("Incomplete editor state");
                int v = signedValue(read32(extension.data() + pos));
                pos += 4;
                return v;
            };
            auto check = [](bool ok) {
                if (!ok)
                    throw std::runtime_error("Invalid editor state");
            };
            fade = word();
            check(fade >= 0 && fade <= 1000);
            const int nb = word();
            check(nb >= 0 && size_t(nb) <= project->scenes.size());
            for (int n = 0; n < nb; ++n) {
                int bank = word(), count = word();
                check(project->scenes.count(bank) && !banks.count(bank) && count > 0 && count <= EditCount);
                auto &params = banks[bank];
                for (int k = 0; k < count; ++k) {
                    int id = word(), v = word();
                    check(bayEditable(id) && v >= thor::minimum[id] && v <= thor::maximum[id] &&
                          params.emplace(id, v).second);
                }
            }
            int nt = word();
            check(nt >= 0 && size_t(nt) <= 4 * project->scenes.size());
            for (int n = 0; n < nt; ++n) {
                int bank = word(), variant = word(), length = word(), enabled = word(), np = word();
                TakeKey key{bank, variant};
                check(project->scenes.count(bank) && variant >= 0 && variant < 4 && !takes.count(key) &&
                      length >= 250 && length <= 30000 && (enabled == 0 || enabled == 1) && np >= 0 &&
                      np <= ClipPoints);
                auto &t = takes[key];
                t.length = length;
                t.enabled = enabled;
                for (int k = 0; k < np; ++k) {
                    int id = word(), at = word(), v = word();
                    check(at >= 0 && at < ClipTicks &&
                          (clipEvent(id) ? v > 0 && v <= 255
                                         : id >= 0 && id < Parameters && id != Level &&
                                               v >= thor::minimum[id] && v <= thor::maximum[id]) &&
                          t.lanes[id].emplace(at, v).second);
                }
            }
            if (format >= Session + 2) {
                const int routing = word();
                check(routing == 0 || routing == 1);
                nodes = routing != 0;
            }
            if (format == Session + 3)
                for (unsigned i = 0; i < controls.size(); ++i) {
                    int limit = i == 1 ? 2 : i == 3 ? 5 : i < 5 ? 1 : i < 13 ? 12 : 100;
                    controls[i] = word();
                    check(controls[i] >= 0 && controls[i] <= limit);
                }
            check(pos == extension.size());
        }
        int activeSlot = slot == -2 ? project->active : slot;
        if (activeSlot >= 0 && variant >= 0)
            project->scenes.at(activeSlot).selected = variant;
        routeFadeMs = fade;
        nodeOutputs = nodes;
        if (wrapped) for (unsigned i=0; i<controls.size(); ++i) daw[i] = controls[i];
        armed = false;
        history.clear();
        liveHoldMask = 0;
        touched.clear();
        modified = std::move(takes);
        // Earlier previews kept saved insert overrides in a session extension.
        for (const auto &[bank, params] : banks)
            for (const auto &[id, v] : params)
                project->scenes.at(bank).patch[id] = packed(id, v);
        for (int i = 0; i < project->sequence.length; ++i)
            project->sequence.steps[i].patch = project->scenes.at(project->sequence.steps[i].slot).patch;
        clearRelay();
        workspace = {project->brushGain, project->brushMod, project->route,        project->wires,
                     project->trim,      project->mod,      project->padEditsRoute};
        projectFile.clear();
        ++projectGeneration;
        publish(project, slot, variant, sequence && project->sequence.length, p);
        error.clear();
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
}
bool Instrument::activate(double sr) {
    if (!std::isfinite(sr) || sr < 1000 || sr > 2000000)
        return false;
    try {
        clearReport();
        rate = int(std::lround(std::clamp(sr, 8000., 96000.)));
        ratio = rate / sr;
        clock = {};
        clock.sampleRate = sr;
        clockReady = false;
        phase = 0;
        primed = false;
        mixer = std::make_unique<SceneMixer>();
        analysisRate.store(rate);
        hostRate = int(std::lround(sr));
        scope.prepare(rate);
        nodeTap.prepare(rate);
        outputTap.prepare(rate);
        mixer->prepare(rate);
        player.prepare(rate);
        hostTransportPlaying = suppressHost = false;
        appliedSnapshot = false;
        wasRunning = false;
        receive();
        return true;
    } catch (...) {
        mixer.reset();
        return false;
    }
}
void Instrument::deactivate() {
    finishLaunch();
    clockReady = false;
    nextScene = nextClip = -1;
    mixer.reset();
    held = {};
    heldCount = 0;
    running = false;
    audibleRevision = 0;
}
void Instrument::receive() {
    bool first = !appliedSnapshot;
    if (!(middle.load(std::memory_order_acquire) & 4) && !first)
        return;
    if (middle.load(std::memory_order_acquire) & 4)
        read = middle.exchange(read, std::memory_order_acq_rel) & 3;
    const Snapshot &s = slots[read];
    int slot = s.slot == -2 ? s.project->active : s.slot;
    mixer->useClips(s.clips);
    // Rebind from the new snapshot even for a score-only edit while
    // the main thread has not yet acknowledged a quantized clip switch.
    // The previous snapshot's compiled clip may be freed on the UI thread.
    const auto pending = launchAck.load(std::memory_order_acquire);
    if (first || audioRevision != s.revision || !pending || unsigned(pending >> 32) != s.revision) {
        sceneOverride = -1;
        mixer->overrideClip(-1, nullptr);
    } else {
        bindOverride(unsigned(pending) >> 4, int(pending & 7) - 1);
    }
    if (first || audioProgramRevision != s.programRevision) {
        player.setProgram(*s.program);
        audioProgramRevision = s.programRevision;
    }
    if (!first && audioRevision == s.revision)
        return;
    audioRevision = s.revision;
    base = s.base;
    player.rewind();
    if (!first && s.liveEdit)
        mixer->setPatch(base, slot, int(int64_t(rate) * routeFadeMs.load() / 1000));
    else if (!first && s.slot >= 0 && wasRunning && !stopRequest.load())
        mixer->recall(base, int(int64_t(rate) * s.project->fadeMs / 1000), slot);
    else {
        mixer->setPatch(base, slot);
        mixer->restartClip();
    }
    appliedSnapshot = true;
    fullSync = true;
    applied = edits.load() - 1;
}
void Instrument::syncEdits() {
    unsigned serial = edits.load();
    unsigned epoch = batchEpoch.load();
    if ((epoch & 1u) || (!fullSync && applied == serial))
        return;
    const Snapshot &s = slots[read];
    bool changed = false, other = false;
    auto update = [&](int id) {
        uint64_t word = values[id].load();
        if (unsigned(word >> 32) != s.revision) return;
        float v = packed(id, signedValue(word));
        if (v != base[id]) {
            if (!changed) staged = base;
            staged[id] = v;
            changed = true;
            other |= id != Level;
        }
    };
    // A new revision replaces every control. During normal automation only
    // read the words touched by the UI or host since the previous boundary.
    if (fullSync) {
        for (auto &word : dirty) word.exchange(0, std::memory_order_acq_rel);
        for (int id : editableIds) update(id);
    } else {
        for (unsigned i = 0; i < dirty.size(); ++i) {
            if (!dirty[i].load(std::memory_order_acquire)) continue;
            unsigned bits = dirty[i].exchange(0, std::memory_order_acq_rel);
            while (bits) {
#ifdef _MSC_VER
                unsigned long bit;
                _BitScanForward(&bit, bits);
#else
                unsigned bit = __builtin_ctz(bits);
#endif
                update(int(32 * i + bit));
                bits &= bits - 1;
            }
        }
    }
    // If a compound edit overlapped this pass, discard the partial result
    // and rescan after its end marker, including any masks consumed above.
    if (batchEpoch.load() != epoch) {
        fullSync = true;
        return;
    }
    fullSync = false;
    if (changed) {
        base = staged;
        if (!s.sequence || sceneOverride >= 0) {
            if (!other) mixer->setOutput(base[Level]);
            else mixer->setPatch(base, sceneOverride >= 0 ? sceneOverride : s.slot == -2 ? s.project->active : s.slot,
                                 int(int64_t(rate) * routeFadeMs.load() / 1000), epoch != appliedEpoch);
        }
    }
    appliedEpoch = epoch;
    applied = serial;
}
void Instrument::reset() {
    if (!mixer)
        return;
    mixer->resetSignal();
    mixer->restartClip();
    player.rewind();
    wasRunning = false;
    strikes = 0;
    rolledRevision = 0;
    fractures = 0;
    relayMask = 0;
    for (auto &command : relayHits)
        command.store(0);
    phase = 0;
    primed = false;
    held = {};
    heldCount = 0;
    running = false;
    audibleRevision = 0;
}
int Instrument::displayValue(int id) const {
    const int stored = value(id);
    if (isMacro(id)) return stored;
    if (audibleRevision.load(std::memory_order_acquire) != revision || !running.load())
        return stored;
    // An edit to another fader must not hide this one's moving clip value.
    const uint64_t reading = audible[id].load(std::memory_order_relaxed);
    return unsigned(reading >> 32) == unsigned(stored) ? signedValue(reading) : stored;
}
void Instrument::key(int channel, int note, bool on) {
    if (channel < 0 || channel >= 16 || note < 36 || note > 43)
        return;
    auto &count = held[channel][note - 36];
    if (on) {
        if (count < 255) {
            ++count;
            ++heldCount;
        }
        mixer->strike(1u << (note - 36), false);
    } else if (count) {
        --count;
        --heldCount;
    }
}
void Instrument::releaseChannel(int channel) {
    for (auto &count : held[channel]) {
        heldCount -= count;
        count = 0;
    }
}
void Instrument::event(const clap_event_header_t *h, unsigned rev) {
    if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    if (h->type == CLAP_EVENT_PARAM_VALUE && h->size >= sizeof(clap_event_param_value_t)) {
        const auto &p = *reinterpret_cast<const clap_event_param_value_t *>(h);
        if (isMacro(p.param_id) && std::isfinite(p.value) && p.note_id == -1 && p.key == -1 &&
            p.channel == -1 && p.port_index == -1)
            macro(p.param_id, int(std::lround(std::clamp(p.value, 0., 100.))), rev);
        else if (editable(p.param_id) && std::isfinite(p.value) && p.note_id == -1 && p.key == -1 &&
            p.channel == -1 && p.port_index == -1)
            setValue(rev, p.param_id, int(std::lround(std::clamp(p.value, -10000., 10000.))));
    } else if (mixer &&
               (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF ||
                h->type == CLAP_EVENT_NOTE_CHOKE) &&
               h->size >= sizeof(clap_event_note_t)) {
        const auto &note = *reinterpret_cast<const clap_event_note_t *>(h);
        if (note.port_index == 0 || note.port_index == -1) {
            if (h->type == CLAP_EVENT_NOTE_ON)
                key(note.channel, note.key, true);
            else
                for (int c = 0; c < 16; ++c)
                    if (note.channel == -1 || c == note.channel) {
                        if (note.key == -1)
                            releaseChannel(c);
                        else
                            key(c, note.key, false);
                    }
        }
    } else if (mixer && h->type == CLAP_EVENT_MIDI && h->size >= sizeof(clap_event_midi_t)) {
        auto &e = *reinterpret_cast<const clap_event_midi_t *>(h);
        if (e.port_index)
            return;
        int status = e.data[0] & 240, channel = e.data[0] & 15;
        if (status == 192 && channel == 0 && daw[0] && !armed && e.data[1] < 128 &&
            slots[read].project->scenes.count(e.data[1])) {
            nextClip = -1;
            nextScene = e.data[1];
            if (!clock.ready() || !daw[1]) launch(3);
        } else if (status == 144 || status == 128)
            key(channel, e.data[1], status == 144 && e.data[2]);
        else if (status == 176 && (e.data[1] == 120 || e.data[1] == 123))
            releaseChannel(channel);
    }
}
void Instrument::flush(const clap_input_events_t *in, const clap_output_events_t *out) {
    unsigned rev = unsigned(values[0].load() >> 32);
    if (in)
        for (uint32_t i = 0; i < in->size(in); ++i)
            event(in->get(in, i), rev);
    emit(out);
}
namespace {
bool connected(const clap_audio_buffer_t &bus) {
    return bus.channel_count == 1 && ((bus.data32 && bus.data32[0]) || (bus.data64 && bus.data64[0]));
}
}
void Instrument::render(const clap_process_t &p, unsigned start, unsigned count, bool run, bool nodes) {
    const auto &out = p.audio_outputs[0];
    auto &s = slots[read];
    if (run && !wasRunning)
        mixer->reseed();
    wasRunning = run;
    std::array<float, 2 * RenderFrames> block;
    auto native = [&](float *dst, unsigned n, float *feeds, float *fx) {
        auto *wires = captureWires.load(std::memory_order_relaxed) ? &scope : nullptr;
        if (run && s.sequence && sceneOverride < 0 && player.ready()) {
            if (sequencePaused.load(std::memory_order_relaxed))
                mixer->render(dst, n, false, wires, feeds, fx);
            else
                player.render(*mixer, dst, n, base[Level], wires, feeds, fx);
        } else
            mixer->render(dst, n, run, wires, feeds, fx);
        if (visible.load(std::memory_order_relaxed) && outputTap.enabled())
            outputTap.write(dst, int(n));
    };
    while (count) {
        unsigned n = std::min(count, RenderFrames);
        if (ratio == 1.)
            native(block.data(), n, nodes ? nodeBlock.data() : nullptr, sendReturns ? fxBlock.data() : nullptr);
        else {
            // Advance the original network in its supported range. Pull only the samples
            // needed here so automation and MIDI still take effect at the host event boundary.
            if (!primed) {
                native(next.data(), 1, nodes ? nextNodes.data() : nullptr, sendReturns ? nextFx.data() : nullptr);
                previous = next;
                previousNodes = nextNodes;
                previousFx = nextFx;
                primed = true;
            }
            for (unsigned i = 0; i < n; ++i) {
                for (int c = 0; c < 2; ++c)
                    block[2 * i + c] = previous[c] + float(phase) * (next[c] - previous[c]);
                if (nodes)
                    for (int c = 0; c < Nodes; ++c)
                        nodeBlock[Nodes * i + c] = previousNodes[c] + float(phase) * (nextNodes[c] - previousNodes[c]);
                if (sendReturns)
                    for (int c = 0; c < 4; ++c)
                        fxBlock[4*i+c] = previousFx[c] + float(phase) * (nextFx[c] - previousFx[c]);
                phase += ratio;
                while (phase >= 1.) {
                    phase -= 1.;
                    previous = next;
                    if (nodes) previousNodes = nextNodes;
                    if (sendReturns) previousFx = nextFx;
                    native(next.data(), 1, nodes ? nextNodes.data() : nullptr, sendReturns ? nextFx.data() : nullptr);
                }
            }
        }
        for (unsigned c = 0; c < 2; ++c)
            for (unsigned i = 0; i < n; ++i) {
                if (out.data32)
                    out.data32[c][start + i] = block[2 * i + c];
                else
                    out.data64[c][start + i] = block[2 * i + c];
            }
        if (nodes) {
            for (unsigned port = 1; port <= Nodes && port < p.audio_outputs_count; ++port) {
                const auto &bus = p.audio_outputs[port];
                if (!connected(bus)) continue;
                const float *src = nodeBlock.data() + port - 1;
                if (bus.data32 && bus.data32[0])
                    for (unsigned i = 0; i < n; ++i) bus.data32[0][start + i] = src[i * Nodes];
                else
                    for (unsigned i = 0; i < n; ++i) bus.data64[0][start + i] = src[i * Nodes];
            }
        }
        if (sendReturns)
            for (unsigned port = Nodes+1; port < p.audio_outputs_count; ++port) {
                auto &bus = p.audio_outputs[port];
                for (unsigned c = 0; c < bus.channel_count; ++c) {
                    const float *src = fxBlock.data() + 2*(port-Nodes-1) + c;
                    if (bus.data32 && bus.data32[c])
                        for (unsigned i=0; i<n; ++i) bus.data32[c][start+i] = src[4*i];
                    else if (bus.data64 && bus.data64[c])
                        for (unsigned i=0; i<n; ++i) bus.data64[c][start+i] = src[4*i];
                }
            }
        start += n;
        count -= n;
    }
}
clap_process_status Instrument::process(const clap_process_t &p) {
    if (!mixer || !p.audio_outputs || !p.audio_outputs_count || p.audio_outputs_count > Nodes + 3)
        return CLAP_PROCESS_ERROR;
    const auto &main = p.audio_outputs[0];
    if (main.channel_count != 2 || (main.data32 ? !main.data32[0] || !main.data32[1]
                                                : !main.data64 || !main.data64[0] || !main.data64[1]))
        return CLAP_PROCESS_ERROR;
    // Keep all bus IDs fixed. Hosts may supply Main alone, a prefix, or inactive auxiliary buses.
    const bool enabled = nodeOutputs.load(std::memory_order_relaxed);
    bool nodes = false;
    sendReturns = false;
    const bool fxEnabled = daw[4].load();
    for (unsigned port = 1; port < p.audio_outputs_count; ++port) {
        auto &bus = p.audio_outputs[port];
        if (port > Nodes) {
            if (bus.channel_count && bus.channel_count != 2) return CLAP_PROCESS_ERROR;
            bus.constant_mask = fxEnabled ? 0 : 3;
            for (unsigned c=0; c<bus.channel_count; ++c) {
                if (bus.data32 && bus.data32[c]) {
                    if (fxEnabled) sendReturns = true;
                    else std::fill_n(bus.data32[c], p.frames_count, 0.f);
                } else if (bus.data64 && bus.data64[c]) {
                    if (fxEnabled) sendReturns = true;
                    else std::fill_n(bus.data64[c], p.frames_count, 0.);
                }
            }
            continue;
        }
        if (bus.channel_count > 1) return CLAP_PROCESS_ERROR;
        if (!connected(bus)) continue;
        bus.constant_mask = enabled ? 0 : 1;
        if (enabled)
            nodes = true;
        else if (bus.data32 && bus.data32[0])
            std::fill_n(bus.data32[0], p.frames_count, 0.f);
        else
            std::fill_n(bus.data64[0], p.frames_count, 0.);
    }
    if (!sendReturns && ratio != 1.) { previousFx = {}; nextFx = {}; }
    if (!nodes && ratio != 1.) {
        previousNodes.fill(0);
        nextNodes.fill(0);
    }
    struct Timing {
        Instrument &f;
        uint32_t frames;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        ~Timing() {
            if (!frames) return;
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
            unsigned us = unsigned((ns + 999) / 1000);
            if (us > f.peakMicros.load(std::memory_order_relaxed)) f.peakMicros.store(us);
            if (double(ns) * f.hostRate.load(std::memory_order_relaxed) > 1.e9 * frames)
                f.overBudget.fetch_add(1, std::memory_order_relaxed);
        }
    } timing{*this, p.frames_count};
    receive();
    lastBlock = int(p.frames_count);
    if (rewindScore.exchange(false))
        player.rewind();
    const Snapshot &snapshot = slots[read];
    int liveSlot = snapshot.slot == -2 ? snapshot.project->active : snapshot.slot;
    if (audioClipOwner != snapshot.clipOwner) {
        audioClipOwner = snapshot.clipOwner;
        pendingAudioRewind = snapshot.restartClip && !snapshot.sequence;
    }
    // Rapid recalls can leave the outgoing deck audible until the incoming deck is available.
    if (pendingAudioRewind && mixer->leadSlot() == liveSlot) {
        mixer->restartClip();
        pendingAudioRewind = false;
    }
    const auto roll = rolledRevision.exchange(0);
    syncEdits();
    emit(p.out_events);
    auto mask = strikes.exchange(0);
    if (roll && roll == snapshot.revision)
        mask |= (1u << Nodes) - 1;
    if (mask)
        mixer->strike(mask, false);
    if (auto broken = fractures.exchange(0))
        mixer->strike(broken, true);
    mixer->liveRelayHold(relayMask.load());
    for (int n = 0; n < Nodes; ++n)
        if (auto ms = relayHits[n].exchange(0))
            mixer->gesture(RelayEventBase + ms, 1u << n);
    auto hostState = [&](bool playing) {
        hostTransportPlaying = playing;
        if (!playing)
            suppressHost = false;
        return playing && !suppressHost;
    };
    auto transport = [&](const clap_event_transport_t &t) {
        bool start = clock.observe(t);
        clockReady = clock.ready();
        if (!clock.playing) nextScene = nextClip = -1;
        if (start && daw[2]) {
            player.rewind();
            mixer->restartClip();
        }
        return hostState(clock.playing);
    };
    bool hostPlaying = p.transport ? transport(*p.transport) : hostState(hostTransportPlaying);
    if (auto stop = stopRequest.exchange(0)) {
        suppressHost = hostTransportPlaying;
        held = {};
        heldCount = 0;
        if (stop & 2u) {
            reset();
            mixer->setPatch(base, slots[read].slot == -2 ? slots[read].project->active : slots[read].slot);
        }
    }
    hostPlaying = hostPlaying && !suppressHost;
    mixer->monitorNodes(visible.load(std::memory_order_relaxed) && nodeTap.enabled() ? &nodeTap : nullptr);
    unsigned done = 0;
    auto until = [&](unsigned end) {
        const bool run = hostPlaying || manual() || heldCount;
        auto segment = [&](unsigned at) {
            if (at == done) return;
            int speed = daw[3].load();
            mixer->setClipPeriod(speed && clock.bpm > 0 ?
                int(std::lround(60. * rate * (1 << (speed-1)) / clock.bpm)) : 0);
            render(p, done, at-done, run, nodes);
            done = at;
        };
        for (unsigned i = done; i < end; ++i) {
            int boundary = clock.tick();
            if ((boundary || !daw[1]) && (nextScene.load() >= 0 || nextClip.load() >= 0)) {
                segment(i);
                launch(boundary);
            }
        }
        segment(end);
    };
    // Publish a simultaneous group of parameters once. Keep MIDI strikes
    // ordered relative to edits, even if their sample offsets are equal.
    bool pending = false;
    if (p.in_events)
        for (unsigned i = 0, n = p.in_events->size(p.in_events); i < n; ++i) {
            auto h = p.in_events->get(p.in_events, i);
            if (!h)
                continue;
            unsigned pos = std::clamp(h->time, done, p.frames_count);
            bool parameter = h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE;
            if (pending && (pos > done || !parameter)) {
                syncEdits();
                pending = false;
            }
            if (pos > done) until(pos);
            if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_TRANSPORT &&
                h->size >= sizeof(clap_event_transport_t))
                hostPlaying = transport(*reinterpret_cast<const clap_event_transport_t *>(h));
            else
                event(h, slots[read].revision);
            pending = parameter;
        }
    if (pending) syncEdits();
    if (done < p.frames_count)
        until(p.frames_count);
    const bool matchingClock = snapshot.sequence || (!pendingAudioRewind && mixer->leadSlot() == liveSlot);
    tick.store(
        token(snapshot.clipOwner, matchingClock ? std::clamp(mixer->clipTick(), 0, ClipTicks - 1) : 0));
    playingStep = slots[read].sequence ? player.step() : -1;
    running.store(wasRunning);
    if (visible.load(std::memory_order_relaxed)) {
        auto report = mixer->readout();
        for (int i = 0; i < Readout; ++i)
            meters[i].store(report[i], std::memory_order_relaxed);
        sounding.store(slots[read].sequence ? player.triggeredSlot() : -1);
    }
    telemetryFrames += p.frames_count;
    const bool update = telemetryFrames >= unsigned(analysisRate.load() / 60) ||
                        audibleEdits.load() != applied || audibleRevision.load() != slots[read].revision;
    if (slots[read].sequence && player.triggeredSlot() >= 0) {
        // Copy the lead controls at a block boundary, including clip modulation and hidden fields.
        readbacks[writeReadback] = {mixer->controls(), slots[read].revision};
        writeReadback = readyReadback.exchange(writeReadback | 4, std::memory_order_acq_rel) & 3;
    }
    if (!visible.load(std::memory_order_relaxed) || !update) {
        if (!visible.load(std::memory_order_relaxed))
            telemetryFrames = 0;
        p.audio_outputs[0].constant_mask = 0;
        return CLAP_PROCESS_CONTINUE;
    }
    telemetryFrames = 0;
    const auto &effective = mixer->controls();
    for (int i : editableIds)
        audible[i].store(token(unsigned(raw(base, i)), raw(effective, i)), std::memory_order_relaxed);
    audibleEdits.store(applied, std::memory_order_release);
    audibleRevision.store(slots[read].revision, std::memory_order_release);
    p.audio_outputs[0].constant_mask = 0;
    return CLAP_PROCESS_CONTINUE;
}
} // namespace desktop
