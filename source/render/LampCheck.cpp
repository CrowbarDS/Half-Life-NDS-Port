#include "render/LampCheck.hpp"

#ifdef HLDS_LAMPCHECK_ON
#include <cmath>
#include <cstdio>
#include <cstring>

#include <nds.h>
#include <NEAMain.h>

#include "Global.hpp"
#include "HlGxBounds.hpp"
#include "HlLamp.hpp"
#include "HlLampCheck.hpp"
#include "HlLampGrid.hpp"
#include "HlMovers.hpp"
#include "HlTexture.hpp"
#include "data/LevelFile.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "render/BankD.hpp"
#include "render/Camera.hpp"
#include "render/FrameFreeze.hpp"
#include "render/WorldDraw.hpp"

namespace hlrt
{
    namespace lampcheck
    {
        using hldata::fx;
        namespace lc = hldata::lampcheck;

        namespace
        {
            struct View
            {
                int x, y, z, yaw, pitch;
            };
            constexpr int kViewsMost = 32;
            /// Passes a scripted view is held before it is checked: the
            /// textures in view streamed, the lamp's light settled.
            constexpr int kSettlePasses = 60;
            View views[kViewsMost];
            int viewCount = 0;
            int viewAt = 0;
            int settle = -1; ///< passes left at views[viewAt]; -1: not there yet
            int pullScale = 256; ///< "pull", 256ths
            bool comboHeld = false;
            /// Select is the lamp's key too: the lamp as it was before the
            /// pass the buttons were pressed in, put back, and the check
            /// run once the passes have drawn it so (-1: none to come).
            bool lampWas = false;
            int comboWait = -1;
            bool comboLamp = false;
            bool dsNoted = false;
            bool selfTested = false;
            int selfWrong = -1; ///< the self-test's cells wrong; -1: its capture failed
            int checks = 0;
            int passNow = kPassFull;

            // The pictures (decoded: an ID a pixel), what each pixel was
            // found to be, what each ID is. In the DSi's own memory.
            TWL_BSS std::uint16_t pictureA[lc::kPixels]; ///< P0, then P1
            TWL_BSS std::uint16_t pictureB[lc::kPixels]; ///< P2
            TWL_BSS std::uint16_t pictureC[lc::kPixels]; ///< findHoles' stack, then P3
            TWL_BSS std::uint8_t classes[lc::kPixels];
            TWL_BSS lc::IdEntry table[lc::kIdEnd];
            int tableCount = 0;
            TWL_BSS lc::LampResult result;
            constexpr int kRunsMost = 32;
            lc::HoleRun runs[kRunsMost];
            /// What the box test found round each hole listed.
            struct RunNote
            {
                int liquid;   ///< a liquid surface's ID beside it, or by its box; 0: none
                int boxHits;  ///< liquid surfaces whose box is there
                int window;   ///< the pixels across the test looked at
                bool placed;  ///< `at` is where the liquid's plane is at the hole
                float at[3];
            };
            RunNote notes[kRunsMost];

            /// A number to two places (the library prints no floats).
            void hundredths(float v, char *out, std::size_t size)
            {
                const long n = std::lround(v * 100.0f);
                const unsigned long a = static_cast<unsigned long>(n < 0 ? -n : n);
                std::snprintf(out, size, "%s%lu.%02lu", n < 0 ? "-" : "", a / 100, a % 100);
            }

            void say(std::FILE *log, const char *line)
            {
                if (log != nullptr)
                    std::fputs(line, log);
            }

