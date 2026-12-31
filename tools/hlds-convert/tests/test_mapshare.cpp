// A map put together on a guest's card (source/net/MapShare.cpp, the
// program's very source over tests/console/'s stand-ins): from the host's
// index, what the card has already and the pieces the host sends -- in
// whatever order the way there gives them, some twice, some long after the
// rest -- it must come out the host's file, byte for byte.

#include "net/MapShare.cpp"

#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <vector>

#include "hlds/NpacWriter.hpp"

using namespace hldata;
using hlrt::MapBuild;
using hlrt::MapSum;
using Bytes = std::vector<std::uint8_t>;

Global global;

namespace
{
    int failures = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            ++failures;
            std::printf("FAIL %s\n", what);
        }
    }

    std::uint32_t seed = 1;
    std::uint32_t rnd()
    {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    }
    std::filesystem::path card;

    Bytes noise(std::size_t bytes)
    {
        Bytes out(bytes);
        for (std::uint8_t &b : out)
            b = static_cast<std::uint8_t>(rnd());
        return out;
    }
    void write(const std::filesystem::path &path, const Bytes &bytes)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    Bytes read(const std::filesystem::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        return Bytes(std::istreambuf_iterator<char>(in), {});
    }
    Bytes archive(const std::vector<std::pair<std::string, Bytes>> &files)
    {
        std::vector<hlds::NpacMember> members;
        for (const auto &[path, data] : files)
        {
            hlds::NpacMember m;
            m.path = path;
            m.data = data;
            members.push_back(m);
        }
        Bytes out;
        std::string error;
        check(hlds::buildNpac(members, false, out, error), error.c_str());
        return out;
    }

    /// All `sent` holds sent to `build`, as much as `flying` pieces on their
    /// way at once and `loss` of a hundred lost: what FetchHost sends by what
    /// the guest says (its 64 and `more`).
    bool deliver(MapBuild &build, const Bytes &sent, int flying, unsigned loss)
    {
        const std::uint32_t pieces = static_cast<std::uint32_t>((sent.size() + kFetchPiece - 1) / kFetchPiece);
        for (int round = 0; round < 100000 && !build.complete(); ++round)
        {
            std::uint32_t base = 0, more[kFetchMoreWords];
            std::uint64_t bits = 0;
            build.have(base, bits, more);
            std::vector<std::uint32_t> way;
            for (std::uint32_t n = 0; n < 1u + kFetchWindow + 32u * kFetchMoreWords && way.size() < static_cast<std::size_t>(flying); ++n)
            {
                const std::uint32_t p = base + n;
                const bool here = n == 0    ? false
                                  : n <= kFetchWindow ? (bits >> (n - 1)) & 1
                                                      : (more[(n - 65) >> 5] >> ((n - 65) & 31)) & 1;
                if (p < pieces && !here)
                    way.push_back(p);
            }
            for (std::size_t i = way.size(); i > 1; --i)
                std::swap(way[i - 1], way[rnd() % i]);
            for (const std::uint32_t p : way)
            {
                if (rnd() % 100 < loss)
                    continue;
                const std::size_t at = p * static_cast<std::size_t>(kFetchPiece);
                const int count = static_cast<int>(std::min<std::size_t>(kFetchPiece, sent.size() - at));
                for (unsigned times = rnd() % 10 == 0 ? 2 : 1; times > 0; --times)
                    if (!build.piece(p, sent.data() + at, count))
                        return false;
            }
        }
        return build.complete();
    }

    Bytes asSent(const char *name, const Bytes &file)
    {
        Bytes sent(kMapCardHeadBytes);
        mapCardHead(name, sent.data());
        sent.insert(sent.end(), file.begin(), file.end());
        return sent;
    }

    std::filesystem::path part()
    {
        char path[160];
        hlrt::mapshare::partPath(path, sizeof(path));
        return path;
    }

    void testWhole()
    {
        for (const std::size_t bytes : {1u, 575u, 576u, 577u, 16383u, 16384u, 16385u, 200000u, 1500003u})
        {
            const Bytes file = noise(bytes);
            const Bytes sent = asSent("arena", file);
            for (const int flying : {1, 64, 256})
            {
                MapBuild build;
                check(build.beginWhole(static_cast<std::uint32_t>(sent.size())), "all of it asked of the host");
                check(deliver(build, sent, flying, flying == 1 ? 0 : 10), "... it all comes");
                char name[kMapCardHeadBytes];
                check(build.name(name) && std::strcmp(name, "arena") == 0, "... with its name");
                check(build.close() && read(part()) == file, "... and is the host's file");
                build.stop();
                check(!std::filesystem::exists(part()), "stopped, nothing is left of it");
            }
        }
    }

    void testBuilt()
    {
        // The host's map; on the guest's card, some of what is in it: in the
        // file every map shares, in another map, and in one of the same
        // length that is not the same.
        std::vector<std::pair<std::string, Bytes>> host, shared, other;
        for (int i = 0; i < 60; ++i)
        {
            const std::string path = "tex/t" + std::to_string(i) + ".htx";
            const Bytes data = noise(200 + rnd() % 40000);
            host.push_back({path, data});
            if (i % 3 == 0)
                shared.push_back({path, data});
            else if (i % 7 == 0)
                other.push_back({path, data});
            else if (i % 11 == 0)
                other.push_back({path, noise(data.size())});
        }
        const Bytes file = archive(host);
        write(card / "common.npac", archive(shared));
        write(card / "maps/other.npac", archive(other));
        const std::filesystem::path theirs = card.string() + "-host.npac";
        write(theirs, file);

        MapSum sum;
        const std::uint32_t hash = nameHash("arena");
        check(sum.begin(theirs.string().c_str(), "arena", hash), "the host's map read");
        while (!sum.step())
            ;
        check(sum.good && hlrt::mapshare::indexFor(hash), "... and its members known");
        Bytes index(64 * 1024);
        index.resize(hlrt::mapshare::indexBlob(index.data(), static_cast<std::uint32_t>(index.size()), "arena"));
        check(!index.empty(), "... for the guest to be told");
        const Bytes sent = asSent("arena", file);
        check(sum.bytes == sent.size() && sum.crc == crc32(sent.data(), sent.size()), "... with what it all comes to");

        for (const int flying : {8, 64, 256})
        {
            MapBuild build;
            check(build.begin(index.data(), static_cast<std::uint32_t>(index.size()), sum.bytes), "put together from the index");
            for (int i = 0; i < 10000 && (build.stage() == MapBuild::Stage::Finding || build.stage() == MapBuild::Stage::Copying); ++i)
                build.step();
            check(build.stage() == MapBuild::Stage::Fetching, "... what the card has is copied");
            check(build.toCome() > 0 && build.toCome() < file.size() * 4 / 5, "... and less asked of the host");
            check(deliver(build, sent, flying, 10), "... which comes");
            check(build.close() && read(part()) == file, "... and the whole is the host's file");
            build.stop();
        }
        std::filesystem::remove(theirs);
    }
} // namespace

std::uint32_t Global::vblanks() { return 0; }
std::string Global::gameDir() const { return card.string() + "/"; }

int main()
{
    card = std::filesystem::temp_directory_path() / ("hl_test_mapshare_" + std::to_string(reinterpret_cast<std::uintptr_t>(&card) >> 12));
    std::filesystem::create_directories(card / "maps");
    testWhole();
    testBuilt();
    std::filesystem::remove_all(card);
    std::printf("a map put together on the card: %s\n", failures == 0 ? "all good" : "FAILED");
    return failures == 0 ? 0 : 1;
}
