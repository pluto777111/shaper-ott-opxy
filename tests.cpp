#include "ott_filter/firmware_runtime.hpp"
#include "ott_filter/shaper/track_indicators.hpp"

#include <cassert>
#include <cstring>
#include <iostream>

namespace {
using S = shaper::Settings;
using ott::InputResult;
constexpr unsigned words = 2 * opxy::block_frames;
constexpr int impulse = 0x10000000;

void track_control() {
    ott::DeviceControls controller;
    assert(controller.load({}));
    controller.select(0, ott::Page::envelope);
    assert(controller.module(2, false) == InputResult::page_changed);
    ott::Panel panel{};
    assert(controller.panel(panel) && panel.mode && !std::strcmp(panel.mode, "SHAPER BANDS"));
    assert(panel.enabled_tracks == 0);
    assert(controller.click(0, true) == InputResult::handled);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.mode, "SHAPER SETTINGS"));
    assert(controller.click(3, false) == InputResult::settings_changed);
    assert(controller.panel(panel) && panel.enabled_tracks == 1);
    assert(controller.turn(1, false, -1, 0) == InputResult::settings_changed);
    assert(controller.turn(3, false, 1, 0) == InputResult::settings_changed);
    assert(controller.project().track[0].shaper_settings.value[S::Bands] == 0);
    assert(controller.click(2, false) == InputResult::page_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.mode, "SHAPER BAND GAIN"));
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(!controller.panel(panel));
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.mode, "SHAPER FULL BAND"));
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.click(3, false) == InputResult::settings_changed);
    assert(!controller.project().track[0].enabled);
    if (!ott::shaper_standalone) {
        assert(controller.click(0, false) == InputResult::settings_changed);
        assert(!controller.project().track[0].shaper_settings.selected);
        assert(controller.click(0, false) == InputResult::page_changed); // OTT's Level Match alternate
        assert(controller.click(3, false) == InputResult::settings_changed);
        assert(controller.click(3, false) == InputResult::settings_changed);
        assert(controller.module(2, false) == InputResult::page_changed);
        assert(controller.panel(panel) && panel.options);
        assert(controller.click(0, false) == InputResult::settings_changed);
    }
    assert(controller.project().track[0].shaper_settings.selected);
    assert(controller.project().track[0].shaper_settings.value[S::Monitor] == 1);
    assert(!controller.project().track[1].enabled);

    for (unsigned track : {1, 3, 4, 7}) {
        controller.select(track, ott::Page::envelope);
        assert(controller.module(2, false) == InputResult::page_changed);
        assert(controller.module(2, false) == InputResult::page_changed);
        assert(controller.click(3, false) == InputResult::settings_changed);
    }
    assert(controller.panel(panel) && panel.enabled_tracks == 0x9a && panel.enabled_count == 4);
    controller.select(2, ott::Page::envelope);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.click(3, false) == InputResult::insert_limit);
    assert(controller.panel(panel) && panel.enabled_tracks == 0x9a);
}

