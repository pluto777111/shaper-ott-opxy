"""Add Shaper to a disposable SDK tree that already has Track OTT."""
from argparse import ArgumentParser
from pathlib import Path
from shutil import copyfile


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one SDK match for {old[:120]!r}")
    return text.replace(old, new, 1)


def track_insert(text):
    text = replace(text, '#include "ott.hpp"', '#include "ott.hpp"\n#include "shaper/processor.hpp"\n#include "shaper/build_config.hpp"\n#include "shaper/ott_dsp.hpp"')
    text = replace(text, "    Controls controls;", "    Controls controls;\n    shaper::Settings shaper_settings;")
    text = replace(text, "            track.settings = settings[index];", """            if (settings[index].shaper_settings.selected != track.settings.shaper_settings.selected ||
                settings[index].enabled != track.settings.enabled) {
                track.shaper_processor.reset();
                track.shaper_active = false;
                if (settings[index].shaper_settings.selected != track.settings.shaper_settings.selected) track.reset();
            }
            track.settings = settings[index];""")
    text = replace(text, "return index < track_count && tracks_[index].active;", """return index < track_count && (tracks_[index].active || tracks_[index].shaper_active);""")
    text = replace(text, "        if (!settings.enabled || !settings.controls.depth) return voices;", """        if (!settings.enabled) return voices;
        if (settings.shaper_settings.selected) {
            if (!track.shaper_active && !voices) return 0;
            track.shaper_processor.process(sum, opxy::block_frames, settings.shaper_settings,
                nullptr, nullptr, nullptr, !voices);
            track.shaper_active = voices != 0 || track.shaper_processor.holds_liquid();
            if (voices) return voices;
            if (track.shaper_active) return 1;
            for (u32 word = 0; word < 2 * opxy::block_frames; ++word) {
                if (sum[word]) { track.shaper_active = true; return 1; }
            }
            track.shaper_processor.reset();
            return 0;
        }
        if (!settings.controls.depth) return voices;""")
    text = replace(text, "        track.processor.process(sum, settings.controls);", """        const auto& c = settings.controls;
        ottsend_ott::Controls effect(c.depth, c.character);
        effect.time = c.time;
        effect.low_trim = c.low_trim;
        effect.high_trim = c.high_trim;
        effect.crossover = c.crossover;
        effect.upward = c.upward;
        effect.downward = c.downward;
        effect.level_match = c.level_match;
        effect.low_protect = c.low_protect;
        effect.focus = c.focus;
        track.processor.process(sum, effect, scratch_);""")
    text = replace(text, "    Track tracks_[track_count];", """    Track tracks_[track_count];
    // Instrument tracks run serially on the audio role.
    i64 scratch_[2 * opxy::block_frames] = {};""")
    text = replace(text, "        Processor processor;", """        ottsend_ott::Processor processor;
        shaper::Processor shaper_processor;
        bool shaper_active = false;""")
    return replace(text, "            processor.reset();\n            active = false;", """            processor.reset();
            shaper_processor.reset();
            shaper_active = false;
            active = false;""")


