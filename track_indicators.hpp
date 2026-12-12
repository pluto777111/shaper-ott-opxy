#pragma once

#include <opxy/draw.hpp>

namespace shaper {

constexpr opxy::u32 track_indicators = 8;

template <class Frame>
void draw_track_indicators(Frame& frame, opxy::u32 first, opxy::u32 enabled_tracks, bool show) {
    for (opxy::u32 track = 0; track < track_indicators; ++track) {
        const auto x = (376 + 12 * static_cast<opxy::i32>(track)) * 1024;
        constexpr auto y = 22 * 1024;
        const auto outline = first + 2 * track;
        const bool enabled = show && (enabled_tracks & (1u << track));
        opxy::draw::place(frame, outline, x, y, show ? 1024 : 1, 0, opxy::draw::keep);
        opxy::draw::place(frame, outline + 1, x, y, enabled ? 1024 : 1, 0, opxy::draw::keep);
    }
}

} // namespace shaper
