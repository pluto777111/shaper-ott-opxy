#pragma once

#include "transient_detector.hpp"

namespace shaper {

// Liquid: Shaper's third mode. It turns a track into gliding, bubbly,
// watery whistles, after the FL Studio "liquid" chain, at a fraction of its cost.
//
//   input -> 3 narrow resonators whose pitch drifts and arcs -> mix
//                     |                                        ^
//                     +-> one wobbling delay with a 4-stage ---+
//                         allpass smear in its feedback loop
//
// Shaper's transient detector starts a new pitch arc on each hit, taking the
// three resonators in turn, so every hit becomes a "bloop". The delay's
// moving time bends the pitch of each repeat, which turns the arcs into the
// dense curved wash. Everything is fixed point and deterministic.
//
// Per sample this costs the detector plus about 30 multiplies. The delay
// lives in one engine shared by all tracks, so Liquid runs on one track at a
// time: the first track that plays through Liquid holds it until its tail
// dies away. Another Liquid track passes its sound through dry meanwhile.
struct LiquidControls {
    // All 0..126, as stored in Settings.
    unsigned tone, resonance, feedback, size, rate, depth, bloop, spread, mix;
    unsigned scale, key, snap;  // scale 0 = off; key 0 = C; snap 0 free .. 126 hard steps
    int32_t output_gain;  // Q16, Shaper's Output control
    bool delta;  // Monitor: Delta hears the wet signal alone
};

class LiquidEngine {
public:
    static constexpr unsigned voices = 3;
    static constexpr unsigned delay_length = 16384;  // 371 ms of 16-bit mono

    // The engine is plain data, zeroed at startup like any static buffer (no
    // constructor runs), and sets up its LFO phases on first use.
    const void* owner() const { return owner_; }
    bool claim(const void* who) {
        if (owner_ && owner_ != who) return false;
        owner_ = who;
        return true;
    }
    void release(const void* who) {
        if (owner_ != who) return;
        clear();
        owner_ = nullptr;
    }

