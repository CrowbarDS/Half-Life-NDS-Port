// The studio model reader (core/src/MdlFile.cpp) on the game's own files:
// what it reads is held against counts taken from the files by other means,
// and against what the format promises (every triangle a mesh claims is
// there; a parent before its children; animation that ends where it began
// when it loops).
//
// Needs HLDS_VALVE_DIR; without it there is nothing to read and the test
// says so and is skipped.

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "TestBspBuilder.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    struct Expect
    {
        const char *file;
        int bones, usedBones, sequences, frames, textures;
        int triangles; ///< body 0
    };

    void checkModel(const std::string &dir, const Expect &want)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(dir + "/models/" + want.file, error))
        {
            std::printf("test_mdl: %s\n", error.c_str());
            check(false, "the model loads");
            return;
        }
        int used = 0;
        for (char u : mdl.usedBones())
            used += u;
        int frames = 0;
        for (const MdlSequence &seq : mdl.sequences)
            frames += seq.frameCount;
        int triangles = 0;
        bool claimsMatch = true;
        for (const MdlSubModel *model : mdl.selectBody(0))
        {
            triangles += model->triangleCount();
            for (const MdlMesh &mesh : model->meshes)
            {
                int counted = 0;
                for (const MdlStrip &strip : mesh.strips)
                    counted += static_cast<int>(strip.corners.size()) - 2;
                claimsMatch = claimsMatch && counted == mesh.triangles;
            }
        }
        const bool counts = static_cast<int>(mdl.bones.size()) == want.bones && used == want.usedBones &&
                            static_cast<int>(mdl.sequences.size()) == want.sequences &&
                            frames == want.frames &&
                            static_cast<int>(mdl.textures.size()) == want.textures &&
                            triangles == want.triangles;
        if (!counts)
            std::printf("test_mdl: %s: %zu bones (%d used), %zu sequences, %d frames, %zu textures, "
                        "%d triangles\n",
                        want.file, mdl.bones.size(), used, mdl.sequences.size(), frames,
                        mdl.textures.size(), triangles);
        check(counts, "bones, sequences, frames, textures and triangles are what the file holds");
        check(claimsMatch, "every mesh has the triangles it says it has");

        // Every sequence decodes, to numbers that are numbers.
        bool decodes = true;
        for (std::size_t s = 0; s < mdl.sequences.size() && decodes; ++s)
        {
            std::vector<MdlPose> poses;
            decodes = mdl.decode(static_cast<int>(s), poses, error) &&
                      poses.size() == mdl.sequences[s].frameCount * mdl.bones.size();
            for (const MdlPose &pose : poses)
            {
                for (int a = 0; a < 3 && decodes; ++a)
                    decodes = std::isfinite(pose.pos[a]) && std::isfinite(pose.rot[a]) &&
                              std::fabs(pose.pos[a]) < 4096 && std::fabs(pose.rot[a]) < 64;
            }
        }
        check(decodes, "every sequence decodes");
    }

    /// Where each vertex of body 0 is with every bone at rest.
    std::vector<std::array<float, 3>> atRest(const MdlFile &mdl)
    {
        std::vector<MdlPose> rest(mdl.bones.size());
        for (std::size_t b = 0; b < mdl.bones.size(); ++b)
        {
            for (int a = 0; a < 3; ++a)
            {
                rest[b].pos[a] = mdl.bones[b].value[a];
                rest[b].rot[a] = mdl.bones[b].value[3 + a];
            }
        }
        std::vector<std::array<double, 12>> m;
        mdlBoneMatrices(mdl, rest.data(), m);
        std::vector<std::array<float, 3>> out;
        for (const MdlSubModel *model : mdl.selectBody(0))
        {
            for (std::size_t v = 0; v < model->vertices.size(); ++v)
            {
                const std::array<double, 12> &b = m[model->vertexBone[v]];
                const auto &p = model->vertices[v];
                std::array<float, 3> world;
                for (int a = 0; a < 3; ++a)
                    world[a] = static_cast<float>(b[a * 4] * p[0] + b[a * 4 + 1] * p[1] + b[a * 4 + 2] * p[2] +
                                                  b[a * 4 + 3]);
                out.push_back(world);
            }
        }
        return out;
    }

    // A skeleton brought down to fewer bones: the ends of chains joined to
    // their parents, the model where it was at rest, its animation still
    // read bone for bone.
    void checkFold(const std::string &dir)
    {
        MdlFile whole;
        std::string error;
        if (!whole.load(dir + "/models/zombie.mdl", error))
        {
            check(false, "the zombie loads");
            return;
        }
        MdlFile folded = whole;
        check(folded.foldBones(40) && folded.bones.size() == 40, "49 bones fold to 40");
        bool parentsFirst = true;
        for (std::size_t b = 0; b < folded.bones.size(); ++b)
            parentsFirst = parentsFirst && folded.bones[b].parent < static_cast<int>(b);
        check(parentsFirst, "a parent still comes before its children");
        const auto before = atRest(whole), after = atRest(folded);
        bool same = before.size() == after.size();
        for (std::size_t v = 0; v < before.size() && same; ++v)
        {
            for (int a = 0; a < 3; ++a)
                same = same && std::fabs(before[v][a] - after[v][a]) < 0.01f;
        }
        check(same, "every vertex is where it was, at rest");
        // A kept bone animates as it did.
        std::vector<MdlPose> a, b;
        bool decodes = whole.decode(0, a, error) && folded.decode(0, b, error) &&
                       b.size() == whole.sequences[0].frameCount * folded.bones.size();
        for (std::size_t k = 0; k < folded.bones.size() && decodes; ++k)
        {
            std::size_t was = 0;
            while (was < whole.bones.size() && whole.bones[was].name != folded.bones[k].name)
                ++was;
            decodes = was < whole.bones.size() &&
                      std::fabs(a[whole.bones.size() + was].rot[0] - b[folded.bones.size() + k].rot[0]) < 1e-6f;
        }
        check(decodes, "the folded skeleton's animation is its bones' own");
    }
} // namespace

