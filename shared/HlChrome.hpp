#pragma once

// Chrome on models, as the game draws it (HlModel.hpp's kModelBatchChrome).
//
// The game gives each vertex of a chrome texture its coordinates afresh every
// frame, from its normal and where its bone is from the eye: for each bone,
// the way from the eye to the bone, `ahead`; "up" is ahead crossed with the
// view's right, "right" is ahead crossed with that up, both made unit and
// turned into the bone's own space; then across = (n . right + 1) / 2 of the
// texture's width, down = (n . up + 1) / 2 of its height. The picture slides
// over the model as it turns against the eye.
//
// On the console the geometry engine does it: with the texture's coordinates
// made from normals, each NORMAL command gives S' = S + n . (m0 m4 m8) and
// T' = T + n . (m1 m5 m9), m the texture matrix, S and T the last TEXCOORD
// (the normal 1.9, the matrix Q12, so the sum shifted down by 21 is in 16ths
// of a texel). So the TEXCOORD is the picture's middle in the skin, and the
// texture matrix for a bone holds right and up, in its space, times half the
// picture's size. The texture's coordinates never leave the picture (n is a
// unit), so it needs no repeating: it is in the model's skin like the rest.
//
// std-only: the converter's tests run the same arithmetic.

#include <cstdint>

#include "HlSoftRoot.hpp"

namespace hldata
{
    /// `v` made one long, Q12: multiplies only (no divide, no root unit).
    /// A zero vector stays zero.
    inline void chromeUnit(const std::int32_t *v, std::int32_t *out)
    {
        const std::uint64_t squared = static_cast<std::uint64_t>(static_cast<std::int64_t>(v[0]) * v[0]) +
                                      static_cast<std::uint64_t>(static_cast<std::int64_t>(v[1]) * v[1]) +
                                      static_cast<std::uint64_t>(static_cast<std::int64_t>(v[2]) * v[2]);
        if (squared == 0)
        {
            out[0] = out[1] = out[2] = 0;
            return;
        }
        // squared = top 2^(32 - c), top in [1/4, 1) of a word; y = 2^30 /
        // sqrt(top / 2^32): 1 / |v| = y 2^(c/2 - 62).
        const int c = __builtin_clzll(squared) & ~1;
        const auto top = static_cast<std::uint32_t>((squared << c) >> 32);
        const std::int64_t y = softroot::detail::inverseRoot(top, 2);
        const int shift = 50 - c / 2;
        for (int a = 0; a < 3; ++a)
            out[a] = static_cast<std::int32_t>((v[a] * y) >> shift);
    }

    /// One bone's texture matrix, as MTX_LOAD_4x3 takes it (its rows m0-m2,
    /// m4-m6, m8-m10, m12-m14). `axes`: the bone's axis i in view space at
    /// [i * 3], Q12 unit long. `at`: the bone's origin in view space (the
    /// eye at 0, x right, y up, z back), at any scale. `halfS` and `halfT`:
    /// half the picture's size in the skin, 16ths of a texel. `onItsSide`:
    /// the picture lies on its side in the skin (its across goes down).
    inline void chromeMatrix(const std::int32_t *axes, const std::int32_t *at, int halfS, int halfT, bool onItsSide,
                             std::int32_t *out)
    {
        std::int32_t ahead[3];
        chromeUnit(at, ahead);
        // up = ahead x (1, 0, 0); right = ahead x up (unit already: the two
        // are square to each other and each one long).
        const std::int32_t across[3] = {0, ahead[2], -ahead[1]};
        std::int32_t up[3];
        chromeUnit(across, up);
        const std::int32_t right[3] = {
            static_cast<std::int32_t>((static_cast<std::int64_t>(ahead[1]) * up[2] -
                                       static_cast<std::int64_t>(ahead[2]) * up[1]) >> 12),
            static_cast<std::int32_t>((static_cast<std::int64_t>(ahead[2]) * up[0] -
                                       static_cast<std::int64_t>(ahead[0]) * up[2]) >> 12),
            static_cast<std::int32_t>((static_cast<std::int64_t>(ahead[0]) * up[1] -
                                       static_cast<std::int64_t>(ahead[1]) * up[0]) >> 12)};
        for (int i = 0; i < 3; ++i)
        {
            // Each in the bone's space: its axis i against them.
            const std::int32_t *axis = axes + i * 3;
            const auto inBone = [&](const std::int32_t *w)
            {
                return static_cast<std::int32_t>((static_cast<std::int64_t>(axis[0]) * w[0] +
                                                  static_cast<std::int64_t>(axis[1]) * w[1] +
                                                  static_cast<std::int64_t>(axis[2]) * w[2]) >> 12);
            };
            const std::int32_t r = inBone(right), u = inBone(up);
            out[i * 3 + 0] = (onItsSide ? u : r) * halfS;
            out[i * 3 + 1] = (onItsSide ? r : u) * halfT;
            out[i * 3 + 2] = 0;
        }
        out[9] = out[10] = out[11] = 0;
    }
} // namespace hldata
