#pragma once

// A room of the game's (HlRoomPresets.hpp) as the DSi's DSP has it, for the
// room effects' Enhanced: the numbers its reverb and echo run on
// (shared/dsp/hl_dsp_proto.h's HL_DSP_ROOM_*), worked out here and written
// into it.
//
// They are the ARM7's own rooms' (HlRoomDsp.hpp: roomLines), at 23802 Hz,
// half the rate the DSi's speakers are fed at, near the game's own 22050:
// the DSP works out what the ARM7 would at that rate (RoomDspFine), and the
// ARM7 does the rest (the water, the sound itself
// made louder, the left side late). Four times as loud at the end: the DSi
// gives the DSP a quarter of its speakers and the ordinary sound three
// (DspAudio), which the ARM7 makes up.
//
// std-only: the host tests run it.

#include <cstdint>

#include "HlRoomDsp.hpp"
#include "HlRoomPresets.hpp"

extern "C"
{
#include "dsp/hl_dsp_proto.h"
}

namespace hldata
{
    inline constexpr int kDspRoomRate = 23802; ///< the DSP's reverb's rate: 47605 / 2

    inline void dspRoomBlock(int room, std::uint16_t out[HL_DSP_ROOM_WORDS])
    {
        room = room < 0 || room >= kRoomCount ? 0 : room;
        const RoomLines lines = roomLines(room, kDspRoomRate, HL_DSP_RVB1_WORDS, HL_DSP_DLY_WORDS);
        auto word = [](int v) { return static_cast<std::uint16_t>(v); };
        out[HL_DSP_ROOM_RVB_LEN1] = word(lines.rvbLen1);
        out[HL_DSP_ROOM_RVB_LEN2] = word(lines.rvbLen2);
        out[HL_DSP_ROOM_RVB_FB] = word(lines.rvbFb);
        out[HL_DSP_ROOM_RVB_NEW] = word(lines.rvbLow ? roomReverbNewQ8(kDspRoomRate) : 256);
        out[HL_DSP_ROOM_DLY_LEN] = word(lines.dlyLen);
        out[HL_DSP_ROOM_DLY_FB] = word(lines.dlyFb);
        out[HL_DSP_ROOM_DLY_LOW] = word(lines.dlyLow ? 1 : 0);
        out[HL_DSP_ROOM_ZERO] = word(lines.zeroQ8);
        static_assert(HL_DSP_RVB2_WORDS * 100 >= HL_DSP_RVB1_WORDS * 71, "the second reverb line holds 0.71 of the first");
        out[HL_DSP_ROOM_LEFT_LEN] = word(roomSamples(kRoomPresets[room].leftMs, kDspRoomRate, HL_DSP_LEFT_WORDS - 1));
    }
} // namespace hldata
