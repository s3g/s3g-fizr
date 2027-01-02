#pragma once
#include "project.h"
#include "daw_clock.h"
#include <clap/clap.h>
#include <filesystem>

namespace desktop {
constexpr unsigned MacroBase = 0x10000;
constexpr bool isMacro(unsigned id) { return id >= MacroBase && id < MacroBase + 8; }
constexpr int targets[] = {-1, fizr::Regen, fizr::Depth, fizr::Rate, fizr::PanRotation,
                           fizr::Cutoff, fizr::Wet, fizr::DelayMs, fizr::Feedback, fizr::DelayReturn,
                           fizr::Decay, fizr::VerbReturn, fizr::Level};
constexpr int LegacyEditable = fizr::Level + 1;
// Keep host IDs equal to Thor parameter IDs even when only selected banks are editable.
constexpr int Editable = fizr::Parameters;
constexpr bool previewEditable(unsigned id) {
    using namespace fizr;
    return id < InsertOffset || (id >= Detail && id < BusSend && (id - Detail) % DetailStride < 9) ||
           (id >= RelayMode && id < RelayHold) || id == RelayHops || id == RelayDelay ||
           (id >= RadioOffset && id < BayOffset);
}
constexpr bool bayEditable(unsigned id) {
    using namespace fizr;
    return (id >= InsertOffset && id < React) || (id >= BayOffset && id < ReactiveBus) ||
           (id >= ReactiveSlots && id < WeaveReturn);
}
constexpr bool returnEditable(unsigned id) {
    using namespace fizr;
    return (id >= BusSend && id < PuckRate) || (id >= ReactiveBus && id < ReactiveSlots) ||
           (id >= WeaveReturn && id < Parameters);
}
constexpr bool newEditable(unsigned id) {
    return bayEditable(id) || returnEditable(id) || (id >= fizr::React && id < fizr::Detail);
}
constexpr bool editable(unsigned id) { return previewEditable(id) || newEditable(id); }
constexpr int PreviewCount = [] {
    int n = 0;
    for (int id = 0; id < Editable; ++id)
        if (previewEditable(id))
            ++n;
    return n;
}();
constexpr int EditCount = [] {
    int count = 0;
    for (int i = 0; i < Editable; ++i)
        if (editable(i))
            ++count;
    return count;
}();
constexpr auto editableIds = [] {
    std::array<int, EditCount> ids{};
    int at = 0;
    for (int i = 0; i < Editable; ++i)
        if (previewEditable(i))
            ids[at++] = i;
    for (int i = 0; i < Editable; ++i)
        if (newEditable(i))
            ids[at++] = i;
    return ids;
}();
// Transient two-screen workspace shared across host editor detach/attach.
struct EditorPosition {
    std::weak_ptr<const Project> project;
    int page = 0, view = 0, matrix = 0, nodeRoute = 0, brushGain = 36, brushMod = 62, fx = 0, meters = 0,
        scenes = 0, family = 0, candidate = 0;
    bool routePad = false, mod = false, clips = false;
    int patchTab = 0, motionTab = 0, shape = 0, amount = 100, insertSlot = 0, grainPage = 0, sendFocus = 0,
        mixView = 4, clipPage = 0, clipView = 1, clipFx = 0, emptySlot = -1, variation = 8;
};
struct Snapshot {
    std::shared_ptr<const Project> project;
    fizr::Patch base{};
    fizr::ClipBank clips;
    std::array<fizr::ClipBank, 4> alternate;
    std::shared_ptr<const fizr::SceneProgram> program;
    unsigned revision = 0, programRevision = 0, clipOwner = 0;
    int slot = -1, variant = -1;
    bool sequence = false, liveEdit = false, restartClip = false;
};
// A single UI publisher. The render thread borrows the current slot until it accepts the next.
// Old projects and clip maps are destroyed on the UI thread when its spare slot is reused.
class Instrument {
  public:
    explicit Instrument(const clap_host_t *h);
    ~Instrument();
    clap_plugin_t plugin{};
    const clap_host_t *host;
    bool activate(double rate);
    // Host preferences, deliberately absent from the portable project codec.
    std::array<std::atomic<int>,21> daw{};
    std::atomic<bool> clockReady{false};
    std::atomic<int> nextScene{-1}, nextClip{-1};
    void requestLaunch(int slot, int variant = -1);
    void finishLaunch(); // editor thread only
    void macro(int id, int value, unsigned rev);
    void deactivate();
    clap_process_status process(const clap_process_t &);
    void flush(const clap_input_events_t *, const clap_output_events_t *);
    void reset();
    bool load(Bytes bytes);
    Bytes save() const;
    Bytes portableProject() const;
    bool saveProjectFile(const std::filesystem::path &path);
    std::filesystem::path projectFile;
    struct Workspace {
        int gain, modulation, route;
        bool wires, trim, mod, routePad;
    } workspace{};
    unsigned projectGeneration = 0, launchGeneration = 0;
    int firstEmpty() const;
    enum class Store { Update, SaveAs, Duplicate };
    bool storeScene(int slot, std::string name, Store mode);
    bool renameScene(int slot, std::string name);
    bool deleteScene(int slot);
    int addFactory(int index); // -1 adds the whole library
    bool sequenceStep(int at, int scene);
    void removeStep(int at);
    void moveStep(int at, int delta);
    void setFade(int step, int dial); // -1 selects recall fade
    void setRate(int dial);
    std::atomic<bool> sequencePaused{false};
    void rewindSequence() {
        sequencePaused = false;
        rewindScore = true;
        host->request_process(host);
    }
    std::atomic<int> playingStep{-1};
    void selectClip(int variant);
    void select(int slot, int variant, bool sequence, bool preserveRelay = false);
    const Snapshot &current() const { return slots[shown]; }
    int value(int id) const;
    void gesture(int id, int value, int type, bool captureUnchanged = false);
    void strike(int node, bool fracture = false);
    void notifyChange(bool params);
    void relayTouch(int node, int ms, unsigned others = 0);
    void toggleRelayHold(int node, int ms);
    void clearRelay();
    int relayLength(int node) const { return relayDuration[node]; }
    unsigned relayHolds() const { return latchedRelay; }
    using TakeKey = std::pair<int, int>;
    TakeKey takeKey() const;
    const Take &take() const;
    bool recording() const { return armed; }
    void toggleRecord();
    // Prevent a render block from observing half of a multi-control patch operation.
    struct Batch {
        Instrument &owner;
        explicit Batch(Instrument &i) : owner(i) { owner.batchEpoch.fetch_add(1); }
        ~Batch() {
            owner.batchEpoch.fetch_add(1);
            if (owner.clipUpdatePending)
                owner.publishClips();
        }
        Batch(const Batch &) = delete;
    };
    void beginClipGesture() { newGesture = true; }
    void editTake(int length, bool enabled, bool clear = false);
    bool canUndo() const { return !history.empty() && undoKey == takeKey(); }
    void undoTake();
    void rewindClip();
    int clipPosition() const;
    void reseedIfRunning();
    std::atomic<int> routeFadeMs{80};
    std::atomic<bool> nodeOutputs{false}; // DAW instance only, independent of the patch and scene.
    int playTick() const;
    void releaseRelay(unsigned others = 0) {
        recordHold(latchedRelay | others);
        relayMask.store(liveHoldMask);
        host->request_process(host);
    }
    fizr::WireScope scope;
    std::atomic<bool> captureWires{false};
    void setManual(bool value);
    void pause(bool panic);
    fizr::AnalysisWindows<fizr::Nodes> nodeTap;
    fizr::AnalysisTap outputTap;
    // Peaks are callback wall times, independent of device/host XRUN reports.
    std::atomic<unsigned> peakMicros{0}, overBudget{0}, lostGestures{0};
    void clearReport() { peakMicros = 0; overBudget = 0; lostGestures = 0; }
    unsigned editSerial() const { return edits.load(std::memory_order_acquire); }
    std::atomic<int> analysisRate{48000}, hostRate{48000}, lastBlock{0};
    bool manual() const { return audition.load(); }
    std::array<std::atomic<float>, fizr::Readout> meters{};
    std::atomic<int> sounding{-1};
    std::atomic<bool> running{false}, visible{false};
    int displayValue(int id) const;
    EditorPosition position;
    void *editor = nullptr;
    std::string error;

