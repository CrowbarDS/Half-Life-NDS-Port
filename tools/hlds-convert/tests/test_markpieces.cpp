// A map's own decals (infodecal) laid as the game lays them (MarkPieces):
// what each is on, which faces it is cut to, and what drawing them costs.
//
// With HLDS_VALVE_DIR, five decals of c1a0c -- on a crate, a door, a wall of
// several brushes, a trim and round a corner -- are laid as the real game
// was seen to lay them (tools/ref/diag/dec_map_c1a0c.txt: what each is on).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "HlMarkPlan.hpp"
#include "TestBspBuilder.hpp"
#include "TestGame.hpp"
#include "hlds/BrushInfo.hpp"
#include "hlds/EntityParser.hpp"
#include "hlds/MarkPieces.hpp"

using namespace hlds;
using namespace hldstest;

namespace
{
    struct Map
    {
        BspFile bsp;
        std::vector<Entity> entities;
        std::vector<BrushInfo> brushes;
        std::vector<MarkOwner> owners;
    };

    bool open(Map &map, const std::vector<std::uint8_t> &bytes)
    {
        std::string error;
        if (!map.bsp.parse(bytes, error) || !parseEntities(map.bsp.entities, map.entities, error))
        {
            std::printf("  (%s)\n", error.c_str());
            return false;
        }
        map.brushes = analyseBrushes(map.bsp, map.entities);
        map.owners = markOwners(map.brushes, map.entities);
        return true;
    }

    double areaOf(const MarkPiece &piece)
    {
        double area = 0;
        for (std::size_t k = 1; k + 1 < piece.points.size(); ++k)
        {
            double a[3], b[3];
            for (int i = 0; i < 3; ++i)
            {
                a[i] = piece.points[k].at[i] - piece.points[0].at[i];
                b[i] = piece.points[k + 1].at[i] - piece.points[0].at[i];
            }
            const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            area += 0.5 * std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        }
        return area;
    }

    double areaOf(const MarkFit &fit)
    {
        double area = 0;
        for (const MarkPiece &piece : fit.pieces)
            area += areaOf(piece);
        return area;
    }

    /// In the room alone (256 across, 128 high): on a plain wall it is one
    /// square; at a corner it is cut in two, a piece on each wall, the two
    /// together the whole; a corner five units off is the wall's alone, cut
    /// where the wall ends; in the air it is on nothing.
    void testRoom()
    {
        Map map;
        check(open(map, buildBoxRoom()), "the room opens");
        const double wall[3] = {127, 0, 64};
        const MarkFit plain = fitMark(map.bsp, map.owners, wall, 32, 32);
        check(plain.owner == -1 && plain.pieces.size() == 1 && plain.pieces[0].points.size() == 4,
              "on a plain wall: the world's, one square");
        check(std::fabs(areaOf(plain) - 32 * 32) < 0.5, "... the whole of it");
        check(plain.pieces[0].normal[0] < -0.99, "... facing into the room");

        const double corner[3] = {126, 126, 64};
        const MarkFit two = fitMark(map.bsp, map.owners, corner, 32, 32);
        check(two.pieces.size() == 2, "at a corner, within four units of both walls: a piece on each");
        bool cut = two.pieces.size() == 2;
        for (const MarkPiece &piece : two.pieces)
            cut = cut && areaOf(piece) < 32 * 32 * 0.6;
        check(cut, "... each cut where its wall ends");

        const double five[3] = {127, 123, 64};
        const MarkFit one = fitMark(map.bsp, map.owners, five, 32, 32);
        check(one.pieces.size() == 1 && std::fabs(areaOf(one) - 32 * 21) < 0.5,
              "five units from the other wall: the near wall's alone, cut where it ends");

        const double air[3] = {0, 0, 64};
        check(fitMark(map.bsp, map.owners, air, 32, 32).pieces.empty(), "in the middle of the room: on nothing");

        // Its corners across the picture: the left edge at u 0 and the right at
        // 1, each the face's own texture way.
        bool spans = !plain.pieces.empty();
        double lo = 1, hi = 0;
        for (const MarkPoint &p : plain.pieces.empty() ? std::vector<MarkPoint>() : plain.pieces[0].points)
        {
            lo = std::min(lo, p.u);
            hi = std::max(hi, p.u);
            spans = spans && p.v >= -1e-9 && p.v <= 1 + 1e-9;
        }
        check(spans && lo < 1e-6 && hi > 1 - 1e-6, "... its picture spread over it, edge to edge");
    }

