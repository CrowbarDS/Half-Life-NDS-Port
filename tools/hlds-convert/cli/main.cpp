// hlds-convert: turns a Half-Life installation into the files the DS port
// reads. A thin driver -- everything it does is in hlds_convert_core.

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "HlUi.hpp"
#include "BoxArt.hpp"
#include "BundledRom.hpp"
#include "DiscImage.hpp"
#include "Install.hpp"
#include "RomHeader.hpp"
#include "HlArchive.hpp"
#include "HlDsCut.hpp"
#include "HlLevelReader.hpp"
#include "hlds/TextureFamily.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/BspFile.hpp"
#include "hlds/Converter.hpp"
#include "hlds/Cooker.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/GxStream.hpp"
#include "hlds/MapStats.hpp"
#include "hlds/MarkPieces.hpp"
#include "hlds/NumberText.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/Pack.hpp"
#include "hlds/Ps2Disc.hpp"
#include "hlds/TextureCook.hpp"
#include "hlds/WadFile.hpp"
#include "hlds/WorkPlan.hpp"

namespace fs = std::filesystem;
using namespace hlds;

namespace
{
    // The geometry engine's per-frame limits (GBATEK, "DS 3D Polygon/Vertex RAM").
    constexpr int kPolygonLimit = 2048;
    constexpr int kVertexLimit = 6144;

    int usage()
    {
        std::fprintf(stderr,
                     "usage:\n"
                     "  hlds-convert --version\n"
                     "  hlds-convert info <map.bsp> [--valve <game folder>] [--entities]\n"
                     "      What the map holds and what it will cost the DS to draw.\n"
                     "      --valve also checks that every texture can be found.\n"
                     "  hlds-convert cook-map <game folder | disc image> <map name> -o <card root> [options]\n"
                     "  hlds-convert cook-all <game folder | disc image> -o <card root> [options]\n"
                     "  hlds-convert cook <game folder | disc image> --maps <a,b,...> -o <card root> [options]\n"
                     "      The game folder is Half-Life's (valve) or another game's beside it\n"
                     "      (bshift; gearbox, DSi only; Hunger, They Hunger; decay, DSi only,\n"
                     "      for two consoles), which takes what\n"
                     "      it has not got of its own from valve, as the game does. Such a game\n"
                     "      goes to a folder of its own on the card, data/bshift/, data/gearbox/,\n"
                     "      data/hunger/ or data/decay/. A game that keeps its files in pak archives (They\n"
                     "      Hunger) is unpacked into this user's cache once and read from there.\n"
                     "      A disc image (.iso, or a .bin/.img/.cue of a CD) with a copy of the\n"
                     "      game on it: the game is copied off it into this user's cache once\n"
                     "      (~/.cache/hlds-convert), and converted from there. Half-Life's\n"
                     "      PlayStation 2 disc will do too, or a folder with its files: it has\n"
                     "      Half-Life and Decay (--game decay). Best on a DSi.\n"
                     "      --game <valve|bshift|gearbox|hunger|decay>  which of the games found there to\n"
                     "                         convert (default valve: Half-Life)\n"
                     "      Cook one map, or every map, and put it on the card under\n"
                     "      <card root>/_nds/hl_nds/data/: one archive a map in maps/, one for\n"
                     "      what every map shares, the music and the manifest. The console's\n"
                     "      program built into this converter (a release's) goes to the card's\n"
                     "      root, if the one there is not that one; and server.ini, which says\n"
                     "      where the relay for online play is, unless the card has one (one\n"
                     "      that says the project's relay's old address is given its new one).\n"
                     "      --device <console> the console the card is for, which the program is\n"
                     "                         made for: dsi, 3ds, ds (a DS, DS Lite or DS\n"
                     "                         flashcard) or emulator. Default ds, which every\n"
                     "                         loader and emulator starts; 3ds is what TWiLight\n"
                     "                         Menu++ offers the wide screen (16:10) for\n"
                     "      --stage <folder>   where the converter keeps its own files, which\n"
                     "                         the archives are made from and the next run\n"
                     "                         finds again (default: a folder for the card in\n"
                     "                         this user's cache -- ~/.cache/hlds-convert, or\n"
                     "                         <card root>-stage if a card has one already)\n"
                     "      --language <name>  a translation installed beside the game folder\n"
                     "                         (valve_french: french), its text and voices\n"
                     "                         over the game's (default: english, the game's own)\n"
                     "      --sprite-format <sprite>=<a3i5|a5i3|auto>\n"
                     "                         the form a sprite's picture is cooked in (by its\n"
                     "                         file's name: flare1=a5i3); again for each. auto,\n"
                     "                         every sprite's default, takes whichever is nearer\n"
                     "                         the picture: A3I5 has 8 steps of see-through and\n"
                     "                         32 colours, A5I3 32 steps and 8 colours\n"
                     "      --no-compress      archives with nothing in them compressed\n"
                     "      --no-addon         Decay as it was released: without the files of\n"
                     "                         decay_addon beside it (its classic pack), which\n"
                     "                         are used if they are there\n"
                     "      --hd-models        Half-Life's, Blue Shift's and Opposing Force's: the\n"
                     "                         models of the high definition pack beside the game\n"
                     "                         (valve_hd, bshift_hd, gearbox_hd) for its own\n"
                     "      --no-textures      levels only; the DS draws them in light alone\n"
                     "      --pak-tier         for a DS with an Expansion Pak too: a map cut for\n"
                     "                         a DS also says what one with a Pak need not cut\n"
                     "                         (its geometry read from the Pak, not the card)\n"
                     "      --ptexconv <path>  the texture encoder, if it is not found by\n"
                     "                         itself (it comes with BlocksDS)\n"
                     "      --light-scale <s>  how strong the baked light is (1.32, the game's)\n"
                     "      --light-power <p>  ... and the power it is lifted by (0.8, the game's)\n"
                     "      --geometry <mode>  guarded (default): merge faces and drop mid-edge\n"
                     "                         vertices where the picture provably does not\n"
                     "                         change. lossless: keep every vertex of the map\n"
                     "      --no-stream-textures  do not stream: by default plain textures only\n"
                     "                         the world wears are cooked at their own size and\n"
                     "                         streamed in as they come into view; without\n"
                     "                         streaming they are shrunk until the whole map fits\n"
                     "      --jobs <n>         threads kept busy: textures encoded at once,\n"
                     "                         and maps cooked at once (up to 6; 3 in a\n"
                     "                         32-bit build; fewer if memory is short).\n"
                     "                         Default: all the computer has but one. What is\n"
                     "                         made is the same with any number\n"
                     "      --hotspots         list each map's ten worst leaves as seen\n"
                     "                         (where, which way, what they cost)\n"
                     "      --texture-report   what each map's textures were planned from:\n"
                     "                         the room, the worst view, what was halved\n"
                     "      --group-across-leaves  let a surface span two leaves (as before\n"
                     "                         the portals): fewer surfaces, drawn whole\n"
                     "                         wherever any of their leaves is seen\n"
                     "      --plain-tiles      do not vary the game's '-' textures face by\n"
                     "                         face: fewer textures and polygons, and\n"
                     "                         floors that repeat\n"
                     "      --start <map>      the map a new game starts in (c0a0)\n"
                     "      --mode <add|replace>  add (default): the game's other maps already\n"
                     "                         on the card stay there. replace: the card keeps\n"
                     "                         the game's maps cooked now, and no others\n"
                     "      What all the maps share, Download Play's archives, the music and\n"
                     "      the manifest are made again from every map of the game on the card,\n"
                     "      whichever run cooked it.\n"
                     "  hlds-convert put-rom -o <card root> [--device <console>]\n"
                     "      Only the console's program, made for that console, at the card's\n"
                     "      root: for a card whose game is converted already. Each game's\n"
                     "      program shows the icon of the player's own game.ico (Decay's: the\n"
                     "      picture in its manual), which the conversion keeps on the card.\n"
                     "  hlds-convert pack -o <card root> [--stage <folder>] [--no-compress]\n"
                     "                   [--game valve|ps2|bshift|gearbox|hunger|decay] [--palettes] [--palette-csv <file>]\n"
                     "      Make the card's archives again from the stage, cooking nothing\n"
                     "      (Half-Life's, unless --game names an expansion, or ps2, its\n"
                     "      PlayStation 2 version). --palettes prints\n"
                     "      what each map's 4x4 palettes would come to as one pool;\n"
                     "      --palette-csv writes it for every map to <file>.\n"
                     "  hlds-convert remove -o <card root> [--game valve|ps2|bshift|gearbox|hunger|decay] [--stage <folder>]\n"
                     "                     <map>...\n"
                     "      Take maps off the card, with what they are sent as for Download\n"
                     "      Play and the music no map left starts; what the maps left share\n"
                     "      and the manifest are made again. Cooks nothing.\n"
                     "  hlds-convert verify <level.hlm | map.npac> [--brushes]\n"
                     "      Open a cooked level with the DS's own reader, decode every\n"
                     "      surface, and print what it costs.\n"
                     "  hlds-convert decal-report --valve <game folder> <map.bsp>... [--rows]\n"
                     "      Where each of the maps' own decals (infodecal) lies by the game's\n"
                     "      rule: on what, on which faces, in how many pieces, what they cost.\n");
        return 2;
    }