  private:
    void publish(std::shared_ptr<const Project>, int slot, int variant, bool sequence, const fizr::Patch &,
                 bool liveEdit = false);
    void receive();
    void publishClips();
    void composeClips(Snapshot &s);
    void exchangeSnapshot(Snapshot next);
    // One render writer and one editor reader. The two sides never own the same patch.
    struct SoundingPatch {
        fizr::Patch patch{};
        unsigned revision = 0;
    };
    std::array<SoundingPatch, 3> readbacks{};
    std::atomic<int> readyReadback{2};
    int writeReadback = 0, readReadback = 1;
    fizr::Patch sceneCapture();
    bool applyHandEdit(int id, int v);
    void recordControl(int id, int before, int v, bool captureUnchanged = false);
    void recordHold(unsigned mask);
    void recordHit(int id, int mask);
    void backupTake();
    std::map<TakeKey, Take> modified;
    std::map<int, int> touched;
    std::shared_ptr<Project> materialize() const;
    fizr::Patch workingPatch() const;
    void updateScore(std::shared_ptr<Project> project, int activeSlot, bool recall,
                     bool selectDuringSequence = false);
    struct GestureBackup {
        Take take;
        std::map<int, int> touched, base;
    };
    std::vector<GestureBackup> history;
    std::atomic<bool> rewindScore{false};
    unsigned programRevision = 0, audioProgramRevision = 0;
    TakeKey undoKey{-1, -1};
    std::atomic<bool> armed{false};
    bool newGesture = true, clipUpdatePending = false;