def device_controls(text):
    text = replace(text, "        if (!open_) open_ = true;", """        if (using_shaper()) {
            if (!open_) { open_ = true; shaper_page_ = ShaperPage::bands; }
            else if (shaper_page_ == ShaperPage::bands) {
                shaper_page_ = ShaperPage::settings;
                shaper_detail_ = 0;
                shaper_timing_ = false;
            } else close();
            return InputResult::page_changed;
        }
        if (!open_) open_ = true;""")
    selector = """        if (!shifted && using_shaper()) {
            if (shaper_page_ == ShaperPage::bands && shaper_multiband()) {
                shaper_band_[track_] = static_cast<opxy::u8>(encoder);
                return InputResult::page_changed;
            }
            if (shaper_page_ == ShaperPage::settings && encoder == 1) {
                if (shaper_detail_) shaper_detail_ = 0;
                else shaper_timing_ = !shaper_timing_;
                return InputResult::page_changed;
            }
            if (shaper_page_ == ShaperPage::settings && encoder == 2) {
                const unsigned rows = shaper_multiband() ? 4 : 2;
                if (++shaper_detail_ == rows) shaper_detail_ = 0;
                return InputResult::page_changed;
            }
        }
        if (!shifted && !is_mix() && encoder == 0 && !shaper_standalone &&
            (using_shaper() ? shaper_page_ == ShaperPage::settings : options_)) {
            auto& selected = settings().shaper_settings.selected;
            selected = !selected;
            options_ = false;
            shaper_page_ = ShaperPage::bands;
            return InputResult::settings_changed;
        }
"""
    text = replace(text, "        if (shifted && is_mix() && encoder == 0)", selector + "        if (shifted && is_mix() && encoder == 0)")
    text = replace(text, "        if (shifted) return InputResult::handled;", "        if (shifted || using_shaper()) return InputResult::handled;")
    text = replace(text, "        const Binding param = binding(encoder, options_);", """        if (using_shaper()) {
            const unsigned param = shaper_parameter(encoder);
            if (param >= shaper::Settings::Count || !detents) return InputResult::handled;
            auto& value = settings().shaper_settings.value[param];
            const int limit = static_cast<int>(shaper::Settings::maximum(param));
            const int step = detents < 0 ? -1 : 1;
            // The scale list steps one key at a time so no key is skipped.
            const bool single = fine || limit < 10 || param == shaper::Settings::LiquidScale;
            const int requested = value + step * (single ? 1 : 3);
            const int next = requested < 0 ? 0 : requested > limit ? limit : requested;
            if (next == value) return InputResult::handled;
            value = static_cast<unsigned char>(next);
            return InputResult::settings_changed;
        }
        const Binding param = binding(encoder, options_);""")
    text = replace(text, "        const bool shifted = options_;", "        if (using_shaper()) return shaper_panel(panel);\n        const bool shifted = options_;")
    text = replace(text, '        panel.help = is_mix() ? "" : nullptr;',
                   '        panel.help = is_mix() ? "" : options_ ? "Click 1: Shaper  M2: Exit" : "White: Bypass  M2: Options";')
    text = replace(text, "    u32 enabled_count;", "    u32 enabled_count;\n    u32 enabled_tracks;")
    text = replace(text, "    bool press;   // the Press is the Mix insert's mode",
                   "    bool press;   // the Press is the Mix insert's mode\n    bool shaper_bands, shaper_settings;\n    u32 shaper_band;")
    text = replace(text, "        panel.enabled_count = count(project_);",
                   "        panel.enabled_count = count(project_);\n        panel.enabled_tracks = active_tracks();")
    text = replace(text, "        panel.press = mix_press();", "        panel.press = mix_press();\n        panel.shaper_bands = panel.shaper_settings = false;")
    text = replace(text, "        project_ = project;", """        project_ = project;
        if (shaper_standalone)
            for (auto& track : project_.track) track.shaper_settings.selected = true;""")
    text = replace(text, "    TrackSettings& settings() { return is_mix() ? project_.mix : project_.track[track_]; }",
                   "    TrackSettings& settings() { return track_ < mix_index ? project_.track[track_] : project_.mix; }")
    text = replace(text, "    const TrackSettings& settings() const { return is_mix() ? project_.mix : project_.track[track_]; }",
                   "    const TrackSettings& settings() const { return track_ < mix_index ? project_.track[track_] : project_.mix; }")
    text = replace(text, "    void close() { open_ = options_ = false; }", """    enum class ShaperPage { bands, settings };
    void close() { open_ = options_ = false; shaper_page_ = ShaperPage::bands; }

    bool using_shaper() const {
        return track_ < mix_index && (shaper_standalone || settings().shaper_settings.selected);
    }

    bool shaper_liquid() const {
        return settings().shaper_settings.value[shaper::Settings::Mode] == shaper::Settings::LiquidMode;
    }

    // Liquid always listens in Full Band, so it hides band selection.
    bool shaper_multiband() const {
        return settings().shaper_settings.value[shaper::Settings::Bands] != 0 && !shaper_liquid();
    }

    u32 active_tracks() const {
        u32 mask = 0;
        for (u32 track = 0; track < TrackInserts::track_count; ++track)
            if (project_.track[track].enabled) mask |= 1u << track;
        return mask;
    }

    static unsigned shaper_settings_parameter(unsigned encoder, bool timing, bool liquid) {
        using S = shaper::Settings;
        static const unsigned rows[3][4] = {
            {S::Mode, S::Bands, S::Mix, S::Monitor},
            {S::AttackLength, S::BodyLength, S::Match, S::Output},
            {S::LiquidRate, S::LiquidDepth, S::LiquidBloop, S::Output},
        };
        return rows[timing ? (liquid ? 2 : 1) : 0][encoder];
    }

    unsigned shaper_parameter(unsigned encoder) const {
        using S = shaper::Settings;
        static const unsigned crossovers[] = {S::LowCrossover, S::MidCrossover, S::HighCrossover, S::Solo};
        static const unsigned liquid[] = {S::LiquidTone, S::LiquidResonance, S::LiquidFeedback, S::LiquidSize};
        if (shaper_page_ == ShaperPage::bands) {
            if (shaper_liquid()) return liquid[encoder];
            const unsigned band = shaper_multiband() ? shaper_band_[track_] : 0;
            return S::FirstBand + band * 5 + encoder;
        }
        if (!shaper_detail_) return shaper_settings_parameter(encoder, shaper_timing_, shaper_liquid());
        if (shaper_liquid()) return encoder == 0 ? S::LiquidScale : S::Count;
        if (!shaper_multiband())
            return encoder == 0 ? static_cast<unsigned>(S::FirstBand + S::Gain) : static_cast<unsigned>(S::Count);
        if (shaper_detail_ == 1) return crossovers[encoder];
        if (shaper_detail_ == 2) return S::FirstBand + encoder * 5 + S::Gain;
        return S::BandState + encoder;
    }

    EncoderValue shaper_value(unsigned param) const {
        using S = shaper::Settings;
        static const char* const labels[] = {
            "Mode", "Bands", "Mix", "Monitor", "Attack Len", "Body Len", "Compensate", "Output",
            "Low Hz", "Mid Hz", "High Hz", "Solo"
        };
        static const char* const band_labels[] = {"Punch", "Attack", "Body", "Sustain", "Gain"};
        static const char* const monitor[] = {"Mon: Mix", "Mon: Delta", "Mon: Attack", "Mon: Body", "Mon: Sustain", "Mon: Remainder"};
        static const char* const band_state[] = {"Active", "Muted", "Bypassed"};
        static const char* const attack_time[] = {
            "Attack 0.35ms", "Attack 0.71ms", "Attack 1.44ms", "Attack 2.89ms", "Attack 5.8ms", "Attack 11.6ms", "Attack 23.2ms"
        };
        static const char* const body_time[] = {
            "Body 2.89ms", "Body 5.8ms", "Body 11.6ms", "Body 23.2ms", "Body 46.4ms", "Body 92.9ms", "Body 185.8ms"
        };
        static const char* const liquid_labels[] = {"Tone", "Resonance", "Feedback", "Size", "Rate", "Depth", "Bloop"};
        static const char* const modes[] = {"Mode: Punch", "Mode: Shape", "Mode: Liquid"};
        if (param >= S::Count) return {"", -1};
        const auto value = settings().shaper_settings.value[param];
        if (param == S::LiquidScale) {
            static const char* const scales[] = {"Major", "Minor", "Maj Pent", "Min Pent", "Dorian", "Chromatic"};
            static const char* const keys[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            static char text[24];
            if (!value) return {"Scale: Off", 0};
            const char* key = keys[(value - 1) % 12];
            const char* scale = scales[(value - 1) / 12];
            unsigned at = 0;
            const char* const parts[] = {key, " ", scale};
            for (const char* part : parts)
                for (const char* c = part; *c && at + 1 < sizeof text; ++c) text[at++] = *c;
            text[at] = 0;
            return {text, static_cast<i32>(value) * (q31::maximum / static_cast<i32>(S::maximum(param)))};
        }
        if (param >= S::LiquidTone) return {liquid_labels[param - S::LiquidTone], value * (q31::maximum / 126)};
        const char* label = param < S::FirstBand ? labels[param] : band_labels[(param - S::FirstBand) % 5];
        if (param == S::Mode) label = modes[value];
        if (param == S::Bands) label = value ? "Four Bands" : "Full Band";
        if (param == S::Monitor) label = monitor[value];
        if (param == S::Match) label = value ? "Compensate On" : "Compensate Off";
        if (param == S::AttackLength) label = attack_time[value];
        if (param == S::BodyLength) label = body_time[value];
        if (param >= S::BandState) label = band_state[value];
        i32 unit = q31::maximum / 126;
        switch (S::maximum(param)) {
        case 1: unit = q31::maximum; break;
        case 2: unit = q31::maximum / 2; break;
        case 4: unit = q31::maximum / 4; break;
        case 5: unit = q31::maximum / 5; break;
        case 6: unit = q31::maximum / 6; break;
        }
        return {label, value * unit};
    }

    bool shaper_panel(Panel& panel) const {
        using S = shaper::Settings;
        static const char* const bands[] = {"1  LOW", "2  LOW MID", "3  HIGH MID", "4  HIGH"};
        static const char* const settings_titles[] = {"SHAPER SETTINGS", "SHAPER CROSSOVERS", "SHAPER BAND GAIN", "SHAPER BAND STATE"};
        const bool liquid = shaper_liquid();
        panel = {};
        panel.track_number = track_ + 1;
        panel.enabled = settings().enabled;
        panel.enabled_count = count(project_);
        panel.enabled_tracks = active_tracks();
        panel.options = true;
        panel.list = 4;
        if (shaper_page_ == ShaperPage::bands) {
            panel.shaper_bands = shaper_multiband();
            panel.shaper_band = shaper_band_[track_];
            panel.mode = liquid ? "LIQUID" : panel.shaper_bands ? "SHAPER BANDS" : "SHAPER FULL BAND";
            panel.help = panel.shaper_bands ? "Click 1-4: Select band" : "White: Bypass M2: Setup";
            if (panel.shaper_bands)
                for (u32 band = 0; band < 4; ++band) panel.secondary[band].label = bands[band];
        } else {
            const unsigned row = !shaper_multiband() && shaper_detail_ ? 2 : shaper_detail_;
            panel.shaper_settings = true;
            panel.options = row != 0;
            panel.mode = liquid ? (row ? "LIQUID SCALE" : "LIQUID SETTINGS") : settings_titles[row];
            panel.help = row ? "2: Settings  3: Next" : "2: Row  3: More";
        }
        for (u32 encoder = 0; encoder < 4; ++encoder) {
            const unsigned param = shaper_parameter(encoder);
            panel.encoders[encoder] = shaper_value(param);
            if (panel.shaper_settings && !panel.options) {
                panel.primary[encoder] = shaper_value(shaper_settings_parameter(encoder, false, liquid));
                panel.secondary[encoder] = shaper_value(shaper_settings_parameter(encoder, true, liquid));
                panel.alternate[encoder] = shaper_timing_;
            }
            panel.centred[encoder] = (param >= S::FirstBand && param < S::BandState) || param == S::Output;
        }
        return true;
    }""")
    return replace(text, "    Sub sub_ = Sub::more;", """    Sub sub_ = Sub::more;
    ShaperPage shaper_page_ = ShaperPage::bands;
    opxy::u8 shaper_band_[TrackInserts::track_count] = {};
    unsigned shaper_detail_ = 0;
    bool shaper_timing_ = false;""")


