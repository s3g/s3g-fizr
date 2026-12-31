#pragma once
#include "fizr_engine.h"
namespace desktop {
constexpr const char *families[] = {"NETWORK", "ELECTRICAL", "NATURAL RADIO"};
constexpr int familyOf[] = {0, 0, 0, 0, 1, 2, 1, 2, 2, 0, 1, 0};
constexpr const char *descriptions[] = {"Resonant feedback circuit",
                                        "Struck and fractured resonant body",
                                        "Single-sideband frequency shift",
                                        "Ring modulation and sidebands",
                                        "Mains buzz, packet chatter and arcing",
                                        "Sferics, tweeks and falling whistlers",
                                        "Beating carriers and receiver overload",
                                        "Overlapping trains of rising chirps",
                                        "Drifting bands of auroral noise",
                                        "Count wire peaks into spaced pulses",
                                        "Tune and lock onto an incoming carrier",
                                        "Imprint incoming bands and strike their afterimage"};
constexpr const char *detailNames[] = {"Body link",  "Body type", "Decay", "Hardness",   "Sensitivity",
                                       "Shift link", "Shift Hz",  "Body",  "Local regen"};
constexpr const char *radioNames[] = {"BUZZ", "PACKETS", "SFERICS", "DISPERSION", "SPREAD", "FADING"};
constexpr const char *natureNames[] = {"ARC",     "TWEEK", "OVERLOAD", "ACTIVITY", "RISE", "TRAIN",
                                       "SCATTER", "WIDTH", "SWELL",    "GRIT",     "DRIFT"};
constexpr const char *extraNames[] = {"REFLEX",        "RECOVER", "FATIGUE",       "RECOVERY",  "DEBRIS",
                                      "PACKET LENGTH", "WORD",    "REPEAT",        "THRESHOLD", "DIVIDE",
                                      "HOLDOFF",       "WIDTH",   "CAPTURE RANGE", "PULL",      "HOLD",
                                      "DRIFT",         "IMPRINT", "DECAY",         "SPREAD",    "ERASE"};
constexpr const char *words[] = {"NOISE",  "ALTERNATE", "PAIR", "NIBBLE",
                                 "SPARSE", "DENSE",     "SYNC", "SCATTER"};
constexpr std::array<std::pair<int, int>, 12> extraRanges{
    {{0, 0}, {2, 3}, {0, 2}, {0, 0}, {5, 3}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {8, 4}, {12, 4}, {16, 4}}};
} // namespace desktop