    /// A crate (a func_wall box 32 x 32 x 64 on the floor): a decal on its
    /// side is the crate's, not the floor's or the room's; near its top edge
    /// it goes over onto the top too (within four units of it), and five
    /// units below that it is cut at the edge alone.
    void testCrate()
    {
        BoxRoom room;
        room.brushes.push_back(BrushBox());
        Map map;
        check(open(map, buildBoxRoom(room)), "the room with a crate opens");
        check(map.owners.size() == 1, "the crate may be decalled");
        const double side[3] = {17, 0, 32};
        const MarkFit on = fitMark(map.bsp, map.owners, side, 32, 32);
        check(on.owner == 0, "a decal on its side is the crate's");
        check(on.pieces.size() == 1 && std::fabs(areaOf(on) - 32 * 32) < 0.5, "... whole on that side");

        const double top[3] = {17, 0, 62};
        const MarkFit over = fitMark(map.bsp, map.owners, top, 32, 32);
        check(over.owner == 0 && over.pieces.size() == 2, "two units under its top: on the side and on the top");

        const double below[3] = {17, 0, 59};
        const MarkFit edge = fitMark(map.bsp, map.owners, below, 32, 32);
        check(edge.owner == 0 && edge.pieces.size() == 1 && std::fabs(areaOf(edge) - 32 * 21) < 0.5,
              "five units under it: the side's alone, cut at its top");

        // Away from the crate, on the room's wall: the world's.
        const double wall[3] = {127, 0, 64};
        check(fitMark(map.bsp, map.owners, wall, 32, 32).owner == -1, "on the room's wall: the world's");
    }

    /// The marks drawn: no more polygons than allowed -- a cut one costs its
    /// pieces', and one too dear leaves room for a cheaper one after it.
    void testChoice()
    {
        using hldata::MarkCandidate;
        MarkCandidate list[3];
        for (int i = 0; i < 3; ++i)
        {
            list[i].slot = static_cast<std::uint8_t>(i);
            list[i].shown = true;
            list[i].near = 10 * (i + 1);
            list[i].area = 1;
        }
        list[1].polygons = 4;
        std::uint64_t drawn = 0;
        check(hldata::markChoose(list, 3, 6, 1000, drawn) == 3 && drawn == 7, "six polygons hold all three (1 + 4 + 1)");
        check(hldata::markChoose(list, 3, 3, 1000, drawn) == 2 && drawn == 5,
              "three: the dear one is left, the one after it drawn");
        check(hldata::markPiecePolygons(4) == 1 && hldata::markPiecePolygons(5) == 2 &&
                  hldata::markPiecePolygons(6) == 2 && hldata::markPiecePolygons(3) == 1,
              "a piece costs its quads and a triangle left over");
    }

    /// c1a0c, as the real game lays its decals: what each of five is on,
    /// and into how many pieces.
    void testC1a0c(const char *valve)
    {
        const std::filesystem::path path = std::filesystem::path(valve) / "maps" / "c1a0c.bsp";
        std::vector<std::uint8_t> bytes;
        {
            FILE *file = std::fopen(path.string().c_str(), "rb");
            if (file == nullptr)
            {
                std::printf("test_markpieces: no %s\n", path.string().c_str());
                return;
            }
            std::fseek(file, 0, SEEK_END);
            bytes.resize(static_cast<std::size_t>(std::ftell(file)));
            std::fseek(file, 0, SEEK_SET);
            const std::size_t got = std::fread(bytes.data(), 1, bytes.size(), file);
            std::fclose(file);
            if (got != bytes.size())
                return;
        }
        Map map;
        check(open(map, bytes), "c1a0c opens");
        struct Spot
        {
            const char *what;
            double at[3];
            double w, h;
            int model; ///< what the game laid it on: 0 the world, else *N
            int pieces, planes;
        };
        // (The game's choices: build/ref/diag/dec_map_c1a0c_pc.csv's mapdecal
        // rows, 2026-12-01.)
        static const Spot kSpots[] = {
            {"a crate's blood", {923, 842, -51}, 48, 48, 80, 4, 3},
            {"a door's blood", {904, 370, -61}, 48, 48, 83, 9, 5},
            {"blood on a wall of several brushes", {1021, 549, -144}, 96, 96, 0, 3, 1},
            {"blood on a trim", {324, 355, -143}, 48, 48, 0, 5, 3},
            {"a scorch round a corner", {1102, 45, -310}, 96, 96, 0, 4, 2},
        };
        for (const Spot &spot : kSpots)
        {
            const MarkFit fit = fitMark(map.bsp, map.owners, spot.at, spot.w, spot.h);
            const int model = fit.owner < 0 ? 0 : map.owners[static_cast<std::size_t>(fit.owner)].model;
            std::vector<const MarkPiece *> planes;
            for (const MarkPiece &piece : fit.pieces)
            {
                bool known = false;
                for (const MarkPiece *other : planes)
                    known = known || piece.normal[0] * other->normal[0] + piece.normal[1] * other->normal[1] +
                                             piece.normal[2] * other->normal[2] > 0.999;
                if (!known)
                    planes.push_back(&piece);
            }
            char what[160];
            std::snprintf(what, sizeof(what), "c1a0c, %s: on *%d as the game, %d pieces on %d planes (got *%d, %zu, %zu)",
                          spot.what, spot.model, spot.pieces, spot.planes, model, fit.pieces.size(), planes.size());
            check(model == spot.model && static_cast<int>(fit.pieces.size()) == spot.pieces &&
                      static_cast<int>(planes.size()) == spot.planes,
                  what);
        }
    }

