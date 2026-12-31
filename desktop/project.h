#pragma once
#include "fizr_scene.h"
#include <string>
#include <string_view>
#include <vector>

namespace desktop {
using Bytes = std::vector<uint8_t>;
struct Take {
    int length = 4000;
    bool enabled = true;
    using Lane = std::map<int, int>;
    std::map<int, Lane> lanes;
    int size() const;
    bool record(int id, int tick, int last, int before, int value);
    bool hit(int id, int tick, int mask);
    std::shared_ptr<const fizr::ControlClip> compile(int variant, unsigned version) const;
};
struct Scene {
    fizr::Patch patch;
    std::string name;
    int selected = 0;
    std::array<Take, 4> takes;
    std::array<std::shared_ptr<const fizr::ControlClip>, 4> clips;
};
struct Project {
    Bytes source;
    fizr::Patch working;
    std::map<int, Scene> scenes;
    fizr::SceneProgram sequence;
    int active = -1;
    int fadeMs = 0;
    int brushGain = 36, brushMod = 62, route = 0;
    int slotCount = 8;
    bool trim = false, wires = true, mod = false, padEditsRoute = false;
};
constexpr size_t MaxProject = (16u << 20) + 16;
std::shared_ptr<Project> parseProject(Bytes file); // throws; caller keeps the previous live project
std::shared_ptr<Project> starterProject();
Bytes encodeProject(const Project &);
int fadeControl(int milliseconds);
int fadeMilliseconds(int control);
int rateControl(float hz);
const Project &factoryLibrary();
uint32_t read32(const uint8_t *bytes);
void append32(Bytes &out, uint32_t value);
} // namespace desktop
