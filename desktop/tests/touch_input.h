#pragma once
#include "../native_touch.h"
#include <stdexcept>
#include <vector>

inline void checkTouchInput() {
    using namespace desktop;
    struct Probe : TouchSink {
        std::vector<Contact> events;
        int mouseCancels = 0;
        void cancelMouse() override { ++mouseCancels; }
        void contact(const Contact &e) override { events.push_back(e); }
    } sink;
    TouchInput input(sink);
    auto &events = sink.events;
    input.zoom = 1.5;
    input.input(150, Phase::Move, 15, 30, 50); // hover
    for (int i = 0; i <= TouchInput::limit; ++i)
        input.input(150 + i, Phase::Down, 15, 30, 100);
    if (events.size() != TouchInput::limit || events.front().x != 10 || events.front().y != 20)
        throw std::runtime_error("Touch count or zoom");
    input.input(151, Phase::Up, 15, 30, 130);
    input.input(50000, Phase::Down, 30, 30, 140, .75f);
    if (events.back().slot != 2 || events.back().twice || events.back().pressure != .75f)
        throw std::runtime_error("Touch reuse or pen pressure");
    input.input(152, Phase::Move, 45, 30, 150);
    if (events.back().slot != 3 || events.back().pressure != -1)
        throw std::runtime_error("A different finger inherited a pen contact");
    input.cancel();
    auto count = events.size();
    input.input(152, Phase::Up, 45, 30, 151);
    if (input.active() || count != 2 * TouchInput::limit + 3 || events.size() != count)
        throw std::runtime_error("Touch cancellation or stale release");
    input.input(8, Phase::Down, 15, 30, 160);
    input.input(8, Phase::Up, 15, 30, 210);
    input.input(9, Phase::Down, 15, 30, 320);
    if (!events.back().twice) throw std::runtime_error("Missing double tap");
    if (sink.mouseCancels) throw std::runtime_error("Touch cancellation interrupted mouse");
    input.focusLost();
    if (sink.mouseCancels != 1 || input.active() || events.back().phase != Phase::Cancel)
        throw std::runtime_error("Editor focus loss left input active");
}
