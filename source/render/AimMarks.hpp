#pragma once

// The brackets round what USE would take, and what is round whom Lock-On
// holds (Game::useBox and lockBox: HlAimMarks.hpp says which), as sprites of
// the top screen's 2D engine over the 3D picture: four corners each, one
// little picture of the display's sheet (HudDraw) turned four ways. They
// cost the 3D engine nothing.

#include <cstdint>

#include "game/Game.hpp"

namespace hlrt
{
    class AimMarks
    {
    public:
        /// Before a pass is drawn, once the camera is where it will be:
        /// where each is on the screen.
        void choose();
        /// From HudDraw::draw() and clear(), once the pass is over: what
        /// choose() made, for the vertical blank to show with the rest of
        /// the frame. (`shown` false: none.)
        void publish(bool shown);
        /// From the vertical blank: the sprites.
        void onVblank();

#ifdef HLDS_CHILD
        static constexpr int kSprites = 4; ///< (USE's alone: no Lock-On there)
#else
        static constexpr int kSprites = 8;
#endif
        static constexpr int kFirstSprite = 62; ///< after the glows' (GlowLayer: 54 + 8)

    private:
        void place(const Game::MarkBox &box, int first, int tile, int bank);

        std::uint16_t shadow_[kSprites][3] = {};
        std::uint16_t shown_[kSprites][3] = {};
        std::uint8_t made_ = 0;  ///< which four choose() made: 1 USE's, 2 Lock-On's
        std::uint8_t shows_ = 0; ///< ... and which the vertical blank shows
    };

    extern AimMarks aimMarks;
} // namespace hlrt
