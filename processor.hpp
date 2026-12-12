#pragma once

#include "transient_detector.hpp"
#include "liquid.hpp"

namespace shaper {

struct Settings {
    enum Parameter {
        Mode, Bands, Mix, Monitor, AttackLength, BodyLength, Match, Output,
        LowCrossover, MidCrossover, HighCrossover, Solo,
        FirstBand, BandState = FirstBand + 4 * 5,
        // Liquid mode (Mode 2). Appended so earlier projects keep their layout.
        LiquidTone = BandState + 4, LiquidResonance, LiquidFeedback, LiquidSize,
        LiquidRate, LiquidDepth, LiquidBloop, LiquidScale,
        Count
    };
    static constexpr unsigned Punch = 0, Attack = 1, Body = 2, Sustain = 3, Gain = 4;
    static constexpr unsigned PunchMode = 0, ShapeMode = 1, LiquidMode = 2;
    static constexpr unsigned legacy_words = 9;  // project versions 12 and 13
    // Scale holds Off, then 6 scales x 12 keys: (value - 1) / 12 is the scale
    // (Major, Minor, Major Pent, Minor Pent, Dorian, Chromatic), % 12 the key from C.
    static constexpr unsigned liquid_scales = 6;
    static_assert(Count % 4 == 0 && Count / 4 <= 11, "Shaper settings must fit the 11 message slots");

    static constexpr unsigned words = Count / 4;
    unsigned char value[Count] = {
        0, 1, 126, 0, 2, 4, 1, 63, 63, 63, 63, 0,
        63, 63, 63, 63, 63, 63, 63, 63, 63, 63,
        63, 63, 63, 63, 63, 63, 63, 63, 63, 63,
        0, 0, 0, 0,
        63, 90, 60, 50, 50, 80, 80, 0
    };
    bool selected = true;

    uint32_t pack(unsigned word) const {
        uint32_t result = word == 0 && selected ? 1u << 28 : 0;
        for (unsigned byte = 0; byte < 4; ++byte)
            result |= uint32_t{value[word * 4 + byte]} << (byte * 7);
        return result;
    }

    bool unpack(unsigned word, uint32_t packed) {
        if (packed >> (word == 0 ? 29 : 28)) return false;
        for (unsigned byte = 0; byte < 4; ++byte) {
            const auto item = (packed >> (byte * 7)) & 127u;
            const unsigned parameter = word * 4 + byte;
            if (item > maximum(parameter)) return false;
            value[parameter] = static_cast<unsigned char>(item);
        }
        if (!word) selected = (packed & (1u << 28)) != 0;
        return true;
    }

    static unsigned maximum(unsigned parameter) {
        if (parameter >= BandState && parameter < LiquidTone) return 2;
        switch (parameter) {
        case Mode: return 2;
        case LiquidScale: return liquid_scales * 12;
        case Bands: case Match: return 1;
        case Monitor: return 5;
        case AttackLength: case BodyLength: return 6;
        case Solo: return 4;
        default: return 126;
        }
    }
};

class Processor {
public:
    void reset() {
        liquid_engine().release(this);
        *this = {};
    }

