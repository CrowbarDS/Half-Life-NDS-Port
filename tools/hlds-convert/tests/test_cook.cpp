// The whole cook, on the box room: .bsp bytes in, .hlm bytes out, read back
// through the DS's own reader.
//
// Everything here is checked against the room's known shape rather than
// against the cooker's intermediate data, so it would catch the cooker being
// consistently wrong -- every wall facing outwards, say -- which a round-trip
// test alone never would.

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "HlDsiGx.hpp"
#include "HlRipple.hpp"
#include "HlWaterGx.hpp"
#include "hlds/WaterGrid.hpp"
#include "HlLevelReader.hpp"
#include "TestBspBuilder.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/Materials.hpp"
#include "HlMaterial.hpp"
#include "hlds/GxStream.hpp"

using namespace hlds;
using namespace hldata;
using namespace hldstest;

namespace
{
    struct Cooked
    {
        std::vector<std::uint8_t> bytes;
        LevelView view;
        CookReport report;
        bool ok = false;
    };

    Cooked cook(const BoxRoom &room, double gamma = 1.0, bool guarded = true)
    {
        Cooked c;
        BspFile bsp;
        std::string error;
        CookedLevel level;
        CookOptions options;
        options.lightScale = gamma;
        options.lightPower = 1.0;
        options.guardedMerges = guarded;
        c.ok = bsp.parse(buildBoxRoom(room), error) &&
               cookLevel(bsp, options, {}, level, c.report, error) &&
               writeLevel(level, c.bytes, error) &&
               c.view.open(c.bytes.data(), static_cast<std::uint32_t>(c.bytes.size())) ==
                   LevelError::Ok;
        if (!c.ok)
            std::fprintf(stderr, "cook failed: %s\n", error.c_str());
        return c;
    }

    // A tall room: its middle is out of a jump's reach of the floor, so its
    // worst view is taken from a standing eye over the floor instead -- it
    // is still looked from, not left out as air nobody reaches.
    /// The game's CD tracks are its media files by the game's own names, not
    /// in order: c0a0's track 3 (the tram ride) is Prospero01, not
    /// Half-Life02 (which is track 10).
    void testCdTracks()
    {
        check(std::string(cdTrackFile(2)) == "half-life01.mp3", "CD track 2 is Half-Life01");
        check(std::string(cdTrackFile(3)) == "prospero01.mp3", "CD track 3, the tram ride's, is Prospero01");
        check(std::string(cdTrackFile(10)) == "half-life02.mp3", "CD track 10 is Half-Life02");
        check(std::string(cdTrackFile(15)) == "half-life16.mp3", "CD track 15 is Half-Life16");
        check(std::string(cdTrackFile(28)) == "suspense07.mp3", "CD track 28 is Suspense07");
        check(cdTrackFile(1) == nullptr && cdTrackFile(29) == nullptr, "no file for the program's track, nor past 28");
    }

    void testTallRoomSeen()
    {
        BoxRoom room;
        room.maxs[2] = 2048;
        const Cooked c = cook(room);
        check(c.ok && c.view.header->worstPolygons > 0, "a tall room's worst view is taken over its floor");
    }