    unsigned clipVersion = 2, audioRevision = 0;
    unsigned nextClipOwner = 0, audioClipOwner = 0;
    bool pendingAudioRewind = false;
    std::atomic<uint64_t> tick{0};
    std::atomic<unsigned> rolledRevision{0};
    void requestClipRestart();
    unsigned liveHoldMask = 0;
    std::array<int, fizr::Nodes> relayDuration{};
    unsigned latchedRelay = 0;
    void syncEdits();
    void event(const clap_event_header_t *, unsigned);
    void setValue(unsigned rev, int id, int value);
    void emit(const clap_output_events_t *);
    void render(const clap_process_t &, unsigned start, unsigned count, bool run, bool nodes);
    std::array<Snapshot, 3> slots;
    int shown = 0, write = 0, read = 1;
    std::atomic<int> middle{2};
    unsigned revision = 0;
    std::array<std::atomic<uint64_t>, Editable> values{};
    std::atomic<unsigned> relayMask{0};
    std::array<std::atomic<int>, fizr::Nodes> relayHits{};
    std::array<std::atomic<unsigned>, (Editable + 31) / 32> dirty{};
    fizr::Patch staged{};
    bool fullSync = true;
    std::atomic<unsigned> edits{0}, strikes{0}, fractures{0};
    std::array<std::atomic<uint64_t>, Editable> audible{};
    std::atomic<unsigned> audibleRevision{0}, audibleEdits{0};
    std::array<std::array<unsigned, 8>, 16> held{};
    unsigned heldCount = 0;
    void key(int channel, int key, bool on);
    void releaseChannel(int channel);
    std::atomic<bool> audition{false};
    std::atomic<unsigned> stopRequest{0};
    bool suppressHost = false, hostTransportPlaying = false;
    struct Edit {
        int id, value, type;
        unsigned revision;
    };
    std::array<Edit, 4 * EditCount> queue{};
    std::atomic<unsigned> head{0}, tail{0};
    std::atomic<unsigned> batchEpoch{0};
    unsigned appliedEpoch = 0;
    unsigned applied = 0;
    std::unique_ptr<fizr::SceneMixer> mixer;
    fizr::ScenePlayer player;
    fizr::Patch base{};
    bool appliedSnapshot = false, wasRunning = false;
    DawClock clock;
    int sceneOverride = -1;
    std::atomic<uint64_t> launchAck{0};
    void launch(int boundary);
    void bindOverride(int slot, int variant);
    bool sendReturns = false;
    std::array<float,4> previousFx{}, nextFx{};
    unsigned telemetryFrames = 0;
    int rate = 48000;
    double ratio = 1, phase = 0;
    std::array<float, 2> previous{}, next{};
    std::array<float, fizr::Nodes> previousNodes{}, nextNodes{};
    static constexpr unsigned RenderFrames = 256;
    std::array<float, RenderFrames * fizr::Nodes> nodeBlock{};
    std::array<float, RenderFrames * 4> fxBlock{};
    bool primed = false;
};
extern const clap_plugin_gui_t gui;
void closeEditor(Instrument &);

} // namespace desktop