            /// Every ID's kind and flags, from the level as it is now.
            void fillTable()
            {
                const hldata::LevelView &view = level.view;
                const std::uint32_t most = static_cast<std::uint32_t>(lc::kIdEnd - lc::kIdFirst);
                const std::uint32_t surfaces = view.surfaceCount < most ? view.surfaceCount : most;
                tableCount = static_cast<int>(lc::kIdFirst + surfaces);
                std::memset(table, 0, sizeof(lc::IdEntry) * static_cast<std::size_t>(tableCount));
                table[lc::kIdSky].kind = lc::kKindSky;
                for (std::uint32_t s = 0; s < surfaces; ++s)
                {
                    lc::IdEntry &e = table[lc::kIdFirst + s];
                    e.kind = lc::kKindWorld;
                    e.surface = static_cast<std::uint16_t>(s);
                    e.plane = static_cast<std::uint16_t>(view.surfaces[s].planeRef + 1);
                    const std::uint16_t texture = view.surfaces[s].texture;
                    if (texture != hldata::kNoTexture && texture < view.textureCount)
                    {
                        const std::uint32_t flags = view.textures[texture].flags;
                        e.flags = static_cast<std::uint8_t>(((flags & hldata::kTextureLiquid) ? lc::kFlagLiquid : 0) |
                                                            ((flags & hldata::kTextureColourKey) ? lc::kFlagMasked : 0));
                    }
                }
                for (std::uint32_t b = 0; b < view.brushCount; ++b)
                {
                    const hldata::Model &model = view.models[view.brushes[b].model];
                    const bool seeThrough = worldDraw.brushSeeThrough(static_cast<int>(b));
                    // (Its planes are the world's only when it is not moved
                    // from where it was built: not turned, nor carried off --
                    // one built round a pivot has its own.)
                    const hldata::BrushState *states = game.brushStates();
                    const fx *pos = states != nullptr ? states[b].pos : view.brushes[b].origin;
                    const bool atRest = pos[0] == 0 && pos[1] == 0 && pos[2] == 0 &&
                                        (states == nullptr || (states[b].angles[0] == 0 && states[b].angles[1] == 0 &&
                                                               states[b].angles[2] == 0));
                    for (std::uint32_t s = model.firstSurface; s < model.firstSurface + model.surfaceCount && s < surfaces;
                         ++s)
                    {
                        lc::IdEntry &e = table[lc::kIdFirst + s];
                        e.kind = lc::kKindBrush;
                        e.entity = static_cast<std::uint16_t>(b);
                        if (!atRest)
                            e.plane = 0;
                        e.flags = static_cast<std::uint8_t>(e.flags | (seeThrough ? lc::kFlagSeeThrough : 0));
                    }
                }
            }

            /// What an ID is, for the log.
            void describe(int id, char *out, std::size_t size)
            {
                if (id == lc::kIdBackdrop)
                    std::snprintf(out, size, "nothing");
                else if (id == lc::kIdSky)
                    std::snprintf(out, size, "sky");
                else if (id < lc::kIdFirst || id >= tableCount)
                    std::snprintf(out, size, "id%d", id);
                else
                {
                    const hldata::LevelView &view = level.view;
                    const lc::IdEntry &e = table[id];
                    const std::uint16_t texture = view.surfaces[e.surface].texture;
                    const char *name = texture < view.textureCount ? view.textures[texture].name : "-";
                    char tex[17];
                    std::memcpy(tex, name, 16);
                    tex[16] = 0;
                    if (e.kind == lc::kKindBrush)
                        std::snprintf(out, size, "brush%u(*%u)/s%u[%s]", static_cast<unsigned>(e.entity),
                                      static_cast<unsigned>(view.brushes[e.entity].model),
                                      static_cast<unsigned>(e.surface), tex);
                    else
                        std::snprintf(out, size, "s%u[%s]", static_cast<unsigned>(e.surface), tex);
                }
            }

            /// Where the brush of entry `e` stands, and whether it is turned
            /// (then its planes are not worked out here).
            bool brushPos(const lc::IdEntry &e, const fx *&pos)
            {
                const hldata::BrushState *states = game.brushStates();
                const hldata::Brush &brush = level.view.brushes[e.entity];
                pos = states != nullptr ? states[e.entity].pos : brush.origin;
                return states == nullptr ||
                       (states[e.entity].angles[0] == 0 && states[e.entity].angles[1] == 0 &&
                        states[e.entity].angles[2] == 0);
            }

            /// ID `id`'s plane in the world (Q12 normal, distance): false if
            /// it has none here.
            bool planeOf(int id, fx normal[3], fx &dist)
            {
                if (id < lc::kIdFirst || id >= tableCount || table[id].kind == lc::kKindNone)
                    return false;
                const lc::IdEntry &e = table[id];
                const hldata::LevelView &view = level.view;
                const std::uint32_t planeIndex = view.surfaces[e.surface].planeRef & hldata::kSurfacePlaneMask;
                const hldata::Plane &plane = view.planes[planeIndex];
                for (int k = 0; k < 3; ++k)
                    normal[k] = plane.normal[k] >> 18;
                dist = plane.dist;
                if (e.kind == lc::kKindBrush)
                {
                    // (Its own plane turned as the brush is -- world = m *
                    // local -- and moved where it stands.)
                    const fx *pos = nullptr;
                    if (!brushPos(e, pos))
                    {
                        std::int32_t m[9];
                        hldata::anglesToAxes(game.brushStates()[e.entity].angles, m);
                        const fx local[3] = {normal[0], normal[1], normal[2]};
                        for (int i = 0; i < 3; ++i)
                            normal[i] = static_cast<fx>((static_cast<std::int64_t>(m[i * 3]) * local[0] +
                                                         static_cast<std::int64_t>(m[i * 3 + 1]) * local[1] +
                                                         static_cast<std::int64_t>(m[i * 3 + 2]) * local[2]) >>
                                                        hldata::kNormalShift);
                    }
                    dist += static_cast<fx>((static_cast<std::int64_t>(normal[0]) * pos[0] +
                                             static_cast<std::int64_t>(normal[1]) * pos[1] +
                                             static_cast<std::int64_t>(normal[2]) * pos[2]) >>
                                            12);
                }
                return true;
            }