    /// A mark's pieces as cooked, back in the world: corner by corner,
    /// from its place.
    std::vector<std::vector<std::array<double, 3>>> decoded(const hldata::LevelView &view,
                                                            const hldata::LogicRecord &record)
    {
        std::vector<std::vector<std::array<double, 3>>> out;
        const auto *bytes = reinterpret_cast<const std::uint8_t *>(view.logicAux + record.firstAux);
        const auto &head = *reinterpret_cast<const hldata::MarkPiecesHead *>(bytes);
        const double unit = (head.flags & hldata::kMarkCoarse) ? 1.0 : 0.5;
        const std::uint8_t *at = bytes + sizeof(hldata::MarkPiecesHead);
        for (int p = 0; p < head.pieces; ++p)
        {
            const auto &one = *reinterpret_cast<const hldata::MarkPieceHead *>(at);
            const auto *corners = reinterpret_cast<const hldata::MarkCorner *>(at + sizeof(hldata::MarkPieceHead));
            std::vector<std::array<double, 3>> piece;
            for (int k = 0; k < one.corners; ++k)
            {
                std::array<double, 3> q;
                for (int i = 0; i < 3; ++i)
                    q[i] = record.move[i] / 4096.0 + corners[k].at[i] * unit;
                piece.push_back(q);
            }
            out.push_back(piece);
            at += sizeof(hldata::MarkPieceHead) + one.corners * sizeof(hldata::MarkCorner);
        }
        return out;
    }

    /// c1a1f cooked as the converter cooks it (decals.wad given): the blood
    /// at 7 -1048 -179 is on the inside of the window's jamb (the plane y
    /// -1050, x 18..28, z -203..-155), and its cooked corners say so.
    void testCooked(const char *dir)
    {
        auto game = std::make_unique<Game>();
        std::string error;
        if (!game->bsp.load(std::string(dir) + "/maps/c1a1f.bsp", error))
            return;
        finish(*game, nullptr, dir);
        check(game->ok, "c1a1f cooks");
        if (!game->ok)
            return;
        const hldata::LevelView &view = game->view;
        int cut = 0, found = 0, sane = 0;
        for (std::uint32_t i = 0; i < view.logicCount; ++i)
        {
            const hldata::LogicRecord &r = view.logic[i];
            if (r.kind != static_cast<std::uint8_t>(hldata::LogicKind::Mark) || !(r.extra[3] & hldata::kMarkPieces))
                continue;
            ++cut;
            // (Every cut mark's corners near its place, its list all there.)
            bool near = r.auxCount != 0;
            for (const auto &piece : near ? decoded(view, r) : std::vector<std::vector<std::array<double, 3>>>())
                for (const auto &q : piece)
                    for (int k = 0; k < 3; ++k)
                        near = near && std::fabs(q[k] - r.move[k] / 4096.0) < 130;
            sane += near ? 1 : 0;
            const double place[3] = {r.move[0] / 4096.0, r.move[1] / 4096.0, r.move[2] / 4096.0};
            if (std::fabs(place[0] - 7) > 1 || std::fabs(place[1] + 1050) > 1 || std::fabs(place[2] + 179) > 1)
                continue;
            ++found;
            const auto pieces = decoded(view, r);
            bool on = pieces.size() == 1;
            for (const auto &piece : pieces)
            {
                for (const auto &q : piece)
                {
                    on = on && q[0] > 17.5 && q[0] < 28.5 && std::fabs(q[1] + 1050) < 0.6 && q[2] > -203.5 && q[2] < -154.5;
                }
            }
            check(on, "c1a1f's blood by the window: its cooked piece on the jamb's inside");
        }
        check(cut > 0 && found == 1, "c1a1f has cut marks, the jamb's among them");
        check(sane == cut, "... every one's pieces all there, about its place");
    }
} // namespace

int main()
{
    testRoom();
    testCrate();
    testChoice();
    const char *dir = std::getenv("HLDS_VALVE_DIR");
    if (dir != nullptr && dir[0] != '\0')
    {
        testC1a0c(dir);
        testCooked(dir);
    }
    else
        std::printf("test_markpieces: HLDS_VALVE_DIR not set, the game's maps were not read\n");
    if (g_failures == 0)
        std::printf("test_markpieces: ok\n");
    return g_failures == 0 ? 0 : 1;
}
