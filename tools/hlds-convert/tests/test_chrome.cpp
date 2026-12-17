// Chrome on models (HlChrome.hpp, HlModel.hpp's kModelBatchChrome).
//
// The texture matrix a bone is given, through the hardware's sum for
// coordinates made from a NORMAL, lands where the game's chrome puts a
// vertex; and, with HLDS_VALVE_DIR, the game's models with chrome cook into
// chrome batches the console's reader takes, each run under one bone with
// its normal said again under it.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "HlChrome.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    struct Lcg
    {
        std::uint32_t state;
        double next() // [-1, 1)
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<double>(state >> 8) / (1u << 23) - 1.0;
        }
    };

    void unit(double *v)
    {
        const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        for (int a = 0; a < 3; ++a)
            v[a] /= length;
    }
    void cross(const double *a, const double *b, double *out)
    {
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
    }
    double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

    void testUnit()
    {
        Lcg lcg{7};
        int worst = 0;
        for (int i = 0; i < 20000; ++i)
        {
            // Of every size, from a few units to near 2^24.
            const double scale = std::pow(2.0, 2 + (lcg.next() + 1) * 11);
            const std::int32_t v[3] = {static_cast<std::int32_t>(lcg.next() * scale),
                                       static_cast<std::int32_t>(lcg.next() * scale),
                                       static_cast<std::int32_t>(lcg.next() * scale)};
            if (v[0] == 0 && v[1] == 0 && v[2] == 0)
                continue;
            std::int32_t out[3];
            hldata::chromeUnit(v, out);
            double exact[3] = {double(v[0]), double(v[1]), double(v[2])};
            unit(exact);
            for (int a = 0; a < 3; ++a)
                worst = std::max(worst, static_cast<int>(std::lround(std::fabs(exact[a] * 4096 - out[a]))));
        }
        char text[96];
        std::snprintf(text, sizeof(text), "a vector made one long is within 2/4096 of it (worst %d)", worst);
        check(worst <= 2, text);
        std::int32_t zero[3] = {0, 0, 0}, out[3] = {1, 1, 1};
        hldata::chromeUnit(zero, out);
        check(out[0] == 0 && out[1] == 0 && out[2] == 0, "a zero vector stays zero");
    }

    /// The hardware's sum for one coordinate made from a normal (1.9): the
    /// TEXCOORD's, and the normal against the matrix's column, shifted down
    /// by 21.
    int madeFrom(int base, const int *normal, const std::int32_t *m, int column)
    {
        const std::int64_t sum = static_cast<std::int64_t>(normal[0]) * m[0 * 3 + column] +
                                 static_cast<std::int64_t>(normal[1]) * m[1 * 3 + column] +
                                 static_cast<std::int64_t>(normal[2]) * m[2 * 3 + column];
        return base + static_cast<int>(sum >> 21);
    }

    void testMatrix()
    {
        Lcg lcg{11};
        int worst = 0;
        for (int i = 0; i < 20000; ++i)
        {
            // A bone turned any way: its axes in view space.
            double q[4] = {lcg.next(), lcg.next(), lcg.next(), lcg.next()};
            const double ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            for (double &c : q)
                c /= ql;
            const double w = q[0], x = q[1], y = q[2], z = q[3];
            const double axes[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y),
                                    2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x),
                                    2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
            // Somewhere in front of the eye, at the view's scale; or (a
            // glow shell's: a bone's place less the point the game circles
            // far off) any way at all, from 1000 to 32000 off.
            double at[3] = {lcg.next() * 3000, lcg.next() * 3000, -200 - (lcg.next() + 1) * 4000};
            if ((i & 2) != 0)
            {
                double way[3] = {lcg.next(), lcg.next(), lcg.next()};
                unit(way);
                const double off = 1000 + (lcg.next() + 1) * 15500;
                for (int k = 0; k < 3; ++k)
                    at[k] = way[k] * off;
            }
            const int halfS = 512, halfT = 256;
            const bool side = (i & 1) != 0;
            std::int32_t axesQ[9], atQ[3], m[12];
            for (int k = 0; k < 9; ++k)
                axesQ[k] = static_cast<std::int32_t>(std::lround(axes[k] * 4096));
            for (int k = 0; k < 3; ++k)
                atQ[k] = static_cast<std::int32_t>(std::lround(at[k]));
            hldata::chromeMatrix(axesQ, atQ, halfS, halfT, side, m);

            // The game's: up = ahead x right, right = ahead x up, in the
            // bone's space; across and down from the normal against them.
            double ahead[3] = {at[0], at[1], at[2]}, up[3], right[3];
            const double viewRight[3] = {1, 0, 0};
            unit(ahead);
            cross(ahead, viewRight, up);
            unit(up);
            cross(ahead, up, right);
            unit(right);
            double upBone[3], rightBone[3];
            for (int k = 0; k < 3; ++k)
            {
                upBone[k] = dot(axes + k * 3, up);
                rightBone[k] = dot(axes + k * 3, right);
            }
            double n[3] = {lcg.next(), lcg.next(), lcg.next()};
            unit(n);
            const int normal[3] = {static_cast<int>(std::lround(n[0] * 511)), static_cast<int>(std::lround(n[1] * 511)),
                                   static_cast<int>(std::lround(n[2] * 511))};
            const double across = dot(n, rightBone), down = dot(n, upBone);
            const double wantS = 1000 + (side ? down : across) * halfS, wantT = 2000 + (side ? across : down) * halfT;
            const int s = madeFrom(1000, normal, m, 0), t = madeFrom(2000, normal, m, 1);
            worst = std::max({worst, static_cast<int>(std::lround(std::fabs(s - wantS))),
                              static_cast<int>(std::lround(std::fabs(t - wantT)))});
        }
        char text[160];
        std::snprintf(text, sizeof(text),
                      "the hardware's coordinates from a bone's matrix are the game's chrome to 3/16 texel, seen "
                      "from the eye or from any way (worst %d)", worst);
        check(worst <= 3, text);
    }

    /// The commands of a packed stream, each with its parameter (0 for one
    /// with none): what the hardware reads.
    struct Read
    {
        std::uint8_t code;
        std::uint32_t param;
    };
    bool readStream(const std::uint32_t *words, int count, std::vector<Read> &out)
    {
        auto params = [](std::uint8_t code) {
            switch (code)
            {
            case 0x00:
            case 0x41:
                return 0;
            case hldata::kGxVtx16:
                return 2;
            default:
                return 1;
            }
        };
        int at = 0;
        while (at < count)
        {
            const std::uint32_t head = words[at++];
            for (int k = 0; k < 4; ++k)
            {
                const auto code = static_cast<std::uint8_t>(head >> (8 * k));
                const int n = params(code);
                if (at + n > count)
                    return false;
                if (code != 0)
                    out.push_back({code, n > 0 ? words[at] : 0});
                at += n;
            }
        }
        return true;
    }

    void testCooked(const char *dir, const char *name, int pictures)
    {
        MdlFile mdl;
        std::string error;
        if (!mdl.load(std::string(dir) + "/models/" + name + ".mdl", error))
        {
            check(false, (std::string(name) + " loads").c_str());
            return;
        }
        const std::vector<std::string> clips = {mdl.sequences.empty() ? std::string() : mdl.sequences[0].label};
        CookedModel cooked;
        ModelCookReport report;
        std::vector<std::uint8_t> bytes;
        char text[160];
        const bool made = cookModel(mdl, clips, cooked, report, error, kModelSkinTexels, false) &&
                          writeModel(cooked, bytes, error);
        std::snprintf(text, sizeof(text), "%s cooks", name);
        check(made, text);
        if (!made)
            return;
        std::vector<std::uint32_t> aligned((bytes.size() + 3) / 4);
        std::memcpy(aligned.data(), bytes.data(), bytes.size());
        hldata::ModelView view;
        std::snprintf(text, sizeof(text), "%s opens, with chrome", name);
        check(view.open(reinterpret_cast<const std::uint8_t *>(aligned.data()), static_cast<std::uint32_t>(bytes.size())) &&
                  view.chrome != nullptr,
              text);
        if (view.chrome == nullptr)
            return;

        // Each batch says the size of a skin of the game's model (what a
        // glow shell spreads its picture by).
        bool skinSized = view.header->batchCount > 0;
        for (int b = 0; b < view.header->batchCount; ++b)
        {
            const int width = (view.batches[b].flags >> hldata::kModelBatchSkinWidth) & 7;
            const int height = (view.batches[b].flags >> hldata::kModelBatchSkinHeight) & 7;
            skinSized = skinSized && std::any_of(mdl.textures.begin(), mdl.textures.end(),
                                                 [&](const MdlTexture &texture)
                                                 {
                                                     return hldata::modelSkinSizeClass(texture.width) == width &&
                                                            hldata::modelSkinSizeClass(texture.height) == height;
                                                 });
        }
        std::snprintf(text, sizeof(text), "%s's batches each say the size of one of its skins", name);
        check(skinSized, text);

        int chromeBatches = 0;
        std::vector<int> middles;
        bool startsWithMiddle = true, oneBonePerRun = true, normalUnderBone = true, noOtherCoords = true, sized = true;
        for (int b = 0; b < view.header->batchCount; ++b)
        {
            const hldata::ModelBatch &batch = view.batches[b];
            if ((batch.flags & hldata::kModelBatchChrome) == 0)
                continue;
            ++chromeBatches;
            const hldata::ModelChrome &record = view.chromeOf(batch);
            const hldata::ModelChromeRun *runs = hldata::ModelView::chromeRuns(record);
            const int middle = static_cast<std::uint16_t>(record.middleS) |
                               static_cast<int>(static_cast<std::uint16_t>(record.middleT)) << 16;
            if (std::find(middles.begin(), middles.end(), middle) == middles.end())
                middles.push_back(middle);
            // Its picture inside the skin.
            sized = sized && record.halfS > 0 && record.halfT > 0 && record.middleS - record.halfS >= 0 &&
                    record.middleT - record.halfT >= 0 &&
                    record.middleS + record.halfS <= 16 * view.header->atlasWidth &&
                    record.middleT + record.halfT <= 16 * view.header->atlasHeight;
            const std::uint32_t *words = view.gx + batch.gxOfs;
            // Before the runs: the picture's middle, alone.
            std::vector<Read> lead;
            startsWithMiddle = startsWithMiddle && readStream(words, runs[0].word, lead) && lead.size() == 1 &&
                               lead[0].code == hldata::kGxTexCoord &&
                               lead[0].param == static_cast<std::uint32_t>(middle);
            for (int r = 0; r < record.runCount; ++r)
            {
                const int end = r + 1 < record.runCount ? runs[r + 1].word : batch.gxWords;
                std::vector<Read> run;
                if (!readStream(words + runs[r].word, end - runs[r].word, run))
                {
                    oneBonePerRun = false;
                    continue;
                }
                int restores = 0;
                bool normalSince = true;
                for (const Read &command : run)
                {
                    if (command.code == hldata::kGxMtxRestore)
                    {
                        ++restores;
                        oneBonePerRun = oneBonePerRun && command.param == runs[r].slot + hldata::kModelFirstSlot;
                        normalSince = false;
                    }
                    else if (command.code == hldata::kGxNormal)
                        normalSince = true;
                    else if (command.code == hldata::kGxVtx16)
                        normalUnderBone = normalUnderBone && normalSince;
                    else if (command.code == hldata::kGxTexCoord)
                        noOtherCoords = false;
                }
                oneBonePerRun = oneBonePerRun && restores == 1;
            }
        }
        std::snprintf(text, sizeof(text), "%s has chrome batches (%d), for its %d pictures (%d)", name, chromeBatches,
                      pictures, static_cast<int>(middles.size()));
        check(chromeBatches > 0 && static_cast<int>(middles.size()) == pictures, text);
        check(sized, "each picture is inside the skin");
        check(startsWithMiddle, "a chrome batch starts with its picture's middle, alone");
        check(oneBonePerRun, "each run is under the one bone it says");
        check(normalUnderBone, "each vertex's normal is said under its bone");
        check(noOtherCoords, "no other texture coordinate is in a chrome batch");
        std::snprintf(text, sizeof(text), "%s's report counts them (%d batches, %d texels)", name, report.chromeBatches,
                      report.chromeTexels);
        check(report.chromeBatches == chromeBatches && report.chromeTexels > 0, text);
    }
} // namespace

int main()
{
    testUnit();
    testMatrix();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
    {
        // (Its gloves' and its slide's: the clip's bullets are left out with
        // the rest of what is never on the screen, ViewModelTrim.)
        testCooked(dir, "v_9mmhandgun", 2);
        testCooked(dir, "scientist", 1);
        testCooked(dir, "w_oxygen", 3);
    }
    else
    {
        std::printf("test_chrome: HLDS_VALVE_DIR not set, the game's models were not cooked\n");
    }
    if (g_failures == 0)
        std::printf("test_chrome: ok\n");
    return g_failures == 0 ? 0 : 1;
}