void band_and_setup_rows() {
    ott::DeviceControls controller;
    assert(controller.load({}));
    controller.select(0, ott::Page::envelope);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.click(3, false) == InputResult::settings_changed);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.module(2, false) == InputResult::page_changed);
    ott::Panel panel{};
    const char* const labels[] = {"Punch", "Attack", "Body", "Sustain"};
    for (unsigned band = 0; band < 4; ++band) {
        assert(controller.click(band, false) == InputResult::page_changed);
        assert(controller.panel(panel) && panel.shaper_bands && panel.shaper_band == band && panel.enabled);
        for (unsigned control = 0; control < 4; ++control) {
            assert(!std::strcmp(panel.encoders[control].label, labels[control]));
            assert(controller.turn(control, false, 1, 0) == InputResult::settings_changed);
            assert(controller.project().track[0].shaper_settings.value[S::FirstBand + band * 5 + control] == 66);
        }
    }
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.primary[0].label, "Mode: Punch"));
    assert(!std::strcmp(panel.secondary[0].label, "Attack 1.44ms"));
    assert(!std::strcmp(panel.encoders[0].label, "Mode: Punch") && !panel.options);
    assert(controller.click(1, false) == InputResult::page_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.encoders[0].label, "Attack 1.44ms") && panel.alternate[3]);
    assert(controller.turn(0, false, 1, 0) == InputResult::settings_changed);
    assert(controller.panel(panel) && !std::strcmp(panel.encoders[0].label, "Attack 2.89ms"));
    for (const char* title : {"SHAPER CROSSOVERS", "SHAPER BAND GAIN", "SHAPER BAND STATE", "SHAPER SETTINGS"}) {
        assert(controller.click(2, false) == InputResult::page_changed);
        assert(controller.panel(panel) && !std::strcmp(panel.mode, title));
    }
    assert(controller.click(3, false) == InputResult::settings_changed);
    assert(controller.panel(panel) && !panel.enabled);
    assert(controller.module(2, false) == InputResult::page_changed);
    assert(!controller.panel(panel));
}

void fast_mix_matches_stage_mix() {
    for (const bool shape : {false, true})
        for (const bool multiband : {false, true})
            for (const unsigned monitor : {0u, 1u}) {
                shaper::Processor fast, reference;
                S settings{};
                settings.value[S::Mode] = shape;
                settings.value[S::Bands] = multiband;
                settings.value[S::Monitor] = monitor;
                settings.value[S::Mix] = 113;
                settings.value[S::Output] = 68;
                for (unsigned band = 0; band < 4; ++band) {
                    const auto base = S::FirstBand + 5 * band;
                    settings.value[base + S::Punch] = 77 - 7 * band;
                    settings.value[base + S::Attack] = 76 - band * 5;
                    settings.value[base + S::Body] = 59 + band * 5;
                    settings.value[base + S::Sustain] = 63 - band * 3;
                    settings.value[base + S::Gain] = 58 + band * 4;
                }
                unsigned prng = 4825;
                for (unsigned block = 0; block < 128; ++block) {
                    opxy::i32 a[words], b[words], attack[words];
                    for (unsigned index = 0; index < words; ++index) {
                        prng = prng * 1664525u + 1013904223u;
                        a[index] = b[index] = (static_cast<opxy::i32>(prng >> 16) - 32768) * 8192;
                    }
                    fast.process(a, opxy::block_frames, settings);
                    reference.process(b, opxy::block_frames, settings, attack);
                    for (unsigned index = 0; index < words; ++index) {
                        const auto error = opxy::i64{a[index]} - b[index];
                        assert(error > -16384 && error < 16384);
                    }
                }
            }
}

void monitor_matches_explicit_stages() {
    for (unsigned configuration = 0; configuration < 4; ++configuration) {
        shaper::Processor monitor, reference;
        S settings{};
        settings.value[S::Bands] = configuration != 0;
        if (configuration == 2) settings.value[S::Solo] = 2;
        if (configuration == 3) {
            settings.value[S::BandState + 1] = 1; // Mute.
            settings.value[S::BandState + 2] = 2; // Bypass.
        }
        settings.value[S::FirstBand + S::Punch] = 87;
        unsigned random = 1977;
        for (unsigned block = 0; block < 80; ++block) {
            settings.value[S::Monitor] = block < 64 ? 2 + (block / 4) % 4 : 0;
            opxy::i32 a[words], b[words], attack[words];
            for (unsigned index = 0; index < words; ++index) {
                random = random * 1664525u + 1013904223u;
                const auto sample = static_cast<opxy::i32>(random >> 16) - 32768;
                a[index] = b[index] = sample * 65536;
            }
            monitor.process(a, opxy::block_frames, settings);
            // A stage-output buffer selects the original explicit implementation.
            reference.process(b, opxy::block_frames, settings, settings.value[S::Monitor] ? attack : nullptr);
            assert(!std::memcmp(a, b, sizeof a));
        }
    }
}

