#pragma once

// The cooked level as the converter holds it while building it, and the one
// function that turns it into the bytes of a .hlm file (shared/HlLevel.hpp).
//
// Nothing else in the converter knows the file layout: the cooker fills these
// vectors, and what the DS reads back is checked by running the DS's own reader
// (HlLevelReader.hpp) over the result before it is ever written to the card.

#include <cstdint>
#include <string>
#include <vector>

#include "HlLevel.hpp"
#include "HlWaterGx.hpp"

namespace hlds
{
    /// A piece of a sprite a map's ctf_hudicon shows (LogicKind::HudIcon),
    /// in the 640 display's pixels: its cell in the map's own sheet
    /// (kHudIconsTexture) is its place among them.
    struct HudIconPiece
    {
        std::string sprite; ///< under sprites/, no extension, lower-case
        int left = 0, top = 0, width = 0, height = 0;
        bool operator==(const HudIconPiece &) const = default;
    };

    struct CookedLevel
    {
        std::int16_t mins[3] = {0, 0, 0};
        std::int16_t maxs[3] = {0, 0, 0};
        std::uint16_t visLeafCount = 0;
        std::uint16_t worstPolygons = 0;
        std::uint16_t worstVertices = 0;
        std::uint32_t farUnits = 0; ///< LevelHeader::farUnits
        std::uint32_t worstTexels = 0;
        std::uint16_t skyTexture = 0; ///< LevelHeader::skyTexture
        std::uint16_t viewModel = 0;  ///< LevelHeader::viewModel
        /// The map's own marks' pictures (LogicCook::markNames): not
        /// written into the level, but given cells in its sheet (Converter).
        std::vector<std::string> markNames;
        std::vector<std::uint8_t> markFallbacks;
        /// The pieces its ctf_hudicons show (LogicCook::hudIcons): not
        /// written into the level, but drawn into its sheet (Converter).
        std::vector<HudIconPiece> hudIcons;
        /// For each leaf, the name of the liquid texture whose fog the eye
        /// in it sees, or "" (Cooker): not written into the level, but made
        /// its fogs (LevelHeader::liquidFogs) and the leaves' kLeafFog
        /// slots by the converter, which has the textures' palettes.
        std::vector<std::string> leafLiquid;
        std::uint32_t liquidFogs[hldata::kLiquidFogs] = {0, 0, 0}; ///< LevelHeader::liquidFogs

        std::vector<hldata::Plane> planes;
        std::vector<std::uint8_t> planeTypes;
        std::vector<hldata::Node> nodes;
        std::vector<hldata::Leaf> leaves;
        std::vector<std::uint16_t> marks;
        std::vector<std::uint16_t> nodeMarks;      ///< Section::NodeMarks
        std::vector<hldata::NodeSpan> nodeSpans;   ///< Section::NodeSpans
        std::vector<std::uint8_t> vis;
        std::vector<hldata::Surface> surfaces;
        std::vector<std::uint32_t> gxStream;
        std::vector<hldata::Model> models;
        std::vector<hldata::ClipNode> clipNodes;
        std::vector<hldata::TextureRef> textures;
        std::vector<hldata::EntityRecord> entities;
        std::string entityText;
        std::vector<hldata::Brush> brushes;
        std::vector<std::uint16_t> brushLeaves;
        std::vector<hldata::LogicRecord> logic;
        std::vector<hldata::LogicAux> logicAux;
        std::vector<hldata::PathCorner> corners;
        std::vector<std::uint32_t> nameHashes = {0};
        std::vector<hldata::Landmark> landmarks;
        std::vector<char> strings = {'\0'};
        std::vector<hldata::ModelRef> modelRefs;
        std::vector<hldata::ActorRecord> actors;
        /// The game's families (familyBit) of those who may come in from a
        /// neighbouring map, besides the actors' own (LevelHeader::families).
        std::uint8_t visitorFamilies = 0;
        std::vector<hldata::PathNode> pathNodes;
        std::vector<hldata::PathLink> pathLinks;
        std::vector<hldata::SoundRef> sounds;
        std::vector<hldata::LogicSound> logicSounds;
        std::vector<hldata::SentenceRecord> sentences;
        std::vector<hldata::SentenceWord> sentenceWords;
        std::uint16_t powerLines = 0; ///< LevelHeader::powerLines
        std::vector<hldata::RoomRecord> rooms;
        std::vector<std::uint16_t> speech;
        std::vector<hldata::MessageRecord> messages;
        std::vector<hldata::ModelSound> modelSounds;
        std::vector<hldata::LightPatch> lightPatches;
        /// A DSi's light laid over some surfaces (LightRefine.hpp): not in
        /// the level, but a member of its own beside it (HlDsiGx.hpp).
        struct FineSurface
        {
            std::uint16_t surface = 0;
            std::vector<std::uint32_t> words;
            int polygons = 0, vertices = 0;
            /// Not written: what it is worth -- the light it puts right
            /// (error times area) for each polygon it adds (all of its own).
            double worth = 0;
            /// Not written: the light it was off by before and is after
            /// (mean error, of 255, times texels), for the report.
            double before = 0, after = 0, texels = 0;
        };
        std::vector<FineSurface> dsiFine;
        /// Liquid surfaces cut on the game's grid, for water that ripples
        /// (WaterGrid.hpp): not in the level either, but a member of their
        /// own (HlWaterGx.hpp).
        struct WaterRun
        {
            std::uint16_t surface = 0; ///< into `surfaces`
            std::vector<std::uint32_t> words;
            int polygons = 0, vertices = 0;
            std::uint16_t ampS = 0, ampT = 0;
            std::vector<hldata::WaterGxPoint> points;
        };
        std::vector<WaterRun> water;
        std::vector<hldata::SpriteRef> sprites;
        /// Not written: the game's path of each of `sprites`, and whether it
        /// is drawn as light (Converter cooks them and fills `sprites` in).
        std::vector<std::string> spritePaths;
        std::vector<bool> spriteLights;
        /// Not written: what `sounds` are made from (the game's own paths,
        /// and which loop), for whoever cooks the sound files and settles
        /// what each is called on the card (Converter).
        std::vector<std::string> soundPaths;
        std::vector<bool> soundLoops;
    };

    /// Serialize, then open the result with the DS's reader. Fails -- with the
    /// reader's own reason -- rather than return a file the console would
    /// refuse.
    bool writeLevel(const CookedLevel &level, std::vector<std::uint8_t> &out,
                    std::string &error);
    /// A DSi's finer runs of `level` (CookedLevel::dsiFine) as the member
    /// "dsi.gx" holds them (HlDsiGx.hpp), for a level of checksum
    /// `levelCrc` (0: the packer sets it). Empty if there are none.
    std::vector<std::uint8_t> dsiGxBytes(const CookedLevel &level, std::uint32_t levelCrc = 0);
    /// Its liquids cut for water that ripples (CookedLevel::water) as the
    /// member "water.gx" holds them (HlWaterGx.hpp), likewise. Empty if
    /// there are none.
    std::vector<std::uint8_t> waterGxBytes(const CookedLevel &level, std::uint32_t levelCrc = 0);
} // namespace hlds