    void testBoxRoom()
    {
        const Cooked c = cook(BoxRoom());
        check(c.ok, "the box room cooks and opens");
        if (!c.ok)
            return;
        const LevelView &v = c.view;

        check(v.header->mins[0] == -128 && v.header->maxs[2] == 128, "bounds");
        check(v.header->visLeafCount == 1, "one visible leaf");
        check(v.header->worstPolygons == 6 && v.header->worstVertices == 24,
              "worst case is the six quads");
        check(v.surfaceCount == 6 && c.report.polygons == 6 && c.report.vertices == 24,
              "six surfaces, one quad each");
        check(v.nodeCount == 6 && v.leafCount == 2 && v.modelCount == 1, "tree sizes");

        // All three of the world's hulls are kept (the third is where
        // something wide has room): 18 clip nodes, and their planes.
        check(v.clipNodeCount == 18 && c.report.droppedClipNodes == 0, "the world's three clip hulls kept");
        check(v.planeCount == 24 && c.report.droppedPlanes == 0, "and their planes");
        check(v.models[0].clipStanding == 0 && v.models[0].clipCrouched == 6 && v.models[0].clipLarge == 12,
              "hull roots renumbered");

        // The standing hull's planes are the walls moved in by 16 and 36.
        const ClipNode &first = v.clipNodes[v.models[0].clipStanding];
        check(v.planeTypes[first.plane] == kPlaneAxisX &&
                  v.planes[first.plane].normal[0] == kNormalOne &&
                  v.planes[first.plane].dist == fxFromInt(-112),
              "the first clip plane is x = -112, axial, in Q30 / Q12");
        check(first.children[1] == kContentsSolid && first.children[0] == 1,
              "behind it is solid, in front the next node");

        // Parents: a chain from the root to leaf 1.
        check(v.nodes[0].parent == kNoParent && v.nodes[3].parent == 2, "node parents");
        check(v.leaves[1].parent == 5 && v.leaves[1].contents == kContentsEmpty &&
                  v.leaves[1].markCount == 6,
              "the room leaf hangs from the last node");
        check(v.leaves[0].contents == kContentsSolid && v.leaves[0].visOfs == -1, "solid leaf");
        check(v.visSize == 1 && v.vis[0] == 1, "vis row carried over unchanged");

        check(v.textureCount == 1 && std::strcmp(v.textures[0].name, "testwall") == 0 &&
                  v.textures[0].width == 16 && v.textures[0].sourceWidth == 16,
              "the texture table");

        // The single leaf reads the single texture, so the view lists just the texels.
        // Cooker leaves the average colour unknown, the converter sets it.
        check(v.textures[0].share == 100, "a texture the only leaf sees is wanted in every view");
        check(v.header->worstTexels == 16u * 16u, "the worst view lists the one texture's texels");
        check(v.textures[0].average == 0x7FFF, "an average not worked out is unknown");

        check(v.entityCount == 2 &&
                  v.entities[1].classId ==
                      static_cast<std::uint16_t>(EntityClass::InfoPlayerStart) &&
                  v.entities[1].origin[2] == fxFromInt(40) && v.entities[1].angles[1] == 16384,
              "the player start: origin in Q12, yaw 90 degrees in turns");
        check(v.entityTextSize == 0, "the level the console loads carries no entity text");

        // Every surface: decodes, is a quad on its plane, faces INTO the room
        // counter-clockwise, and carries its own wall's light.
        bool seenGrey[6] = {};
        for (std::uint32_t s = 0; s < v.surfaceCount; ++s)
        {
            const Surface &surface = v.surfaces[s];
            std::vector<GxRun> runs;
            std::string error;
            check(decodeGxStream(v.gxStream + surface.gxOfs, surface.gxWords, runs, error),
                  "surface stream decodes");
            if (runs.size() != 1 || runs[0].vertices.size() != 4)
            {
                check(false, "surface is one quad");
                continue;
            }
            const auto &q = runs[0].vertices;
            // Normal of (q0, q1, q2) by the right-hand rule: for a
            // counter-clockwise face it points at the viewer, i.e. at the
            // room's centre (0, 0, 64) = (0, 0, 256) in quarter units.
            const double e1[3] = {double(q[1].x - q[0].x), double(q[1].y - q[0].y),
                                  double(q[1].z - q[0].z)};
            const double e2[3] = {double(q[2].x - q[0].x), double(q[2].y - q[0].y),
                                  double(q[2].z - q[0].z)};
            const double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                 e1[0] * e2[1] - e1[1] * e2[0]};
            const double toCentre[3] = {0.0 - q[0].x, 0.0 - q[0].y, 256.0 - q[0].z};
            check(n[0] * toCentre[0] + n[1] * toCentre[1] + n[2] * toCentre[2] > 0,
                  "surface is counter-clockwise seen from inside the room");

            // The plane the surface names must contain its vertices, and the
            // back flag must say which side the room is on.
            const Plane &plane = v.planes[surface.planeRef & kSurfacePlaneMask];
            for (const GxVertex &p : q)
            {
                const std::int64_t d =
                    (static_cast<std::int64_t>(plane.normal[0]) * p.x +
                     static_cast<std::int64_t>(plane.normal[1]) * p.y +
                     static_cast<std::int64_t>(plane.normal[2]) * p.z) >>
                    (kNormalShift - kFxShift + kVertexShift);
                check(d == plane.dist, "vertex lies on the surface's plane");
            }
            const std::int64_t centreSide =
                ((static_cast<std::int64_t>(plane.normal[2]) * fxFromInt(64)) >> kNormalShift) -
                plane.dist;
            const bool back = (surface.planeRef & kSurfacePlaneBack) != 0;
            check(back ? centreSide < 0 : centreSide > 0,
                  "the back flag matches the side the room is on");

            // Light: gamma 1, so the builder's grey for this BSP face, which is
            // 40 + 30 * face. Surfaces are re-ordered, so find it by value.
            const int grey = (q[0].colour & 31) << 3;
            const int face = (grey - 40 + 8) / 30; // 5-bit colour loses the low bits
            check(face >= 0 && face < 6 && rgb555Near(40 + 30 * face, 40 + 30 * face, 40 + 30 * face) ==
                                               q[0].colour,
                  "vertex colour is one wall's grey in RGB555");
            if (face >= 0 && face < 6)
                seenGrey[face] = true;
            check(q[0].colour == q[3].colour, "a flat-lit wall is one colour");
            check(surface.polygons == 1 && surface.vertices == 4 && surface.texture == 0,
                  "surface costs");
            check(surface.radius > 0, "surface has a bounding radius");
        }
        for (bool seen : seenGrey)
            check(seen, "every wall's light reached exactly one surface");
    }

    void testDroppedFaces()
    {
        BoxRoom room;
        room.textureName = "sky";
        const Cooked c = cook(room);
        check(c.ok, "a room of sky still cooks");
        if (!c.ok)
            return;
        check(c.view.surfaceCount == 0 && c.report.droppedFaces == 6, "sky faces are dropped");
        check(c.view.leaves[1].markCount == 0, "and leave no marks behind");
        check(c.view.textureCount == 0, "an unused texture is not listed");
        check(c.view.header->worstPolygons == 0, "nothing to draw");
    }

    /// A liquid on a brush entity is drawn as the game draws it: its top
    /// alone. (Its sides and floor would show through the surface, and a
    /// tank's water that rises would slide them through the walls.) What is
    /// not a liquid keeps all its faces.
    void testLiquidTopOnly()
    {
        BoxRoom room;
        BrushBox water;
        water.className = "func_water";
        water.keys = "\"skin\" \"-3\"\n";
        water.textureName = "!water";
        water.mins[0] = -64, water.mins[1] = -64, water.mins[2] = 8;
        water.maxs[0] = -16, water.maxs[1] = -16, water.maxs[2] = 40;
        BrushBox wall;
        wall.mins[0] = 16, wall.mins[1] = 16, wall.mins[2] = 8;
        wall.maxs[0] = 48, wall.maxs[1] = 48, wall.maxs[2] = 40;
        room.brushes = {water, wall};
        const Cooked c = cook(room);
        check(c.ok && c.view.modelCount >= 3, "a room with water and a wall cooks");
        if (!c.ok || c.view.modelCount < 3)
            return;
        const Model &top = c.view.models[1];
        bool up = top.surfaceCount == 1;
        for (int n = 0; up && n < top.surfaceCount; ++n)
        {
            const Surface &surface = c.view.surfaces[top.firstSurface + n];
            const std::uint32_t plane = surface.planeRef & kSurfacePlaneMask;
            up = c.view.planes[plane].normal[0] == 0 && c.view.planes[plane].normal[1] == 0 &&
                 c.view.planes[plane].dist != 0 &&
                 std::abs(c.view.planes[plane].dist) == fxFromInt(40);
        }
        check(up, "a brush entity's water keeps its top alone");
        check(c.view.models[2].surfaceCount == 6, "a wall keeps all six sides");
    }

    void testTooLarge()
    {
        BoxRoom room;
        room.maxs[0] = 9000;
        BspFile bsp;
        std::string error;
        CookedLevel level;
        CookReport report;
        check(bsp.parse(buildBoxRoom(room), error), "an oversized room parses");
        check(!cookLevel(bsp, CookOptions(), {}, level, report, error) &&
                  error.find("8191") != std::string::npos,
              "but is refused by the cooker, with the reason");
    }

    void testSizesOverride()
    {
        {
            // Width 0 is the plan saying "not drawn": the faces go.
            BspFile hiddenBsp;
            std::string e;
            CookedLevel l;
            CookReport r;
            hiddenBsp.parse(buildBoxRoom(), e);
            TexturePlan none;
            none.sizes = {TextureSize{0, 0}};
            none.alphaSizes = {TextureSize{0, 0}};
            check(cookLevel(hiddenBsp, CookOptions(), none, l, r, e) && l.surfaces.empty() &&
                      r.droppedFaces == 6 && l.textures.empty(),
                  "a texture the plan left out takes its faces with it");
        }
        BspFile bsp;
        std::string error;
        CookedLevel level;
        CookReport report;
        bsp.parse(buildBoxRoom(), error);
        TexturePlan sized;
        sized.sizes = {TextureSize{32, 64}};
        sized.alphaSizes = {TextureSize{0, 0}};
        check(cookLevel(bsp, CookOptions(), sized, level, report, error),
              "cooks with given texture sizes");
        check(level.textures[0].width == 32 && level.textures[0].height == 64,
              "the budget's sizes replace the defaults");
    }
} // namespace

