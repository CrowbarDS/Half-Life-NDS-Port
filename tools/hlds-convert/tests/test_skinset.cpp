// A skin laid out for its map (HlModel.hpp's kModelSkinSet).
//
// The heads a map's skin has not are drawn, with no spare heads' skin, as
// another of the model's own -- each part's choice alone, the body number
// itself never changed; and, with HLDS_VALVE_DIR, the scientist cooks with
// two of its heads left out of the map's skin: into a spare heads' skin
// where it is asked for, not at all where it is not, the console's reader
// taking either. What a texture covers, which its share of the skin goes by,
// counts the triangles across a joint too (a shirt is nearly all those).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "HlModel.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    void testFallback()
    {
        // Three parts as the game makes them: the body (one), the heads
        // (four, base 1), what is held (two, base 4).
        hldata::ModelHeader header{};
        header.bodyPartCount = 3;
        const hldata::ModelBodyPart parts[3] = {{1, 1}, {1, 4}, {4, 2}};
        const std::uint32_t lacks[3] = {0, 0b1100, 0};
        hldata::ModelView view;
        view.header = &header;
        view.bodyParts = parts;
        check(view.bodyWithoutSpare(6) == 6, "with no set, the body is drawn as it is");
        view.skinLacks = lacks;
        bool right = true;
        for (int held = 0; held < 2; ++held)
        {
            for (int head = 0; head < 4; ++head)
            {
                const int drawn = view.bodyWithoutSpare(held * 4 + head);
                const int wantHead = head >= 2 ? 0 : head;
                right = right && drawn == held * 4 + wantHead &&
                        hldata::ModelView::bodyChoice(parts[2], drawn) == held;
            }
        }
        check(right, "a head the skin has not is drawn as its first own; what is held stays");
        check(view.bodyWithoutSpare(-1) == -1, "a body under 0 (every first choice) stays");
        const std::uint32_t firstLacked[3] = {0, 0b0011, 0};
        view.skinLacks = firstLacked;
        check(view.bodyWithoutSpare(-1) == 2 && view.bodyWithoutSpare(5) == 6,
              "with the first heads lacked, the first one kept is drawn");
        check(hldata::modelSkinFile("scientist", 256, 192, false, 0x1234abcdu) == "scientist.256x192-1234abcd.htx" &&
                  hldata::modelSkinFile("scientist", 256, 192) == "scientist.256x192.htx" &&
                  hldata::modelSpareSkinFile("scientist", 128, 64) == "scientist.heads.128x64.htx",
              "the skins' file names carry the set's tag, the spare its own");
    }

    /// Two squares of 16 units, each a texture of its own whole: one on a
    /// single bone, one from a bone to the next.
    void testAcrossJoint()
    {
        MdlFile mdl;
        mdl.bones.resize(2);
        mdl.bones[1].parent = 0;
        mdl.bones[1].value[0] = 10; // (10 units along)
        mdl.textures.resize(2);
        for (MdlTexture &texture : mdl.textures)
        {
            texture.width = texture.height = 16;
            texture.pixels.assign(256, 0);
        }
        mdl.skins = {{0, 1}};
        mdl.bodyParts.resize(1);
        mdl.bodyParts[0].models.resize(1);
        MdlSubModel &sub = mdl.bodyParts[0].models[0];
        sub.normals = {{0, 0, 1}};
        sub.normalBone = {0};
        for (int square = 0; square < 2; ++square)
        {
            MdlMesh mesh;
            mesh.skinRef = square;
            mesh.triangles = 2;
            MdlStrip strip;
            for (int k = 0; k < 4; ++k)
            {
                const int x = (k & 1) * 16, y = (k >> 1) * 16;
                const bool next = square == 1 && x != 0;
                sub.vertices.push_back({static_cast<float>(next ? x - 10 : x), static_cast<float>(y), 0});
                sub.vertexBone.push_back(next ? 1 : 0);
                strip.corners.push_back({square * 4 + k, 0, x != 0 ? 15 : 0, y != 0 ? 15 : 0});
            }
            mesh.strips.push_back(strip);
            sub.meshes.push_back(mesh);
        }
        const std::vector<AtlasDensity> covers = modelTextureDensities(mdl);
        check(covers.size() == 2 && covers[0].area2 == 2 * 256 * 256 && covers[0].seen == covers[1].seen,
              "a square of 16 units is counted as 256 square units");
        check(covers.size() == 2 && covers[1].area2 == covers[0].area2, "and so is one across a joint");
    }

    struct Opened
    {
        std::vector<std::uint32_t> words;
        hldata::ModelView view;
        bool ok = false;
    };

    void open(const CookedModel &cooked, Opened &out)
    {
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!writeModel(cooked, bytes, error))
            return;
        out.words.assign((bytes.size() + 3) / 4, 0);
        std::memcpy(out.words.data(), bytes.data(), bytes.size());
        out.ok = out.view.open(reinterpret_cast<const std::uint8_t *>(out.words.data()),
                               static_cast<std::uint32_t>(bytes.size()));
    }

    void testCooked(const char *dir)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(std::string(dir) + "/models/scientist.mdl", error))
        {
            check(false, "the scientist loads");
            return;
        }
        const std::vector<bool> heads = modelHeadParts(mdl);
        int headParts = 0;
        for (const bool head : heads)
            headParts += head ? 1 : 0;
        check(headParts == 1 && heads.size() > 1 && heads[1], "the scientist's heads are its second part");
        if (headParts != 1 || heads.size() < 2 || !heads[1])
            return;
        // Its shirt, from one bone of the spine to the next: some 400 square
        // units, not the 90 of its triangles on one bone.
        const std::vector<AtlasDensity> covers = modelTextureDensities(mdl);
        bool shirt = false;
        for (std::size_t t = 0; t < covers.size(); ++t)
            shirt = shirt || (mdl.textures[t].name.find("(chest)") != std::string::npos &&
                              covers[t].area2 / 512 > 300 && covers[t].area2 / 512 < 500);
        check(shirt, "the scientist's shirt counts for all it covers");
        const std::vector<std::string> clips = {mdl.sequences[0].label};
        ModelCookReport report;

        CookedModel plain;
        check(cookModel(mdl, clips, plain, report, error), "the scientist cooks as for every map");
        Opened plainView;
        open(plain, plainView);
        check(plainView.ok && plainView.view.skinSet == nullptr && plainView.view.skinTag() == 0,
              "laid out for all, it has no set");

        for (const bool spare : {true, false})
        {
            ModelLean lean;
            lean.share = true;
            lean.drop[1] = 0b1100;
            lean.spare = spare;
            CookedModel cooked;
            const char *how = spare ? "with a spare heads' skin" : "with none";
            char text[160];
            std::snprintf(text, sizeof(text), "the scientist cooks for a map without two heads, %s", how);
            check(cookModel(mdl, clips, cooked, report, error, kModelSkinTexels, false, lean), text);
            Opened opened;
            open(cooked, opened);
            std::snprintf(text, sizeof(text), "it opens, %s", how);
            check(opened.ok && opened.view.skinSet != nullptr, text);
            if (!opened.ok || opened.view.skinSet == nullptr)
                continue;
            const hldata::ModelView &view = opened.view;
            std::snprintf(text, sizeof(text), "its set has a tag and says what the skin lacks, %s", how);
            check(view.skinTag() != 0 && view.skinLacks[0] == 0 && view.skinLacks[1] == 0b1100, text);
            std::snprintf(text, sizeof(text), "the spare's size is said where it is made, %s", how);
            check((view.skinSet->spareWidth != 0) == spare && (cooked.spare.width != 0) == spare &&
                      (!spare || (view.skinSet->spareWidth == cooked.spare.width &&
                                  view.skinSet->spareHeight == cooked.spare.height &&
                                  cooked.spare.width * cooked.spare.height <= kSpareSkinTexels)),
                  text);
            int lacked = 0, own = 0;
            for (int b = 0; b < view.header->batchCount; ++b)
            {
                const hldata::ModelBatch &batch = view.batches[b];
                if (batch.bodyPart == 1)
                    (view.fromSpare(batch.bodyPart, batch.subModel) ? lacked : own)++;
            }
            std::snprintf(text, sizeof(text), "the lacked heads have batches only from a spare skin (%d), %s",
                          lacked, how);
            check(own > 0 && (lacked > 0) == spare, text);
        }
    }
} // namespace

int main()
{
    testFallback();
    testAcrossJoint();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
        testCooked(dir);
    else
        std::printf("test_skinset: HLDS_VALVE_DIR not set, the scientist was not cooked\n");
    if (g_failures == 0)
        std::printf("test_skinset: ok\n");
    return g_failures == 0 ? 0 : 1;
}
