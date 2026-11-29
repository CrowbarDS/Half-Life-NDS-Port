#pragma once

// One map's textures to .htx files on the card.
//
// For each texture a drawn face uses, in each form it is wanted: find its pixels (in the map, or in one
// of the map's WADs), bring them to the planned size, encode, write. A texture
// already on the card from an earlier cook -- same pixels, same size, same
// settings, which the header's hash records -- is left alone, so cooking the
// whole game encodes each texture once however many maps share it.

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "HlTexture.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/TextureEncoder.hpp"
#include "hlds/TextureBudget.hpp"
#include "hlds/WadFile.hpp"

namespace hlds
{
    struct TextureCookReport
    {
        int encoded = 0;
        int reused = 0;
        std::vector<std::string> missing; ///< textures found nowhere
        /// Each 4x4 texture by its plain file name: the colours it was
        /// cooked with (its stage file: stagedTextureName).
        std::map<std::string, int> variants;
    };

    /// One point of a texture's colour curve: what its palette costs and how
    /// far it is from the picture when the encoder is allowed `cap` colours.
    struct ColourPoint
    {
        int cap = 0;
        int colours = 0;          ///< what the encoder used
        std::uint32_t bytes = 0;  ///< its palette, as the console gives it (rounded to 4)
        double error = 0;         ///< squared error over red, green and blue, all texels
        std::size_t fileBytes = 0; ///< its stage file
    };
    struct ColourCurve
    {
        int texels = 0;
        int today = 0; ///< the plan's colours: the cook's own rule
        std::vector<ColourPoint> points; ///< by cap, today's among them; empty: not a 4x4 texture
    };
    struct ColourCurveReport
    {
        int textures = 0;
        int encoded = 0, reused = 0;  ///< points
        std::uint64_t stageBytes = 0; ///< the points' stage files
        std::uint64_t extraBytes = 0; ///< ... less those of the plan's own colours
    };

    /// The caps a texture the plan gives `cap` colours is measured at: half
    /// and twice that, none under 16 (or `cap` if smaller), nor over 512 or
    /// what its blocks can use; `cap` itself always.
    std::vector<int> curveCaps(int cap, int texels);

    /// Each 4x4 texture of the plan at each of its curveCaps, by texture lump
    /// index: encoded into the stage under its colours' name, or found there.
    bool measureColourCurves(const BspFile &bsp, const WadSet &wads, const TexturePlan &plan,
                             ITextureEncoder &encoder, const std::filesystem::path &texDir,
                             std::vector<ColourCurve> &curves, ColourCurveReport &report, std::string &error);

    /// The bytes of a .htx file.
    std::vector<std::uint8_t> packTexture(const CookedTexture &texture, std::uint32_t flags,
                                          std::uint32_t sourceHash);
    /// The reverse, with the header checked.
    bool unpackTexture(const std::vector<std::uint8_t> &bytes, CookedTexture &texture,
                       hldata::TextureHeader &header);

    /// A missing texture is reported, not fatal: the DS draws that surface in
    /// its light alone. An encoder or write failure is fatal.
    bool cookTextures(const BspFile &bsp, const WadSet &wads, const TexturePlan &plan,
                      ITextureEncoder &encoder, const std::filesystem::path &texDir,
                      TextureCookReport &report, std::string &error);
    /// The six sides of a sky box, in the order they are cooked and drawn:
    /// the endings of their file names in the game's gfx/env folder.
    inline constexpr const char *kSkySides[6] = {"rt", "bk", "lf", "ft", "up", "dn"};
    inline constexpr int kSkySize = hldata::kSkySide; ///< each side, as cooked

    /// Whether all six pictures of the sky `name` are in `gameDir`, each
    /// a .bmp or a .tga.
    bool skyExists(const std::filesystem::path &gameDir, const std::string &name);

    /// Cook the six sides of `name` into `texDir`, as <name><side>_128x128.htx.
    bool cookSky(const std::filesystem::path &gameDir, const std::string &name,
                 ITextureEncoder &encoder, const std::filesystem::path &texDir, std::string &error);
} // namespace hlds
