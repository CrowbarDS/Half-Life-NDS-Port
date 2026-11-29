#pragma once

// Which file of the stage each 4x4 world texture of a map is packed from.
//
// The stage keeps a texture of a name and size once for every map that
// uses it -- but two maps may want it with a different number of colours.
// So a 4x4 world texture is cooked under a name that says how many colours
// it was asked for ("crate_64x64.c88.htx"), and each map lists the ones it
// uses beside its level (maps/<map>.tcol, the stage's alone: nothing on the
// card changes, where the member is still "tex/crate_64x64.htx").
//
// A map has three lists:
//   card   what its archive packs;
//   base   the same sizes, with the colours the cook's own rule gives them
//          (coloursFor): what a console sent the map at full quality gets;
//   guest  the smaller sizes a console sent the map has (guestTexturePlan).
// A texture a list does not name (a sky's, an A3I5 one, a stage from before
// the lists) is packed from its plain name.

#include <filesystem>
#include <map>
#include <string>

namespace hlds
{
    enum class TextureVariant
    {
        Card,
        Base,
        Guest,
        Count
    };

    struct TextureVariants
    {
        /// By plain file name ("crate_64x64.htx"): the colours asked for.
        std::map<std::string, int> lists[static_cast<int>(TextureVariant::Count)];

        std::map<std::string, int> &of(TextureVariant v) { return lists[static_cast<int>(v)]; }
        const std::map<std::string, int> &of(TextureVariant v) const { return lists[static_cast<int>(v)]; }
    };

    /// "crate_64x64.htx", 88 -> "crate_64x64.c88.htx".
    std::string stagedTextureName(const std::string &fileName, int colours);

    /// <stage>/maps/<map>.tcol
    std::filesystem::path textureVariantsPath(const std::filesystem::path &stage, const std::string &map);

    bool writeTextureVariants(const std::filesystem::path &path, const TextureVariants &variants,
                              std::string &error);
    /// False (and `variants` empty) when there is no such file or it does not read.
    bool readTextureVariants(const std::filesystem::path &path, TextureVariants &variants);

    /// The stage's file for `fileName` in list `variant`: its colours' name
    /// when the list names it, else the plain name.
    std::string stagedTextureFile(const TextureVariants &variants, TextureVariant variant,
                                  const std::string &fileName);
} // namespace hlds
