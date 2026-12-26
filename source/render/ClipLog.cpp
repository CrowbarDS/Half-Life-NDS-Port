#include "render/ClipLog.hpp"

#ifdef HLDS_CLIPLOG_ON
#include "Global.hpp"
#include "game/Player.hpp"
#include "render/Camera.hpp"

#include <cstdio>
#include <cstring>

// The log, clip.bin: one record a pass, little-endian, read by
// tools/emu/clipflips.py --
//   u16 pass, u16 yaw (65536 a turn), i16 pitch, u8 flags (1 the world cut
//   short, 2 a brush cut, pressure << 2), u8 0, u32 a sum of the picture
//   (the surfaces drawn, the brushes and their cuts, each model's level),
//   u16 surfaces cut, u16 brushes, u16 models, u16 watched; kFigures x i16:
//   the pass's polygon budget, the world's polygons, the close zone's need,
//   the models' share, the brushes' share, the lamp's, the polygons the
//   world cut, where it was cut (whole units), the yield step, the far
//   polygons; and what timed it and what the hardware said: the vblanks
//   the pass took, the hardware's overflow and underflow (as latched at
//   the last vblank), its least lines, the polygons it held, the spare
//   added to the budget (less than 0: held back) and the quarters of it
//   let in, and draw distance auto's far end (0: not auto);
//   then u32 per surface cut (its index, top bit: in the close zone), u16
//   per brush (its index, top bit: left out or cut short), 3 x i16 per
//   model (actor; its level, 15 left out, 14 behind a wall, | class << 4 | levels << 8 |
//   close << 12; polygons counted), and one bit per watched
//   surface -- each surface ever cut, in the order first cut -- set if it
//   is drawn this pass (padded to 4 bytes).

namespace hlrt
{
    namespace cliplog
    {
        namespace
        {
            struct Look
            {
                int passes, yaw, pitch;
                bool stands = false; ///< at `eye`, `yaw` and `pitch` where it looks
                std::int16_t eye[3] = {};
            };
            constexpr int kLooksMost = 512;
            Look looks[kLooksMost];
            int lookCount = 0;
            int lookAt = 0;   ///< the line now running
            int lookPass = 0; ///< passes of it run
            bool done = false;
            bool logging = false;
            std::uint16_t passNo = 0;

            constexpr int kCutsMost = 96, kBrushesMost = 96, kModelsMost = 32, kWatchMost = 2048;
            std::uint32_t cuts[kCutsMost];
            int cutCount = 0;
            std::uint16_t brushes[kBrushesMost];
            int brushCount = 0;
            std::int16_t models[kModelsMost][3];
            int modelCount = 0;
            std::uint32_t watch[kWatchMost];
            int watchCount = 0;

            constexpr std::uint32_t kLogBytes = 128 * 1024;
            std::uint8_t log[kLogBytes];
            std::uint32_t logUsed = 0;
            bool logFull = false;

            void put(const void *data, std::uint32_t bytes)
            {
                std::memcpy(log + logUsed, data, bytes);
                logUsed += bytes;
            }

            std::uint32_t sum(std::uint32_t h, std::uint32_t v)
            {
                for (int i = 0; i < 4; ++i)
                {
                    h ^= (v >> (i * 8)) & 0xFF;
                    h *= 16777619u;
                }
                return h;
            }

            void flush()
            {
                if (std::FILE *file = std::fopen(global.dataPath("clip.bin").c_str(), "wb"))
                {
                    std::fwrite(log, 1, logUsed, file);
                    std::fclose(file);
                }
                if (std::FILE *file = std::fopen(global.dataPath("clip.done").c_str(), "w"))
                {
                    std::fprintf(file, "%u passes, %lu bytes%s\n", passNo, static_cast<unsigned long>(logUsed),
                                 logFull ? ", log full" : "");
                    std::fclose(file);
                }
            }
        }

        bool addLook(int passes, int yawDegrees, int pitchDegrees)
        {
            if (lookCount >= kLooksMost || passes <= 0)
                return false;
            looks[lookCount++] = {passes, yawDegrees, pitchDegrees};
            return true;
        }

        bool addStand(int passes, const int *eye, int yawDegrees, int pitchDegrees)
        {
            if (!addLook(passes, yawDegrees, pitchDegrees))
                return false;
            Look &look = looks[lookCount - 1];
            look.stands = true;
            for (int a = 0; a < 3; ++a)
                look.eye[a] = static_cast<std::int16_t>(eye[a]);
            return true;
        }