    // Each optional stereo stage stream is aligned with the processed output.
    // The three unity-gain stages reconstruct the input delayed by two frames.
    void process(int32_t* stereo, unsigned frames, const Settings& settings,
                 int32_t* attack = nullptr, int32_t* body = nullptr, int32_t* sustain = nullptr,
                 bool draining_tail = false) {
        const unsigned bands = settings.value[Settings::Bands] ? 4 : 1;
        const unsigned monitor = settings.value[Settings::Monitor];
        const unsigned solo = bands == 4 ? settings.value[Settings::Solo] : 0;
        const bool explicit_stages = monitor >= 2 || attack || body || sustain;
        const bool monitor_only = monitor >= 2 && !attack && !body && !sustain;
        const bool liquid = settings.value[Settings::Mode] == Settings::LiquidMode;
        if (liquid != last_liquid_) {
            reset();
            last_liquid_ = liquid;
        }
        if (liquid) {
            process_liquid(stereo, frames, settings);
            return;
        }
        const bool shape = settings.value[Settings::Mode] == Settings::ShapeMode;
        if (last_bands_ && bands != last_bands_) reset();
        last_bands_ = bands;
        const int32_t unit = 65536;
        const int32_t mix = settings.value[Settings::Mix] * unit / 126;
        const auto output_gain = gain(settings.value[Settings::Output] - 63);
        const unsigned attack_shift = 4 + settings.value[Settings::AttackLength];
        const unsigned body_shift = 7 + settings.value[Settings::BodyLength];
        // Coefficient endpoints span approximately 80–350 Hz, 400–2500 Hz and
        // 2800–9500 Hz. Adjacent low-pass results are subtracted to form bands.
        int32_t coefficient[] = {
            743 + settings.value[Settings::LowCrossover] * 2690 / 126,
            3630 + settings.value[Settings::MidCrossover] * 15980 / 126,
            21560 + settings.value[Settings::HighCrossover] * 26800 / 126
        };
        if (draining_tail && bands == 4) settle_silent_crossovers(stereo, frames, coefficient);
        int32_t gains[4][3];
        bool included[4] = {};
        bool complete = !solo;
        bool neutral = complete && output_gain == unit;
        for (unsigned band = 0; band < bands; ++band) {
            const auto* controls = settings.value + Settings::FirstBand + band * 5;
            const auto band_state = bands == 4 ? settings.value[Settings::BandState + band] : 0;
            included[band] = band_state != 1 && (!solo || solo == band + 1);
            complete = complete && included[band];
            if (monitor_only) continue;
            if (band_state == 2) {
                for (auto& stage : gains[band]) stage = unit;
            } else if (shape) {
                for (unsigned stage = 0; stage < 3; ++stage)
                    gains[band][stage] = gain(controls[Settings::Attack + stage] - 63);
            } else {
                const int punch = controls[Settings::Punch] - 63;
                gains[band][0] = gain(punch);
                gains[band][1] = gains[band][2] = settings.value[Settings::Match] ? gain(-punch / 3) : unit;
            }
            const auto trim = band_state == 2 ? unit : gain(controls[Settings::Gain] - 63);
            neutral = neutral && included[band] && trim == unit && gains[band][0] == unit &&
                gains[band][1] == unit && gains[band][2] == unit;
            const auto level = multiply(multiply(output_gain, trim), mix);
            for (unsigned stage = 0; stage < 3; ++stage)
                gains[band][stage] = multiply(gains[band][stage], level);
            if (!explicit_stages) {
                gains[band][0] -= gains[band][1];
                gains[band][1] -= gains[band][2];
            }
        }
        if (monitor_only)
            render<true, true, true>(stereo, frames, bands, monitor, 0, attack_shift, body_shift,
                coefficient, gains, included, complete, false, nullptr, nullptr, nullptr);
        else if (explicit_stages)
            render<true, true>(stereo, frames, bands, monitor, unit - mix, attack_shift, body_shift,
                coefficient, gains, included, complete, neutral, attack, body, sustain);
        else if (shape)
            render<false, true>(stereo, frames, bands, monitor, unit - mix, attack_shift, body_shift,
                coefficient, gains, included, complete, neutral, nullptr, nullptr, nullptr);
        else
            render<false, false>(stereo, frames, bands, monitor, unit - mix, attack_shift, body_shift,
                coefficient, gains, included, complete, neutral, nullptr, nullptr, nullptr);
    }

    bool holds_liquid() const { return liquid_engine().owner() == this; }

private:
    // Liquid runs on whichever Liquid track plays first and holds the shared
    // engine until its tail ends. Any other Liquid track passes through dry.
    void process_liquid(int32_t* stereo, unsigned frames, const Settings& settings) {
        bool silent = true;
        for (unsigned i = 0; i < 2 * frames; ++i) silent = silent && stereo[i] == 0;
        if (!holds_liquid() && (silent || !liquid_engine().claim(this))) return;
        const auto* v = settings.value;
        const unsigned scale = v[Settings::LiquidScale];
        const LiquidControls controls{
            v[Settings::LiquidTone], v[Settings::LiquidResonance], v[Settings::LiquidFeedback],
            v[Settings::LiquidSize], v[Settings::LiquidRate], v[Settings::LiquidDepth],
            v[Settings::LiquidBloop], 63, v[Settings::Mix],
            scale ? (scale - 1) / 12 + 1 : 0, scale ? (scale - 1) % 12 : 0, 126,
            gain(static_cast<int>(v[Settings::Output]) - 63), v[Settings::Monitor] == 1};
        constexpr unsigned chunk = 16;  // keeps the onset buffer small on the audio stack
        for (unsigned start = 0; start < frames; start += chunk) {
            const unsigned count = frames - start < chunk ? frames - start : chunk;
            int32_t* block = stereo + 2 * start;
            int onsets[chunk];
            auto& detector = band_[0].detector;
            for (unsigned f = 0; f < count; ++f)
                onsets[f] = detector.push(block[2 * f] >> 2, block[2 * f + 1] >> 2);
            if (!liquid_engine().process(block, count, onsets, controls)) {
                liquid_engine().release(this);
                detector.reset();
            }
        }
    }

