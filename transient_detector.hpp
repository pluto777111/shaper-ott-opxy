#pragma once

#include "wide.hpp"

namespace shaper {

// Prototype for linked stereo Q31 audio at 44.1 kHz. The mask returned by
// push() applies to the input from two frames earlier. Both channels use the
// same mask, so a one-sided transient does not pull the stereo image sideways.
class TransientDetector {
public:
    static constexpr unsigned delay = 2;
    static constexpr int unity = 32768;

    int push(int32_t left, int32_t right) {
        const unsigned novelty = max(channels_[0].push(left), channels_[1].push(right));
        const unsigned attack = max(previous_novelty_, novelty / 2);
        previous_novelty_ = novelty;
        return static_cast<int>(attack);
    }

    void reset() { *this = {}; }

private:
    template<class T> static T max(T a, T b) { return a > b ? a : b; }

    struct Channel {
        unsigned push(int32_t next) {
            const auto amplitude = static_cast<uint32_t>(current < 0 ? -int64_t{current} : current);
            const auto energy = wide(current, current) - wide(previous, next);
            const auto positive_energy = energy > 0 ? static_cast<uint32_t>(energy >> 31) : 0;
            const auto bend = int64_t{current} * 2 - previous - next;
            const auto curvature = current ? static_cast<uint32_t>((bend < 0 ? -bend : bend) >> 1) : 0;
            amplitude_peak = decay(amplitude_peak);
            energy_peak = decay(energy_peak);
            curvature_peak = decay(curvature_peak);
            const unsigned onset = max(max(strength(amplitude, amplitude_peak + (amplitude_peak >> 1)),
                strength(positive_energy, uint64_t{energy_peak} * 2 + (energy_peak >> 2))),
                strength(curvature, uint64_t{curvature_peak} + (curvature_peak >> 1)));
            amplitude_peak = max(amplitude_peak, amplitude);
            energy_peak = max(energy_peak, positive_energy);
            curvature_peak = max(curvature_peak, curvature);
            previous = current;
            current = next;
            return onset;
        }

        // A shift-based leaky maximum, about 23 ms at 44.1 kHz. Round the
        // decrement up so low-level samples cannot leave a stuck reference.
        static uint32_t decay(uint32_t value) {
            return value - (value >> 10) - ((value & 1023u) != 0);
        }

        static unsigned strength(uint32_t feature, uint64_t threshold) {
            if (feature <= threshold) return 0;
            // Approximate the normalized excess with shifts/comparisons. No
            // per-sample division, logarithms or transcendental functions.
            const uint32_t excess = feature - static_cast<uint32_t>(threshold);
            if (!threshold || excess >= feature - (feature >> 2)) return unity;
            if (excess >= feature >> 1) return unity * 3 / 4;
            if (excess >= feature >> 2) return unity / 2;
            return unity / 4;
        }

        int32_t previous = 0;
        int32_t current = 0;
        uint32_t amplitude_peak = 0;
        uint32_t energy_peak = 0;
        uint32_t curvature_peak = 0;
    };

    Channel channels_[2];
    unsigned previous_novelty_ = 0;
};

} // namespace shaper