        bool beginPass()
        {
            logging = false;
            if (done || lookCount == 0)
                return false;
            if (lookAt >= lookCount)
            {
                done = true;
                flush();
                return false;
            }
            // (The line's turn so far, in the camera's units, less what the
            // passes before it had: whole, however it divides.)
            const Look &look = looks[lookAt];
            // (The first line is the lead-in -- the map settling, its
            // textures read -- and is not logged.)
            const bool lead = lookAt == 0;
            auto part = [&](int degrees, int k)
            { return static_cast<int>(static_cast<long long>(degrees) * 65536 * k / (360LL * look.passes)); };
            if (look.stands)
            {
                hldata::PlayerState &state = player.state;
                for (int a = 0; a < 3; ++a)
                {
                    state.origin[a] = hldata::fxFromInt(look.eye[a]) - (a == 2 ? state.viewHeight : 0);
                    state.velocity[a] = 0;
                }
                camera.yaw = static_cast<std::uint16_t>((look.yaw * 65536) / 360);
                camera.pitch = static_cast<std::int16_t>((look.pitch * 65536) / 360);
            }
            else
            {
                const int yaw = part(look.yaw, lookPass + 1) - part(look.yaw, lookPass);
                const int pitch = part(look.pitch, lookPass + 1) - part(look.pitch, lookPass);
                camera.yaw = static_cast<std::uint16_t>(camera.yaw + yaw);
                camera.pitch = static_cast<std::int16_t>(camera.pitch + pitch);
            }
            camera.clampPitch();
            if (++lookPass >= look.passes)
            {
                lookPass = 0;
                ++lookAt;
            }
            ++passNo;
            cutCount = brushCount = modelCount = 0;
            logging = !lead;
            return logging;
        }

        void surfaceCut(std::uint32_t surface, bool close)
        {
            if (!logging)
                return;
            if (cutCount < kCutsMost)
                cuts[cutCount++] = surface | (close ? 0x80000000u : 0);
            int w = 0;
            while (w < watchCount && watch[w] != surface)
                ++w;
            if (w == watchCount && watchCount < kWatchMost)
                watch[watchCount++] = surface;
        }

        void brush(std::uint32_t index, bool cut)
        {
            if (logging && brushCount < kBrushesMost)
                brushes[brushCount++] = static_cast<std::uint16_t>((index & 0x7FFF) | (cut ? 0x8000 : 0));
        }

        void model(int actor, int level, int polygons, int kind, int levels, bool close)
        {
            if (!logging || modelCount >= kModelsMost)
                return;
            models[modelCount][0] = static_cast<std::int16_t>(actor);
            models[modelCount][1] = static_cast<std::int16_t>((level < 0 ? 15 : level & 15) | (kind & 15) << 4 |
                                                              (levels & 15) << 8 | (close ? 1 << 12 : 0));
            models[modelCount][2] = static_cast<std::int16_t>(polygons);
            ++modelCount;
        }

        void endPass(const std::uint32_t *chosen, std::uint32_t words, bool budgetHit, bool brushCut, int pressure,
                     const int *figures)
        {
            if (!logging)
                return;
            logging = false;
            const std::uint32_t maskBytes = ((static_cast<std::uint32_t>(watchCount) + 31) / 32) * 4;
            const std::uint32_t bytes = 20 + kFigures * 2 + cutCount * 4 + ((brushCount * 2 + 3) & ~3u) + modelCount * 6 + 2 + maskBytes;
            if (logUsed + bytes > kLogBytes)
            {
                logFull = true;
                return;
            }
            std::uint32_t h = 2166136261u;
            for (std::uint32_t i = 0; chosen != nullptr && i < words; ++i)
                h = sum(h, chosen[i]);
            for (int i = 0; i < brushCount; ++i)
                h = sum(h, brushes[i]);
            for (int i = 0; i < modelCount; ++i)
                h = sum(h, static_cast<std::uint16_t>(models[i][0]) | static_cast<std::uint32_t>(models[i][1]) << 16);
            const std::uint16_t head[3] = {passNo, camera.yaw, static_cast<std::uint16_t>(camera.pitch)};
            put(head, 6);
            const std::uint8_t flags[2] = {
                static_cast<std::uint8_t>((budgetHit ? 1 : 0) | (brushCut ? 2 : 0) | (pressure << 2)), 0};
            put(flags, 2);
            put(&h, 4);
            const std::uint16_t counts[4] = {static_cast<std::uint16_t>(cutCount), static_cast<std::uint16_t>(brushCount),
                                             static_cast<std::uint16_t>(modelCount),
                                             static_cast<std::uint16_t>(watchCount)};
            put(counts, 8);
            for (int i = 0; i < kFigures; ++i)
            {
                const int v = figures[i] > 32767 ? 32767 : (figures[i] < -32768 ? -32768 : figures[i]);
                const std::int16_t f = static_cast<std::int16_t>(v);
                put(&f, 2);
            }
            put(cuts, cutCount * 4);
            put(brushes, brushCount * 2);
            if (brushCount & 1)
            {
                const std::uint16_t pad = 0;
                put(&pad, 2);
            }
            put(models, modelCount * 6);
            const std::uint16_t pad = 0;
            put(&pad, 2);
            for (std::uint32_t b = 0; b < maskBytes; b += 4)
            {
                std::uint32_t bits = 0;
                for (int k = 0; k < 32 && static_cast<int>(b * 8) + k < watchCount; ++k)
                {
                    const std::uint32_t s = watch[b * 8 + k];
                    if (chosen != nullptr && (s >> 5) < words && (chosen[s >> 5] & (1u << (s & 31))))
                        bits |= 1u << k;
                }
                put(&bits, 4);
            }
        }
    }
}
#endif