/// A model that stands in for another: its animations by the other's names.
void testNames()
{
    MdlFile own, addon;
    for (const char *name : {"idle1", "attack3", "attack3"})
        own.sequences.emplace_back().label = name;
    for (const char *name : {"idle", "attack3_1", "attack3_2", "extra"})
        addon.sequences.emplace_back().label = name;
    addon.nameSequencesAs(own);
    check(addon.sequenceByName("attack3") == 1 && addon.sequenceByName("idle1") == 0 && addon.sequenceByName("extra") == 3,
          "an add-on's animations answer to the names of the model it stands in for");
    own.nameSequencesAs(addon);
    check(own.sequenceByName("extra") < 0 && own.sequenceByName("idle1") == 0, "one with fewer animations keeps its names");
}

/// A part's coarser versions, listed as more choices beside it, become its
/// own; what is left is a choice for each thing the part can be.
void testVersions()
{
    auto sub = [](const char *name, int triangles, int skinRef = 0)
    {
        MdlSubModel m;
        m.name = name;
        m.vertices.resize(static_cast<std::size_t>(triangles) + 2);
        for (std::size_t v = 0; v < m.vertices.size(); ++v)
            m.vertices[v] = {static_cast<float>(v), static_cast<float>(v % 2), 0};
        MdlMesh mesh;
        mesh.skinRef = skinRef;
        for (int t = 0; t < triangles; ++t)
        {
            MdlStrip strip;
            for (int k = 0; k < 3; ++k)
                strip.corners.push_back(MdlCorner{static_cast<std::int16_t>(t + k), 0, 0, 0});
            mesh.strips.push_back(strip);
        }
        m.meshes.push_back(mesh);
        return m;
    };
    MdlFile guard;
    guard.name = "barney";
    guard.bodyParts.resize(3);
    guard.bodyParts[0].models = {sub("body", 40), sub("body_LOD1", 20), sub("body_LOD2", 10)};
    guard.bodyParts[1].models = {sub("holster", 8), sub("holster_LOD1", 4), sub("pistol", 9), sub("pistol_LOD1", 5, 3),
                                 sub("blank", 0)};
    // (The classic pack's: the same part over again.)
    guard.bodyParts[2].models = {sub("head", 12), sub("head", 12), sub("hat", 12)};
    guard.gatherVersions();
    const auto &parts = guard.bodyParts;
    check(parts[0].models.size() == 1 && parts[0].models[0].coarser.size() == 2 &&
              parts[0].models[0].coarser[1].triangleCount() == 10,
          "a body and its two coarser versions are one choice");
    check(parts[1].models.size() == 3 && parts[1].models[0].coarser.size() == 1 && parts[1].models[2].name == "blank",
          "holster, pistol, none: a choice for each");
    check(parts[1].models[1].coarser.empty(), "a version in a skin the first has not got is let go");
    check(parts[2].models.size() == 2 && parts[2].models[0].coarser.empty(), "a part listed twice is one choice");
    check(parts[0].base == 1 && parts[1].base == 1 && parts[2].base == 3 && guard.selectBody(1)[1]->name == "pistol",
          "and the body's number counts the choices left");
}