            /// The ray from the eye through a pixel's middle (Q12; not of
            /// unit length), and its length.
            float pixelRay(int x, int y, fx dir[3])
            {
                const float across = (2.0f * (static_cast<float>(x) + 0.5f)) / lc::kWidth - 1.0f;
                const float down = 1.0f - (2.0f * (static_cast<float>(y) + 0.5f)) / lc::kHeight;
                const float tx = std::tan(static_cast<float>(camera.fovDrawnAcross) * 3.14159265f / 360.0f);
                const float ty = std::tan(static_cast<float>(camera.fovDegrees) * 3.14159265f / 360.0f);
                float length = 0;
                for (int k = 0; k < 3; ++k)
                {
                    const float d = static_cast<float>(camera.forward[k]) + static_cast<float>(camera.right[k]) * across * tx +
                                    static_cast<float>(camera.up[k]) * down * ty;
                    dir[k] = static_cast<fx>(d);
                    length += (d / 4096.0f) * (d / 4096.0f);
                }
                return std::sqrt(length);
            }

            /// How far along the ray through (x, y) ID `id`'s plane is
            /// (units); false if it has none or the ray misses it.
            bool distanceAt(int id, int x, int y, float &units, float *at = nullptr)
            {
                fx normal[3], dist = 0, dir[3];
                if (!planeOf(id, normal, dist))
                    return false;
                const float length = pixelRay(x, y, dir);
                fx along = 0;
                if (!lc::rayHit(camera.pos, dir, normal, dist, along) || along <= 0)
                    return false;
                units = static_cast<float>(along) / 4096.0f * length;
                if (at != nullptr)
                    for (int k = 0; k < 3; ++k)
                        at[k] = (static_cast<float>(camera.pos[k]) +
                                 static_cast<float>(dir[k]) * (static_cast<float>(along) / 4096.0f)) /
                                4096.0f;
                return true;
            }

            /// The pull the lamp gives ID `id`'s light seen along the ray
            /// through (x, y): 4096ths of the distance.
            int pullAt(int id, int x, int y)
            {
                fx normal[3], dist = 0, dir[3];
                if (!planeOf(id, normal, dist))
                    return 0;
                const float length = pixelRay(x, y, dir) * 4096.0f;
                const float dot = (static_cast<float>(normal[0]) * dir[0] + static_cast<float>(normal[1]) * dir[1] +
                                   static_cast<float>(normal[2]) * dir[2]) /
                                  4096.0f;
                const int cosine = static_cast<int>(std::fabs(dot) / length * 4096.0f);
                return pull(hldata::lampPull(cosine));
            }

            // ---- The box test round a hole.

            /// The geometry engine's BOX_TEST: whether any of the box
            /// (vertex numbers) is in the view as the hardware clips it.
            bool boxInView(const std::int16_t *mins, const std::int16_t *maxs)
            {
                auto pair = [](int lo, int hi) -> std::uint32_t {
                    return (static_cast<std::uint32_t>(lo) & 0xFFFF) | (static_cast<std::uint32_t>(hi) << 16);
                };
                GFX_BOX_TEST = pair(mins[0], mins[1]);
                GFX_BOX_TEST = pair(mins[2], maxs[0] - mins[0]);
                GFX_BOX_TEST = pair(maxs[1] - mins[1], maxs[2] - mins[2]);
                while (GFX_STATUS & GFX_STATUS_TEST_BUSY)
                {
                }
                return (GFX_STATUS & BIT(1)) != 0;
            }

            /// The clip matrix times one that blows `window` pixels round
            /// (x, y) up to the whole view: false if it does not fit 20.12.
            bool pickMatrix(const int *clip, int x, int y, int window, m4x4 &out)
            {
                const std::int64_t sx = (static_cast<std::int64_t>(lc::kWidth) << 12) / window;
                const std::int64_t sy = (static_cast<std::int64_t>(lc::kHeight) << 12) / window;
                const std::int64_t cx = ((2 * x + 1) * 4096LL) / lc::kWidth - 4096;
                const std::int64_t cy = 4096 - ((2 * y + 1) * 4096LL) / lc::kHeight;
                // Row vectors: clip' = clip x pick; pick's columns x and y
                // scaled, its last row the shift.
                std::int64_t pick[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, 4096, 0, -(sx * cx) >> 12, -(sy * cy) >> 12, 0,
                                         4096};
                for (int row = 0; row < 4; ++row)
                    for (int column = 0; column < 4; ++column)
                    {
                        std::int64_t sum = 0;
                        for (int k = 0; k < 4; ++k)
                            sum += static_cast<std::int64_t>(clip[row * 4 + k]) * pick[k * 4 + column];
                        sum >>= 12;
                        if (sum > 0x7FFFFFFF || sum < -0x7FFFFFFF)
                            return false;
                        out.m[row * 4 + column] = static_cast<int>(sum);
                    }
                return true;
            }

