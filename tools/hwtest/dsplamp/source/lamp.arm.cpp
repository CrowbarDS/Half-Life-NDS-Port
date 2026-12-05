// The ARM9's side, in ARM code as the game's lamp is: the lamp's whole grid
// builder on test_ui's random surfaces (timed, and its output hashed as
// test_ui hashes it), and the two kernels the DSP is timed on.

#include "lamp.hpp"

#include <array>
#include <cstdio>
#include <vector>

#include <nds.h>

#include "hlds/GxStream.hpp"
#include "kernels.hpp"

namespace dsplamp
{
    using namespace hldata;

    namespace
    {
        LampGrid grid; // (as the console has it: static, not on the stack)

        /// What the game's Sender does with the light, but into memory: a
        /// word for each primitive, four for each corner.
        struct Packed
        {
            std::uint32_t word[4096];
            int at = 0;
            void vertex(const LampVertex &c, std::int32_t ds, std::int32_t dt)
            {
                if (at + 4 > 4096)
                    return;
                word[at++] = c.colour;
                word[at++] = (static_cast<std::uint32_t>(c.s + ds) & 0xFFFF) | (static_cast<std::uint32_t>(c.t + dt) << 16);
                word[at++] = ((static_cast<std::uint32_t>((c.pos[1] + 512) >> 10) & 0xFFFF) << 16) |
                             (static_cast<std::uint32_t>((c.pos[0] + 512) >> 10) & 0xFFFF);
                word[at++] = static_cast<std::uint32_t>((c.pos[2] + 512) >> 10) & 0xFFFF;
            }
            bool strip(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                if (at < 4096)
                    word[at++] = static_cast<std::uint32_t>(3 | n << 8);
                for (int i = 0; i < n; ++i)
                    vertex(*v[i], ds, dt);
                return true;
            }
            bool polygon(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                if (at < 4096)
                    word[at++] = static_cast<std::uint32_t>((n == 4 ? 1 : 0) | n << 8);
                for (int i = 0; i < n; ++i)
                    vertex(*v[i], ds, dt);
                return true;
            }
        };
        Packed packed;

        /// test_ui's hash of what was made: each polygon (a strip's quads one
        /// by one), its corners' texture place, position and colour.
        struct Hashed
        {
            std::uint64_t sum = 1469598103934665603ull;
            int sent = 0;
            void mix(std::int64_t v) { sum = (sum ^ static_cast<std::uint64_t>(v)) * 1099511628211ull; }
            void corner(const LampVertex &x, std::int32_t ds, std::int32_t dt)
            {
                mix(x.s + ds);
                mix(x.t + dt);
                mix(x.pos[0]);
                mix(x.pos[1]);
                mix(x.colour);
            }
            bool strip(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                for (int i = 0; i + 3 < n; i += 2)
                {
                    for (const int k : {i, i + 1, i + 3, i + 2})
                        corner(*v[k], ds, dt);
                    ++sent;
                }
                return true;
            }
            bool polygon(const LampVertex *const *v, int n, std::int32_t ds, std::int32_t dt)
            {
                for (int i = 0; i < n; ++i)
                    corner(*v[i], ds, dt);
                ++sent;
                return true;
            }
        };
    } // namespace