    int cmdInfo(const std::vector<std::string> &args)
    {
        fs::path bspPath;
        fs::path valveDir;
        bool listEntities = false;
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "--valve" && i + 1 < args.size())
                valveDir = args[++i];
            else if (args[i] == "--entities")
                listEntities = true;
            else if (bspPath.empty())
                bspPath = args[i];
            else
                return usage();
        }
        if (bspPath.empty())
            return usage();

        BspFile bsp;
        std::string error;
        if (!bsp.load(bspPath, error))
        {
            std::fprintf(stderr, "error: %s\n", error.c_str());
            return 1;
        }
        const MapStats stats = computeMapStats(bsp);

        std::printf("%s\n", bspPath.filename().string().c_str());
        std::printf("  bounds      (%.0f %.0f %.0f) .. (%.0f %.0f %.0f)\n", stats.mins[0],
                    stats.mins[1], stats.mins[2], stats.maxs[0], stats.maxs[1], stats.maxs[2]);
        std::printf("  lumps       %zu planes, %zu vertices, %zu faces, %zu nodes, %zu leaves,\n"
                    "              %zu clipnodes, %zu models, %zu KB lighting, %zu KB vis\n",
                    bsp.planes.size(), bsp.vertices.size(), bsp.faces.size(), bsp.nodes.size(),
                    bsp.leaves.size(), bsp.clipNodes.size(), bsp.models.size(),
                    bsp.lighting.size() / 1024, bsp.visibility.size() / 1024);
        std::printf("  world       %d faces, %d drawn -> %d triangles, or %d polygons / %d "
                    "vertices as quads\n",
                    stats.worldFaces, stats.drawnWorldFaces, stats.worldCost.triangles,
                    stats.worldCost.polygons, stats.worldCost.vertices);
        std::printf("  brush ents  %d drawn faces in %zu models\n", stats.brushModelFaces,
                    bsp.models.size() - 1);
        std::printf("  textures    %d (%d embedded), %d used by drawn faces\n",
                    stats.textureCount, stats.embeddedTextures, stats.usedTextures);

        if (!valveDir.empty())
        {
            std::vector<Entity> entities;
            if (!parseEntities(bsp.entities, entities, error))
            {
                std::fprintf(stderr, "error: %s\n", error.c_str());
                return 1;
            }
            std::vector<std::string> missingWads;
            WadSet wads;
            wads.openForMap(valveDir, entities.empty() ? "" : entities[0].value("wad"),
                            missingWads);
            int unresolved = 0;
            for (const BspTexture &tex : bsp.textures)
            {
                if (tex.missing || tex.embedded || isUndrawnTexture(tex.name))
                    continue;
                if (!wads.contains(tex.name))
                {
                    std::printf("  MISSING texture '%s'\n", tex.name.c_str());
                    ++unresolved;
                }
            }
            std::printf("  wads        %zu opened, %zu not found, %d textures unresolved\n",
                        wads.wadCount(), missingWads.size(), unresolved);
            for (const std::string &name : missingWads)
                std::printf("              not found: %s\n", name.c_str());
        }

        std::printf("\n  PVS load per leaf (upper bound: no frustum or distance culling)\n");
        std::printf("    leaves    %d\n", stats.visLeaves);
        std::printf("    median    %d polygons\n", stats.medianPolygons);
        std::printf("    90%%       %d polygons\n", stats.p90Polygons);
        std::printf("    worst     %d polygons / %d vertices (%d triangles) from leaf %d\n",
                    stats.worst.cost.polygons, stats.worst.cost.vertices,
                    stats.worst.cost.triangles, stats.worst.leaf);
        std::printf("    limit     %d polygons / %d vertices per pass\n", kPolygonLimit,
                    kVertexLimit);
        for (std::size_t b = 0; b < stats.histogram.size(); ++b)
        {
            if (stats.histogram[b] == 0)
                continue;
            std::printf("    %5zu..%-5zu %5d leaves\n", b * MapStats::kBucket,
                        (b + 1) * MapStats::kBucket - 1, stats.histogram[b]);
        }

        if (listEntities)
        {
            std::printf("\n  entities\n");
            for (const auto &entry : stats.classCounts)
                std::printf("    %4d  %s\n", entry.second, entry.first.c_str());
        }
        return 0;
    }

    void printArchive(const MapResult &r)
    {
        if (r.archiveMembers != 0)
            std::printf("  on the card: %d KB in one archive of %d files (%d KB inflated); its index %u bytes of "
                        "%u; sounds loaded with the map %d KB\n",
                        r.archiveKb, r.archiveMembers, r.archiveRawKb, static_cast<unsigned>(r.archiveIndexBytes),
                        static_cast<unsigned>(hldata::kMapIndexMost), r.keptSoundKb);
        if (r.archiveMembers != 0)
            std::printf("%s", paletteStudyLine(r.palettes).c_str());
        if (r.archiveMembers != 0 && r.dsNeedBeforeSounds != 0)
        {
            const char *lean[] = {"", "; its models one level of detail",
                                  "; its models one level of detail, animation a little looser",
                                  "; its models one level of detail, animation looser",
                                  "; its models one level of detail, animation much looser"};
            const int step = r.dsLeanStep >= 0 && r.dsLeanStep <= 4 ? r.dsLeanStep : 0;
            // (And what of the level it reads from the card, or goes without.)
            std::string cuts = lean[step];
            if ((r.dsCut & hldata::kDsCutVis) != 0)
                cuts += "; visibility read from the card";
            if ((r.dsCut & hldata::kDsCutGx) != 0)
                cuts += "; geometry read from the card";
            if ((r.dsCut & hldata::kDsCutLightPatch) != 0)
                cuts += "; no light changes";
            if (r.dsBreakGibs != 0)
                cuts += "; breakables' pieces as models (" + std::to_string(r.dsBreakGibs) + ")";
            if (r.dsVisitorModels + r.dsVisitorLeft != 0)
                cuts += "; models of monsters from next door: " + std::to_string(r.dsVisitorModels) + " of " +
                        std::to_string(r.dsVisitorLeft + r.dsVisitorModels) +
                        (r.dsVisitorLeft != 0 ? " (the others stay behind)" : "");
            if (r.dsWeaponSkins)
                cuts += "; weapons' skins smaller";
            if ((r.dsCut & hldata::kDsCutKeys) != 0)
                cuts += "; animation read from the card (" + std::to_string(r.dsKeyCacheKb) + " KB kept)";
            cuts += " (level " + std::to_string(r.dsLevelKb) + " KB, models " + std::to_string(r.dsModelKb) +
                    " KB, weapons' skins " + std::to_string(r.dsSkinKb) + " KB)";
            if (r.dsSpareKb >= r.keptSoundKb)
                std::printf("  DS: fits, its sounds and all, %ld KB spare%s\n", r.dsSpareKb - r.keptSoundKb, cuts.c_str());
            else if (r.dsSpareKb >= 0)
                std::printf("  DS: fits, with room for %ld KB of its %d KB of sounds%s\n", r.dsSpareKb, r.keptSoundKb,
                            cuts.c_str());
            else
                std::printf("  DS: SHORT by %ld KB without any sound%s\n", -r.dsSpareKb, cuts.c_str());
            // (With an Expansion Pak, if a cut for one was made.)
            if (r.pakCut >= 0)
                std::printf("  DS with an Expansion Pak: %s; room for %ld KB of sounds\n",
                            (r.pakCut & hldata::kDsCutGx) != 0 ? "geometry read from the Pak, no light changes"
                                                                : "the level whole",
                            r.pakSpareKb);
        }
    }

    /// KB, to the nearest.
    unsigned kb(std::uint32_t bytes) { return (bytes + 512) / 1024; }

    /// What a level is made of (LevelReport.hpp): its sections, biggest
    /// first, and what paging its geometry would leave a DS.
    void printLevelReport(const LevelReport &r)
    {
        using hldata::Section;
        int order[hldata::kSectionCount];
        for (int i = 0; i < hldata::kSectionCount; ++i)
            order[i] = i;
        std::stable_sort(order, order + hldata::kSectionCount,
                         [&](int a, int b) { return r.sectionBytes[a] > r.sectionBytes[b]; });
        std::string line = "  sections:";
        std::uint32_t other = 0;
        const char *comma = "";
        for (int i : order)
        {
            const std::uint32_t bytes = r.sectionBytes[i];
            if (bytes < 4096)
            {
                other += bytes;
                continue;
            }
            char one[160];
            const auto section = static_cast<Section>(i);
            if (section == Section::GxStream)
                std::snprintf(one, sizeof(one), "%s %s %u KB (world %u, brushes %u)", comma, sectionName(section),
                              kb(bytes), kb(r.paging.worldBytes), kb(r.paging.brushBytes));
            else if (section == Section::ClipNodes)
                std::snprintf(one, sizeof(one), "%s %s %u KB (hulls 1/3/2: %u/%u/%u)", comma, sectionName(section),
                              kb(bytes), kb(r.clipHullBytes[0]), kb(r.clipHullBytes[1]), kb(r.clipHullBytes[2]));
            else
                std::snprintf(one, sizeof(one), "%s %s %u", comma, sectionName(section), kb(bytes));
            line += one;
            comma = ",";
        }
        char rest[48];
        std::snprintf(rest, sizeof(rest), "%s other %u KB", comma, kb(other));
        std::printf("%s%s\n", line.c_str(), rest);
        const GxPaging &p = r.paging;
        if (p.pages == 0)
            return;
        std::printf("  DS paging, %u KB pages: world %u KB in %u pages (%u bigger than a page); worst view %u pages = "
                    "%u KB (its own %u KB, leaf %d), mean %u KB; light patch on the world %u KB; about %d KB %s "
                    "on a DS\n",
                    p.pageBytes / 1024, kb(p.worldBytes), p.pages, p.oversize, p.worstPages,
                    kb(p.worstPages * p.pageBytes), kb(p.worstExactBytes), p.worstLeaf, kb(p.meanPageBytes),
                    kb(p.worldPatchBytes), std::abs(p.savingBytes()) / 1024, p.savingBytes() >= 0 ? "less" : "more");
    }

    /// --hotspots: each map's worst leaves as seen, where and which way.
    bool verboseHotspots = false;
    /// --texture-report: what each map's textures were planned from.
    bool textureReport = false;

    void printTextureReport(const hlds::MapResult &r)
    {
        const hlds::TextureReport &t = r.textures;
        if (!t.made)
        {
            std::printf("  textures: none streamed\n");
            return;
        }
        const auto k = [](long texels) { return static_cast<double>(texels) / 1024; };
        std::printf("  textures (K texels): %.0f in all = sky %.0f + skins %.0f + weapon %.0f + spare heads %.0f + finer "
                    "skins %.0f + kept %.0f; %.0f for one view\n",
                    k(t.pool), k(t.sky), k(t.skins), k(t.heldSkin), k(t.spareSkins), k(t.finerSkins), k(t.resident),
                    k(t.region));
        for (const auto &view : {std::make_pair("all round", &t.round), std::make_pair("its PVS", &t.pvs)})
            std::printf("    worst view, %s: %.0f whole, %.0f as cooked; %ld colours; %d textures at leaf %d (%d %d %d)\n",
                        view.first, k(view.second->whole), k(view.second->planned), view.second->colours,
                        view.second->textures, view.second->leaf, view.second->at[0], view.second->at[1],
                        view.second->at[2]);
        std::printf("    halved: %d not, %d once, %d twice, %d more; %.0f of %.0f kept (%.0f%%)\n", t.halved[0], t.halved[1],
                    t.halved[2], t.halved[3], k(t.keptTexels), k(t.wholeTexels),
                    t.wholeTexels != 0 ? 100.0 * static_cast<double>(t.keptTexels) / static_cast<double>(t.wholeTexels) : 100.0);
        std::printf("    finer on a DSi: %zu", t.finer.size());
        for (const std::string &name : t.finer)
            std::printf(" %s", name.c_str());
        std::printf("; no room for %zu", t.finerRefused.size());
        for (const std::string &name : t.finerRefused)
            std::printf(" %s", name.c_str());
        std::printf("\n    colours: %d of %d (%d of them kept); %.0f a texture; %d skins' palettes of %d\n", t.coloursUsed,
                    t.colourBudget, t.residentColours, t.coloursEach, t.skinPalettes, t.skinColours);
        if (r.farCells.size > 0)
            std::printf("    far away in one colour, by size: %.0f%%, then %.0f%%\n", 100 * r.farCells.flatSize[0] / r.farCells.size,
                        100 * r.farCells.flatSize[1] / r.farCells.size);
        for (const auto &list : {std::make_pair("that view", &t.viewed), std::make_pair("skins", &t.models)})
        {
            std::printf("    %s:", list.first);
            for (const auto &item : *list.second)
                std::printf(" %s %dx%d%s", item.name.c_str(), item.width, item.height,
                            std::string(static_cast<std::size_t>(item.halvings), '/').c_str());
            std::printf("\n");
        }
    }

    void printResult(const MapResult &r)
    {
        // (Its name first: with several maps cooked at once, the report of
        // one comes after the start of another, "[n/m] name" of that one.)
        std::printf("%s, done:\n", r.name.c_str());
        for (const std::string &warning : r.warnings)
            std::printf("  warning: %s\n", warning.c_str());
        if (!r.ok)
        {
            std::printf("  FAILED: %s\n", r.error.c_str());
            return;
        }
        std::printf("  %zu KB (stream %d KB); %d faces -> %d surfaces, %d -> %d vertices (%d%%)\n"
                    "  worst leaf %d polygons / %d vertices; %d brush entities, %d logic "
                    "records, %d entities of %d classes not handled yet\n"
                    "  %d textures (%d encoded): %d KB compressed texels, %d KB A3I5\n",
                    r.levelBytes / 1024, r.streamKb, r.faces, r.surfaces, r.faceVertices,
                    r.vertices, r.faceVertices ? r.vertices * 100 / r.faceVertices : 100,
                    r.worstPolygons, r.worstVertices, r.brushes, r.logicRecords,
                    r.unsupportedEntities, r.unsupportedClasses, r.texturesUsed,
                    r.texturesEncoded, r.texelKb, r.alphaTexelKb);
        if (r.marksLaid != 0)
            std::printf("  decals: %d laid as the game does, %d on nothing, %d cut into %d pieces "
                        "(%d polygons, %d bytes)\n",
                        r.marksLaid, r.marksNowhere, r.marksCut, r.markPieces, r.markPolygons, r.markBytes);
        if (r.curveTextures != 0)
            std::printf("  colour curves: %d textures, %d points encoded, %d found in the stage, %.1f s (the "
                        "textures' own cook %.1f s); stage files %d KB, %d KB of them beyond the plan's colours\n",
                        r.curveTextures, r.curveEncoded, r.curveReused, r.curveMs / 1000.0, r.textureMs / 1000.0,
                        r.curveStageKb, r.curveExtraKb);
        if (r.colourPlanApplied)
            std::printf("  colours shared out again: %d textures with more, %d with fewer (the most lost %.2f dB, "
                        "gained %.2f); %.2f -> %.2f dB in all; palettes %d -> %d bytes\n",
                        r.coloursUp, r.coloursDown, -r.colourWorstLossDb, r.colourBestGainDb, r.colourPsnrBefore,
                        r.colourPsnrAfter, r.colourPaletteBefore, r.colourPaletteAfter);
        else if (r.curveTextures != 0)
            std::printf("  colours as the cook's own rule gives them: the plan does not fit\n");
        if (!r.unsupported.empty())
        {
            std::printf("    not handled:");
            for (const auto &entry : r.unsupported)
                std::printf(" %s (%d)", entry.first.c_str(), entry.second);
            std::printf("\n");
        }
        if (r.streamedTextures != 0)
            std::printf("  %d streamed: %d KB texels total; one place all round up to %d KB (its PVS %d KB; %d KB free), "
                        "%d KB resident\n",
                        r.streamedTextures, r.streamTotalKb, r.streamWorstViewKb, r.streamPvsViewKb, r.streamRegionKb,
                        r.streamResidentKb);
        if (r.skyFiner)
            std::printf("  DSi: its sky twice as fine round the horizon (%d KB left of one view's room)\n", r.skyRoomKb);
        // What can be seen, as the portals have it: the worst a view asks
        // for (and the PVS's figure it replaced), how far it reaches, and
        // whether that makes the map heavy (its fog always on).
        std::printf("  %d portals; seen worst %d polygons / %d vertices (PVS %d / %d); far %d; %s\n", r.portals,
                    r.worstPolygons, r.worstVertices, r.pvsWorstPolygons, r.pvsWorstVertices, r.farUnits,
                    hldata::levelIsHeavy(r.worstPolygons, r.worstVertices) ? "heavy (fog always)" : "light");
        if (r.seenBefore != 0)
            std::printf("  made for a PC: pairs of leaves that see each other %lld -> %lld; %d brushes (%d faces) joined to "
                        "the world; small surfaces %d -> %d; %d simpler copies for far away; %d glows joined to others\n",
                        r.seenBefore, r.seenAfter, r.mergedBrushes, r.mergedFaces, r.farCells.joinedFrom,
                        r.farCells.joinedInto, r.farCells.cells, r.joinedGlows);
        if (r.dsiFineSurfaces != 0)
            std::printf("  DSi: light laid over %d surfaces (+%d polygons, %d KB; their light off by %.1f, now %.1f of 255); "
                        "seen worst %d polygons / %d vertices\n",
                        r.dsiFineSurfaces, r.dsiFinePolygons, r.dsiFineKb, r.dsiErrorBefore, r.dsiErrorAfter,
                        r.dsiWorstPolygons, r.dsiWorstVertices);
        if (r.waterSurfaces != 0 || r.waterRefused != 0)
            std::printf("  water: %d liquid surfaces cut to ripple (%d could not be; +%d polygons / +%d vertices, %d KB); "
                        "seen worst %d polygons / %d vertices, on a DSi %d / %d\n",
                        r.waterSurfaces, r.waterRefused, r.waterPolygons, r.waterVertices, r.waterKb,
                        r.waterWorstPolygons, r.waterWorstVertices, r.dsiWaterWorstPolygons, r.dsiWaterWorstVertices);
        if (r.chromeModels != 0)
            std::printf("  chrome: %d models (%d batches), its pictures %d texels of their skins\n", r.chromeModels,
                        r.chromeBatches, r.chromeTexels);
        if (verboseHotspots)
        {
            for (const auto &spot : r.hotspots)
                std::printf("    hotspot leaf %d at %d %d %d yaw %d pitch %d: %d polygons / %d vertices\n", spot.leaf,
                            spot.at[0], spot.at[1], spot.at[2], spot.yaw, spot.pitch, spot.polygons, spot.vertices);
        }
        printLevelReport(r.level);
        printArchive(r);
        if (textureReport)
            printTextureReport(r);
        if (r.heldPlaces != 0)
            std::printf("  %d places where the player is kept shut in or still; %d models seen close from them, "
                        "their skins made smaller last\n",
                        r.heldPlaces, r.heldSkins);
        if (r.pathNodes != 0)
            std::printf("  %d nodes, %d ways between them (%s; %d through doors and what breaks, %d not walked by a "
                        "trial over the world alone, %d ways down added; the longest %d units%s)\n",
                        r.pathNodes, r.pathLinks, r.pathFromGraph ? "the game's graph" : "worked out", r.pathDoorLinks,
                        r.pathRefused, r.pathDrops, r.pathLongest,
                        r.pathTooLong != 0 ? ", some too long for the format left out" : "");
        if (r.markSheetHeight != 0)
            std::printf("  marks' sheet 256x%d: %d cells, %d of the map's own %d pictures; %d KB of bank D more than "
                        "256x64, off the '{' textures' and sprites' share\n",
                        r.markSheetHeight, r.markCells, r.markOwnKept, r.markOwnWanted, (r.markSheetHeight - 64) / 4);
        if (r.models != 0)
        {
            std::printf("  %d actors of %d models: %d KB, skins %dK texels\n", r.actors, r.models,
                        r.modelKb, r.modelTexelKb);
            if (r.laidSkins != 0)
                std::printf("    %d skins laid out for the map's heads; room for %d spare heads' skins (%dK texels)%s\n",
                            r.laidSkins, r.spareSkins, r.spareTexels / 1024,
                            r.headGuessesOff != 0 ? (", " + std::to_string(r.headGuessesOff) + " made again with the actors' heads").c_str() : "");
            // (One of each model, added up: how much a level of detail saves.)
            std::printf("    levels of detail: %d triangles near, %d far (the game's own: %d; a DSi has those too, in %d KB)\n",
                        r.modelTriangles, r.modelTrianglesFar, r.modelTrianglesFull, r.modelKbDsi);
        }
        if (r.guestTexelKb != 0)
            std::printf("  sent to a console: textures %dK texels, all at once (%d of them smaller there)\n",
                        r.guestTexelKb, r.guestShrunk);
        if (r.sprites != 0 || r.spritesMissing != 0)
            std::printf("  %d sprites: %dK texels (%d not found, %d in A5I3)\n", r.sprites, r.spriteTexelKb,
                        r.spritesMissing, r.spritesA5i3);
        if (r.sounds != 0 || r.soundsMissing != 0)
        {
            std::printf("  %d sounds: %d KB (%d at half rate, %d not found); %d music tracks\n",
                        r.sounds, r.soundKb, r.soundsHalved, r.soundsMissing, r.musicTracks);
            // (What a DSi is given over a DS.)
            if (r.soundsTwinned != 0)
                std::printf("    on a DSi: %d KB, %d of them at a better rate\n", r.soundKbDsi, r.soundsTwinned);
        }
    }

    /// Where the converter keeps its own files, when it is not told (--stage):
    /// install::defaultStage, said.
    void chooseStage(ConvertOptions &options)
    {
        if (!options.stageRoot.empty())
            return;
        bool kept = false;
        options.stageRoot = install::defaultStage(options.cardRoot, install::userCacheFolder(), kept);
        std::printf("the converter's own files (to make the archives again): %s%s\n",
                    options.stageRoot.string().c_str(), kept ? " (beside the card, as before)" : "");
    }

    /// The console's programs built into this converter, made for `device`,
    /// at the card's root (each if the one there is not that already):
    /// Half-Life's, and an expansion's whose data is on the card (Opposing
    /// Force's not for a DS). Nonzero if one could not be.
    int putConsoleProgram(const std::filesystem::path &cardRoot, install::Device device, bool told)
    {
        if (install::bundledRom(hldata::kGameHalfLife).empty())
        {
            std::printf("no console's program is built into this converter: copy %s yourself\n", install::kRomNames[0]);
            return 0;
        }
        const std::filesystem::path data = cardRoot / "_nds" / "hl_nds" / "data";
        for (int game = 0; game < install::kRomGames; ++game)
        {
            const std::span<const std::uint8_t> rom = install::bundledRom(game);
            const bool there = install::gamePlayableIn(data, game);
            if (rom.empty() || !install::romWanted(game, device, there))
            {
                if (!rom.empty() && there)
                    std::printf("the console's program, %s: not for %s\n", install::kRomNames[game],
                                install::deviceTitle(device));
                continue;
            }
            std::vector<std::uint8_t> made;
            std::string why;
            if (!install::romFor(rom, game, device, made, why))
            {
                std::fprintf(stderr, "error: the console's program: %s\n", why.c_str());
                return 1;
            }
            // (With its game's own icon, if the converter made one: the
            // ROM's own otherwise.)
            std::vector<std::uint8_t> icon;
            if (install::iconIn(data, game, icon) && !install::putIcon(made, icon, why))
                std::printf("the console's program, %s: its own icon kept (%s)\n", install::kRomNames[game], why.c_str());
            const install::RomPut put = install::putRom(made, cardRoot / install::kRomNames[game], why);
            if (put == install::RomPut::Failed)
            {
                std::fprintf(stderr, "error: the console's program: %s\n", why.c_str());
                return 1;
            }
            std::printf("the console's program, %s, for %s: %s\n", install::kRomNames[game], install::deviceTitle(device),
                        put == install::RomPut::Same ? "already on the card" : "put on the card");
        }
        if (!told)
            std::printf("  (--device dsi, 3ds, ds or emulator says which; on a 3DS, --device 3ds lets TWiLight Menu++\n"
                        "   offer the wide screen)\n");
        return 0;
    }

    /// The games' covers, on a card with a menu that shows them, from Steam's
    /// (this user's, and the one `game`'s folder is in, if any). One that
    /// can't be written is only said: the games are there without.
    void putCovers(const std::filesystem::path &cardRoot, const std::filesystem::path &game)
    {
        std::vector<std::filesystem::path> steam = install::userSteamRoots();
        steam.push_back(install::steamOf(game));
        install::Covers covers;
        std::string why;
        if (!install::putCovers(cardRoot, steam, covers, why))
            std::fprintf(stderr, "a cover could not be written: %s\n", why.c_str());
        else if (const std::string said = install::describe(covers); !said.empty())
            std::printf("%s\n", said.c_str());
    }

    /// `--device <console>` at args[i]: the console, into `device`. False
    /// (and said) for a name that is not one.
    bool readDevice(const std::vector<std::string> &args, std::size_t &i, install::Device &device)
    {
        const std::string &name = args[++i];
        if (install::deviceFromName(name, device))
            return true;
        std::fprintf(stderr, "--device wants dsi, 3ds, ds or emulator (not \"%s\")\n", name.c_str());
        return false;
    }

    /// put-rom: only the console's program.
    int cmdPutRom(const std::vector<std::string> &args)
    {
        std::filesystem::path card;
        install::Device device = install::kDefaultDevice;
        bool told = false;
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "-o" && i + 1 < args.size())
                card = args[++i];
            else if (args[i] == "--device" && i + 1 < args.size())
            {
                if (!readDevice(args, i, device))
                    return 2;
                told = true;
            }
            else
                return usage();
        }
        if (card.empty())
            return usage();
        if (install::bundledRom(hldata::kGameHalfLife).empty())
        {
            std::fprintf(stderr, "error: no console's program is built into this converter\n");
            return 1;
        }
        const int put = putConsoleProgram(card, device, told);
        if (put == 0)
            putCovers(card, {});
        return put;
    }

    /// cook-map and cook-all: the same run, over one map or over all of them.
    /// A disc image where the game folder goes (copied off it into this
    /// user's cache: once), or a folder with the expansion `game` beside it:
    /// `gameDir` then the folder of the game asked for.
    bool resolveGame(fs::path &gameDir, const std::string &game)
    {
        std::error_code ec;
        install::GameFolder found;
        const bool image = fs::is_regular_file(gameDir, ec);
        if (!image)
            found = install::checkGame(gameDir);
        if (image || found.onDisc)
        {
            const fs::path cache = install::userCacheFolder();
            if (cache.empty())
            {
                std::fprintf(stderr, "error: this system says no cache folder to copy the disc image's game into\n");
                return false;
            }
            int shown = -1;
            const auto progress = [&](std::uint64_t done, std::uint64_t all, const std::string &)
            {
                const int percent = all == 0 ? 100 : static_cast<int>(done * 100 / all);
                if (percent / 5 != shown / 5)
                {
                    shown = percent;
                    std::printf("copying the game off %s: %d%%\n", gameDir.filename().string().c_str(), percent);
                    std::fflush(stdout);
                }
            };
            std::string why;
            const install::GameFolder disc = found;
            if (image ? !install::gameFromImage(gameDir, cache / "hlds-convert", progress, nullptr, found, why)
                      : !install::unpackGame(disc, cache / "hlds-convert", progress, nullptr, found, why))
            {
                std::fprintf(stderr, "error: %s: %s\n", gameDir.string().c_str(), why.c_str());
                return false;
            }
            std::printf("%s: the game is in %s\n", found.ps2 ? "PlayStation 2 disc" : "disc image",
                        found.valve.parent_path().string().c_str());
        }
        else if (!game.empty())
        {
            if (!found.ok)
            {
                std::fprintf(stderr, "error: %s: %s\n", gameDir.string().c_str(), found.why.c_str());
                return false;
            }
        }
        else
        {
            return true;
        }
        std::string wanted = game.empty() ? "valve" : game;
        for (char &c : wanted)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (wanted == "valve")
        {
            gameDir = found.valve;
            return true;
        }
        std::string there = " valve";
        for (const fs::path &expansion : found.expansions)
        {
            if (install::lowerName(expansion.filename()) == wanted)
            {
                gameDir = expansion;
                return true;
            }
            there += " " + install::lowerName(expansion.filename());
        }
        std::fprintf(stderr, "error: no %s there (there is:%s)\n", wanted.c_str(), there.c_str());
        return false;
    }

    /// `a,b,c`: lower-case, each once, in order.
    std::vector<std::string> mapList(const std::string &given)
    {
        std::vector<std::string> out;
        std::string one;
        for (std::size_t i = 0; i <= given.size(); ++i)
        {
            if (i == given.size() || given[i] == ',')
            {
                if (!one.empty() && std::find(out.begin(), out.end(), one) == out.end())
                    out.push_back(one);
                one.clear();
            }
            else
                one += static_cast<char>(std::tolower(static_cast<unsigned char>(given[i])));
        }
        return out;
    }

    /// cook-map (`list` false, `all` false), cook-all, cook (`list`).
    int cmdCook(const std::vector<std::string> &args, bool all, bool list = false)
    {
        std::string gameName;
        ConvertOptions options;
        std::string mapName;
        std::vector<std::string> listed;
        bool replace = false;
        std::string language;
        install::Device device = install::kDefaultDevice;
        bool deviceTold = false;
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "-o" && i + 1 < args.size())
                options.cardRoot = args[++i];
            else if (args[i] == "--game" && i + 1 < args.size())
                gameName = args[++i];
            else if (args[i] == "--device" && i + 1 < args.size())
            {
                if (!readDevice(args, i, device))
                    return 2;
                deviceTold = true;
            }
            else if (args[i] == "--no-addon")
                options.addon = false;
            else if (args[i] == "--hd-models")
                options.hd = true;
            else if (args[i] == "--no-textures")
                options.textures = false;
            else if (args[i] == "--pak-tier")
                options.pakTier = true;
            else if (args[i] == "--ptexconv" && i + 1 < args.size())
                options.ptexconv = args[++i];
            else if (args[i] == "--light-power" && i + 1 < args.size())
                options.lightPower = hlds::readNumber(args[++i]);
            else if ((args[i] == "--light-scale" || args[i] == "--light-gamma") && i + 1 < args.size())
                options.lightScale = hlds::readNumber(args[++i]);
            else if (args[i] == "--geometry" && i + 1 < args.size())
            {
                const std::string &mode = args[++i];
                if (mode != "guarded" && mode != "lossless")
                    return usage();
                options.guardedMerges = mode == "guarded";
            }
            else if (args[i] == "--stream-textures")
                options.streamTextures = true;
            else if (args[i] == "--no-stream-textures")
                options.streamTextures = false;
            else if (args[i] == "--jobs" && i + 1 < args.size())
            {
                const std::string &value = args[++i];
                const int jobs = std::atoi(value.c_str());
                if (jobs < 1 || value.find_first_not_of("0123456789") != std::string::npos)
                {
                    std::fprintf(stderr, "--jobs wants a number of threads, 1 or more (not \"%s\")\n", value.c_str());
                    return 2;
                }
                options.jobs = jobs;
            }
            else if (args[i] == "--plain-tiles")
                hlds::setRandomTiling(false);
            else if (args[i] == "--group-across-leaves")
                options.groupByLeaf = false;
            else if (args[i] == "--hotspots")
                verboseHotspots = true;
            else if (args[i] == "--texture-report")
                textureReport = true;
            else if (args[i] == "--start" && i + 1 < args.size())
                options.startMap = args[++i];
            else if (args[i] == "--stage" && i + 1 < args.size())
                options.stageRoot = args[++i];
            else if (args[i] == "--no-compress")
                options.compress = false;
            else if (args[i] == "--maps" && list && i + 1 < args.size())
                listed = mapList(args[++i]);
            else if (args[i] == "--mode" && i + 1 < args.size())
            {
                const std::string &mode = args[++i];
                if (mode != "add" && mode != "replace")
                {
                    std::fprintf(stderr, "--mode wants add or replace (not \"%s\")\n", mode.c_str());
                    return 2;
                }
                replace = mode == "replace";
            }
            else if (args[i] == "--language" && i + 1 < args.size())
                language = args[++i];
            else if (args[i] == "--sprite-format" && i + 1 < args.size())
            {
                const std::string given = args[++i];
                const std::size_t equals = given.find('=');
                SpriteFormat form = SpriteFormat::Auto;
                if (equals == std::string::npos || equals == 0 || !parseSpriteFormat(given.substr(equals + 1), form))
                {
                    std::fprintf(stderr, "error: --sprite-format wants <sprite>=<a3i5|a5i3|auto>, not %s\n",
                                 given.c_str());
                    return 2;
                }
                options.spriteFormats[spriteName(given.substr(0, equals))] = form;
            }
            else if (options.gameDir.empty())
                options.gameDir = args[i];
            else if (!all && !list && mapName.empty())
            {
                mapName = args[i];
                for (char &c : mapName)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            else
                return usage();
        }
        if (options.gameDir.empty() || options.cardRoot.empty() || options.lightScale <= 0 ||
            (!all && !list && mapName.empty()) || (list && listed.empty()))
            return usage();
        if (!resolveGame(options.gameDir, gameName))
            return 1;
        chooseStage(options);
        // (A long run: whatever else the computer is used for goes first.)
        lowerPriority();
        for (char &c : language)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!language.empty() && language != "english")
        {
            if (!chooseLanguage(options, language))
            {
                std::string found;
                for (const std::string &one : gameLanguages(options.gameDir))
                    found += " " + one;
                std::fprintf(stderr, "error: no %s translation beside %s (there is: english%s)\n", language.c_str(),
                             options.gameDir.string().c_str(), found.c_str());
                return 1;
            }
            for (const std::filesystem::path *dir : {&options.languageDir, &options.baseLanguageDir})
            {
                if (!dir->empty())
                    std::printf("language: %s, from %s\n", language.c_str(), dir->string().c_str());
            }
        }

        Converter converter(options);
        if (converter.game() != hldata::kGameHalfLife)
            std::printf("game: %s, over Half-Life's files from %s\n", hldata::gameInfo(converter.game()).heading,
                        (options.baseDir.empty() ? baseFolder(options.gameDir) : options.baseDir).string().c_str());
        if (const std::filesystem::path addon = addonFolder(options.gameDir); options.addon && !addon.empty())
            std::printf("add-on: its files first, from %s\n", addon.string().c_str());
        if (options.hd)
        {
            if (const std::filesystem::path hd = hdFolder(options.gameDir); !hd.empty())
                std::printf("high definition models: from %s\n", hd.string().c_str());
            else
                std::printf("high definition models: this game has no pack of them beside it, its own are used\n");
        }
        const std::string problem = converter.preflight();
        if (!problem.empty())
        {
            std::fprintf(stderr, "error: %s\n", problem.c_str());
            return 1;
        }

        const std::vector<std::string> names =
            all ? converter.listMaps() : list ? listed : std::vector<std::string>{mapName};
        {
            const Computer computer = thisComputer();
            std::printf("this computer: %s; %s\n", describe(computer).c_str(),
                        describe(planWork(computer, options.jobs, names.size())).c_str());
        }
        if (list)
        {
            // (Every one named is the game's: none cooked otherwise.)
            const std::vector<std::string> game = converter.listMaps();
            for (const std::string &name : names)
            {
                if (std::find(game.begin(), game.end(), name) == game.end())
                {
                    std::fprintf(stderr, "error: %s is not one of the game folder's maps\n", name.c_str());
                    return 1;
                }
            }
        }
        // (The PC's maps and the PlayStation 2 version's don't mix: Half-Life's
        // are in two folders, and Decay's in one.)
        {
            const bool ps2 = isPs2Copy(options.gameDir);
            const int place = install::placeOf(converter.game(), ps2);
            const std::vector<std::string> there = converter.cardMaps();
            const int edition = there.empty() ? -1 : install::editionOnCard(options.cardRoot, place);
            if (edition >= 0 && (edition == hldata::kEditionPs2) != ps2)
            {
                const char *const other = ps2 ? "PC" : "PlayStation 2";
                const bool stays = std::any_of(there.begin(), there.end(), [&](const std::string &map)
                                               { return std::find(names.begin(), names.end(), map) == names.end(); });
                if (stays && !replace)
                {
                    std::fprintf(stderr,
                                 "error: the card has the %s version's maps of this game, and the two can't be mixed: "
                                 "--mode replace puts these in their place\n",
                                 other);
                    return 1;
                }
                std::printf("the %s version's maps on the card are replaced: games saved on them can't be loaded any "
                            "more\n",
                            other);
            }
        }
        // (Replace: those on the card not cooked now go, once these are.)
        std::vector<std::string> drop;
        if (replace)
        {
            for (const std::string &there : converter.cardMaps())
            {
                if (std::find(names.begin(), names.end(), there) == names.end())
                    drop.push_back(there);
            }
            if (!drop.empty())
                std::printf("replace: %zu maps of the game's on the card go once these are cooked\n", drop.size());
        }
        std::string error;
        const int failed = converter.cookMaps(
            names,
            [&](std::size_t index, const std::string &name)
            {
                std::printf("[%zu/%zu] %s\n", index + 1, names.size(), name.c_str());
                std::fflush(stdout);
            },
            printResult, nullptr, error, {}, drop);
        if (!error.empty())
            std::fprintf(stderr, "error: %s\n", error.c_str());
        // What was made for the card as a whole.
        const CommonResult &common = converter.common();
        std::printf("for the card: %d of %d fonts, %s, %s, %s, %s, %d menu sounds; %s, %s, %s, %s\n", common.fonts,
                    hldata::kFontCount,
                    common.hud ? "the head-up display" : "no head-up display",
                    common.icons ? "the weapons' pictures" : "no weapons' pictures",
                    common.title ? "the game's title" : "no title",
                    common.loading ? "the loading picture" : "no loading picture", common.sounds,
                    common.menu ? "the menu's background" : "no menu background",
                    common.logo ? "the animated title" : "no animated title",
                    common.intro ? "the Valve intro" : "no intro",
                    common.titleMusic ? "the title's music" : "no title music");
        for (const std::string &warning : common.warnings)
            std::printf("  warning: %s\n", warning.c_str());
        if (!common.guest.empty())
            std::printf("sent to a console with no card (its memory, textures aside):\n");
        for (const std::string &line : common.guest)
            std::printf("%s\n", line.c_str());
        if (all || list)
            std::printf("%zu maps, %d failed\n", names.size(), failed);
        // The program the data is for, if one is built in, made for the console.
        if (!install::bundledRom(hldata::kGameHalfLife).empty() && putConsoleProgram(options.cardRoot, device, deviceTold) != 0)
            return 1;
        // Where the relay for online play is, unless the card says already.
        {
            std::string why;
            const install::IniPut ini = install::putServerIni(options.cardRoot, why);
            if (ini == install::IniPut::Failed)
            {
                std::fprintf(stderr, "error: server.ini: %s\n", why.c_str());
                return 1;
            }
            std::printf("online play: %s\n", ini == install::IniPut::Written ? "server.ini says the project's relay"
                                              : ini == install::IniPut::Moved
                                                  ? "server.ini moved to the project's relay's new address"
                                                  : "the card's own server.ini is kept");
        }
        putCovers(options.cardRoot, options.gameDir);
        return failed == 0 ? 0 : 1;
    }

    /// `--game <name>`: a game by its folder's name, or `ps2`, Half-Life's
    /// PlayStation 2 version, in a folder of its own on the card.
    bool readGame(const std::string &name, ConvertOptions &options)
    {
        const bool ps2 = name == "ps2";
        options.game = ps2 ? hldata::kGameHalfLife : hldata::gameFromFolder(name.c_str());
        options.edition = ps2 ? hldata::kEditionPs2 : hldata::kEditionPc;
        return options.game < hldata::kGameCount;
    }

    /// pack: the card's archives again, from the stage.
    int cmdPack(const std::vector<std::string> &args)
    {
        ConvertOptions options;
        std::string paletteCsv;
        bool paletteLines = false;
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "-o" && i + 1 < args.size())
                options.cardRoot = args[++i];
            else if (args[i] == "--stage" && i + 1 < args.size())
                options.stageRoot = args[++i];
            else if (args[i] == "--no-compress")
                options.compress = false;
            else if (args[i] == "--start" && i + 1 < args.size())
                options.startMap = args[++i];
            else if (args[i] == "--palette-csv" && i + 1 < args.size())
                paletteCsv = args[++i];
            else if (args[i] == "--palettes")
                paletteLines = true;
            else if (args[i] == "--game" && i + 1 < args.size())
            {
                if (!readGame(args[++i], options))
                    return usage();
            }
            else
                return usage();
        }
        if (options.cardRoot.empty())
            return usage();
        if (options.game >= hldata::kGameCount)
            options.game = hldata::kGameHalfLife;
        chooseStage(options);
        Converter converter(options);
        std::string error;
        int maps = 0;
        long cardKb = 0, rawKb = 0;
        std::string csv;
        const int failed = converter.packAll(
            [&](const MapResult &r)
            {
                ++maps;
                cardKb += r.archiveKb;
                rawKb += r.archiveRawKb;
                if (!r.ok)
                    std::printf("%s: FAILED: %s\n", r.name.c_str(), r.error.c_str());
                else if (paletteLines)
                    std::printf("%s\n%s", r.name.c_str(), paletteStudyLine(r.palettes).c_str());
                if (r.ok)
                    csv += paletteStudyCsvRow(r.name, r.palettes);
            },
            error);
        if (!paletteCsv.empty())
        {
            std::FILE *file = std::fopen(paletteCsv.c_str(), "w");
            if (file == nullptr)
                std::fprintf(stderr, "error: %s could not be written\n", paletteCsv.c_str());
            else
            {
                std::fputs((paletteStudyCsvHeader() + csv).c_str(), file);
                std::fclose(file);
            }
        }
        if (!error.empty())
            std::fprintf(stderr, "error: %s\n", error.c_str());
        for (const std::string &warning : converter.common().warnings)
            std::printf("  warning: %s\n", warning.c_str());
        // What each map takes of the memory of a console sent it.
        if (!converter.common().guest.empty())
            std::printf("sent to a console with no card (its memory, textures aside):\n");
        for (const std::string &line : converter.common().guest)
            std::printf("%s\n", line.c_str());
        std::printf("%d maps packed, %d failed: %ld MB on the card for %ld MB of files\n", maps, failed,
                    cardKb / 1024, rawKb / 1024);
        return failed == 0 ? 0 : 1;
    }

    /// remove: maps off the card, what the rest share made again.
    int cmdRemove(const std::vector<std::string> &args)
    {
        ConvertOptions options;
        std::vector<std::string> names;
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "-o" && i + 1 < args.size())
                options.cardRoot = args[++i];
            else if (args[i] == "--stage" && i + 1 < args.size())
                options.stageRoot = args[++i];
            else if (args[i] == "--no-compress")
                options.compress = false;
            else if (args[i] == "--game" && i + 1 < args.size())
            {
                if (!readGame(args[++i], options))
                    return usage();
            }
            else if (!args[i].empty() && args[i][0] != '-')
            {
                for (const std::string &one : mapList(args[i]))
                    names.push_back(one);
            }
            else
                return usage();
        }
        if (options.cardRoot.empty() || names.empty())
            return usage();
        if (options.game >= hldata::kGameCount)
            options.game = hldata::kGameHalfLife;
        chooseStage(options);
        Converter converter(options);
        const std::vector<std::string> there = converter.cardMaps();
        int missing = 0;
        for (const std::string &name : names)
        {
            if (std::find(there.begin(), there.end(), name) == there.end())
            {
                std::printf("%s is not on the card\n", name.c_str());
                ++missing;
            }
        }
        std::string error;
        const int gone = converter.removeMaps(names, error);
        if (gone < 0)
        {
            std::fprintf(stderr, "error: %s\n", error.c_str());
            return 1;
        }
        for (const std::string &warning : converter.common().warnings)
            std::printf("  warning: %s\n", warning.c_str());
        std::printf("%d maps taken off the card, %zu left\n", gone, converter.cardMaps().size());
        return missing == 0 ? 0 : 1;
    }

    int cmdVerify(const std::vector<std::string> &allArgs)
    {
        std::vector<std::string> args;
        bool listBrushes = false;
        for (const std::string &arg : allArgs)
        {
            if (arg == "--brushes")
                listBrushes = true;
            else
                args.push_back(arg);
        }
        if (args.size() != 1)
            return usage();
        std::vector<std::uint8_t> bytes;
        std::string error;
        // (A map's archive: the level in it, put together as the console
        // puts it together.)
        std::size_t archiveBytes = 0;
        if (fs::path(args[0]).extension() == ".npac" ? !unpackLevel(args[0], bytes, archiveBytes, error)
                                                     : !readFile(args[0], bytes, error))
        {
            std::fprintf(stderr, "error: %s\n", error.c_str());
            return 1;
        }
        hldata::LevelView view;
        const hldata::LevelError result =
            view.open(bytes.data(), static_cast<std::uint32_t>(bytes.size()));
        if (result != hldata::LevelError::Ok)
        {
            std::fprintf(stderr, "error: %s\n", hldata::levelErrorText(result));
            return 1;
        }

        // Read every surface the way the console will, and hold each to the
        // costs its record claims: the renderer budgets from those.
        long polygons = 0;
        long vertices = 0;
        GxShapeAudit shapes;
        for (std::uint32_t s = 0; s < view.surfaceCount; ++s)
        {
            const hldata::Surface &surface = view.surfaces[s];
            std::vector<GxRun> runs;
            if (!decodeGxStream(view.gxStream + surface.gxOfs, surface.gxWords, runs, error))
            {
                std::fprintf(stderr, "error: surface %u: %s\n", s, error.c_str());
                return 1;
            }
            int p = 0;
            int v = 0;
            for (const GxRun &run : runs)
            {
                p += run.polygons();
                v += static_cast<int>(run.vertices.size());
            }
            if (p != surface.polygons || v != surface.vertices)
            {
                std::fprintf(stderr, "error: surface %u claims %d/%d but holds %d/%d\n", s,
                             surface.polygons, surface.vertices, p, v);
                return 1;
            }
            polygons += p;
            vertices += v;

            // And to a shape the hardware draws from every side it is seen.
            const hldata::Plane &plane =
                view.planes[surface.planeRef & hldata::kSurfacePlaneMask];
            const double sign = (surface.planeRef & hldata::kSurfacePlaneBack) ? -1.0 : 1.0;
            const double normal[3] = {sign * plane.normal[0], sign * plane.normal[1],
                                      sign * plane.normal[2]};
            const GxShapeAudit one = auditGxShapes(runs, normal);
            if (!one.clean())
            {
                std::fprintf(stderr,
                             "error: surface %u: %d polygons lead with three vertices in line, "
                             "%d are wound backwards, %d have a reflex corner, %d have no area\n",
                             s, one.flatLead, one.reversed, one.reflex, one.noArea);
            }
            if (!one.quadsSafe())
            {
                std::fprintf(stderr,
                             "error: surface %u: quads the DS would draw wrongly: %d concave, %d crossed, "
                             "%d bent off a line by the grid\n",
                             s, one.concaveQuads, one.crossedQuads, one.nearQuads);
            }
            shapes += one;
        }
        if (!shapes.clean() || !shapes.quadsSafe())
            return 1;

        const auto *dir = reinterpret_cast<const hldata::SectionDir *>(
            bytes.data() + sizeof(hldata::LevelHeader));
        std::printf("%s: ok, version %u, %zu KB\n", fs::path(args[0]).filename().string().c_str(),
                    view.header->version, bytes.size() / 1024);
        for (int i = 0; i < hldata::kSectionCount; ++i)
        {
            std::printf("  %-14s %7u records %8.1f KB\n", sectionName(static_cast<hldata::Section>(i)),
                        dir[i].count, dir[i].size / 1024.0);
        }
        printLevelReport(reportLevel(view));
        std::printf("  every surface decodes: %ld polygons, %ld vertices in all\n", polygons,
                    vertices);
        std::printf("  every polygon leads with a turn, the way its surface faces; no quad the DS draws wrongly\n");
        std::printf("  worst leaf by PVS: %u polygons, %u vertices (limit %d / %d a pass)\n",
                    view.header->worstPolygons, view.header->worstVertices, kPolygonLimit,
                    kVertexLimit);
        if (listBrushes)
        {
            static const char *const kClasses[] = {"opaque", "cutout", "blend", "colour", "hidden"};
            std::printf("  brush entities (model, class, alpha, solid, bounds, leaves, surfaces)\n");
            for (std::uint32_t i = 0; i < view.brushCount; ++i)
            {
                const hldata::Brush &b = view.brushes[i];
                std::printf("    *%-3u %-6s a%-2u %s (%d %d %d)..(%d %d %d) leaves %u surfaces %u\n",
                            b.model, kClasses[b.renderClass], b.alpha,
                            (b.flags & hldata::kBrushSolid) ? "solid" : "     ", b.mins[0],
                            b.mins[1], b.mins[2], b.maxs[0], b.maxs[1], b.maxs[2], b.leafCount,
                            view.models[b.model].surfaceCount);
            }
        }
        std::printf("  resident on the DS: about %zu KB\n", bytes.size() / 1024);
        return 0;
    }

    /// decal-report: the maps' own decals laid as the game lays them
    /// (MarkPieces), against the one square each is drawn as now.
    int cmdDecalReport(const std::vector<std::string> &args)
    {
        fs::path valveDir;
        std::vector<fs::path> maps;
        bool rows = false, near = false;
        double nearAt[3] = {0, 0, 0};
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            if (args[i] == "--valve" && i + 1 < args.size())
                valveDir = args[++i];
            else if (args[i] == "--rows")
                rows = true;
            else if (args[i] == "--near" && i + 1 < args.size())
            {
                // ("x,y,z": three numbers, a comma after each of the first two.)
                std::string_view rest(args[++i]);
                int read = 0;
                for (; read < 3; ++read)
                {
                    std::size_t used = 0;
                    nearAt[read] = hlds::readNumber(rest, &used);
                    rest.remove_prefix(used);
                    if (used == 0 || (read < 2 && (rest.empty() || rest.front() != ',')))
                        break;
                    if (read < 2)
                        rest.remove_prefix(1);
                }
                near = read == 3;
                rows = true;
            }
            else
                maps.push_back(args[i]);
        }
        if (valveDir.empty() || maps.empty())
            return usage();
        WadFile decals;
        std::string error;
        if (!decals.open(valveDir / "decals.wad", error))
        {
            std::fprintf(stderr, "error: %s\n", error.c_str());
            return 1;
        }
        struct Sum
        {
            int decals = 0, onBrush = 0, onPivot = 0, onOpenDoor = 0, none = 0, multi = 0, corner = 0, hanging = 0;
            int piecesTotal = 0, pointsTotal = 0, polygonsBefore = 0, polygonsAfter = 0, bytes = 0, missing = 0;
        } all;
        if (rows)
            std::printf("map,index,texture,x,y,z,w,h,owner,model,near,pieces,points,polys,cover,planes,bytes,nx,ny,nz\n");
        for (const fs::path &path : maps)
        {
            BspFile bsp;
            if (!bsp.load(path, error))
            {
                std::fprintf(stderr, "error: %s: %s\n", path.string().c_str(), error.c_str());
                continue;
            }
            std::vector<Entity> entities;
            if (!parseEntities(bsp.entities, entities, error))
            {
                std::fprintf(stderr, "error: %s: %s\n", path.string().c_str(), error.c_str());
                continue;
            }
            const std::vector<BrushInfo> brushes = analyseBrushes(bsp, entities);
            const std::vector<MarkOwner> owners = markOwners(brushes, entities);
            const std::string map = path.stem().string();
            Sum one;
            for (std::size_t e = 0; e < entities.size(); ++e)
            {
                const Entity &entity = entities[e];
                if (entity.className() != "infodecal")
                    continue;
                std::string texture(entity.value("texture"));
                for (char &c : texture)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                double origin[3] = {0, 0, 0};
                entity.vec3("origin", origin);
                IndexedImage picture;
                std::string why;
                if (!decals.read(texture, picture, why))
                {
                    ++one.missing;
                    continue;
                }
                const double w = picture.width, h = picture.height;
                const MarkFit fit = fitMark(bsp, owners, origin, w, h);
                ++one.decals;
                one.polygonsBefore += 1;
                int points = 0, polygons = 0, bytes = static_cast<int>(sizeof(hldata::MarkPiecesHead));
                double cover = 0;
                std::vector<std::array<double, 3>> planes;
                for (const MarkPiece &piece : fit.pieces)
                {
                    const int n = static_cast<int>(piece.points.size());
                    points += n;
                    polygons += hldata::markPiecePolygons(n);
                    bytes += static_cast<int>(sizeof(hldata::MarkPieceHead) + n * sizeof(hldata::MarkCorner));
                    double area = 0;
                    for (int i = 1; i + 1 < n; ++i)
                    {
                        double a[3], b[3];
                        for (int k = 0; k < 3; ++k)
                        {
                            a[k] = piece.points[i].at[k] - piece.points[0].at[k];
                            b[k] = piece.points[i + 1].at[k] - piece.points[0].at[k];
                        }
                        const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                                             a[0] * b[1] - a[1] * b[0]};
                        area += 0.5 * std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                    }
                    cover += area;
                    bool known = false;
                    for (const auto &p : planes)
                        known = known || (p[0] * piece.normal[0] + p[1] * piece.normal[1] + p[2] * piece.normal[2]) > 0.999;
                    if (!known)
                        planes.push_back({piece.normal[0], piece.normal[1], piece.normal[2]});
                }
                cover /= w * h;
                // (What the cook keeps: a list only for one that is cut, in
                // whole LogicAux.)
                const bool whole = fit.pieces.size() == 1 && fit.pieces[0].points.size() == 4 && cover > 0.999;
                bytes = fit.pieces.empty() || whole ? 0 : (bytes + 7) / 8 * 8;
                one.piecesTotal += static_cast<int>(fit.pieces.size());
                one.pointsTotal += points;
                one.polygonsAfter += polygons;
                one.bytes += bytes;
                one.none += fit.pieces.empty() ? 1 : 0;
                one.multi += fit.pieces.size() > 1 ? 1 : 0;
                one.corner += planes.size() > 1 ? 1 : 0;
                one.hanging += !fit.pieces.empty() && cover < 0.995 * static_cast<double>(planes.size()) ? 1 : 0;
                std::string ownerName = "world";
                int model = 0;
                if (fit.owner >= 0)
                {
                    const MarkOwner &owner = owners[static_cast<std::size_t>(fit.owner)];
                    ownerName = owner.className;
                    model = owner.model;
                    ++one.onBrush;
                    for (const BrushInfo &info : brushes)
                    {
                        if (info.entity != owner.entity)
                            continue;
                        one.onPivot += info.hasPivot ? 1 : 0;
                        const int flags = std::atoi(std::string(entities[static_cast<std::size_t>(owner.entity)].value("spawnflags")).c_str());
                        one.onOpenDoor += (info.className == "func_door" || info.className == "func_door_rotating") && (flags & 1) ? 1 : 0;
                    }
                }
                if (near && std::fabs(origin[0] - nearAt[0]) < 64 && std::fabs(origin[1] - nearAt[1]) < 64 &&
                    std::fabs(origin[2] - nearAt[2]) < 64)
                {
                    std::printf("# %s %zu %s (%.0f %.0f %.0f) %dx%d\n", map.c_str(), e, texture.c_str(), origin[0], origin[1],
                                origin[2], static_cast<int>(w), static_cast<int>(h));
                    for (const MarkPiece &piece : fit.pieces)
                    {
                        const BspFace &face = bsp.faces[static_cast<std::size_t>(piece.face)];
                        const BspTexInfo &info = bsp.texInfos[static_cast<std::size_t>(face.texInfo)];
                        std::printf("#   face %d %s n (%.2f %.2f %.2f):", piece.face,
                                    bsp.textures[static_cast<std::size_t>(info.miptex)].name.c_str(), piece.normal[0],
                                    piece.normal[1], piece.normal[2]);
                        for (const MarkPoint &q : piece.points)
                            std::printf(" (%.1f %.1f %.1f | %.2f %.2f)", q.at[0], q.at[1], q.at[2], q.u, q.v);
                        std::printf("\n");
                    }
                }
                if (rows)
                {
                    std::string shape;
                    for (const MarkPiece &piece : fit.pieces)
                        shape += (shape.empty() ? "" : "+") + std::to_string(piece.points.size());
                    const double *n = planes.empty() ? nullptr : planes[0].data();
                    std::printf("%s,%zu,%s,%.1f,%.1f,%.1f,%d,%d,%s,%d,%d,%zu,%s,%d,%.3f,%zu,%d,%.2f,%.2f,%.2f\n", map.c_str(), e,
                                texture.c_str(), origin[0], origin[1], origin[2], static_cast<int>(w),
                                static_cast<int>(h), ownerName.c_str(), model, fit.nearFaces, fit.pieces.size(),
                                shape.empty() ? "-" : shape.c_str(), polygons, cover, planes.size(), bytes,
                                n ? n[0] : 0.0, n ? n[1] : 0.0, n ? n[2] : 0.0);
                }
            }
            if (!rows && one.decals > 0)
                std::printf("%-12s decals %3d on-brush %2d multi %3d corner %2d hanging %3d none %2d pieces %4d "
                            "polygons %3d -> %3d  bytes %5d%s\n",
                            map.c_str(), one.decals, one.onBrush, one.multi, one.corner, one.hanging, one.none,
                            one.piecesTotal, one.polygonsBefore, one.polygonsAfter, one.bytes,
                            one.missing ? " (pictures missing)" : "");
            all.decals += one.decals;
            all.onBrush += one.onBrush;
            all.onPivot += one.onPivot;
            all.onOpenDoor += one.onOpenDoor;
            all.none += one.none;
            all.multi += one.multi;
            all.corner += one.corner;
            all.hanging += one.hanging;
            all.piecesTotal += one.piecesTotal;
            all.pointsTotal += one.pointsTotal;
            all.polygonsBefore += one.polygonsBefore;
            all.polygonsAfter += one.polygonsAfter;
            all.bytes += one.bytes;
            all.missing += one.missing;
        }
        std::fprintf(rows ? stderr : stdout,
                     "all: decals %d (pictures missing %d), on a brush %d (turning %d, door begun open %d), "
                     "on nothing %d, in several pieces %d, round a corner %d, hanging over an edge now %d; "
                     "pieces %d, corners %d, polygons %d -> %d, bytes %d\n",
                     all.decals, all.missing, all.onBrush, all.onPivot, all.onOpenDoor, all.none, all.multi,
                     all.corner, all.hanging, all.piecesTotal, all.pointsTotal, all.polygonsBefore,
                     all.polygonsAfter, all.bytes);
        return 0;
    }
} // namespace

int main(int argc, char *argv[])
{
    if (argc < 2)
        return usage();
    const std::string command = argv[1];
    if (command == "--version")
    {
        std::printf("hlds-convert %s\n", hlds::kConverterVersion);
        return 0;
    }
    const std::vector<std::string> args(argv + 2, argv + argc);
    if (command == "info")
        return cmdInfo(args);
    if (command == "cook-map")
        return cmdCook(args, false);
    if (command == "cook-all")
        return cmdCook(args, true);
    if (command == "cook")
        return cmdCook(args, false, true);
    if (command == "remove")
        return cmdRemove(args);
    if (command == "pack")
        return cmdPack(args);
    if (command == "put-rom")
        return cmdPutRom(args);
    if (command == "verify")
        return cmdVerify(args);
    if (command == "decal-report")
        return cmdDecalReport(args);
    return usage();
}