            /// Liquid surface `s`'s box in the world's vertex numbers, if it
            /// was drawn this pass and has one here.
            bool liquidBox(std::uint32_t s, std::int16_t mins[3], std::int16_t maxs[3])
            {
                const hldata::LevelView &view = level.view;
                const lc::IdEntry &e = table[lc::kIdFirst + s];
                if (e.kind == lc::kKindWorld)
                {
                    const std::uint32_t *bits = worldDraw.chosenBits();
                    if ((s >> 5) >= worldDraw.chosenWordCount() || !(bits[s >> 5] >> (s & 31) & 1))
                        return false;
                }
                else if (e.kind != lc::kKindBrush || !worldDraw.checkBrushDrawn(e.entity))
                    return false;
                const hldata::Surface &surface = view.surfaces[s];
                if (!hldata::gxStreamBounds(level.gxAt(surface), surface.gxWords, mins, maxs))
                    return false;
                if (e.kind == lc::kKindBrush)
                {
                    const fx *pos = nullptr;
                    if (!brushPos(e, pos))
                        return false;
                    for (int k = 0; k < 3; ++k)
                    {
                        const int lo = mins[k] + (pos[k] >> 10), hi = maxs[k] + (pos[k] >> 10);
                        if (lo < -32768 || hi > 32767)
                            return false;
                        mins[k] = static_cast<std::int16_t>(lo);
                        maxs[k] = static_cast<std::int16_t>(hi);
                    }
                }
                return hldata::gxBoxFits(mins, maxs);
            }

            /// The liquid surfaces whose box is in the view `window` pixels
            /// round (x, y) blows up to the whole of it (the box test, under
            /// the clip matrix `clip`): how many, the first in `first`.
            /// `window` 0 if no window up to 64 fits the matrix.
            int pickLiquids(const int *clip, int x, int y, int &first, int &window)
            {
                first = 0;
                m4x4 pick;
                window = 4;
                while (window <= 64 && !pickMatrix(clip, x, y, window, pick))
                    window *= 2;
                if (window > 64)
                {
                    window = 0;
                    return 0;
                }
                int hits = 0;
                glMatrixMode(GL_PROJECTION);
                glPushMatrix();
                glLoadMatrix4x4(&pick);
                glMatrixMode(GL_MODELVIEW);
                glPushMatrix();
                glLoadIdentity();
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE,
                               static_cast<NEA_OtherFormatEnum>(NEA_MODULATION | NEA_RENDER_FAR_CLIPPED |
                                                                NEA_RENDER_ONEA_DOT_POLYS));
                GFX_BEGIN = 0;
                GFX_END = 0;
                for (int id = lc::kIdFirst; id < tableCount; ++id)
                {
                    if (!(table[id].flags & lc::kFlagLiquid))
                        continue;
                    std::int16_t mins[3], maxs[3];
                    if (!liquidBox(static_cast<std::uint32_t>(id - lc::kIdFirst), mins, maxs) || !boxInView(mins, maxs))
                        continue;
                    ++hits;
                    if (first == 0)
                        first = id;
                }
                glPopMatrix(1);
                glMatrixMode(GL_PROJECTION);
                glPopMatrix(1);
                glMatrixMode(GL_MODELVIEW);
                return hits;
            }

            /// The clip matrix of the world as the pass drew it.
            void worldClip(int *clip)
            {
                camera.apply();
                glGetFixed(GL_GET_MATRIX_CLIP, clip);
            }

            /// Each hole listed: the liquid round it, by its neighbours and
            /// by the box test there; and where that liquid's plane is.
            void noteRuns(int listed)
            {
                int clip[16];
                worldClip(clip);
                for (int n = 0; n < listed; ++n)
                {
                    const lc::HoleRun &run = runs[n];
                    RunNote &note = notes[n];
                    note = RunNote{};
                    for (int k = 0; k < run.nearCount; ++k)
                        if (run.near[k] >= lc::kIdFirst && run.near[k] < tableCount &&
                            (table[run.near[k]].flags & lc::kFlagLiquid))
                            note.liquid = run.near[k];
                    int boxed = 0;
                    note.boxHits = pickLiquids(clip, run.x, run.y, boxed, note.window);
                    if (note.liquid == 0)
                        note.liquid = boxed;
                    float units = 0;
                    if (note.liquid != 0)
                        note.placed = distanceAt(note.liquid, run.x, run.y, units, note.at);
                }
            }

