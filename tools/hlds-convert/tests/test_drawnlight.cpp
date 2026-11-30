// test_drawnlight: the light as the console draws it (DrawnLight.hpp) -- a
// polygon filled line by line -- and the cut of a face it chooses.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "hlds/DrawnLight.hpp"
#include "hlds/FaceBuilder.hpp"

using namespace hlds;

namespace
{
    int g_failures = 0;

    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++g_failures;
        }
    }

    bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

    constexpr double kPi = 3.14159265358979323846;

    /// A colour that is one plane is filled the same whichever way the lines
    /// run, quad or triangle.
    void testAffineIsExact()
    {
        const std::vector<std::array<double, 2>> quad = {{0, 0}, {3, 0.5}, {2.5, 2}, {-0.5, 1.5}};
        auto plane = [](double x, double y) { return 10 + 7 * x - 4 * y; };
        std::vector<double> value;
        for (const auto &p : quad)
            value.push_back(plane(p[0], p[1]));
        const double at[][2] = {{1, 1}, {0.2, 0.3}, {2.2, 1.4}, {1.5, 0.4}};
        bool ok = true;
        for (const auto &p : at)
            for (int d = 0; d < 16; ++d)
            {
                double out;
                ok = ok && scanlineFill(quad, value, d * kPi / 16, p[0], p[1], out) && near(out, plane(p[0], p[1]));
            }
        check(ok, "a plane of colour is filled exactly from every direction");
    }

    /// A twisted square: blended both ways while its sides lie along the
    /// lines; seen as a diamond, two triangles split on the level diagonal.
    void testTwistedSquare()
    {
        const std::vector<std::array<double, 2>> square = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        const std::vector<double> value = {0, 0, 255, 0};
        double out = -1;
        check(scanlineFill(square, value, 0, 0.5, 0.5, out) && near(out, 255.0 / 4),
              "lines along its sides: the centre blended both ways");
        check(scanlineFill(square, value, kPi / 4, 0.5, 0.5, out) && near(out, 255.0 / 2),
              "a diamond: the centre on the diagonal (0,0)-(1,1)");
        check(scanlineFill(square, value, 3 * kPi / 4, 0.5, 0.5, out) && near(out, 0),
              "the other diamond: the centre on the diagonal (1,0)-(0,1)");
        check(!scanlineFill(square, value, 0, 0.5, 2, out), "a line that misses it");
    }

    FacePoint point(double x, double y)
    {
        FacePoint p{};
        p.pos[0] = x;
        p.pos[1] = y;
        p.pos[2] = 0;
        return p;
    }

    /// Of the zig-zags fit to send, the one the score likes best: a
    /// pentagon's triangle goes where the light wants it.
    void testScoredCut()
    {
        const std::vector<FacePoint> pentagon = {point(0, 0), point(64, -32), point(128, 0), point(128, 64),
                                                 point(0, 64)};
        auto triangleOf = [](const std::vector<std::vector<int>> &pieces)
        {
            std::vector<int> tri;
            for (const auto &piece : pieces)
                if (piece.size() == 3)
                    tri = piece;
            std::sort(tri.begin(), tri.end());
            return tri;
        };
        for (int want = 0; want < 5; ++want)
        {
            // (Better the nearer the triangle's middle corner is to `want`.)
            const PieceScore score = [&](const std::vector<std::vector<int>> &pieces)
            {
                const std::vector<int> tri = triangleOf(pieces);
                return tri.size() == 3 && tri[1] == want ? 0.0 : 1.0;
            };
            const std::vector<std::vector<int>> pieces = decompose(pentagon, score);
            int covered = 0;
            for (const auto &piece : pieces)
                covered += static_cast<int>(piece.size()) - 2;
            check(covered == 3, "the pentagon is cut into three triangles' worth");
            const std::vector<int> tri = triangleOf(pieces);
            if (want >= 1 && want <= 3)
                check(tri.size() == 3 && tri[1] == want, "the triangle the score asked for");
        }
        check(triangleOf(decompose(pentagon, PieceScore())) == triangleOf(decompose(pentagon)),
              "no score: decompose's own cut");
    }
} // namespace

int main()
{
    testAffineIsExact();
    testTwistedSquare();
    testScoredCut();
    if (g_failures == 0)
        std::printf("test_drawnlight: ok\n");
    return g_failures == 0 ? 0 : 1;
}