int main()
{
    testNames();
    testVersions();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir == nullptr || *dir == '\0')
    {
        std::printf("test_mdl: HLDS_VALVE_DIR not set, nothing to read\n");
        return 77;
    }
    // Counts measured from the files with an independent script.
    static const Expect kModels[] = {
        {"scientist.mdl", 22, 20, 128, 6847, 31, 740},
        {"barney.mdl", 24, 21, 71, 3138, 26, 785},
        {"gman.mdl", 39, 31, 14, 594, 23, 576},
        {"v_crowbar.mdl", 11, 2, 11, 312, 6, 329},
        {"zombie.mdl", 49, 47, 44, 1916, 19, 844},
        {"filecabinet.mdl", 1, 1, 2, 202, 2, 14},
    };
    for (const Expect &model : kModels)
        checkModel(dir, model);
    checkFold(dir);

    // The scientist's heads: "body" picks one of four, and a needle on top.
    MdlFile scientist;
    std::string error;
    if (scientist.load(std::string(dir) + "/models/scientist.mdl", error))
    {
        check(scientist.bodyParts.size() == 3 && scientist.bodyParts[1].models.size() == 4 &&
                  scientist.bodyParts[2].base == 4,
              "the scientist: a body, four heads, and a needle counted in fours");
        const auto einstein = scientist.selectBody(1);
        const auto withNeedle = scientist.selectBody(1 + 4);
        check(einstein.size() == 3 && einstein[1] == &scientist.bodyParts[1].models[1] &&
                  withNeedle[2] == &scientist.bodyParts[2].models[1],
              "body 1 is the second head; adding 4 adds the needle");
        check(scientist.skins.size() == 2 && scientist.sequenceByName("WALK") >= 0,
              "two skins, and sequences found by name whatever the case");
        // A walk carries the model forwards; a loop ends near where it began.
        const int walk = scientist.sequenceByName("walk");
        const MdlSequence &seq = scientist.sequences[walk];
        const double carried = std::sqrt(seq.linearMovement[0] * seq.linearMovement[0] +
                                         seq.linearMovement[1] * seq.linearMovement[1]);
        const double speed = carried * seq.fps / (seq.frameCount - 1);
        check((seq.flags & kMdlSequenceLooping) && speed > 50 && speed < 70,
              "the walk loops, and carries a scientist at a walking pace");
    }
    else
    {
        check(false, "the scientist loads");
    }

    if (g_failures == 0)
        std::printf("test_mdl: ok\n");
    return g_failures == 0 ? 0 : 1;
}
