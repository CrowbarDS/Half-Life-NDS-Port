#include "global_header.hpp"

#include "render/AimMarks.hpp"

#include <cstring>

#include "net/NetGame.hpp"
#include "render/Camera.hpp"
#include "render/GlowLayer.hpp"
#include "render/HudDraw.hpp"

namespace hlrt
{
    AimMarks aimMarks;

    static_assert(AimMarks::kFirstSprite == GlowLayer::kFirstSprite + GlowLayer::kSprites);

    namespace
    {
        /// As GlowLayer has it: how many sixteenths in front of the eye a
        /// pixel is camera.hudPixel sixteenths across.
        constexpr int kDepth = 3058;
        /// The least a mark is, across and down, how far it stands off what
        /// it is round, and how near the screen's edges it comes.
        constexpr int kLeast = 18, kOff = 3, kEdge = 2;
    } // namespace

    HL_SMALL void AimMarks::place(const Game::MarkBox &box, int first, int tile, int bank)
    {
        int left = 1 << 20, right = -(1 << 20), top = 1 << 20, bottom = -(1 << 20);
        bool ahead = false;
        // Its eight corners on the screen (from the eye, in sixteenths).
        for (int corner = 0; corner < 8; ++corner)
        {
            std::int32_t d[3];
            for (int a = 0; a < 3; ++a)
                d[a] = (((corner >> a) & 1 ? box.maxs[a] : box.mins[a]) - camera.pos[a]) >> 8;
            std::int32_t depth = (d[0] * camera.forward[0] + d[1] * camera.forward[1] + d[2] * camera.forward[2]) >> 12;
            const std::int32_t across = (d[0] * camera.right[0] + d[1] * camera.right[1] + d[2] * camera.right[2]) >> 12;
            const std::int32_t up = (d[0] * camera.up[0] + d[1] * camera.up[1] + d[2] * camera.up[2]) >> 12;
            ahead = ahead || depth > 0;
            // (One beside the eye or behind it: as far to that side as one just
            // in front would be.)
            depth = depth < 32 ? 32 : depth;
            const int x = 128 + across * kDepth / (camera.hudPixelX * depth), y = 96 - up * kDepth / (camera.hudPixel * depth);
            left = x < left ? x : left;
            right = x > right ? x : right;
            top = y < top ? y : top;
            bottom = y > bottom ? y : bottom;
        }
        if (!ahead || right < 0 || left > 255 || bottom < 0 || top > 191)
            return;
        const auto fit = [](int &low, int &high, int size)
        {
            low -= kOff;
            high += kOff;
            if (high - low < kLeast)
            {
                low = (low + high - kLeast) / 2;
                high = low + kLeast;
            }
            low = low < kEdge ? kEdge : (low > size - kEdge - kLeast ? size - kEdge - kLeast : low);
            high = high > size - kEdge ? size - kEdge : (high < low + kLeast ? low + kLeast : high);
        };
        fit(left, right, 256);
        fit(top, bottom, 192);
        for (int n = 0; n < 4; ++n)
        {
            const int x = n & 1 ? right - 8 : left, y = n & 2 ? bottom - 8 : top;
            std::uint16_t *s = shadow_[first + n];
            s[0] = static_cast<std::uint16_t>((y & 0xFF) | 0x0400);
            s[1] = static_cast<std::uint16_t>((x & 0x1FF) | (n & 1 ? 1 << 12 : 0) | (n & 2 ? 1 << 13 : 0));
            s[2] = static_cast<std::uint16_t>(tile | ATTR2_PRIORITY(1) | (bank << 12));
        }
        made_ = static_cast<std::uint8_t>(made_ | (first == 0 ? 1 : 2));
    }

    void AimMarks::choose()
    {
        made_ = 0;
        if (!hudDraw.spritesLive())
            return;
#if HLDS_WITH(OPFOR)
        // (Their corners' place on the sheet is Capture the Flag's there.)
        if (netGame.playing() && netGame.match().rules.ctf())
            return;
#endif
        if (game.useBox.on)
            place(game.useBox, 0, HudDraw::kUseTile, HudDraw::kUseBank);
#ifndef HLDS_CHILD
        if (game.lockBox.on)
            place(game.lockBox, 4, HudDraw::kLockTile, HudDraw::kLockBank);
#endif
    }

    void AimMarks::publish(bool shown)
    {
        const int state = enterCriticalSection();
        shows_ = shown ? made_ : 0;
        std::memcpy(shown_, shadow_, sizeof(shown_));
        leaveCriticalSection(state);
        // (Shown once, as the glows are.)
        made_ = 0;
    }

    void AimMarks::onVblank()
    {
        auto *oam = reinterpret_cast<volatile std::uint16_t *>(0x07000000) + kFirstSprite * 4;
        for (int k = 0; k < kSprites; ++k, oam += 4)
        {
            if (!(shows_ & (k < 4 ? 1 : 2)))
            {
                oam[0] = 0x0200;
                continue;
            }
            oam[0] = shown_[k][0];
            oam[1] = shown_[k][1];
            oam[2] = shown_[k][2];
        }
    }
} // namespace hlrt