    // stereo: interleaved Q31, frames long. onset_frames: per frame, the
    // detector's onset strength (0..32768) for that frame.
    // Returns true while the effect is still producing sound.
    bool process(int32_t* stereo, unsigned frames, const int* onsets, const LiquidControls& c) {
        if (!initialised_) {
            clear();
            lfo_[0] = 0;
            lfo_[1] = 0x55555555u;
            lfo_[2] = 0xaaaaaaaau;
            wobble_ = 0x40000000u;
            smear_lfo_ = 0x20000000u;
            initialised_ = true;
        }
        bool silent = true;
        for (unsigned i = 0; i < 2 * frames; ++i) silent = silent && stereo[i] == 0;

        // ---- block-rate control ----
        // Rate: 0.08 .. 5 Hz. Every LFO is a fixed multiple of it.
        const int32_t rate_octave = static_cast<int32_t>(c.rate) * (6 << 16) / 126;
        const uint32_t lfo_step = static_cast<uint32_t>(exp2_scale(7791, rate_octave)) * frames;  // 0.08 Hz
        lfo_[0] += lfo_step;
        lfo_[1] += lfo_step + (lfo_step >> 2) + (lfo_step >> 3);       // x1.375
        lfo_[2] += lfo_step + (lfo_step >> 1) + (lfo_step >> 2);       // x1.75
        wobble_ += lfo_step - (lfo_step >> 2) - (lfo_step >> 4);       // x0.69
        smear_lfo_ += lfo_step + (lfo_step >> 2) + (lfo_step >> 4);    // x1.31
        // Arcs last 0.9 s at the slowest rate and 0.15 s at the fastest.
        const uint32_t arc_step = static_cast<uint32_t>(exp2_scale(108230, mul16(rate_octave, 28086))) * frames;

        const int32_t depth = static_cast<int32_t>(c.depth) * 8521760;       // Q30, 0..~1.0
        const int32_t bloop = static_cast<int32_t>(c.bloop) * (3 << 16) / 126; // octaves, Q16, 0..3
        const int32_t tone_octave = static_cast<int32_t>(c.tone) * (4 << 16) / 126;
        const int32_t q = 322122547 - static_cast<int32_t>(c.resonance) * 2300875;  // Q30, 0.30 .. 0.03
        const int32_t feedback = static_cast<int32_t>(c.feedback) * 7243548;        // Q30, 0 .. 0.85
        const int32_t spread = static_cast<int32_t>(c.spread) * 8521760;            // Q30, 0 .. 1

        // Start pitch arcs for hits seen in the last block.
        for (unsigned f = 0; f < frames; ++f) {
            if (holdoff_) { --holdoff_; continue; }
            if (onsets[f] >= 16384) {
                auto& v = voice_[next_voice_];
                v.arc = 0;
                v.arcing = true;
                v.velocity = onsets[f];
                next_voice_ = next_voice_ + 1 == voices ? 0 : next_voice_ + 1;
                holdoff_ = 2646;  // 60 ms
            }
        }

        int32_t f_target[voices], df[voices];
        for (unsigned i = 0; i < voices; ++i) {
            auto& v = voice_[i];
            int32_t octave = tone_octave + static_cast<int32_t>(i) * 58982;  // +0.9 octave per voice
            octave += mul30(mul30(sine(lfo_[i] + i * 0x5a000000u), depth), 1 << 15);  // +-0.5 octave drift
            if (v.arcing) {
                const uint32_t p = v.arc >> 16;  // 0..65535
                const int32_t shape = static_cast<int32_t>(wide(4 * p, 65536 - p) >> 16);  // 0..65536
                int32_t lift = mul16(mul16(shape, bloop), v.velocity * 2);
                octave += (i & 1) ? -lift : lift;
                const uint32_t next = v.arc + arc_step;
                if (next < v.arc) v.arcing = false; else v.arc = next;
            }
            octave = quantize(octave, c);
            if (octave < -(1 << 16)) octave = -(1 << 16);
            if (octave > 344064) octave = 344064;  // 5.25 octaves above C3: about 5 kHz
            // Octave 0 is C3 (130.81 Hz). w = 2*pi*fc/44100 in Q30 (65.41 Hz one
            // octave down, so the exponent stays positive). The Chamberlin
            // filter tunes exactly with f = 2 sin(w/2) = w - w^3/24 (to 0.1 cent here).
            const int32_t w = exp2_scale(10006019, octave + (1 << 16));
            f_target[i] = w - mul30(mul30(w, w), w) / 24;
            if (!started_) v.f = f_target[i];
            df[i] = (f_target[i] - v.f) / static_cast<int32_t>(frames);
        }

        // Delay times in Q8 samples. Size: 10 .. 117 ms. Wobble +-25 % of it.
        const int32_t base = 441 + static_cast<int32_t>(c.size) * 4725 / 126;
        const int32_t wob = mul30(sine(wobble_), mul30(depth, 268435456));  // +-0.25
        const int32_t left_target = (base + mul30(base, wob)) << 8;
        const int32_t right_target = left_target + (mul30(left_target, mul30(spread, 322122547)));  // up to +30 %
        if (!started_) { delay_left_ = left_target; delay_right_ = right_target; }
        const int32_t step_left = (left_target - delay_left_) / static_cast<int32_t>(frames);
        const int32_t step_right = (right_target - delay_right_) / static_cast<int32_t>(frames);
        const int32_t smear = 590558003 + mul30(sine(smear_lfo_), 268435456);  // 0.55 +- 0.25

        const int32_t mix = static_cast<int32_t>(c.mix) * 65536 / 126;
        const int32_t dry_gain = c.delta ? 0 : 65536 - mix;
        const int32_t wet_gain = mul16(mix, c.output_gain);
        const int32_t cross = 1073741824 - spread;  // how much each side hears the other voice
        started_ = true;

        int32_t peak = 0;
        for (unsigned frame = 0; frame < frames; ++frame) {
            const int32_t dry_left = stereo[2 * frame], dry_right = stereo[2 * frame + 1];
            const int32_t x = (dry_left >> 7) + (dry_right >> 7);  // mono, 6 bits of resonator headroom

            int32_t y[voices];
            for (unsigned i = 0; i < voices; ++i) {
                auto& v = voice_[i];
                v.f += df[i];
                v.low += mul30(v.f, v.band);
                const int32_t high = x - v.low - mul30(q, v.band);
                v.band += mul30(v.f, high);
                y[i] = mul30(q, v.band);  // unity gain at the peak
            }
            const int32_t sum = y[0] + y[1] + y[2];
            const int32_t left_voices = y[0] + (y[2] >> 1) + mul30(y[1], cross);
            const int32_t right_voices = y[1] + (y[2] >> 1) + mul30(y[0], cross);

            delay_left_ += step_left;
            delay_right_ += step_right;
            const int32_t tap_left = read(delay_left_);
            const int32_t tap_right = read(delay_right_);
            int32_t loop = sum + mul30(feedback, (tap_left >> 1) + (tap_right >> 1));
            for (auto& stage : smear_) {
                const int32_t out = mul30(smear, loop - stage.y) + stage.x;
                stage.x = loop;
                stage.y = out;
                loop = out;
            }
            // Round toward zero: the loop then always loses a little energy
            // and cannot settle into a quiet limit cycle.
            const int32_t clipped = soft_clip(loop);
            int32_t stored = clipped >= 0 ? clipped >> 11 : -((-clipped) >> 11);
            if (stored > 32767) stored = 32767;
            if (stored < -32767) stored = -32767;
            delay_[write_ & (delay_length - 1)] = static_cast<short>(stored);
            ++write_;

            // Wet is at 2^25 = full scale here. Bring it to Q31 with 8x (+18 dB)
            // of make-up, since the narrow resonators keep only a sliver of the input.
            const int32_t wet_left = (left_voices >> 1) + tap_left;
            const int32_t wet_right = (right_voices >> 1) + tap_right;
            const int32_t wet_peak = larger(wet_left < 0 ? -wet_left : wet_left, wet_right < 0 ? -wet_right : wet_right);
            if (wet_peak > peak) peak = wet_peak;
            stereo[2 * frame] = knee(wide(dry_left, dry_gain) / 65536 + wide(wet_left, wet_gain) / 128);
            stereo[2 * frame + 1] = knee(wide(dry_right, dry_gain) / 65536 + wide(wet_right, wet_gain) / 128);
        }

        // Once the input is silent, a tail below about -84 dBFS is gated off:
        // fixed-point rounding in a resonant loop can otherwise hum forever.
        if (silent && peak < 512) {
            if (++quiet_blocks_ >= 8) {
                clear();
                for (unsigned i = 0; i < 2 * frames; ++i) stereo[i] = 0;
                return false;
            }
        } else {
            quiet_blocks_ = 0;
        }
        return true;
    }

private:
    struct Voice {
        int32_t low, band, f, velocity;
        uint32_t arc;
        bool arcing;
    };
    struct Stage { int32_t x, y; };