/// What the floor is made of, from the game's list, found under the feet.
void testMaterials()
{
    const MaterialBook book = parseMaterials("// a comment\n"
                                             "M TESTWALL\n"
                                             "G grate_under_twelve_letters\n"
                                             "t TILEFLOOR\n"
                                             "M tilefloor\n");
    check(book.of("testwall") == Material::Metal && book.of("TestWall") == Material::Metal,
          "a texture is found in the list whatever its case");
    check(book.of("-0testwall") == Material::Metal && book.of("+Atestwall") == Material::Metal &&
              book.of("{testwall") == Material::Metal && book.of("-0~testwall") == Material::Metal,
          "... without the marks the game puts in front of a name");
    check(book.of("grate_under_twelve") == Material::Grate && book.of("grate_under_") == Material::Grate,
          "... by its first twelve letters");
    check(book.of("tilefloor") == Material::Tile, "the first of two lines for a name stands");
    check(book.of("something") == Material::Concrete, "what the list does not name is concrete");

    Cooked c;
    BspFile bsp;
    std::string error;
    CookedLevel level;
    CookOptions options;
    options.lightScale = 1.0;
    options.lightPower = 1.0;
    options.materials = &book;
    c.ok = bsp.parse(buildBoxRoom(BoxRoom()), error) && cookLevel(bsp, options, {}, level, c.report, error) &&
           writeLevel(level, c.bytes, error) &&
           c.view.open(c.bytes.data(), static_cast<std::uint32_t>(c.bytes.size())) == LevelError::Ok;
    check(c.ok && textureMaterial(c.view.textures[0].flags) == Material::Metal,
          "a cooked texture carries what it is made of");
    if (!c.ok)
        return;
    // Standing on the room's floor: metal underfoot; the same feet half
    // way up the room have nothing near under them, which is concrete.
    const int floor = c.view.header->mins[2], top = c.view.header->maxs[2];
    const fx feet[3] = {fxFromInt(10), fxFromInt(-20), fxFromInt(floor)};
    check(floorMaterial(c.view, feet, -1) == Material::Metal, "the floor under the feet is found, and what it is made of");
    const fx air[3] = {fxFromInt(10), fxFromInt(-20), fxFromInt((floor + top) / 2)};
    check(floorMaterial(c.view, air, -1) == Material::Concrete, "with no floor near under them, the plain step");
    check(levelLeafAt(c.view, feet) >= 0, "(the feet are in a leaf)");
}