def firmware(text):
    text = replace(text, "constexpr u32 project_bytes = 1 + settings_count * (1 + 4 * parameter_count);", """constexpr u32 legacy_project_bytes = 1 + settings_count * (1 + 4 * parameter_count);
constexpr u32 shaper_words = shaper::Settings::words;
constexpr u32 project_bytes = legacy_project_bytes + 4 * shaper_words * TrackInserts::track_count;
inline u32 wire_slots(u32 index) { return parameter_count + (index < mix_index ? shaper_words : 0); }
// Shaper words reuse the OTT parameter message ids, so they must fit in that range.
static_assert(shaper_words <= parameter_count, "Shaper settings exceed the parameter message ids");""")
    text = replace(text, "    data[0] = 11;", "    data[0] = 14;")
    text = replace(text, "    return at;\n}\n\ninline bool decode_project", """    for (const auto& track : project.track)
        for (u32 slot = 0; slot < shaper_words; ++slot) {
            const u32 word = track.shaper_settings.pack(slot);
            for (u32 byte = 0; byte < 4; ++byte) data[at++] = static_cast<Byte>(word >> (8 * byte));
        }
    return at;
}

inline bool decode_project""")
    text = replace(text, "data[0] > 11", "data[0] > 14")
    text = replace(text, "    if (count != 1 + count_settings * (1 + 4 * slots)) return false;", """    // Version 14 added Liquid's settings. Versions 12 and 13 stored fewer Shaper words.
    const u32 stored_words = version >= 14 ? shaper_words : shaper::Settings::legacy_words;
    const u32 extra = version >= 12 ? 4 * stored_words * TrackInserts::track_count : 0;
    if (count != 1 + count_settings * (1 + 4 * slots) + extra) return false;""")
    text = replace(text, "    project = next;", """    if (version >= 12) {
        for (auto& track : next.track)
            for (u32 slot = 0; slot < stored_words; ++slot) {
                u32 word = 0;
                for (u32 byte = 0; byte < 4; ++byte) word |= static_cast<u32>(data[at++]) << (8 * byte);
                if (!track.shaper_settings.unpack(slot, word)) return false;
            }
    }
    // Existing enabled OTT inserts keep their processor. Previously bypassed
    // slots without an accessible selector start on Shaper after the upgrade.
    if (version < 12)
        for (auto& track : next.track) track.shaper_settings.selected = !track.enabled;
    else if (version == 12)
        for (auto& track : next.track)
            if (!track.enabled) track.shaper_settings.selected = true;
    if (shaper_standalone)
        for (auto& track : next.track) {
            track.enabled = track.enabled && track.shaper_settings.selected;
            track.shaper_settings.selected = true;
        }
    project = next;""")
    text = replace(text, "    for (u32 index = first; index < end; ++index)\n        for (u32 slot = 0; slot < parameter_count; ++slot)\n            send(message_id + 1 + slot, static_cast<i32>(read_slot(config(project, index).controls, setting_parameter(index, slot))));", """    for (u32 index = first; index < end; ++index) {
        const auto& setting = config(project, index);
        for (u32 slot = 0; slot < parameter_count; ++slot)
            send(message_id + 1 + slot, static_cast<i32>(read_slot(setting.controls, setting_parameter(index, slot))));
        for (u32 slot = parameter_count; slot < wire_slots(index); ++slot)
            send(message_id + 1 + slot - parameter_count,
                 static_cast<i32>(setting.shaper_settings.pack(slot - parameter_count)));
    }""")
    text = replace(text, """            const auto parameter = setting_parameter(index_, slot_);
            if (index_ == end_ || id != message_id + 1 + slot_ || !valid(parameter, word)) {
                reading_ = false;
            } else {
                write_slot(config(staged_, index_).controls, parameter, word);
                if (++slot_ == parameter_count) {
                    slot_ = 0;
                    ++index_;
                }
            }""", """            if (index_ == end_) { reading_ = false; return true; }
            auto& setting = config(staged_, index_);
            if (slot_ < parameter_count) {
                const auto parameter = setting_parameter(index_, slot_);
                if (id != message_id + 1 + slot_ || !valid(parameter, word)) { reading_ = false; return true; }
                write_slot(setting.controls, parameter, word);
            } else {
                const u32 extra_slot = slot_ - parameter_count;
                if (id != message_id + 1 + extra_slot || !setting.shaper_settings.unpack(extra_slot, word)) {
                    reading_ = false;
                    return true;
                }
            }
            if (++slot_ == wire_slots(index_)) {
                slot_ = 0;
                ++index_;
            }""")
    return text


