#pragma once

// What is seen for a moment in a fight: an alien slave's bolt, spit and
// grenades in the air, a houndeye's blast, an explosion.
//
// Plain shapes in flat colour, facing the camera -- a handful of polygons a
// frame, with no textures (the game's own sprites are not converted). The
// things themselves are the game's (ActorWorld::effects and ::shots, kept
// by shared/HlMonsters.hpp); this only draws them.

#include "HlGameBuild.hpp"
#include <cstdint>

#include "HlActors.hpp"
#include "HlFixed.hpp"

namespace hldata
{
    struct NetMatch;
}

namespace hlrt
{
    class EffectDraw
    {
    public:
        /// List what there is to draw this pass, farthest first, and add
        /// what it will cost. Call once the parts of the map in view are
        /// known, before the world is chosen.
        void gather(int &polygons, int &vertices);
        /// How many things are in the list (the glows the models asked for
        /// since gather() among them). Then each is drawn by its place,
        /// under the polygon ID given; and end() when all are. drawItem
        /// says how many of the IDs after it it took as well (they are
        /// handed out in a round: kIdSeeThroughFirst..).
        int begin();
        std::int32_t distance(int n) const { return items_[n].distance; }
        int drawItem(int n, int id);
        /// Leaves the modelview as the camera's, no texture bound and the
        /// level's polygon format.
        void end();

        /// The marks on the walls in view (ActorWorld::decals): each a flat
        /// picture in its wall's plane, drawn only where the wall's own
        /// depth is. After everything solid, before what is see-through.
        /// Returns how many it drew.
        int drawDecals();
        /// The most marks drawn in a pass (half of it on a DS).
        static constexpr int kDecalPolygons = 48;
        /// Let go of the marks' shapes (made once each, as they are first
        /// seen): the map they were made in is gone.
        void forgetMarks();

        /// A match's sprays (HlNetGame.hpp): each player's made into a
        /// picture of its own, in its colour -- once the map is loaded, and
        /// let go with it -- and drawn on its wall as the marks are, after
        /// them. Returns how many it drew.
        void loadSprays(const hldata::NetMatch &match);
        void dropSprays();
        int drawSprays();
        /// The small things that are solid (cans, casings, the pieces of
        /// what is not glass), in as few runs as there are textures among
        /// them. With the marks. Returns how many triangles it drew.
        int drawSolid();
        /// Add what the marks and the solid small things may cost this
        /// pass: what there is of them, and nothing when there are none.
        void reserve(int &polygons, int &vertices) const;

        /// A glow to be drawn with this frame's effects: at `at`, `alpha`
        /// solid (1..31), `half` units across either way. For whoever draws
        /// something that glows somewhere only it knows (a turret's eye).
        void glow(const hldata::fx *at, int alpha, std::uint16_t colour, int half);

    private:
        struct Glow
        {
            hldata::fx at[3];
            std::uint16_t colour;
            std::uint8_t alpha, half;
        };
        static constexpr int kMaxGlows = 40; ///< (the nihilanth's spheres are twenty of them)
        Glow glows_[kMaxGlows];
        int glowCount_ = 0;

        static constexpr int kMaxItems = 96;
        enum : std::uint8_t { kRecord, kShot, kEffect, kGlow, kMine };
        struct Item
        {
            std::int32_t distance;
            std::uint16_t index;
            std::uint8_t type;
        };
        Item items_[kMaxItems];
        int count_ = 0;
        static constexpr int kMaxSprays = 8; ///< (kNetPlayers)
        void *sprayMaterials_[kMaxSprays] = {};
        void *sprayPalettes_[kMaxSprays] = {};
        std::uint32_t sprayMade_[kMaxSprays] = {}; ///< the hash of the spray in each
        int refused_ = 0; ///< this pass: what was in view and found the list full
        int lateGlows_ = 0; ///< this pass: begin()'s glows from the models

    public:
        /// What this pass had in view and could not take (the list was full).
        int refused() const { return refused_; }
        /// The marks this pass had in view and did not draw (no room).
        int marksCut() const { return marksCut_; }
        /// This pass's see-through things (each its own polygon ID), and of
        /// those the glows models asked for once it was costed.
        int items() const { return count_; }
        int lateGlows() const { return lateGlows_; }
        /// Beam pieces drawn this pass with an end within 6 units of the eye
        /// (a profiling build's count; 0 otherwise).
        int nearPieces() const;

    private:
        void drawRecord(int index);
        void drawShot(int index);
        void drawEffect(int index);
        void drawGlow(int index);
        void drawMine(int index);
        /// Opposing Force's live wires in view (LogicKind::Wire): each
        /// segment a three-sided tube in its model's skin, drawn if `draw`.
        /// Returns the triangles. A DSi's only (TWL code; not the child's).
#if HLDS_WITH(OPFOR)
        int wires(bool draw) const;
        /// Opposing Force's in flight (kShotFirstOpFor on): a shock roach's
        /// bolt, a spore. A DSi's only (TWL code).
        void opforShot(const hldata::Projectile &shot);
#endif
        bool pieceSeen(const hldata::Piece &piece) const;
        void pieceCorners(const hldata::Piece &piece);

        /// The marks drawn the pass before (a bit each, by their place):
        /// those keep the room they had, a little more of it than one new.
        std::uint64_t decalShown_ = 0;
        /// How far the marks have given way to a frame short of room for its
        /// enemies (0..8 eighths of a quarter): a step a pass, not at once.
        int decalYield_ = 0;
        int marksCut_ = 0;
        /// The marks' room set aside this pass (reserve): no more are drawn.
        mutable int reservedMarks_ = 0;
    };

    /// Which way a mark lies on its wall, as the engine lays a decal: along
    /// the wall's texture's s (Q12, unit, in `u`), its rows the other way
    /// (`mirror`) where the texture's t runs against the picture's down.
    /// `leaf`: the leaf in front of a mark on the world. False if no surface
    /// of the wall is found. (MarkAxis.cpp.)
    bool markTextureAxis(const hldata::Decal &decal, int leaf, hldata::fx *u, bool &mirror);

    extern EffectDraw effectDraw;
} // namespace hlrt