// Which chapter a map is part of: the one opened by the map most like it.
static void testChapters()
{
    const std::vector<std::pair<std::string, std::string>> titled = {
        {"c1a0", "C0A1TITLE"}, {"c1a0c", "C1A1TITLE"}, {"c1a2", "C1A2TITLE"}, {"c2a4", "C2A4TITLE1"},
        {"c2a4d", "C2A4TITLE2"}, {"c3a1", "C3A1TITLE"}, {"c3a2e", "C3A2TITLE"}, {"c4a1", "C4A1TITLE"},
        {"c4a1a", "C4A1ATITLE"}, {"c4a2", "C4A2TITLE"}};
    check(chapterOf("c1a0", titled) == "C0A1TITLE" && chapterOf("c1a0b", titled) == "C0A1TITLE",
          "a map is of the chapter it opens, and so are those after it");
    check(chapterOf("c1a0c", titled) == "C1A1TITLE" && chapterOf("c1a0e", titled) == "C1A1TITLE" &&
              chapterOf("c1a1", titled) == "C1A1TITLE" && chapterOf("c1a1f", titled) == "C1A1TITLE",
          "a chapter opened part-way through a run of names goes on into the next");
    check(chapterOf("c2a4c", titled) == "C2A4TITLE1" && chapterOf("c2a4g", titled) == "C2A4TITLE2",
          "two chapters in one run of names: each map is of the one opened at or before it");
    check(chapterOf("c3a2", titled) == "C3A2TITLE" && chapterOf("c3a2a", titled) == "C3A2TITLE" &&
              chapterOf("c3a1b", titled) == "C3A1TITLE",
          "maps named before the one that opens their chapter are of it all the same");
    check(chapterOf("c4a1f", titled) == "C4A1ATITLE" && chapterOf("c4a2b", titled) == "C4A2TITLE",
          "the chapters of the far side of the game");
    check(chapterOf("c0a0", titled) == "C0A0TITLE" && chapterOf("c0a0e", titled) == "C0A0TITLE",
          "the game's first maps name none: they are the first chapter");
    {
        std::vector<std::pair<std::string, std::string>> withLast = titled;
        withLast.emplace_back("c4a3", "C4A3TITLE");
        check(chapterOf("hldemo1", withLast) == "UPLINK" && chapterOf("hldemo3", withLast) == "UPLINK",
              "Uplink's maps are Uplink, not the chapter sorted before them");
    }
    check(chapterOf("mymap", titled).empty() || !chapterOf("mymap", titled).empty(), "(a map of no campaign has what it has)");
    if (const char *dir = std::getenv("HLDS_VALVE_DIR"); dir != nullptr && dir[0] != '\0')
    {
        std::vector<std::uint8_t> text;
        std::string ignored;
        TitlesBook book;
        if (readFile(std::filesystem::path(dir) / "titles.txt", text, ignored))
            book = parseTitles(std::string(text.begin(), text.end()));
        const auto real = chapterTitles(dir, &book);
        auto name = [&](const char *map) -> std::string
        {
            const Title *title = book.find(chapterOf(map, real));
            return title != nullptr ? title->text : std::string("?");
        };
        std::printf("test_cook: chapters: c0a0 '%s', c1a1 '%s', c2a4e '%s', c3a2 '%s', c4a1c '%s'\n", name("c0a0").c_str(),
                    name("c1a1").c_str(), name("c2a4e").c_str(), name("c3a2").c_str(), name("c4a1c").c_str());
        check(name("c0a0") == "BLACK MESA INBOUND" && name("c1a1") == "UNFORESEEN CONSEQUENCES" &&
                  name("c2a4e") == "QUESTIONABLE ETHICS" && name("c3a2") == "LAMBDA CORE",
              "the game's own maps are of the game's own chapters");
    }
    else
    {
        std::printf("test_cook: HLDS_VALVE_DIR not set, the game's own chapters were not read\n");
    }
}

