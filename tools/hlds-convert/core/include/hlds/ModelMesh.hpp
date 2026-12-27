#pragma once

// A model's meshes, made fewer and made into strips: with meshoptimizer
// (thirdparty/meshoptimizer).
//
// FEWER TRIANGLES, at several levels of detail. A sub-model's strips and
// fans are taken apart into triangles over "wedges" -- one for each distinct
// (place with the model standing, bone, texture, texel) -- and simplified
// with the texture coordinates and normals weighed in the error beside the
// shape. The simplifier only ever keeps vertices the model has: every one
// that is left is on its own bone, at its own place, with its own texel, so
// each vertex moves as it did and no seam of the texture opens. Which
// triangles a bone carries does change: a corner taken onto a neighbour on
// another bone is a triangle that now bends there. That is seen most at the
// mouth, where the lips touch as the model stands, so a lip could go onto
// the face for nothing; with a mouth, how far each vertex moves as it opens
// is weighed too. Each level is made from the one before, and says how far it
// is from the model as it was, in the game's units (with the mouth shut and
// open): that is what the console picks a level by (ModelDraw).
//
// FEWER VERTICES SENT. The DS has no index buffers: a vertex costs each time
// it is sent, so a triangle in a long strip costs one and a loose one three.
// Every model's meshes -- thinned or not -- are made into strips afresh, more
// than one way, and whichever way sends the fewest vertices is kept.

#include <array>
#include <vector>

#include "hlds/MdlFile.hpp"

namespace hlds
{
    struct MeshTriangle
    {
        MdlCorner c[3];
        int mesh = 0;
    };

    /// A sub-model's strips and fans as triangles (those with no area left
    /// out).
    std::vector<MeshTriangle> meshTriangles(const MdlSubModel &model);

    /// How many vertices the console is sent for it: a strip's corners; three
    /// for each triangle of a fan, which the hardware has not got.
    int sentVertices(const MdlSubModel &model);

    /// What the simplifier is told about a sub-model besides its shape.
    struct MeshInput
    {
        const MdlSubModel *model = nullptr;
        /// Where each vertex is with the model standing (model space).
        const std::vector<std::array<double, 3>> *rest = nullptr;
        /// Each normal, likewise turned to model space.
        std::vector<std::array<double, 3>> normals;
        /// For each mesh: one over its texture's width and height (0: none).
        std::vector<std::array<double, 2>> texel;
        /// Where each vertex is with the mouth open as far as it goes, or
        /// null: the model has no mouth (mdlMouthOpen).
        const std::vector<std::array<double, 3>> *opened = nullptr;
    };

    /// ... for `model` of `mdl`, with every bone's matrix as the model
    /// stands (mdlBoneMatrices). `rest` is filled, and must outlive the
    /// input.
    MeshInput meshInput(const MdlFile &mdl, const MdlSubModel &model,
                        const std::vector<std::array<double, 12>> &standing,
                        std::vector<std::array<double, 3>> &rest);
    /// ... and with its mouth open (`open`, mdlMouthOpen's): `opened` is
    /// filled, and must outlive the input too.
    MeshInput meshInput(const MdlFile &mdl, const MdlSubModel &model,
                        const std::vector<std::array<double, 12>> &standing,
                        std::vector<std::array<double, 3>> &rest,
                        const std::vector<std::array<double, 12>> &open,
                        std::vector<std::array<double, 3>> &opened);

    struct MeshLevel
    {
        MdlSubModel model; ///< the same vertices and normals; new strips
        int triangles = 0;
        /// How far it is from the sub-model as it was: the distance, in
        /// units, that all but three in a hundred of the model's own
        /// vertices are within of this level's surface (with the model
        /// standing). With a mouth, the larger of that and the same with the
        /// mouth open.
        double error = 0;
        /// How far, with the mouth open, the farthest vertex of the mouth
        /// (meshMouth) is from this level's surface: 0 with no mouth.
        double mouthError = 0;
    };

    /// One level for each of `targets` (triangles, falling), each made from
    /// the one before. A target at or over what there is gives the mesh as
    /// it is (in new strips); one that cannot be reached gives as near as
    /// could be got. `stray`: how far, in units, a triangle may be taken from
    /// where it was, at most (0: as far as the target needs).
    std::vector<MeshLevel> meshLevels(const MeshInput &input, const std::vector<int> &targets, double stray = 0);

    /// The same for a sub-model with coarser versions made by hand (`own`: it,
    /// then those, falling): each level from the version of the fewest
    /// triangles that has enough. A hand keeps what a thinning of the finest
    /// loses -- a collar, a badge, an arm. How far off a level is is said of
    /// own[0].
    std::vector<MeshLevel> meshLevels(const std::vector<MeshInput> &own, const std::vector<int> &targets);

    /// The same for what is made of many loose pieces (a wheelchair's tubes
    /// and wheels), which stop short of a target and lose their round ones
    /// first: each level thinned no further than its own stray, then its
    /// smallest pieces left out, whole, until it is within the target. Its
    /// error is that of the pieces it keeps.
    struct PieceLevel
    {
        int triangles = 0;
        double stray = 0;
    };
    std::vector<MeshLevel> meshPieceLevels(const MeshInput &input, const std::vector<PieceLevel> &levels);

    /// `model` with the same triangles, corner for corner, in whichever
    /// strips send the fewest vertices (its own, if nothing does better).
    MdlSubModel restripped(const MdlSubModel &model);

    /// How much of each of three views (along x, y and z) the triangles
    /// cover, with the model standing: for telling how much of a model's
    /// outline a thinning has cost.
    void meshCoverage(const std::vector<MeshTriangle> &triangles, const std::vector<std::array<double, 3>> &rest,
                      float out[3]);

    /// That distance, for any thinning of `source`.
    double meshError(const std::vector<MeshTriangle> &source, const std::vector<MeshTriangle> &thin,
                     const std::vector<std::array<double, 3>> &rest);
    /// ... or for one made of other vertices (`thinRest`).
    double meshError(const std::vector<MeshTriangle> &source, const std::vector<std::array<double, 3>> &rest,
                     const std::vector<MeshTriangle> &thin, const std::vector<std::array<double, 3>> &thinRest);

    /// What the mouth is, of a sub-model with one: the vertices that move as
    /// it opens (`moving`), and those and every vertex sharing a triangle
    /// with one (`band`), the mouth and what is round it.
    struct MeshMouth
    {
        std::vector<char> moving;
        std::vector<char> band;
    };
    MeshMouth meshMouth(const std::vector<MeshTriangle> &source, const std::vector<std::array<double, 3>> &rest,
                        const std::vector<std::array<double, 3>> &opened);

    /// How a thinning has kept the mouth.
    struct MouthKept
    {
        /// The farthest the band's vertices are from the thinning's surface,
        /// with the mouth open (units).
        double error = 0;
        /// Triangles with corners both on what moves and on what does not,
        /// in the thinning and in `source`: one more is a lip or a chin
        /// held to the face when the mouth opens.
        int torn = 0, tornBefore = 0;
        /// The area, standing, of triangles all on what moves: the jaw.
        double jawArea = 0, jawAreaBefore = 0;
    };
    MouthKept meshMouthKept(const std::vector<MeshTriangle> &source, const std::vector<MeshTriangle> &thin,
                            const std::vector<std::array<double, 3>> &rest,
                            const std::vector<std::array<double, 3>> &opened);
} // namespace hlds