void silent_crossover_tails_settle() {
    for (const unsigned monitor : {0u, 1u, 2u, 3u, 4u, 5u}) {
        for (const unsigned solo : {0u, 1u, 2u, 3u, 4u}) {
            ott::TrackSettings settings[ott::TrackInserts::track_count]{};
            auto& track = settings[0];
            track.enabled = true;
            track.shaper_settings.value[S::Monitor] = monitor;
            track.shaper_settings.value[S::Solo] = solo;
            track.shaper_settings.value[S::FirstBand + S::Punch] = 93;
            ott::TrackInserts inserts;
            assert(inserts.configure(settings));
            opxy::i32 signal[words] = {-1073741824, 536870912};
            assert(inserts.process(0, signal, 1) == 1);
            assert(inserts.needs_tail(0));
            for (unsigned block = 0; block < 256 && inserts.needs_tail(0); ++block) {
                opxy::i32 silence[words] = {};
                inserts.process(0, silence, 0);
            }
            assert(!inserts.needs_tail(0));
        }
    }
}

void indicator_geometry() {
    opxy::draw::Frame<0, 0, 16, 0, 1> frame{};
    for (unsigned mask = 0; mask < 256; ++mask) {
        shaper::draw_track_indicators(frame, 0, mask, true);
        assert(opxy::draw::valid(frame));
        for (unsigned track = 0; track < 8; ++track) {
            assert(frame.nodes[2 * track].scale == 1024);
            assert(frame.nodes[2 * track + 1].scale == ((mask & (1u << track)) ? 1024 : 1));
        }
    }
    shaper::draw_track_indicators(frame, 0, 255, false);
    assert(opxy::draw::valid(frame));
    for (const auto& node : frame.nodes) assert(node.scale == 1);
}

// Rewrite a current project as the 9-word Shaper layout of versions 12 and 13.
unsigned to_legacy_shaper_words(const ott::Byte* current, ott::Byte* older) {
    unsigned at = ott::legacy_project_bytes;
    std::memcpy(older, current, at);
    for (unsigned track = 0; track < ott::TrackInserts::track_count; ++track) {
        const auto* words = current + ott::legacy_project_bytes + 4 * track * ott::shaper_words;
        std::memcpy(older + at, words, 4 * S::legacy_words);
        at += 4 * S::legacy_words;
    }
    return at;
}

void persistence_and_audio() {
    ott::ProjectSettings project{};
    project.track[1].shaper_settings.selected = false;
    project.track[0].shaper_settings.selected = true;
    project.track[0].shaper_settings.value[S::Mode] = 1;
    project.track[0].shaper_settings.value[S::FirstBand + S::Attack] = 100;
    project.track[0].shaper_settings.value[S::Bands] = 0;
    project.track[0].enabled = true;
    ott::Byte bytes[ott::project_bytes] = {};
    assert(ott::encode_project(project, bytes) == sizeof bytes);
    ott::ProjectSettings restored{};
    assert(ott::decode_project(bytes, sizeof bytes, restored));
    assert(restored.track[0].enabled && restored.track[0].shaper_settings.selected);
    assert(restored.track[1].shaper_settings.selected == ott::shaper_standalone);
    assert(restored.track[0].shaper_settings.value[S::FirstBand + S::Attack] == 100);
    auto legacy = bytes[0];
    bytes[0] = 11;
    assert(ott::decode_project(bytes, ott::legacy_project_bytes, restored));
    assert(restored.track[0].enabled == !ott::shaper_standalone);
    assert(restored.track[0].shaper_settings.selected == ott::shaper_standalone);
    assert(restored.track[1].shaper_settings.selected);
    // Versions 12 and 13 stored 9 Shaper words per track instead of 11.
    ott::Byte older[ott::project_bytes] = {};
    const unsigned older_bytes = to_legacy_shaper_words(bytes, older);
    older[0] = 12;
    assert(ott::decode_project(older, older_bytes, restored));
    assert(restored.track[1].shaper_settings.selected);
    older[0] = 13;
    assert(ott::decode_project(older, older_bytes, restored));
    assert(restored.track[0].shaper_settings.value[S::FirstBand + S::Attack] == 100);
    assert(restored.track[0].shaper_settings.value[S::Reserved] == S{}.value[S::Reserved]);
    assert(!ott::decode_project(older, sizeof bytes, restored));
    bytes[0] = legacy;
    assert(!ott::decode_project(bytes, sizeof bytes - 1, restored));

    ott::AudioInsert audio;
    auto publish = [&](unsigned selection, unsigned sequence) {
        ott::publish(project, selection, false, sequence,
            [&](unsigned id, opxy::i32 value) { assert(audio.receive(id, value)); });
    };
    publish(0, 1);
    audio.start_track(0);
    opxy::i32 input[words] = {impulse, -impulse};
    audio.process(0, input, 1);
    assert(input[0] == 0 && input[2] == 0);
    assert(input[4] > impulse && input[5] < -impulse);

    project.track[0].enabled = false;
    publish(1, 2);
    audio.start_track(0);
    opxy::i32 dry[words] = {impulse, -impulse};
    audio.process(0, dry, 1);
    assert(dry[0] == impulse && dry[1] == -impulse && dry[4] == 0);
    if (!ott::shaper_standalone) {
        project.track[0].shaper_settings.selected = false;
        publish(1, 3);
        audio.start_track(0);
        audio.process(0, dry, 1);
        assert(dry[0] == impulse && dry[1] == -impulse && dry[4] == 0);
    }
}

