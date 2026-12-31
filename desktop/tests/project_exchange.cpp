#include "instrument.h"
#include "bay.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace desktop;
using namespace fizr;

static void expect(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
static const clap_host_t host = {CLAP_VERSION,
                                 nullptr,
                                 "Exchange",
                                 "s3g",
                                 "",
                                 "1",
                                 [](const clap_host_t *, const char *) -> const void * { return nullptr; },
                                 [](const clap_host_t *) {},
                                 [](const clap_host_t *) {},
                                 [](const clap_host_t *) {}};

static void bayUndoParity() {
    std::array<int, Parameters> before{}, after{};
    int a = bay::slot(0, 0), b = bay::slot(1, 1);
    int input = bay::wire(0), output = bay::wire(3);
    after[a] = 10;
    after[b] = 2;
    after[input] = after[output] = 5;
    auto live = after;
    // These manual edits touch fields that randomization itself left unchanged.
    live[bay::field(0, 0, 11)] = 42;
    live[input + 1] = 75;
    bay::undoRoll(before, after, [&](int id) { return live[id]; }, [&](int id, int v) { live[id] = v; });
    expect(live[a] == 10 && live[bay::field(0, 0, 11)] == 42 && live[input] == 5 && live[input + 1] == 75,
           "Insert undo partially reverted a manually edited processor or cable");
    expect(live[b] == 0 && live[output] == 0, "Insert undo skipped untouched processor or cable");
}
static void rollStrikeParity() {
    std::array<std::unique_ptr<Instrument>, 3> copies;
    for (auto &copy : copies) {
        copy = std::make_unique<Instrument>(&host);
        expect(copy->activate(48000), "Roll test activation");
    }
    auto block = [](Instrument &instrument) {
        std::array<float, 256> left{}, right{};
        float *channels[]{left.data(), right.data()};
        clap_audio_buffer_t out{};
        out.channel_count = 2;
        out.data32 = channels;
        clap_process_t p{};
        p.audio_outputs = &out;
        p.audio_outputs_count = 1;
        p.frames_count = left.size();
        expect(instrument.process(p) == CLAP_PROCESS_CONTINUE, "Roll test render");
        return left;
    };
    copies[0]->reseedIfRunning();
    for (auto &copy : copies) {
        block(*copy);
        copy->setManual(true);
    }
    for (int i = 0; i < 20; ++i) {
        auto rolled = block(*copies[0]);
        expect(block(*copies[1]) == rolled && block(*copies[2]) == rolled, "Stopped roll injected a strike");
    }
    copies[0]->reseedIfRunning();
    for (int n = 0; n < Nodes; ++n)
        copies[1]->strike(n);
    bool heardStrike = false;
    for (int i = 0; i < 12; ++i) {
        auto rolled = block(*copies[0]);
        expect(rolled == block(*copies[1]), "Roll did not strike all eight nodes");
        heardStrike |= rolled != block(*copies[2]);
    }
    expect(heardStrike, "Running roll produced no new strike");
}
static void performanceParity() {
    bayUndoParity();
    rollStrikeParity();
    auto f = std::make_unique<Instrument>(&host);
    auto edit = [&](int id, int v) { f->gesture(id, v, CLAP_EVENT_PARAM_VALUE); };
    int a = f->firstEmpty();
    expect(f->storeScene(a, "A", Instrument::Store::SaveAs), "A scene");
    const int drive = NodeOffset + 2, insert = bay::slot(0, 0);
    edit(drive, 20);
    edit(insert, 0);
    expect(f->storeScene(a, "A", Instrument::Store::Update), "A update");
    int b = f->firstEmpty();
    expect(f->storeScene(b, "B", Instrument::Store::SaveAs), "B scene");
    edit(drive, 80);
    edit(Regen, 61);
    expect(f->storeScene(b, "B", Instrument::Store::Update), "B update");
    f->select(a, -1, false);
    edit(drive, 44);
    edit(insert, 2);
    auto portable = parseProject(f->portableProject());
    expect(portable->working[insert] == 2 && portable->scenes.at(a).patch[insert] == 0,
           "Uncommitted insert leaked to stored scene");
    f->select(b, -1, false);
    f->select(a, -1, false);
    expect(f->value(drive) == 20 && f->value(insert) == 0, "Recall retained an uncommitted edit");
    while (f->current().project->sequence.length)
        f->removeStep(0);
    f->sequenceStep(0, b);
    f->setFade(0, 0);
    f->select(a, -1, true);
    expect(f->activate(48000), "Activation failed");
    f->setManual(true);
    float left[128]{}, right[128]{};
    float *channels[]{left, right};
    clap_audio_buffer_t out{};
    out.channel_count = 2;
    out.data32 = channels;
    clap_process_t process{};
    process.frames_count = 128;
    process.audio_outputs = &out;
    process.audio_outputs_count = 1;
    auto render = [&]() {
        for (int i = 0; i < 40; ++i)
            f->process(process);
    };
    render();
    edit(Level, 45);
    expect(f->current().sequence, "Main level interrupted sequence");
    f->storeScene(a, "A", Instrument::Store::Update);
    expect(std::abs(f->current().project->scenes.at(a).patch[drive] - .80f) < .0001f && f->value(drive) == 20,
           "Scene Update must capture sounding patch and preserve pre-sequence working patch");
    int c = f->firstEmpty();
    f->storeScene(c, "Captured", Instrument::Store::SaveAs);
    expect(f->current().sequence && f->takeKey().first == c && f->playingStep == 0,
           "Save As interrupted sequence");
    edit(drive, 52);
    f->visible = true;
    render();
    expect(!f->current().sequence && f->displayValue(drive) == 52 && f->value(Regen) == 61 &&
               f->value(Level) == 45,
           "Hand edit did not take over the sounding patch");
    clap_event_transport_t event{};
    event.header = {sizeof(event), 64, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
    event.flags = CLAP_TRANSPORT_IS_PLAYING;
    process.transport = &event;
    clap_input_events_t events{};
    events.ctx = &event;
    events.size = [](const clap_input_events_t *) { return 1u; };
    events.get = [](const clap_input_events_t *list, uint32_t) {
        return &static_cast<const clap_event_transport_t *>(list->ctx)->header;
    };
    process.in_events = &events;
    f->pause(false);
    render();
    expect(!f->running, "Repeated host play event defeated local Pause");
    event.flags = 0;
    render();
    event.flags = CLAP_TRANSPORT_IS_PLAYING;
    render();
    expect(f->running, "Host Stop/Play did not resume playback");
    f->select(c, -1, true);
    render();
    f->toggleRelayHold(1, 30);
    f->toggleRelayHold(4, 180);
    f->toggleRecord();
    render();
    expect(f->take().lanes.at(RelayEventBase + 30).at(0) & 2, "First held relay missing at record start");
    expect(f->take().lanes.at(RelayEventBase + 180).at(0) & 16, "Second held relay lost its duration");
    expect(f->take().lanes.at(RelayHops).at(0) == f->value(RelayHops) &&
               f->take().lanes.at(RelayDelay).at(0) == f->value(RelayDelay),
           "Recording held relays lost their hop or delay configuration");
    f->toggleRelayHold(1, 30);
    expect(f->relayHolds() == 16, "Released the wrong relay");
    f->toggleRecord();
    f->pause(false);
    expect(!f->relayHolds(), "Pause left a relay held");
    int clean = f->firstEmpty();
    f->selectClip(2);
    f->toggleRecord();
    f->strike(3);
    f->toggleRecord();
    expect(f->storeScene(clean, "Fresh slot", Instrument::Store::Update), "Empty-slot save failed");
    const auto &fresh = f->current().project->scenes.at(clean);
    expect(fresh.selected == 0 && std::all_of(fresh.takes.begin(), fresh.takes.end(),
                                              [](const Take &t) { return t.lanes.empty(); }),
           "Saving in an empty slot copied another scene's clips");
    f->select(c, -1, false);
    expect(f->takeKey().second == 2 && !f->take().lanes.empty(), "Empty slot save changed source clip");
    int copy = f->firstEmpty();
    expect(f->storeScene(copy, "With clips", Instrument::Store::SaveAs) && f->takeKey().second == 2 &&
               !f->take().lanes.empty(),
           "Save As lost clips");
    f->setManual(true);
    render();
    expect(f->clipPosition() > 0, "Playing clip shows no clock");
    int priorTick = f->playTick();
    f->rewindClip();
    f->selectClip(1);
    f->selectClip(2); // Same sounding clip, different selection before the render thread runs.
    f->process(process);
    expect(f->playTick() >= priorTick, "A stale rewind changed a reselected clip");
    f->rewindClip();
    expect(f->clipPosition() == 0, "Live rewind did not reset clock");
    f->process(process);
    f->editTake(f->take().length, false);
    render();
    int disabledTick = f->playTick();
    f->rewindClip();
    expect(f->clipPosition() < 0 && f->playTick() == disabledTick, "Disabled clip accepted rewind");
    f->selectClip(1);
    render();
    expect(f->clipPosition() < 0, "Empty clip shows a playhead");
    f->toggleRecord();
    f->strike(7);
    expect(f->take().lanes.at(StrikeEvent).at(0) == 128, "New recording started away from zero");
    render();
    int recordingTick = f->playTick();
    f->rewindClip();
    expect(f->playTick() == recordingTick, "User rewind moved an armed recording");
    f->toggleRecord();
    f->select(a, -1, false);
    edit(drive, 37); // Live patch is unsaved and distinct from both the stored scene and sounding step.
    f->select(a, -1, true);
    f->setManual(false);
    event.flags = 0;
    render();
    event.flags = CLAP_TRANSPORT_IS_PLAYING;
    render();
    expect(f->current().sequence && f->playingStep >= 0, "Sequence did not start");
    int seqTick = f->playTick();
    f->rewindClip();
    expect(f->clipPosition() < 0 && f->playTick() == seqTick, "Live clip rewind touched sequence");
    event.flags = 0;
    render();
    expect(!f->running && f->current().sequence, "DAW Stop exited sequence");
    event.flags = CLAP_TRANSPORT_IS_PLAYING;
    render();
    expect(f->running && f->current().sequence, "DAW Play did not resume sequence");
    f->pause(false);
    render();
    expect(!f->current().sequence && !f->running && f->playingStep == -1 && f->value(drive) == 37,
           "Main Pause failed to restore unsaved Live patch");
    f->setManual(true);
    render();
    expect(f->running && !f->current().sequence && f->displayValue(drive) == 37, "Run did not resume Live");
    f->select(a, -1, true);
    render();
    f->pause(true);
    render();
    expect(!f->current().sequence && !f->running && f->value(drive) == 37, "Panic retained sequence");
    auto file = f->portableProject();
    f->routeFadeMs = 275;
    expect(f->load(file) && f->routeFadeMs == 275, "Portable load reset Route Fade");
}

int main(int argc, char **argv) {
    try {
        expect(argc == 4, "Expected mode, input and output");
        std::ifstream in(std::filesystem::u8path(argv[2]), std::ios::binary);
        Bytes bytes(std::istreambuf_iterator<char>(in), {});
        auto f = std::make_unique<Instrument>(&host);
        expect(f->load(bytes), "Project rejected");
        if (std::string(argv[1]) == "return") {
            expect(f->takeKey() == Instrument::TakeKey{9, 1}, "Thor scene / clip change missing");
            expect(f->value(Regen) == 71 && f->current().project->scenes.at(9).name == "Retour / 東京",
                   "Thor edits missing");
            expect(f->portableProject() == bytes, "Desktop changed the Thor rewrite");
            return 0;
        }
        performanceParity();
        auto original = parseProject(bytes);
        expect(original->scenes.count(9) && f->takeKey().first == 9, "Sparse fixture missing");
        f->selectClip(2);
        f->editTake(1321, true, true);
        f->toggleRecord();
        expect(f->playTick() == 0, "Recording did not start at zero");
        f->selectClip(0);
        expect(f->recording() && f->takeKey().second == 2, "Slot change interrupted recording");
        auto change = [&](int id, int v) {
            f->beginClipGesture();
            f->gesture(id, v, CLAP_EVENT_PARAM_VALUE);
        };
        int before = f->value(Depth), threshold = f->value(Threshold);
        change(Depth, before == 99 ? 1 : 99);
        change(Threshold, threshold == 27 ? 20 : 27);
        f->undoTake();
        expect(f->value(Threshold) == threshold && f->canUndo(), "Missing base value or earlier undo");
        f->undoTake();
        expect(f->value(Depth) == before && !f->take().lanes.count(Depth),
               "Undo did not restore the earlier lane");
        change(Depth, 73);
        f->beginClipGesture();
        f->strike(5);
        f->toggleRecord();
        change(bay::slot(3, 2), 10);
        change(bay::wire(14), 2);
        change(bay::field(3, 2, 10), 1200);
        expect(f->storeScene(9, "Échange / 東京", Instrument::Store::Update), "Update failed");
        f->select(0, -1, false);
        f->select(9, -1, false);
        expect(f->takeKey().second == 2 && f->value(bay::field(3, 2, 10)) == 1200,
               "Recall lost clip or insert");
        int copy = f->firstEmpty();
        expect(f->storeScene(copy, "Copied scene", Instrument::Store::Duplicate), "Duplicate failed");
        for (int i = 0; i < 4; ++i)
            expect(f->current().project->scenes.at(copy).takes[i].lanes ==
                       f->current().project->scenes.at(9).takes[i].lanes,
                   "Duplicate lost a variant");
        expect(f->renameScene(copy, "Temp"), "Rename failed");
        expect(f->sequenceStep(f->current().project->sequence.length, copy), "Could not append step");
        expect(f->deleteScene(copy), "Delete failed");
        expect(f->current().project->sequence.length == 2, "Deleted scene still in sequence");
        f->select(9, -1, false);
        f->setFade(-1, 700);
        f->setRate(720);
        f->setFade(0, 421);
        f->moveStep(0, 1);
        f->setFade(0, 122);
        f->workspace = {-43, 77, 21, true, true, true, true};
        change(Regen, 43); // A working edit intentionally distinct from the stored scene.
        auto memory = f->save();
        expect(f->load(memory) && f->value(Regen) == 43, "DAW state restore");
        expect(f->saveProjectFile(std::filesystem::u8path(argv[3])), "Could not write portable project");
        auto score = f->current().project;
        for (int i : {0, 1, 3})
            expect(score->scenes.at(9).takes[i].lanes == original->scenes.at(9).takes[i].lanes,
                   "Untouched clip changed");
        // Run past step one, switch variants, then render a single frame.
        expect(f->activate(48000), "Activate failed");
        f->select(9, -1, true);
        f->setManual(true);
        float l[128]{}, r[128]{};
        float *channels[]{l, r};
        clap_audio_buffer_t out{};
        out.channel_count = 2;
        out.data32 = channels;
        clap_process_t process{};
        process.frames_count = 128;
        process.audio_outputs = &out;
        process.audio_outputs_count = 1;
        for (int i = 0; i < 26; ++i)
            f->process(process);
        expect(f->playingStep == 1, "Fixture did not reach second step");
        f->selectClip(1);
        process.frames_count = 1;
        f->process(process);
        expect(f->playingStep == 1, "Selecting a clip rewound the scene sequence");
        std::cout << "Authored and exported sparse four-clip project.\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
