// A track's file read into the music's long ring (shared/HlMusicFill.hpp),
// played against a plain copy of the file: every block the ARM7 is told of
// is the file's, whatever block the track is taken up at and however far
// ahead the reads are; nothing still to be played is written over; pieces
// end on the card's sectors but at the ring's end and the file's; none is
// longer than the card is read in; and all of the track comes.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "HlMusicFill.hpp"
#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    std::vector<std::uint8_t> makeFile(std::uint32_t blocks)
    {
        std::vector<std::uint8_t> file(sizeof(StereoHeader) + blocks * MusicFill::kBlockBytes);
        std::uint32_t seed = 4242 + blocks;
        for (std::uint8_t &byte : file)
        {
            seed = seed * 1664525u + 1013904223u;
            byte = static_cast<std::uint8_t>(seed >> 24);
        }
        return file;
    }

    struct Run
    {
        bool same = true, kept = true, sectors = true, length = true, all = true;
        std::uint32_t pieces = 0, split = 0;
    };

    /// The track played from `block`, its ring topped up by at most `reads`
    /// pieces for each block played.
    Run play(const std::vector<std::uint8_t> &file, std::uint32_t blocks, std::uint32_t block, int reads)
    {
        Run run;
        std::vector<std::uint8_t> ring(MusicFill::kRingBytes, 0xEE);
        MusicFill fill;
        fill.open(block, blocks);
        std::uint32_t written = 0;
        const std::uint32_t total = blocks - block;
        for (std::uint32_t reading = 0; reading < total;)
        {
            for (int k = 0; k < reads; ++k)
            {
                const MusicFill::Piece piece = fill.next(reading);
                if (piece.bytes == 0)
                    break;
                run.length = run.length && piece.bytes <= MusicFill::kPiece &&
                             piece.ring + piece.bytes <= MusicFill::kRingBytes && piece.file + piece.bytes <= file.size();
                if (!run.length)
                    return run;
                const std::uint32_t ends = piece.file + piece.bytes;
                if (ends % MusicFill::kSector != 0 && ends != file.size())
                {
                    ++run.split;
                    run.sectors = run.sectors && piece.ring + piece.bytes == MusicFill::kRingBytes;
                }
                std::memcpy(ring.data() + piece.ring, file.data() + piece.file, piece.bytes);
                ++run.pieces;
                written += fill.took(piece.bytes);
                run.kept = run.kept && fill.left() == total - written;
                // (All there is to play, the block being played with it, is
                // still what it was.)
                for (std::uint32_t b = reading; b < written; ++b)
                    run.same = run.same && std::memcmp(ring.data() + (b % MusicFill::kRingBlocks) * MusicFill::kBlockBytes,
                                                       file.data() + sizeof(StereoHeader) + (block + b) * MusicFill::kBlockBytes,
                                                       MusicFill::kBlockBytes) == 0;
            }
            if (written > reading)
                ++reading;
            else if (fill.next(reading).bytes == 0)
            {
                run.all = false; // (nothing to play, and nothing more to come)
                return run;
            }
        }
        run.all = written == total && fill.left() == 0 && fill.next(total).bytes == 0;
        return run;
    }
} // namespace

int main()
{
    static_assert(MusicFill::kPiece == 8 * 1024);
    static_assert(sizeof(StereoHeader) % 4 == 0 && MusicFill::kBlockBytes % 4 == 0); // (the card's driver wants words)
    bool same = true, kept = true, sectors = true, length = true, all = true;
    // Every place a block can have in its sector is met by 64 starts in a row.
    for (const std::uint32_t blocks : {1u, 3u, 4u, 63u, 64u, 65u, 130u, 300u})
    {
        const std::vector<std::uint8_t> file = makeFile(blocks);
        for (std::uint32_t block = 0; block < blocks && block < 70; ++block)
        {
            for (const int reads : {1, 2, 50})
            {
                const Run run = play(file, blocks, block, reads);
                same = same && run.same;
                kept = kept && run.kept;
                sectors = sectors && run.sectors;
                length = length && run.length;
                all = all && run.all;
            }
        }
    }
    check(same, "each block told of is the file's, until it has been played");
    check(kept, "the blocks still to come are counted");
    check(sectors, "a piece ends on a sector, but at the ring's end");
    check(length, "no piece is longer than 8 KB, or past the ring or the file");
    check(all, "all of the track comes");
    {
        const std::vector<std::uint8_t> file = makeFile(1000);
        const Run run = play(file, 1000, 0, 1);
        check(run.pieces <= 1000 * MusicFill::kBlockBytes / MusicFill::kPiece + 2 * (1000 / MusicFill::kRingBlocks + 2),
              "a long track is some four blocks a read");
        std::printf("1000 blocks: %u pieces, %u ending inside a sector\n", run.pieces, run.split);
    }
    // Full, it waits until a whole piece has room.
    {
        MusicFill fill;
        fill.open(0, 1000);
        std::uint32_t told = 0;
        for (MusicFill::Piece piece = fill.next(0); piece.bytes != 0; piece = fill.next(0))
            told += fill.took(piece.bytes);
        check(told >= MusicFill::kRingBlocks - 4 && told <= MusicFill::kRingBlocks, "filled to within a piece");
        check(fill.next(told).bytes != 0, "... and read on once it has been played");
    }
    if (g_failures == 0)
        std::printf("test_musicfill: ok\n");
    return g_failures == 0 ? 0 : 1;
}