    void settle_silent_crossovers(const int32_t* stereo, unsigned frames, const int32_t (&coefficient)[3]) {
        for (unsigned index = 0; index < 2 * frames; ++index)
            if (stereo[index]) return;
        // With a zero input, a negative low-pass state can stop just below
        // zero when its positive correction rounds down. Clear only those
        // stalled states so the track's exact-zero tail check can let it sleep.
        for (unsigned band = 0; band < 3; ++band)
            for (auto& low : crossover_[band])
                if (low < 0 && multiply(-low, coefficient[band]) == 0) low = 0;
    }

    template <bool ExplicitStages, bool Shape, bool MonitorOnly = false>
    void render(int32_t* stereo, unsigned frames, unsigned bands, unsigned monitor, int32_t dry_gain,
                unsigned attack_shift, unsigned body_shift, const int32_t (&coefficient)[3],
                const int32_t (&gains)[4][3], const bool (&included)[4], bool complete, bool neutral,
                int32_t* attack, int32_t* body, int32_t* sustain) {
        const bool complement = monitor >= 4;
        const bool needs_attack_mask = monitor != 4;
        const bool needs_body_mask = monitor == 3 || monitor == 4;
        for (unsigned frame = 0; frame < frames; ++frame) {
            const unsigned index = 2 * frame;
            int32_t input[2] = {stereo[index], stereo[index + 1]};
            int32_t dry[2];
            for (unsigned ch = 0; ch < 2; ++ch) {
                dry[ch] = input_delay_[ch][0];
                input_delay_[ch][0] = input_delay_[ch][1];
                input_delay_[ch][1] = input[ch];
            }
            if (!ExplicitStages && neutral) {
                stereo[index] = monitor ? 0 : dry[0];
                stereo[index + 1] = monitor ? 0 : dry[1];
                continue;
            }

            // Two bits of headroom keep the difference bands and the stage
            // arithmetic bounded even with a full-scale input.
            int32_t split[4][2] = {{input[0] >> 2, input[1] >> 2}};
            if (bands == 4) {
                for (unsigned ch = 0; ch < 2; ++ch) {
                    const auto source = split[0][ch];
                    int32_t previous = 0;
                    for (unsigned band = 0; band < 3; ++band) {
                        auto& low = crossover_[band][ch];
                        low += multiply(source - low, coefficient[band]);
                        split[band][ch] = low - previous;
                        previous = low;
                    }
                    split[3][ch] = source - previous;
                }
            }
            int64_t stages[3][2] = {};
            int64_t wet[2] = {};
            for (unsigned band = 0; band < bands; ++band) {
                auto& state = band_[band];
                const int32_t onset = state.detector.push(split[band][0], split[band][1]);
                state.attack = larger(fall(state.attack, attack_shift), onset);
                state.body = larger(fall(state.body, body_shift), state.attack);
                int32_t band_gain = 0;
                if (!ExplicitStages && included[band]) {
                    // Body's mask includes Attack. Fold the three complementary
                    // gains into one before applying it to the linked stereo pair.
                    auto change = wide(state.attack, gains[band][0]);
                    if (Shape) change += wide(state.body, gains[band][1]);
                    band_gain = gains[band][2] + static_cast<int32_t>((change + 16384) >> 15);
                }
                for (unsigned ch = 0; ch < 2; ++ch) {
                    const int32_t sample = state.delayed[ch][0];
                    state.delayed[ch][0] = state.delayed[ch][1];
                    state.delayed[ch][1] = split[band][ch];
                    if (!included[band]) continue;
                    if (MonitorOnly) {
                        // Body is the difference of two rounded products. The
                        // other monitors need only one mask. For Sustain and
                        // Remainder, subtract from the aligned dry input if all
                        // bands are present to preserve the split's rounding.
                        const auto first = needs_attack_mask ? static_cast<int32_t>(wide(sample, state.attack) >> 15) : 0;
                        const auto early = needs_body_mask ? static_cast<int32_t>(wide(sample, state.body) >> 15) : 0;
                        const auto stage = monitor == 3 ? early - first : first + early;
                        wet[ch] += complement && !complete ? sample - stage : stage;
                        continue;
                    }
                    if (!ExplicitStages) {
                        wet[ch] += wide(sample, band_gain) >> 16;
                        continue;
                    }
                    const auto first = static_cast<int32_t>(wide(sample, state.attack) >> 15);
                    const auto early = static_cast<int32_t>(wide(sample, state.body) >> 15);
                    const int32_t values[] = {first, early - first, sample - early};
                    for (unsigned stage = 0; stage < 3; ++stage) {
                        stages[stage][ch] += values[stage];
                        wet[ch] += wide(values[stage], gains[band][stage]) >> 16;
                    }
                }
            }
            for (unsigned ch = 0; ch < 2; ++ch) {
                if (MonitorOnly) {
                    const auto stage = wet[ch] * 4;
                    stereo[index + ch] = saturate(complement && complete ? dry[ch] - stage : stage);
                    continue;
                }
                const auto mixed = neutral ? dry[ch] : wet[ch] * 4 + multiply(dry[ch], dry_gain);
                if (!ExplicitStages) {
                    stereo[index + ch] = saturate(monitor == 1 ? mixed - dry[ch] : mixed);
                    continue;
                }
                if (attack) attack[index + ch] = saturate(stages[0][ch] * 4);
                if (body) body[index + ch] = saturate(stages[1][ch] * 4);
                const int64_t tail = complete ? dry[ch] - (stages[0][ch] + stages[1][ch]) * 4 : stages[2][ch] * 4;
                if (sustain) sustain[index + ch] = saturate(tail);
                if (monitor == 1) stereo[index + ch] = saturate(mixed - dry[ch]);
                else if (monitor == 2 || monitor == 3) stereo[index + ch] = saturate(stages[monitor - 2][ch] * 4);
                else if (monitor == 4) stereo[index + ch] = saturate(tail);
                else if (monitor == 5) stereo[index + ch] = saturate(stages[1][ch] * 4 + tail);
                else stereo[index + ch] = neutral ? dry[ch] : saturate(mixed);
            }
        }
    }