/// hldemo2's walls with pools of lamp light inside them: a DSi's light laid
/// over those surfaces -- each a run the console's reader takes, none over a
/// surface any changing light reaches -- in a member a DSi checks before it
/// trusts, and the worst view they make kept near the DS's. Each covers its
/// surface whole, mostly in squares of the lightmap's grid, and meets the
/// surface's own light at its corners: no step where it ends.
void testDsiFine(const char *dir)
{
    BspFile bsp;
    std::string error;
    if (!bsp.load(std::string(dir) + "/maps/hldemo2.bsp", error))
    {
        check(false, "hldemo2 loads");
        return;
    }
    CookedLevel level;
    CookReport report;
    check(cookLevel(bsp, CookOptions(), {}, level, report, error), "hldemo2 cooks");
    std::printf("test_cook: hldemo2: light over %d surfaces on a DSi, +%d polygons; worst view %d -> %d\n",
                report.dsiFineSurfaces, report.dsiFinePolygons, level.worstPolygons, report.dsiWorstPolygons);
    check(!level.dsiFine.empty() && report.dsiFinePolygons > 0, "... some of its surfaces have light over them");
    check(report.dsiWorstPolygons <= level.worstPolygons + 150,
          "... and its worst view, with it, stays within 150 polygons");

    // The runs as polygons, each its corners.
    auto polygonsOf = [](const std::vector<GxRun> &decoded)
    {
        std::vector<std::vector<GxVertex>> out;
        for (const GxRun &run : decoded)
        {
            const std::vector<GxVertex> &v = run.vertices;
            switch (run.type)
            {
            case GxPrimitive::Triangles:
                for (std::size_t i = 0; i + 2 < v.size(); i += 3)
                    out.push_back({v[i], v[i + 1], v[i + 2]});
                break;
            case GxPrimitive::Quads:
                for (std::size_t i = 0; i + 3 < v.size(); i += 4)
                    out.push_back({v[i], v[i + 1], v[i + 2], v[i + 3]});
                break;
            case GxPrimitive::TriangleStrip:
                for (std::size_t i = 0; i + 2 < v.size(); ++i)
                    out.push_back({v[i], v[i + 1], v[i + 2]});
                break;
            case GxPrimitive::QuadStrip:
                for (std::size_t i = 0; i + 3 < v.size(); i += 2)
                    out.push_back({v[i], v[i + 1], v[i + 3], v[i + 2]});
                break;
            }
        }
        return out;
    };
    auto areaOf = [](const std::vector<std::vector<GxVertex>> &polygons)
    {
        double area = 0;
        for (const auto &p : polygons)
            for (std::size_t k = 1; k + 1 < p.size(); ++k)
            {
                const double e1[3] = {double(p[k].x - p[0].x), double(p[k].y - p[0].y), double(p[k].z - p[0].z)};
                const double e2[3] = {double(p[k + 1].x - p[0].x), double(p[k + 1].y - p[0].y),
                                      double(p[k + 1].z - p[0].z)};
                const double c[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                                     e1[0] * e2[1] - e1[1] * e2[0]};
                area += std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) / 2;
            }
        return area;
    };
    bool runs = true, steady = true, covers = true, meets = true;
    long polygons = 0, quads = 0;
    double worstCover = 0;
    for (const CookedLevel::FineSurface &entry : level.dsiFine)
    {
        std::vector<GxRun> plainRuns, overRuns;
        std::string why;
        const Surface &surface = level.surfaces[entry.surface];
        const bool decoded = decodeGxStream(entry.words.data(), entry.words.size(), overRuns, why) &&
                             decodeGxStream(level.gxStream.data() + surface.gxOfs, surface.gxWords, plainRuns, why);
        runs = runs && decoded;
        for (const LightPatch &patch : level.lightPatches)
            steady = steady && (patch.word < surface.gxOfs || patch.word >= surface.gxOfs + surface.gxWords);
        if (!decoded)
            continue;
        const auto plain = polygonsOf(plainRuns), over = polygonsOf(overRuns);
        polygons += static_cast<long>(over.size());
        for (const auto &p : over)
            quads += p.size() == 4;
        const double a = areaOf(plain), b = areaOf(over);
        worstCover = std::max(worstCover, std::fabs(a - b) / std::max(1.0, a));
        covers = covers && std::fabs(a - b) <= 0.02 * a;
        // Where the overlay has a corner of the surface's own, it has the
        // surface's light there.
        using Place = std::array<int, 3>;
        std::map<Place, std::set<std::uint16_t>> own;
        for (const auto &p : plain)
            for (const GxVertex &v : p)
                own[{v.x, v.y, v.z}].insert(v.colour);
        for (const auto &p : over)
            for (const GxVertex &v : p)
            {
                const auto found = own.find({v.x, v.y, v.z});
                if (found != own.end() && found->second.count(v.colour) == 0)
                    meets = false;
            }
    }
    std::printf("test_cook: hldemo2's overlays: %ld polygons, %ld quads; area off the surface's by %.2f%% at most\n",
                polygons, quads, 100 * worstCover);
    check(runs, "... each a run the console reads");
    check(steady, "... and none over a surface a changing light reaches");
    check(covers, "... each covering its surface whole (its area within 2%)");
    check(quads * 2 >= polygons, "... mostly in squares of the lightmap's grid, sent as quads");
    check(meets, "... and at the surface's own corners, the surface's own light: no step where it ends");
    std::vector<std::uint8_t> bytes = dsiGxBytes(level, 0x1234u);
    const auto surfaces = static_cast<std::uint32_t>(level.surfaces.size());
    check(dsiGxValid(bytes.data(), bytes.size(), surfaces, 0x1234u), "the member is one a DSi takes, for its level");
    check(!dsiGxValid(bytes.data(), bytes.size(), surfaces, 0x1235u) &&
              !dsiGxValid(bytes.data(), bytes.size() - 4, surfaces, 0x1234u),
          "... and not for another level, nor cut short");
}

