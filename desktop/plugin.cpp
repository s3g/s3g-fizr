#include "instrument.h"
#include "sound_fields.h"
#include "bay.h"
#include "thor_schema.h"
#include <cstdio>
#include <cstring>

namespace desktop {
namespace {
const char *const features[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t description = {CLAP_VERSION,
                                              "com.s3g.fizr.instrument",
                                              "s3g FIZR",
                                              "s3g",
                                              "https://s3g.github.io/s3g-fizr/",
                                              "https://s3g.github.io/s3g-fizr/",
                                              "",
                                              FIZR_PLUGIN_VERSION,
                                              "Eight-node feedback instrument",
                                              features};
Instrument &self(const clap_plugin_t *p) { return *static_cast<Instrument *>(p->plugin_data); }

const clap_plugin_audio_ports_t audio = {
    [](const clap_plugin_t *, bool input) -> uint32_t { return input ? 0 : 3 + fizr::Nodes; },
    [](const clap_plugin_t *, uint32_t index, bool input, clap_audio_port_info_t *info) {
        if (input || index > fizr::Nodes + 2)
            return false;
        *info = {};
        info->id = index;
        info->flags = CLAP_AUDIO_PORT_SUPPORTS_64BITS;
        if (index == 0) {
            std::snprintf(info->name, sizeof(info->name), "Stereo Out");
            info->flags |= CLAP_AUDIO_PORT_IS_MAIN;
            info->channel_count = 2;
            info->port_type = CLAP_PORT_STEREO;
        } else if (index > fizr::Nodes) {
            std::snprintf(info->name, sizeof(info->name), "%s Return", index == 9 ? "Delay" : "Reverb");
            info->channel_count = 2;
            info->port_type = CLAP_PORT_STEREO;
        } else {
            std::snprintf(info->name, sizeof(info->name), "Node %u", unsigned(index));
            info->channel_count = 1;
            info->port_type = CLAP_PORT_MONO;
        }
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    }};
const clap_plugin_note_ports_t notes = {
    [](const clap_plugin_t *, bool in) -> uint32_t { return in ? 1 : 0; },
    [](const clap_plugin_t *, uint32_t index, bool in, clap_note_port_info_t *info) {
        if (!in || index)
            return false;
        *info = {};
        info->id = 0;
        info->supported_dialects = CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_CLAP;
        info->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
        std::snprintf(info->name, sizeof(info->name), "Node strikes (36-43)");
        return true;
    }};
const clap_plugin_params_t params = {
    [](const clap_plugin_t *) -> uint32_t { return EditCount + 8; },
    [](const clap_plugin_t *, uint32_t i, clap_param_info_t *v) {
        if (i >= EditCount + 8)
            return false;
        *v = {};
        if (i >= EditCount) {
            v->id = MacroBase + i - EditCount;
            v->max_value = 100;
            v->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED;
            std::snprintf(v->name, sizeof(v->name), "Macro %u", i - EditCount + 1);
            return true;
        }
        i = editableIds[i];
        v->id = i;
        v->min_value = thor::minimum[i];
        v->max_value = thor::maximum[i];
        v->default_value = thor::defaults[i];
        v->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED;
        if (i < 2 * fizr::Routes) {
            int route = i % 64;
            std::snprintf(v->name, sizeof(v->name), "N%d to N%d %s", route % 8 + 1, route / 8 + 1,
                          i < 64 ? "Gain" : "Mod");
            std::snprintf(v->module, sizeof(v->module), "Matrix");
        } else if (i < fizr::GlobalOffset) {
            const char *fields[] = {"Engine", "Level", "Drive", "Tune", "Color"};
            int n = i - fizr::NodeOffset;
            std::snprintf(v->name, sizeof(v->name), "N%d %s", n / 5 + 1, fields[n % 5]);
            std::snprintf(v->module, sizeof(v->module), "Nodes/Node %d", n / 5 + 1);
        } else if (newEditable(i)) {
            std::string label;
            const char *module = "Patch/Return";
            if (bayEditable(i)) {
                label = bay::address(i);
                module = "Nodes/Insert";
            } else if (returnEditable(i))
                label = bay::returnName(i);
            else {
                const char *react[] = {"Mode", "Depth", "Threshold", "Attack", "Release"};
                label = react[i - fizr::React];
                module = "Motion/React";
            }
            std::snprintf(v->name, sizeof(v->name), "%s", label.c_str());
            std::snprintf(v->module, sizeof(v->module), "%s", module);
        } else if ((i >= fizr::Detail && i < fizr::BusSend) || i >= fizr::RadioOffset) {
            using namespace fizr;
            int base = Detail, stride = DetailStride;
            const char *const *names = detailNames;
            if (i >= ExtraOffset) {
                base = ExtraOffset;
                stride = ExtraStride;
                names = extraNames;
            } else if (i >= NatureOffset) {
                base = NatureOffset;
                stride = NatureStride;
                names = natureNames;
            } else if (i >= RadioOffset) {
                base = RadioOffset;
                stride = RadioStride;
                names = radioNames;
            }
            int n = (i - base) / stride;
            std::snprintf(v->name, sizeof(v->name), "N%d %s", n + 1, names[(i - base) % stride]);
            std::snprintf(v->module, sizeof(v->module), "Nodes/Node %d/Sound", n + 1);
        } else if (i >= fizr::RelayMode) {
            if (i < fizr::RelayHold)
                std::snprintf(v->name, sizeof(v->name), "N%u Response", i - fizr::RelayMode + 1);
            else
                std::snprintf(v->name, sizeof(v->name), "%s", i == fizr::RelayHops ? "Travel" : "Hop Time");
            std::snprintf(v->module, sizeof(v->module), "Relay");
        } else {
            using namespace fizr;
            static constexpr const char *global[] = {
                "Main Level",  "Regeneration",    "Motion Depth", "Motion Rate",  "Motion Shape",
                "Motion Hold", "Motion Response", "Motion Speed", "Pan Rotation", "Pan Mode"};
            static constexpr const char *filter[] = {"Filter Type", "Cutoff", "Filter Mix"};
            static constexpr const char *returns[] = {
                "Delay Time", "Feedback",  "Delay Return", "Reverb Decay", "Reverb Tone", "Reverb Return",
                "Delay Tone", "Crossfeed", "Reverb Type",  "Pre-delay",    "Reverb Width"};
            static_assert(std::size(global) == PanSlot - Level &&
                          std::size(returns) == InsertOffset - DelayMs);
            const char *section = "Mix";
            if (i < PanSlot) {
                std::snprintf(v->name, sizeof(v->name), "%s", global[i - Level]);
                if (i >= Depth && i <= Fast)
                    section = "Motion";
            } else if (i >= DelayMs || (i >= Filter && i < DelaySend)) {
                section = "FX";
                std::snprintf(v->name, sizeof(v->name), "%s",
                              i >= DelayMs ? returns[i - DelayMs] : filter[i - Filter]);
            } else {
                unsigned start =
                    i >= VerbSend
                        ? VerbSend
                        : i >= DelaySend ? DelaySend : i >= Solo ? Solo : i >= Mute ? Mute : PanSlot;
                const char *field = start == VerbSend
                                        ? "Reverb Send"
                                        : start == DelaySend
                                              ? "Delay Send"
                                              : start == Solo ? "Solo" : start == Mute ? "Mute" : "Pan Slot";
                std::snprintf(v->name, sizeof(v->name), "N%u %s", i - start + 1, field);
            }
            std::snprintf(v->module, sizeof(v->module), "%s", section);
        }
        return true;
    },
    [](const clap_plugin_t *p, clap_id id, double *v) {
        if (!isMacro(id) && !editable(id))
            return false;
        *v = self(p).value(id);
        return true;
    },
    [](const clap_plugin_t *, clap_id id, double v, char *dst, uint32_t len) {
        if ((!isMacro(id) && !editable(id)) || !len || !std::isfinite(v))
            return false;
        std::snprintf(dst, len, "%.0f", v);
        return true;
    },
    [](const clap_plugin_t *, clap_id id, const char *s, double *v) {
        if ((!isMacro(id) && !editable(id)) || !s)
            return false;
        char *end = nullptr;
        double number = std::strtod(s, &end);
        if (s == end || *end || !std::isfinite(number))
            return false;
        *v = isMacro(id) ? std::clamp(std::round(number), 0., 100.) : std::clamp(std::round(number), double(thor::minimum[id]), double(thor::maximum[id]));
        return true;
    },
    [](const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
        self(p).flush(in, out);
    }};
const clap_plugin_state_t state = {
    [](const clap_plugin_t *p, const clap_ostream_t *stream) {
        try {
            self(p).finishLaunch();
            const auto bytes = self(p).save();
            for (size_t pos = 0; pos < bytes.size();) {
                auto n = stream->write(stream, bytes.data() + pos, bytes.size() - pos);
                if (n <= 0 || uint64_t(n) > bytes.size() - pos)
                    return false;
                pos += size_t(n);
            }
            return true;
        } catch (...) {
            return false;
        }
    },
    [](const clap_plugin_t *p, const clap_istream_t *stream) {
        try {
            Bytes result;
            std::array<uint8_t, 8192> block;
            for (;;) {
                auto n = stream->read(stream, block.data(), block.size());
                if (!n)
                    break;
                if (n < 0 || uint64_t(n) > block.size() || result.size() + n > (MaxProject * 8))
                    return false;
                result.insert(result.end(), block.begin(), block.begin() + n);
            }
            if (!self(p).load(std::move(result)))
                return false;
            auto *host = self(p).host;
            if (auto *par =
                    static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS)))
                par->rescan(host, CLAP_PARAM_RESCAN_VALUES);
            return true;
        } catch (...) {
            return false;
        }
    }};
const void *extension(const clap_plugin_t *, const char *id) {
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS))
        return &audio;
    if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS))
        return &notes;
    if (!std::strcmp(id, CLAP_EXT_PARAMS))
        return &params;
    if (!std::strcmp(id, CLAP_EXT_STATE))
        return &state;
    if (!std::strcmp(id, CLAP_EXT_GUI))
        return &gui;
    return nullptr;
}
const clap_plugin_factory_t factory = {
    [](const clap_plugin_factory_t *) -> uint32_t { return 1; },
    [](const clap_plugin_factory_t *, uint32_t i) -> const clap_plugin_descriptor_t * {
        return i ? nullptr : &description;
    },
    [](const clap_plugin_factory_t *, const clap_host_t *h, const char *id) -> const clap_plugin_t * {
        if (!h || !clap_version_is_compatible(h->clap_version) || std::strcmp(id, description.id))
            return nullptr;
        try {
            auto f = std::make_unique<Instrument>(h);
            f->plugin = {
                &description,
                f.get(),
                [](const clap_plugin_t *) { return true; },
                [](const clap_plugin_t *p) { delete &self(p); },
                [](const clap_plugin_t *p, double sr, uint32_t, uint32_t) { return self(p).activate(sr); },
                [](const clap_plugin_t *p) { self(p).deactivate(); },
                [](const clap_plugin_t *) { return true; },
                [](const clap_plugin_t *) {},
                [](const clap_plugin_t *p) { self(p).reset(); },
                [](const clap_plugin_t *p, const clap_process_t *b) { return self(p).process(*b); },
                extension,
                [](const clap_plugin_t *p) { self(p).finishLaunch(); }};
            return &f.release()->plugin;
        } catch (...) {
            return nullptr;
        }
    }};
} // namespace
} // namespace desktop
bool CLAP_ABI fizrInit(const char *) { return true; }
void CLAP_ABI fizrDeinit() {}
const void *CLAP_ABI fizrFactory(const char *id) {
    return id && !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &desktop::factory : nullptr;
}