    void clear() {
        for (auto& v : voice_) v = Voice();
        for (auto& s : smear_) s = Stage();
        for (auto& d : delay_) d = 0;
        delay_left_ = delay_right_ = 0;
        started_ = false;
        quiet_blocks_ = 0;
        holdoff_ = 0;
        next_voice_ = 0;
    }

    int32_t read(int32_t delay_q8) const {
        const uint32_t whole = static_cast<uint32_t>(delay_q8) >> 8;
        const int32_t fraction = delay_q8 & 255;
        const int32_t a = delay_[(write_ - whole) & (delay_length - 1)];
        const int32_t b = delay_[(write_ - whole - 1) & (delay_length - 1)];
        return ((a * (256 - fraction) + b * fraction) << 3);  // back to the 2^25 scale (x 2^11 / 2^8)
    }

    // Pull a pitch (octaves above C, Q16) toward the nearest note of the scale.
    static int32_t quantize(int32_t octave, const LiquidControls& c) {
        static constexpr unsigned short scales[] = {
            0,       // Off
            0x0ab5,  // Major: 0 2 4 5 7 9 11
            0x05ad,  // Minor: 0 2 3 5 7 8 10
            0x0295,  // Major pentatonic: 0 2 4 7 9
            0x04a9,  // Minor pentatonic: 0 3 5 7 10
            0x06ad,  // Dorian: 0 2 3 5 7 9 10
            0x0fff,  // Chromatic
        };
        if (!c.scale || c.scale >= sizeof scales / sizeof scales[0] || !c.snap) return octave;
        const unsigned mask = scales[c.scale];
        const int32_t semitones = octave * 12;  // Q16
        const int32_t nearest = (semitones + 32768) >> 16;
        const int32_t from_key = nearest - static_cast<int32_t>(c.key);
        int32_t degree = from_key % 12;
        if (degree < 0) degree += 12;
        // Search outward from the nearest semitone, preferring the closer side.
        const bool above = semitones - (nearest << 16) > 0;
        int32_t offset = 0;
        for (int32_t distance = 0; distance < 12; ++distance) {
            const int32_t first = above ? distance : -distance, second = -first;
            if (mask & (1u << ((degree + first + 12) % 12))) { offset = first; break; }
            if (mask & (1u << ((degree + second + 12) % 12))) { offset = second; break; }
        }
        const int32_t target = (nearest + offset) << 16;
        const int32_t pulled = semitones + static_cast<int32_t>(wide(target - semitones, static_cast<int32_t>(c.snap) * 520) >> 16);
        return pulled / 12;  // 126 * 520 = 65520: full snap lands within 0.0001 semitone
    }