void stage_reconstruction() {
    for (const bool multiband : {false, true}) {
        shaper::Processor processor;
        S settings{};
        settings.value[S::Bands] = multiband;
        settings.value[S::Monitor] = 1;
        opxy::i32 dry[words] = {impulse + 3, -impulse + 1};
        for (unsigned i = 2; i < words; ++i) dry[i] = 17 * static_cast<int>(i) * (i & 1 ? -1 : 1);
        opxy::i32 audio[words], attack[words], body[words], sustain[words];
        std::memcpy(audio, dry, sizeof dry);
        processor.process(audio, opxy::block_frames, settings, attack, body, sustain);
        for (unsigned i = 0; i < words; ++i) {
            assert(audio[i] == 0);
            assert(attack[i] + body[i] + sustain[i] == (i >= 4 ? dry[i - 4] : 0));
        }
    }
    S settings{};
    settings.value[S::Mode] = 1;
    for (unsigned band = 0; band < 4; ++band) {
        settings.value[S::FirstBand + band * 5 + S::Attack] = 126;
        settings.value[S::BandState + band] = 2;
    }
    shaper::Processor bypassed;
    opxy::i32 sample[words] = {impulse, -impulse};
    bypassed.process(sample, opxy::block_frames, settings);
    assert(sample[4] == impulse && sample[5] == -impulse);
    for (unsigned band = 0; band < 4; ++band) settings.value[S::BandState + band] = 1;
    shaper::Processor muted;
    opxy::i32 silence[words] = {impulse, -impulse};
    muted.process(silence, opxy::block_frames, settings);
    for (const auto value : silence) assert(value == 0);
}

struct Noise {
    unsigned state = 12345;
    opxy::i32 next() { state = state * 1664525u + 1013904223u; return static_cast<opxy::i32>(state); }
};