    static int32_t larger(int32_t a, int32_t b) { return a > b ? a : b; }
    static int32_t multiply(int32_t a, int32_t b) { return static_cast<int32_t>(wide(a, b) >> 16); }
    static int32_t fall(int32_t value, unsigned shift) {
        return value ? value - ((value + (1 << shift) - 1) >> shift) : 0;
    }
    static int32_t saturate(int64_t value) {
        return value > 2147483647 ? 2147483647 : value < -2147483648LL ? -2147483647 - 1 : static_cast<int32_t>(value);
    }
    static int32_t gain(int control) {
        // Q16, -24 to +24 dB. Set in the block setup, never in the sample loop.
        static const int32_t table[] = {
            4135, 4320, 4514, 4717, 4928, 5149, 5380, 5621, 5873, 6136, 6411, 6699,
            6999, 7313, 7641, 7984, 8341, 8715, 9106, 9514, 9941, 10387, 10852, 11339,
            11847, 12379, 12934, 13513, 14119, 14752, 15414, 16105, 16827, 17581, 18370, 19193,
            20054, 20953, 21892, 22874, 23899, 24971, 26090, 27260, 28482, 29759, 31094, 32488,
            33944, 35466, 37056, 38718, 40454, 42267, 44162, 46142, 48211, 50373, 52631, 54991,
            57456, 60032, 62724, 65536, 68474, 71544, 74752, 78103, 81605, 85264, 89087, 93081,
            97254, 101615, 106170, 110931, 115904, 121101, 126530, 132203, 138130, 144324, 150794, 157555,
            164619, 172000, 179711, 187769, 196187, 204983, 214173, 223776, 233809, 244292, 255244, 266688,
            278645, 291138, 304191, 317830, 332079, 346968, 362524, 378778, 395760, 413504, 432044, 451414,
            471653, 492800, 514894, 537979, 562100, 587301, 613633, 641145, 669890, 699925, 731306, 764094,
            798352, 834146, 871544, 910620, 951447, 994105, 1038676,
        };
        return table[control + 63];
    }

    struct Band {
        TransientDetector detector;
        int32_t delayed[2][2] = {};
        int32_t attack = 0;
        int32_t body = 0;
    };

    Band band_[4];
    int32_t crossover_[3][2] = {};
    int32_t input_delay_[2][2] = {};
    unsigned last_bands_ = 0;
    bool last_liquid_ = false;
};

} // namespace shaper
