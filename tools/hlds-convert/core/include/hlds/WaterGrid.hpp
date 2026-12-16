#pragma once

// A liquid surface cut for water that ripples (shared/HlWaterGx.hpp): its
// faces cut on the game's grid of 64 units, built as any surface is, and each
// corner given the two angles its texture moves by.
//
// The cuts are at whole multiples of 64 on each axis (in the model's own
// space, for a brush's), so neighbouring faces -- of one surface or of two --
// are cut at the same places and meet; a point of a cut is worked out from
// its edge's two ends taken in one order, whichever face it is worked out for,
// so that both faces have it exactly alike.

#include <cstdint>
#include <vector>

#include "hlds/FaceBuilder.hpp"
#include "hlds/LevelWriter.hpp"
#include "hlds/MeshOptimize.hpp"
#include "hlds/TextureSize.hpp"

namespace hlds
{
    /// `faces` cut on a grid of `cell` units: each piece within one cell,
    /// with the face's key, normal and sources, its points' positions,
    /// texture coordinates and colours worked out along the face's edges.
    /// Pieces with no area are left out.
    std::vector<MeshFace> cutOnGrid(const std::vector<const MeshFace *> &faces, double cell);

    using WaterSurface = CookedLevel::WaterRun;

    /// The run that draws `faces` rippling, at the texture's `cooked` size
    /// (its coordinates 64 to the texture, as the level's own liquids are):
    /// false if it cannot be (a corner that would move past what a
    /// TEXCOORD holds, a run too long), `out` then left as it was.
    bool buildWaterSurface(const std::vector<const MeshFace *> &faces, TextureSize cooked, WaterSurface &out);

    /// A corner's angle for texture coordinate `c` (source texels): c / 8
    /// radians, in turns of 65536.
    std::uint16_t waterPhase(double c);
} // namespace hlds