def panel(text):
    text = replace(text, '#include "ott_filter/screen_fx.hpp"',
                   '#include "ott_filter/screen_fx.hpp"\n#include "ott_filter/shaper/track_indicators.hpp"')
    text = replace(text, "using Display = opxy::draw::Frame<fx::outlines, fx::points, fx::node_total, fx::text_total, 1>;",
                   """static_assert(shaper::track_indicators == ott::TrackInserts::track_count, "track indicators");
using Display = opxy::draw::Frame<fx::outlines, fx::points, fx::node_total + 2 * shaper::track_indicators, fx::text_total, 1>;""")
    ids = "".join(f'    "insert_outline{i + 1}", "insert_fill{i + 1}",\n' for i in range(8))
    text = replace(text, '    "ott_title", "ott_status", "ott_help",', ids + '    "ott_title", "ott_status", "ott_help",')
    text = replace(text, "else line(0, 14, 30, panel.track_number ? title : fx_title);", """else line(0, 14, 30, panel.track_number ? (panel.mode ? panel.mode : title) : fx_title);""")
    text = replace(text, 'char status[] = "0/4 ON  OTT BYPASS";', 'char status[] = "0/4 ON  FX: BYPASS";')
    text = replace(text, 'i == 0 && panel.track_number ? (panel.secondary[i].value ? "Match Auto" : "Match Off")',
                   'i == 0 && panel.track_number && !panel.shaper_settings ? (panel.secondary[i].value ? "Match Auto" : "Match Off")')
    text = replace(text, '    line(21, 365, 197, !corner ? "" : !panel.enabled ? "Bypass" : panel.depth_zero ? "Dry" : "On", 880);',
                   '    line(21, 365, 197, panel.shaper_settings ? "White: Bypass" : !corner ? "" : !panel.enabled ? "Bypass" : panel.depth_zero ? "Dry" : "On", 880);')
    text = replace(text, '    line(22, 365, 213, corner ? "Shift+Click 4" : "", 880);',
                   '    line(22, 365, 213, corner ? "Shift+Click 4" : panel.shaper_settings && !ott::shaper_standalone ? "Click 1: OTT" : "", 880);')
    text = replace(text, '            line(11 + i, x, 150, !panel.options && alternate ? label : "");\n            line(15 + i, x, 150, !panel.options && !alternate ? label : "");', """            if (panel.shaper_bands) {
                const bool selected = panel.shaper_band == i;
                line(11 + i, x, 166, selected ? panel.secondary[i].label : "");
                line(15 + i, x, 166, selected ? "" : panel.secondary[i].label);
            } else {
                line(11 + i, x, 150, !panel.options && alternate ? label : "");
                line(15 + i, x, 150, !panel.options && !alternate ? label : "");
            }""")
    text = replace(text, "    line(1, 14, 59, panel.track_number ? status : \"\");", """    line(1, 14, 59, panel.track_number ? status : "");
    shaper::draw_track_indicators(display, fx::node_total, panel.enabled_tracks, panel.track_number != 0);""")
    text = replace(text, "void* active_mixer;\n", "")
    text = replace(text, "    if (track < ott::TrackInserts::track_count) active_mixer = nullptr;\n", "")
    text = replace(text, "    if (!selection) ott::publish(controls.project(), ott::mix_index + 1, reset, ++sequence, send);\n", "")
    start = text.index("namespace {\nbool on_mix_eq")
    end = text.index("u32 sdk_ott_present()", start)
    return text[:start] + """// Forward the shared adapter's master hooks to stock.
u32 sdk_master_buttons(void* controller, const u32* event) {
    return sdk_master_stock_buttons(controller, event);
}
u32 sdk_master_shift_buttons(void* controller, const u32* event) {
    return sdk_master_stock_shift_buttons(controller, event);
}
void sdk_master_turn(void* controller, u32 position, const i32* event) {
    sdk_master_stock_turn(controller, position, event);
}
void sdk_master_frame(void* screen, i32 elapsed) {
    sdk_master_stock_frame(screen, elapsed);
}
void sdk_master_process(void* context, i32* left, i32* right) {
    stock_whole<void(void*, i32*, i32*), 0x11a02c10>()(context, left, right);
}

""" + text[end:]