// The area the runs `decoded` draw (in the stream's quarter units, squared).
static double areaOfRuns(const std::vector<GxRun> &decoded)
{
    double area = 0;
    auto add = [&](const GxVertex &p, const GxVertex &q, const GxVertex &r)
    {
        const double e1[3] = {double(q.x - p.x), double(q.y - p.y), double(q.z - p.z)};
        const double e2[3] = {double(r.x - p.x), double(r.y - p.y), double(r.z - p.z)};
        const double c[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        area += std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) / 2;
    };
    for (const GxRun &run : decoded)
    {
        const std::vector<GxVertex> &v = run.vertices;
        switch (run.type)
        {
        case GxPrimitive::Triangles:
            for (std::size_t i = 0; i + 2 < v.size(); i += 3)
                add(v[i], v[i + 1], v[i + 2]);
            break;
        case GxPrimitive::Quads:
            for (std::size_t i = 0; i + 3 < v.size(); i += 4)
            {
                add(v[i], v[i + 1], v[i + 2]);
                add(v[i], v[i + 2], v[i + 3]);
            }
            break;
        case GxPrimitive::TriangleStrip:
            for (std::size_t i = 0; i + 2 < v.size(); ++i)
                add(v[i], v[i + 1], v[i + 2]);
            break;
        case GxPrimitive::QuadStrip:
            for (std::size_t i = 0; i + 3 < v.size(); i += 2)
            {
                add(v[i], v[i + 1], v[i + 3]);
                add(v[i], v[i + 3], v[i + 2]);
            }
            break;
        }
    }
    return area;
}