    static int32_t mul30(int32_t a, int32_t b) {
        return static_cast<int32_t>((wide(a, b) + (1 << 29)) >> 30);
    }
    static int32_t mul16(int32_t a, int32_t b) { return static_cast<int32_t>(wide(a, b) >> 16); }
    static int32_t larger(int32_t a, int32_t b) { return a > b ? a : b; }
    // Untouched below -2.5 dBFS (so Mix at 0 is the exact dry signal there),
    // then a quadratic knee that reaches full scale smoothly instead of clipping.
    static int32_t knee(int64_t v) {
        constexpr int64_t start = int64_t{3} << 29, span = int64_t{1} << 29, top = 2147483647;
        const bool negative = v < 0;
        const int64_t m = negative ? -v : v;
        if (m <= start) return static_cast<int32_t>(v);
        const int64_t u = m - start;
        const int64_t y = u >= 2 * span ? top :
            start + u - (wide(static_cast<int32_t>(u), static_cast<int32_t>(u)) >> 31);
        const int64_t bounded = y > top ? top : y;
        return static_cast<int32_t>(negative ? -bounded : bounded);
    }

    // Parabolic sine, Q30, max error about 2 %.
    static int32_t sine(uint32_t phase) {
        int32_t t = static_cast<int32_t>((phase + 0x40000000u) >> 1) - 0x40000000;
        if (t < 0) t = -t;
        t = (0x20000000 - t) << 1;  // triangle -1..1
        const int32_t t3 = mul30(mul30(t, t), t);
        return mul30(t, 1610612736) - (t3 >> 1);
    }

    // base * 2^(octave / 65536), octave from -1 to 7.
    static int32_t exp2_scale(int32_t base, int32_t octave) {
        static constexpr int32_t table[17] = {  // 2^(i/16), Q29
            536870912, 560640218, 585461881, 611382493, 638450709, 666717336,
            696235435, 727060411, 759250125, 792865000, 827968133, 864625414,
            902905651, 942880699, 984625594, 1028218694, 1073741824};
        const int32_t whole = octave >> 16;
        const uint32_t fraction = static_cast<uint32_t>(octave) & 0xffffu;
        const uint32_t index = fraction >> 12;
        const int32_t low = table[index];
        const int32_t step = static_cast<int32_t>(wide(table[index + 1] - low, fraction & 0xfff) >> 12);
        const int32_t scaled = static_cast<int32_t>(wide(base, low + step) >> 29);
        return whole >= 0 ? scaled << whole : scaled >> -whole;
    }

    // Cubic soft clip to +-2^26 with unity slope at zero.
    static int32_t soft_clip(int32_t x) {
        constexpr int32_t limit = 1 << 26, knee = 3 << 25;
        if (x >= knee) return limit;
        if (x <= -knee) return -limit;
        const int32_t x2 = static_cast<int32_t>(wide(x, x) >> 26);
        const int32_t x3 = static_cast<int32_t>(wide(x2, x) >> 26);
        return x - static_cast<int32_t>(wide(x3, 318145725) >> 31);  // 4/27
    }

    // No member initialisers: the engine must stay trivially constructible.
    const void* owner_;
    Voice voice_[voices];
    Stage smear_[4];
    uint32_t lfo_[voices];
    uint32_t wobble_, smear_lfo_;
    int32_t delay_left_, delay_right_;
    uint32_t write_, holdoff_, quiet_blocks_;
    unsigned next_voice_;
    bool started_, initialised_;
    short delay_[delay_length];
};

// One engine for the whole device (about 33 KB), so Liquid is one track at a
// time. A template's static member gives one shared, zero-initialised
// definition from a header in C++11 (the SDK builds with -std=gnu++11).
template <class Unused = void> struct LiquidHolder { static LiquidEngine engine; };
template <class Unused> LiquidEngine LiquidHolder<Unused>::engine;
inline LiquidEngine& liquid_engine() { return LiquidHolder<>::engine; }

} // namespace shaper