            /// The box test at the picture's middle, beside what P0 drew
            /// there: that the test finds the liquid in view (a line of the
            /// log each check).
            void noteMiddle(std::FILE *log)
            {
                if (log == nullptr)
                    return;
                constexpr int x = lc::kWidth / 2, y = lc::kHeight / 2;
                int clip[16];
                worldClip(clip);
                int first = 0, window = 0;
                const int hits = pickLiquids(clip, x, y, first, window);
                char drawn[64], boxed[64];
                describe(pictureA[y * lc::kWidth + x], drawn, sizeof(drawn));
                describe(first, boxed, sizeof(boxed));
                std::fprintf(log, "middle: drawn %s; liquid boxes there %d (window %d)%s%s\n", drawn, hits, window,
                             hits > 0 ? ", first " : "", hits > 0 ? boxed : "");
            }

            // ---- The passes.

            void drawPass()
            {
                camera.apply();
                worldDraw.checkDraw(passNow);
            }

            /// The self-test: 32 x 32 flat cells, each an ID's colour, filling
            /// the view.
            void drawSelfTest()
            {
                glMatrixMode(GL_PROJECTION);
                glLoadIdentity();
                glMatrixMode(GL_MODELVIEW);
                glLoadIdentity();
                GFX_TEX_FORMAT = 0;
                NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), NEA_CULL_NONE, NEA_MODULATION);
                constexpr int kStepX = 8192 / lc::kSelfColumns, kStepY = 8192 / lc::kSelfRows;
                glBegin(GL_QUADS);
                for (int row = 0; row < lc::kSelfRows; ++row)
                    for (int column = 0; column < lc::kSelfColumns; ++column)
                    {
                        GFX_COLOR = lc::colourOf(lc::selfTestId(row * lc::kSelfColumns + column));
                        const int x0 = -4096 + column * kStepX, y0 = 4096 - row * kStepY;
                        glVertex3v16(static_cast<v16>(x0), static_cast<v16>(y0), 0);
                        glVertex3v16(static_cast<v16>(x0), static_cast<v16>(y0 - kStepY), 0);
                        glVertex3v16(static_cast<v16>(x0 + kStepX), static_cast<v16>(y0 - kStepY), 0);
                        glVertex3v16(static_cast<v16>(x0 + kStepX), static_cast<v16>(y0), 0);
                    }
                glEnd();
            }

            bool take(int pass, std::uint16_t *into)
            {
                passNow = pass;
                NEA_Process(drawPass);
                if (!frameFreeze.capture3D(into))
                    return false;
                lc::decodeCapture(into);
                return true;
            }

            // ---- What is written.

            void writePicture(std::FILE *log, int number)
            {
                char name[32];
                std::snprintf(name, sizeof(name), "lampcheck-%03d.bmp", number);
                std::FILE *file = std::fopen(global.dataPath(name).c_str(), "wb");
                if (file == nullptr)
                {
                    say(log, "picture: not written\n");
                    return;
                }
                std::uint8_t header[54];
                lc::pictureHeader(header);
                std::fwrite(header, 1, sizeof(header), file);
                static std::uint8_t row[lc::kWidth * 3];
                for (int y = lc::kHeight - 1; y >= 0; --y)
                {
                    for (int x = 0; x < lc::kWidth; ++x)
                    {
                        const int i = y * lc::kWidth + x;
                        const std::uint32_t c = lc::pictureColour(classes[i], pictureA[i]);
                        row[x * 3 + 0] = static_cast<std::uint8_t>(c);
                        row[x * 3 + 1] = static_cast<std::uint8_t>(c >> 8);
                        row[x * 3 + 2] = static_cast<std::uint8_t>(c >> 16);
                    }
                    std::fwrite(row, 1, sizeof(row), file);
                }
                std::fclose(file);
                if (log != nullptr)
                    std::fprintf(log, "picture %s\n", name);
            }

            void writeLamp(std::FILE *log)
            {
                if (log == nullptr)
                    return;
                const std::uint32_t *t = result.totals;
                std::fprintf(log,
                             "lamp: lit %lu depth-hole %lu (edge %lu) grid-hole %lu seam-hole %lu paint-over %lu (edge %lu) "
                             "fight %lu skipped %lu surfaces %d%s\n",
                             static_cast<unsigned long>(t[lc::kClassLit]), static_cast<unsigned long>(t[lc::kClassDepthHole]),
                             static_cast<unsigned long>(t[lc::kClassDepthHoleEdge]),
                             static_cast<unsigned long>(t[lc::kClassGridHole]), static_cast<unsigned long>(t[lc::kClassSeamHole]),
                             static_cast<unsigned long>(t[lc::kClassOver]),
                             static_cast<unsigned long>(t[lc::kClassOverEdge]), static_cast<unsigned long>(t[lc::kClassFight]),
                             static_cast<unsigned long>(t[lc::kClassSkipped]), result.surfaceCount,
                             result.full ? "+" : "");
                const WorldDraw::CheckLampNote &note = worldDraw.checkLampNote();
                std::fprintf(log, "lamp pass: %d surfaces lit (%d on brushes; %d solid brushes drawn) polygons %d of %d%s\n",
                             note.surfaces, note.brushSurfaces, note.brushes, note.polygons, note.most,
                             note.full ? ", out of room" : "");
                // The worst sixteen.
                bool listed[lc::kTallyMost] = {};
                for (int rank = 0; rank < 16 && rank < result.surfaceCount; ++rank)
                {
                    int worst = -1;
                    for (int n = 0; n < result.surfaceCount; ++n)
                        if (!listed[n] && (worst < 0 || lc::tallyWrong(result.surfaces[n]) >
                                                            lc::tallyWrong(result.surfaces[worst])))
                            worst = n;
                    if (worst < 0)
                        break;
                    listed[worst] = true;
                    const lc::SurfaceTally &s = result.surfaces[worst];
                    char what[64], onto[64];
                    describe(s.id, what, sizeof(what));
                    std::fprintf(log, "  %s lit %lu depth %lu/%lu grid %lu seam %lu over %lu/%lu fight %lu", what,
                                 static_cast<unsigned long>(s.count[lc::kClassLit]),
                                 static_cast<unsigned long>(s.count[lc::kClassDepthHole]),
                                 static_cast<unsigned long>(s.count[lc::kClassDepthHoleEdge]),
                                 static_cast<unsigned long>(s.count[lc::kClassGridHole]),
                                 static_cast<unsigned long>(s.count[lc::kClassSeamHole]),
                                 static_cast<unsigned long>(s.count[lc::kClassOver]),
                                 static_cast<unsigned long>(s.count[lc::kClassOverEdge]),
                                 static_cast<unsigned long>(s.count[lc::kClassFight]));
                    if (s.onto != 0)
                    {
                        describe(s.onto, onto, sizeof(onto));
                        std::fprintf(log, " onto %s at %u %u", onto, static_cast<unsigned>(s.overX),
                                     static_cast<unsigned>(s.overY));
                        // How far in front of the wall what it landed on
                        // stands, there, and how far the light is pulled.
                        float behind = 0, front = 0;
                        if (distanceAt(s.id, s.overX, s.overY, behind) && distanceAt(s.onto, s.overX, s.overY, front))
                        {
                            char gap[16], reach[16];
                            hundredths(behind - front, gap, sizeof(gap));
                            hundredths(behind * static_cast<float>(pullAt(s.id, s.overX, s.overY)) / 4096.0f, reach,
                                       sizeof(reach));
                            std::fprintf(log, " gap %s u pull %s u", gap, reach);
                        }
                    }
                    std::fputc('\n', log);
                }
            }

            void writeHoles(std::FILE *log, int found, int listed)
            {
                if (log == nullptr)
                    return;
                int cracks = 0, liquid = 0;
                for (int n = 0; n < listed; ++n)
                {
                    cracks += runs[n].crack ? 1 : 0;
                    liquid += runs[n].crack && notes[n].liquid != 0 ? 1 : 0;
                }
                std::fprintf(log, "holes: %d found, %d listed, cracks %d (by a liquid %d)\n", found, listed, cracks,
                             liquid);
                // By a liquid first, then other cracks, then the wide.
                for (int order = 0; order < 3; ++order)
                    for (int n = 0; n < listed; ++n)
                    {
                        const lc::HoleRun &run = runs[n];
                        const RunNote &note = notes[n];
                        const int kind = run.crack ? (note.liquid != 0 ? 0 : 1) : 2;
                        if (kind != order)
                            continue;
                        std::fprintf(log, "  %s %u %u px %lu box %u..%u %u..%u", run.crack ? "crack" : "hole",
                                     static_cast<unsigned>(run.x), static_cast<unsigned>(run.y),
                                     static_cast<unsigned long>(run.pixels), static_cast<unsigned>(run.minX),
                                     static_cast<unsigned>(run.maxX), static_cast<unsigned>(run.minY),
                                     static_cast<unsigned>(run.maxY));
                        char what[64];
                        if (note.liquid != 0)
                        {
                            describe(note.liquid, what, sizeof(what));
                            std::fprintf(log, " liquid %s", what);
                            if (note.placed)
                            {
                                char x[16], y[16], z[16];
                                hundredths(note.at[0], x, sizeof(x));
                                hundredths(note.at[1], y, sizeof(y));
                                hundredths(note.at[2], z, sizeof(z));
                                std::fprintf(log, " at %s %s %s", x, y, z);
                            }
                        }
                        std::fprintf(log, " boxes %d window %d near", note.boxHits, note.window);
                        for (int k = 0; k < run.nearCount; ++k)
                        {
                            describe(run.near[k], what, sizeof(what));
                            std::fprintf(log, " %s", what);
                        }
                        std::fputc('\n', log);
                    }
            }

            int freePictureNumber()
            {
                for (int n = checks; n < 1000; ++n)
                {
                    char name[32];
                    std::snprintf(name, sizeof(name), "lampcheck-%03d.bmp", n);
                    std::FILE *file = std::fopen(global.dataPath(name).c_str(), "rb");
                    if (file == nullptr)
                        return n;
                    std::fclose(file);
                }
                return 999;
            }

            void run(const char *map, int scripted)
            {
                std::FILE *log = std::fopen(global.dataPath("lampcheck.txt").c_str(), "a");
                if (!isDSiMode())
                {
                    if (!dsNoted)
                        say(log, "lampcheck: DSi only\n");
                    dsNoted = true;
                    if (log != nullptr)
                        std::fclose(log);
                    return;
                }
                if (!level.loaded() || worldDraw.chosenBits() == nullptr || frameFreeze.frozen() || bankD.lent())
                {
                    say(log, "lampcheck: nothing to check now\n");
                    if (log != nullptr)
                        std::fclose(log);
                    return;
                }
                const int number = freePictureNumber();
                checks = number + 1;
                if (log != nullptr)
                {
                    std::fprintf(log, "\nlampcheck %d map %s view %ld %ld %ld %d %d (%s) lamp %s\n", number, map,
                                 static_cast<long>(camera.pos[0] >> 12), static_cast<long>(camera.pos[1] >> 12),
                                 static_cast<long>(camera.pos[2] >> 12), (camera.yaw * 360) >> 16,
                                 (camera.pitch * 360) / 65536, scripted >= 0 ? "script" : "button",
                                 game.lampLit ? "lit" : "not lit");
                    if (pullScale != 256)
                        std::fprintf(log, "pull %d%%\n", pullScale * 100 / 256);
                }
                fillTable();

                Global::waitVBlank();
                bankD.lend();
                const std::uint32_t control = GFX_CONTROL;
                GFX_CONTROL = control & ~static_cast<std::uint32_t>(GL_ANTIALIAS | GL_OUTLINE | GL_FOG | GL_BLEND);
                NEA_ClearColorSet(0, 31, 63);

                if (!selfTested)
                {
                    NEA_Process(drawSelfTest);
                    if (frameFreeze.capture3D(pictureA))
                    {
                        // (The first cells wrong, as drawn and as captured:
                        // what a console does to a colour.)
                        int shown = 0;
                        for (int cell = 0; cell < lc::kSelfColumns * lc::kSelfRows && shown < 8; ++cell)
                        {
                            const int x = (cell % lc::kSelfColumns) * lc::kSelfCellWidth + lc::kSelfCellWidth / 2;
                            const int y = (cell / lc::kSelfColumns) * lc::kSelfCellHeight + lc::kSelfCellHeight / 2;
                            const std::uint16_t want = lc::colourOf(lc::selfTestId(cell));
                            const std::uint16_t got = pictureA[y * lc::kWidth + x];
                            if ((got & 0x7FFF) != want && log != nullptr)
                            {
                                std::fprintf(log, "selftest cell %d at %d %d drawn %04x captured %04x\n", cell, x, y, want,
                                             got);
                                ++shown;
                            }
                        }
                        lc::decodeCapture(pictureA);
                        selfWrong = lc::selfTestWrong(pictureA);
                    }
                    selfTested = true;
                }
                if (log != nullptr)
                {
                    if (selfWrong == 0)
                        std::fprintf(log, "selftest ok\n");
                    else if (selfWrong < 0)
                        std::fprintf(log, "selftest: not captured\n");
                    else
                        std::fprintf(log, "selftest bad %d of %d: nothing checked\n", selfWrong,
                                     lc::kSelfColumns * lc::kSelfRows);
                }

                if (selfWrong == 0)
                {
                    std::memset(classes, 0, sizeof(classes));
                    int listed = 0, found = 0;
                    bool taken = take(kPassFull, pictureA);
                    if (taken)
                    {
                        noteMiddle(log);
                        found = lc::findHoles(pictureA, classes, pictureC, runs, kRunsMost, listed);
                        noteRuns(listed);
                    }
                    taken = taken && take(kPassOpaque, pictureA) && take(kPassLamp, pictureB) &&
                            take(kPassLampOver, pictureC);
                    if (!taken)
                        say(log, "capture failed: nothing checked\n");
                    else
                    {
                        lc::classifyLamp(pictureA, pictureB, pictureC, table, tableCount, classes, result);
                        if (game.lampLit)
                            writeLamp(log);
                        writeHoles(log, found, listed);
                        writePicture(log, number);
                    }
                }

                GFX_CONTROL = control;
                worldDraw.checkClearBack();
                bankD.giveBack();
                if (log != nullptr)
                    std::fclose(log);
            }

            /// The player put at a scripted view, the lamp on and full.
            void place(const View &v)
            {
                hldata::PlayerState &state = player.state;
                state.origin[0] = hldata::fxFromInt(v.x);
                state.origin[1] = hldata::fxFromInt(v.y);
                state.origin[2] = hldata::fxFromInt(v.z) - state.viewHeight; // (the log gives the eye's)
                for (fx &s : state.velocity)
                    s = 0;
                camera.yaw = static_cast<std::uint16_t>((v.yaw * 65536) / 360);
                camera.pitch = static_cast<std::int16_t>((v.pitch * 65536) / 360);
                game.lamp.on = true;
                game.lamp.charge = hldata::kLampFull;
            }

            /// Whether the eye is at `v`, looking its way.
            bool there(const View &v)
            {
                const long dx = (camera.pos[0] >> 12) - v.x, dy = (camera.pos[1] >> 12) - v.y,
                           dz = (camera.pos[2] >> 12) - v.z;
                const int yaw = (camera.yaw * 360) >> 16;
                const int turn = ((yaw - v.yaw) % 360 + 360) % 360;
                return dx > -16 && dx < 16 && dy > -16 && dy < 16 && dz > -16 && dz < 16 && (turn <= 1 || turn >= 359);
            }
        } // namespace

        bool addView(int x, int y, int z, int yawDegrees, int pitchDegrees)
        {
            if (viewCount >= kViewsMost)
                return false;
            views[viewCount++] = View{x, y, z, yawDegrees, pitchDegrees};
            return true;
        }

        void setPull(int percent)
        {
            pullScale = percent < 0 ? 0 : percent * 256 / 100;
        }

        int pull(int lampPull)
        {
            return (lampPull * pullScale) >> 8;
        }

        std::uint16_t surfaceColour(std::uint32_t index)
        {
            const std::uint32_t id = lc::kIdFirst + index;
            return lc::colourOf(id < static_cast<std::uint32_t>(lc::kIdEnd) ? static_cast<int>(id) : lc::kIdWorldFlat);
        }

        void send(const std::uint32_t *words, int count, std::uint16_t colour)
        {
            // How many words each command takes after it.
            auto params = [](std::uint32_t code) -> int {
                switch (code)
                {
                case 0x00: case 0x11: case 0x15: case 0x41: return 0;
                case 0x16: case 0x18: return 16;
                case 0x17: case 0x19: return 12;
                case 0x1A: return 9;
                case 0x1B: case 0x1C: case 0x70: return 3;
                case 0x23: case 0x71: return 2;
                case 0x34: return 32;
                default: return 1;
                }
            };
            GFX_COLOR = colour;
            int at = 0;
            while (at < count)
            {
                const std::uint32_t header = words[at++];
                GFX_FIFO = header;
                for (int k = 0; k < 4; ++k)
                {
                    const std::uint32_t code = (header >> (8 * k)) & 0xFF;
                    for (int n = params(code); n > 0 && at < count; --n, ++at)
                        GFX_FIFO = code == 0x20 ? colour : words[at];
                }
            }
        }

        void afterPass(const char *map)
        {
            // The script's views, one after another.
            if (viewAt < viewCount && level.loaded())
            {
                // (Counted while the eye is there: a map may show another
                // view for a while after it is loaded.)
                if (!there(views[viewAt]))
                    settle = -1;
                else if (settle < 0)
                    settle = kSettlePasses;
                if (settle > 0 && --settle == 0)
                {
                    run(map, viewAt);
                    settle = -1;
                    if (++viewAt == viewCount)
                    {
                        if (std::FILE *done = std::fopen(global.dataPath("lampcheck.done").c_str(), "w"))
                            std::fclose(done);
                    }
                }
                if (viewAt < viewCount)
                    place(views[viewAt]);
            }
            // L, R and Select held: once each time they are. (Select is the
            // lamp's key as well: it is put back as it was, and the check
            // waits two passes for it.)
            constexpr std::uint32_t kCombo = KEY_L | KEY_R | KEY_SELECT;
            const bool combo = (keysHeld() & kCombo) == kCombo;
            if (combo && !comboHeld && comboWait < 0)
            {
                comboLamp = lampWas;
                comboWait = 2;
            }
            comboHeld = combo;
            if (comboWait >= 0)
            {
                game.lamp.on = comboLamp;
                if (comboWait-- == 0)
                    run(map, -1);
            }
            lampWas = game.lamp.on;
        }
    } // namespace lampcheck
} // namespace hlrt
#endif