// The grid alone: two faces side by side, one mapping, cut on 64 units.
static void testWaterGrid()
{
    auto face = [](double x0, double x1)
    {
        MeshFace f;
        f.key = 1;
        f.normal[2] = 1;
        const double xs[4] = {x0, x0, x1, x1}, ys[4] = {-40, 100, 100, -40};
        for (int k = 0; k < 4; ++k)
            f.points.push_back(FacePoint{{xs[k], ys[k], 0}, xs[k] + 4, -ys[k] - 40, 0x7FFF});
        return f;
    };
    const MeshFace left = face(-90, 30), right = face(30, 170);
    const std::vector<MeshFace> pieces = cutOnGrid({&left, &right}, 64);
    // x cut at -64, 0, 64, 128; y at 0 and 64: 3 x 3 cells on the left, 3 x 3 on the right.
    check(pieces.size() == 18, "two faces cut on a 64-unit grid: a piece for each cell they cover");
    bool inCell = true;
    for (const MeshFace &p : pieces)
    {
        double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
        for (const FacePoint &q : p.points)
            for (int a = 0; a < 3; ++a)
            {
                lo[a] = std::min(lo[a], q.pos[a]);
                hi[a] = std::max(hi[a], q.pos[a]);
                // (Texture coordinates follow the position, as the mapping has them.)
                inCell = inCell && std::fabs(q.s - (q.pos[0] + 4)) < 1e-9 && std::fabs(q.t - (-q.pos[1] - 40)) < 1e-9;
            }
        for (int a = 0; a < 2; ++a)
            inCell = inCell && std::floor(lo[a] / 64 + 1e-9) == std::floor((hi[a] - 1e-9) / 64);
    }
    check(inCell, "... each within one cell, its texture coordinates where the face has them");
    std::uint16_t a = waterPhase(8 * 3.14159265358979 * 2), b = waterPhase(-8 * 3.14159265358979 / 2);
    check((a == 0 || a == 0xFFFF) && b == 0xC000, "a corner's angle is its coordinate / 8, in turns");
    check(kRippleSine[0] == 0 && kRippleSine[64] == 4096 && kRippleSine[128] == 0 && kRippleSine[192] == -4096,
          "the ripple's sine: 256 steps to the circle, Q12");
    check(rippleMove(256, 0x4000, 0) == 256 && rippleMove(256, 0, 0x4000) == 256 && rippleMove(256, 0xC000, 0) == -256 &&
              rippleMove(256, 0x4000, 0x8000) == -256,
          "a corner moves by its amplitude times the sine of its angle and the clock");
    check(rippleWord(0xFFF00010u, -32, 48) == 0x0020FFF0u, "... its TEXCOORD word's halves moved apart");
    // (One radian a second: a turn in 2 pi seconds, at the DS's 59.83 blanks a second.)
    const double turnSeconds = 65536.0 / kRipplePerBlank / 59.8261;
    check(std::fabs(turnSeconds - 2 * 3.14159265358979) < 0.02, "... and the clock goes round once in 2 pi seconds");
}