    void runSurfaces(SurfaceTimes &out)
    {
        using namespace hlds;
        out = SurfaceTimes{};
        Hashed hashed;
        // (test_ui's testLampGridRandom, draw for draw.)
        std::uint64_t seed = 0x51ED27A3C0FFEE11ull;
        auto next = [&seed]()
        {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            return seed;
        };
        auto upTo = [&next](int n) { return static_cast<int>(next() % static_cast<std::uint64_t>(n)); };
        const fx up[3] = {0, 0, kFxOne};
        const LampGridTexture texture{64, 64, 64, 64};
        for (int run = 0; run < 3000; ++run)
        {
            const int kind = run % 4; // 0 ordinary, 1 tiny, 2 long and thin, 3 on the grid's lines
            const int step = (run / 4) % 2 ? 32 : 16;
            const int lightX = upTo(161) - 80, lightY = upTo(161) - 80;
            const LampLight light{{fxFromInt(lightX), fxFromInt(lightY), fxFromInt(5 + upTo(66))}, 64 + upTo(193)};
            int columns = 3 + upTo(4), rows = 3 + upTo(4), across = 0, along = 0;
            switch (kind)
            {
            case 0: across = 64 + upTo(193); along = 64 + upTo(193); break;
            case 1: across = 2 + upTo(11); along = 2 + upTo(11); columns = rows = 4 + upTo(5); break;
            case 2: across = 800 + upTo(1201); along = 4 + upTo(9); columns = 2 + upTo(2); rows = 3 + upTo(6); break;
            default: across = step * 4; along = step * 4; break;
            }
            const int x0 = lightX * 4 - columns * across / 2, y0 = lightY * 4 - rows * along / 2;
            std::vector<std::array<int, 2>> at((columns + 1) * (rows + 1));
            std::vector<std::uint16_t> colour(at.size());
            for (int j = 0; j <= rows; ++j)
            {
                for (int i = 0; i <= columns; ++i)
                {
                    int x = x0 + i * across, y = y0 + j * along;
                    if (kind == 3)
                    {
                        const int line = step * 4;
                        x = (x >= 0 ? x / line : -((-x + line - 1) / line)) * line + upTo(3) - 1;
                        y = (y >= 0 ? y / line : -((-y + line - 1) / line)) * line + upTo(3) - 1;
                    }
                    else if (i > 0 && i < columns && j > 0 && j < rows)
                    {
                        x += across >= 10 ? upTo(across / 5 * 2 + 1) - across / 5 : 0;
                        y += along >= 10 ? upTo(along / 5 * 2 + 1) - along / 5 : 0;
                    }
                    at[j * (columns + 1) + i] = {x, y};
                    colour[j * (columns + 1) + i] = static_cast<std::uint16_t>(upTo(32) | upTo(32) << 5 | upTo(32) << 10);
                }
            }
            auto vertexOf = [&](int i, int j)
            {
                const auto &p = at[j * (columns + 1) + i];
                GxVertex v;
                v.x = static_cast<std::int16_t>(p[0]);
                v.y = static_cast<std::int16_t>(p[1]);
                v.z = 0;
                v.s = static_cast<std::int16_t>(p[0] * 4);
                v.t = static_cast<std::int16_t>(p[1] * 4);
                v.colour = colour[j * (columns + 1) + i];
                return v;
            };
            std::vector<int> cut(columns * rows);
            for (int &c : cut)
                c = upTo(3);
            GxPacker packer;
            packer.begin(GxPrimitive::Quads);
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < columns; ++i)
                {
                    if (cut[j * columns + i] != 0)
                        continue;
                    for (const auto &c : {std::array<int, 2>{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}})
                        packer.vertex(vertexOf(c[0], c[1]));
                }
            packer.begin(GxPrimitive::Triangles);
            for (int j = 0; j < rows; ++j)
                for (int i = 0; i < columns; ++i)
                {
                    const int c = cut[j * columns + i];
                    if (c == 0)
                        continue;
                    const std::array<std::array<int, 2>, 6> tri =
                        c == 1 ? std::array<std::array<int, 2>, 6>{{{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j}, {i + 1, j + 1}, {i, j + 1}}}
                               : std::array<std::array<int, 2>, 6>{{{i, j}, {i + 1, j}, {i, j + 1}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}}};
                    for (const auto &k : tri)
                        packer.vertex(vertexOf(k[0], k[1]));
                }
            const std::vector<std::uint32_t> words = packer.finish();

            // Timed: the build alone, into memory as the game's Sender
            // would send it.
            packed.at = 0;
            cpuStartTiming(0);
            grid.build(words.data(), static_cast<int>(words.size()), up, light, texture, step, packed);
            const std::uint32_t ticks = cpuEndTiming();
            const int s = step == 32 ? 1 : 0;
            out.ticks[kind][s] += ticks;
            ++out.count[kind][s];
            out.words += static_cast<std::uint32_t>(words.size());
            out.packedWords += static_cast<std::uint32_t>(packed.at);
            // ... and again, hashed.
            grid.build(words.data(), static_cast<int>(words.size()), up, light, texture, step, hashed);
            ++out.surfaces;
            if (out.surfaces % 100 == 0)
                std::printf("\x1b[5;0H%d of 3000", out.surfaces);
        }
        out.hash = hashed.sum;
        out.polygonsOut = hashed.sent;
    }

    std::uint32_t armGrid(const std::int16_t *in, std::int16_t *out, int times)
    {
        cpuStartTiming(0);
        for (int n = 0; n < times; ++n)
        {
            gridLight(in, out);
            asm volatile("" ::: "memory"); // (each time over, not once)
        }
        return cpuEndTiming();
    }

    std::uint32_t armCross32(const std::int16_t *items, int count, std::int16_t *out, int times)
    {
        cpuStartTiming(0);
        for (int n = 0; n < times; ++n)
        {
            crossings32(items, count, out);
            asm volatile("" ::: "memory");
        }
        return cpuEndTiming();
    }

    std::uint32_t armCross64(const std::int16_t *items, int count, std::int16_t *out, int times)
    {
        cpuStartTiming(0);
        for (int n = 0; n < times; ++n)
        {
            crossings64(items, count, out);
            asm volatile("" ::: "memory");
        }
        return cpuEndTiming();
    }
} // namespace dsplamp