// Liquid was removed. Shape is the last mode, and a project saved with a
// track in Liquid (Mode 2) still loads, opening that track in Shape.
void liquid_removed() {
    ott::DeviceControls controller;
    assert(controller.load({}));
    controller.select(0, ott::Page::envelope);
    assert(controller.module(2, false) == InputResult::page_changed);  // Bands
    assert(controller.module(2, false) == InputResult::page_changed);  // Settings
    ott::Panel panel{};
    assert(controller.turn(0, false, 1, 0) == InputResult::settings_changed);
    assert(controller.turn(0, false, 1, 0) == InputResult::handled);
    assert(controller.project().track[0].shaper_settings.value[S::Mode] == S::ShapeMode);
    assert(controller.panel(panel) && !std::strcmp(panel.mode, "SHAPER SETTINGS"));
    assert(!std::strcmp(panel.encoders[0].label, "Mode: Shape"));

    ott::ProjectSettings project{};
    auto& saved = project.track[2].shaper_settings;
    saved.value[S::FirstBand + S::Attack] = 100;
    saved.value[S::Reserved] = 126;      // an old Liquid control at its maximum
    saved.value[S::Reserved + 7] = 72;   // the old Liquid scale
    project.track[2].enabled = true;
    ott::Byte bytes[ott::project_bytes] = {};
    assert(ott::encode_project(project, bytes) == sizeof bytes && bytes[0] == 14);
    const unsigned mode_byte = ott::legacy_project_bytes + 4 * ott::shaper_words * 2;
    assert((bytes[mode_byte] & 127) == S::PunchMode);
    bytes[mode_byte] = static_cast<ott::Byte>((bytes[mode_byte] & ~127) | 2);
    ott::ProjectSettings restored{};
    assert(ott::decode_project(bytes, sizeof bytes, restored));
    const auto& loaded = restored.track[2].shaper_settings;
    assert(loaded.value[S::Mode] == S::ShapeMode);
    for (unsigned i = 1; i < S::Count; ++i) assert(loaded.value[i] == saved.value[i]);
    // Values above any mode are still rejected.
    bytes[mode_byte] = static_cast<ott::Byte>((bytes[mode_byte] & ~127) | 3);
    assert(!ott::decode_project(bytes, sizeof bytes, restored));
}

void track_ott_audio() {
    for (const auto mode : {ott::Mix, ott::Pad, ott::Drum}) {
        for (const auto focus : {ott::Stereo, ott::Mono, ott::Mid, ott::Side}) {
            for (const bool match : {false, true}) {
                ott::TrackInserts inserts;
                ott::TrackSettings config[ott::TrackInserts::track_count]{};
                config[0].enabled = true;
                config[0].shaper_settings.selected = false;
                config[0].controls.character = mode;
                config[0].controls.focus = focus;
                config[0].controls.level_match = match ? opxy::q31::maximum : 0;
                assert(inserts.configure(config));
                Noise noise;
                bool changed = false;
                for (unsigned n = 0; n < 16; ++n) {
                    opxy::i32 block[words], dry[words];
                    for (unsigned i = 0; i < words; ++i) block[i] = dry[i] = noise.next() >> 4;
                    assert(inserts.process(0, block, 1) == 1);
                    changed |= std::memcmp(block, dry, sizeof block) != 0;
                    for (unsigned i = 0; i < words; ++i) {
                        constexpr auto limit = ottsend_ott::Processor::track_ceiling * 64;
                        assert(block[i] >= -limit && block[i] <= limit);
                        if (focus == ott::Mono) assert(block[i] == block[i ^ 1]);
                    }
                }
                assert(changed);
                for (unsigned n = 0; n < 129 && inserts.needs_tail(0); ++n) {
                    opxy::i32 block[words]{};
                    inserts.process(0, block, 0);
                }
                assert(!inserts.needs_tail(0));
                config[0].enabled = false;
                assert(inserts.configure(config));
                opxy::i32 dry[words] = {impulse, -impulse};
                assert(inserts.process(0, dry, 1) == 1);
                assert(dry[0] == impulse && dry[1] == -impulse);
            }
        }
    }
}
}

int main() {
    track_control();
    band_and_setup_rows();
    fast_mix_matches_stage_mix();
    monitor_matches_explicit_stages();
    silent_crossover_tails_settle();
    indicator_geometry();
    persistence_and_audio();
    stage_reconstruction();
    liquid_removed();
    track_ott_audio();
    std::cout << "Passed Shaper, Track OTT, controls, bypass, settings migration, stage reconstruction and Liquid removal.\n";
}