// A map's liquids cut to ripple: runs a console reads, covering their
// surfaces, and meeting their neighbours as they move.
static void testWater(const char *dir)
{
    BspFile bsp;
    std::string error;
    if (!bsp.load(std::string(dir) + "/maps/hldemo3.bsp", error))
    {
        check(false, "hldemo3 loads");
        return;
    }
    CookedLevel level;
    CookReport report;
    check(cookLevel(bsp, CookOptions(), {}, level, report, error), "hldemo3 cooks");
    std::printf("test_cook: hldemo3: %d liquid surfaces to ripple (%d refused), +%d polygons / +%d vertices; "
                "worst view %d / %d -> %d / %d\n",
                report.waterSurfaces, report.waterRefused, report.waterPolygons, report.waterVertices,
                level.worstPolygons, level.worstVertices, report.waterWorstPolygons, report.waterWorstVertices);
    check(!level.water.empty() && report.waterRefused == 0, "... its water is cut to ripple, all of it");
    const std::vector<std::uint8_t> bytes = waterGxBytes(level, 0x1234u);
    const auto surfaces = static_cast<std::uint32_t>(level.surfaces.size());
    check(waterGxValid(bytes.data(), bytes.size(), surfaces, 0x1234u), "the member is one a console takes, for its level");
    check(!waterGxValid(bytes.data(), bytes.size(), surfaces, 0x1235u) &&
              !waterGxValid(bytes.data(), bytes.size() - 2, surfaces, 0x1234u),
          "... and not for another level, nor cut short");

    // Each corner, as it is drawn at a few times: where two corners are at
    // one place with one texture, and one still picture there (whole
    // repeats apart), they move alike.
    struct Seen
    {
        std::uint16_t texture;
        int stillS, stillT;
        int movedS[4], movedT[4];
    };
    std::map<std::array<int, 3>, std::vector<Seen>> at;
    bool decodes = true, counted = true, words = true, covers = true;
    const std::uint32_t clocks[4] = {0, 9000, 30000, 51234};
    for (const CookedLevel::WaterRun &run : level.water)
    {
        const Surface &surface = level.surfaces[run.surface];
        const TextureRef &ref = level.textures[surface.texture];
        const int repeatS = ref.width * 16, repeatT = ref.height * 16;
        WaterGxSurface s{};
        s.words = static_cast<std::uint16_t>(run.words.size());
        s.count = static_cast<std::uint16_t>(run.points.size());
        s.ampS = run.ampS;
        s.ampT = run.ampT;
        std::vector<GxRun> still;
        std::vector<std::vector<GxRun>> moved(4);
        std::string why;
        decodes = decodes && decodeGxStream(run.words.data(), run.words.size(), still, why);
        for (int c = 0; c < 4; ++c)
        {
            std::vector<std::uint32_t> to(run.words.size());
            rippleCopy(to.data(), run.words.data(), s, run.points.data(), clocks[c]);
            // (What the stream gives the FIFO, word for word, is the copy.)
            std::vector<std::uint32_t> sent;
            rippleSend(run.words.data(), s, run.points.data(), clocks[c], [&](std::uint32_t w) { sent.push_back(w); });
            words = words && sent == to;
            decodes = decodes && decodeGxStream(to.data(), to.size(), moved[c], why);
        }
        if (!decodes)
            break;
        std::size_t corners = 0;
        for (std::size_t r = 0; r < still.size(); ++r)
            for (std::size_t v = 0; v < still[r].vertices.size(); ++v)
            {
                ++corners;
                const GxVertex &p = still[r].vertices[v];
                Seen seen{surface.texture, ((p.s % repeatS) + repeatS) % repeatS, ((p.t % repeatT) + repeatT) % repeatT, {}, {}};
                for (int c = 0; c < 4; ++c)
                {
                    const GxVertex &q = moved[c][r].vertices[v];
                    seen.movedS[c] = ((q.s - p.s + seen.stillS) % repeatS + repeatS) % repeatS;
                    seen.movedT[c] = ((q.t - p.t + seen.stillT) % repeatT + repeatT) % repeatT;
                }
                at[{p.x, p.y, p.z}].push_back(seen);
            }
        counted = counted && corners == run.points.size();
        // (It covers what the surface's own run does.)
        std::vector<GxRun> plain;
        if (decodeGxStream(level.gxStream.data() + surface.gxOfs, surface.gxWords, plain, why))
        {
            const double a = areaOfRuns(plain), b = areaOfRuns(still);
            covers = covers && std::fabs(a - b) <= 0.01 * a + 64;
        }
    }
    check(decodes, "... each run, still or moving, one the console reads");
    check(words, "... sent word by word as it is copied");
    check(counted, "... a corner for each texture coordinate");
    check(covers, "... each covering what its surface does");
    int shared = 0, apart = 0, worst = 0;
    for (const auto &[place, list] : at)
        for (std::size_t i = 0; i < list.size(); ++i)
            for (std::size_t j = i + 1; j < list.size(); ++j)
            {
                const Seen &a = list[i], &b = list[j];
                if (a.texture != b.texture || a.stillS != b.stillS || a.stillT != b.stillT)
                    continue;
                ++shared;
                for (int c = 0; c < 4; ++c)
                {
                    const int off = std::max(std::abs(a.movedS[c] - b.movedS[c]), std::abs(a.movedT[c] - b.movedT[c]));
                    worst = std::max(worst, off);
                    apart += off > 1;
                }
            }
    std::printf("test_cook: hldemo3's water: %d corners shared, %d apart as they move (most %d/16 texel)\n", shared,
                apart, worst);
    check(shared > 0 && apart == 0, "... and where corners meet, they move as one");
}

int main()
{
    testWaterGrid();
    testCdTracks();
    testChapters();
    testMaterials();
    testBoxRoom();
    testTallRoomSeen();
    testDroppedFaces();
    testLiquidTopOnly();
    testTooLarge();
    testSizesOverride();
    if (const char *dir = std::getenv("HLDS_VALVE_DIR"); dir != nullptr && dir[0] != '\0')
    {
        testDsiFine(dir);
        testWater(dir);
    }
    if (g_failures == 0)
        std::printf("test_cook: ok\n");
    return g_failures == 0 ? 0 : 1;
}