def track_ott_dsp(text):
    # The send-only boundary de-clicker can alter instrument attacks.
    text = replace(text, "        repair_block_start(sum, force_mono);\n", "")
    # Level Match uses the same meter and output cap on the segmented path.
    text = replace(text, "if (!matching && !focus && gain_period == 8)", "if (!focus && gain_period == 8)")
    return replace(text, "                        output[2 * (start + frame) + ch] = sample;",
        """                        output[2 * (start + frame) + ch] = sample;
                        if (meter_active && (!lean || (frame & 1) == meter_parity_))
                            wet_power += (channels == 1 ? 2 : 1) * meter_square(sample >> 10);""")


def artwork(text):
    indicators = "".join(
        f'  <path id="insert_outline{i + 1}" transform="matrix(0.001 0 0 0.001 {376 + 12*i} 22)" '
        'fill="none" stroke="#737373" stroke-width="1" d="M-4 -4H4V4H-4Z"/>\n'
        f'  <path id="insert_fill{i + 1}" transform="matrix(0.001 0 0 0.001 {376 + 12*i} 22)" '
        'fill="#A0A0A0" d="M-3 -3H3V3H-3Z"/>\n'
        for i in range(8)
    )
    return replace(text, "</svg>", indicators + "</svg>")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path, help="disposable SDK checkout with the Track OTT adapter")
    parser.add_argument("master_fx", type=Path, help="pinned Master FX checkout containing the OTT Send DSP")
    args = parser.parse_args()
    platform = args.sdk / "sdk/platform/opxy-1.2.1"
    insert = platform / "ott_filter"
    changes = {
        insert / "track_insert.hpp": track_insert,
        insert / "device_controls.hpp": device_controls,
        insert / "firmware_runtime.hpp": firmware,
        platform / "ott_insert.cpp": panel,
        platform / "ott_filter.svg": artwork,
    }
    updated = {path: transform(path.read_text()) for path, transform in changes.items()}
    destination = insert / "shaper"
    destination.mkdir()
    source = Path(__file__).resolve().parent
    for name in ("transient_detector.hpp", "liquid.hpp", "processor.hpp", "track_indicators.hpp"):
        copyfile(source / name, destination / name)
    (destination / "wide.hpp").write_text('''#pragma once
#include <opxy/q31.hpp>
namespace shaper {
using int32_t = opxy::i32;
using uint32_t = opxy::u32;
using int64_t = opxy::i64;
using uint64_t = __UINT64_TYPE__;
using opxy::q31::wide;
}
''')
    (destination / "build_config.hpp").write_text("#pragma once\nnamespace ott { constexpr bool shaper_standalone = false; }\n")
    send = args.master_fx / "ottsend"
    (destination / "ott_dsp.hpp").write_text(track_ott_dsp((send / "ott_dsp.hpp").read_text()))
    copyfile(send / "ott_tables.hpp", destination / "ott_tables.hpp")
    for path, content in updated.items():
        path.write_text(content)


if __name__ == "__main__":
    main()
