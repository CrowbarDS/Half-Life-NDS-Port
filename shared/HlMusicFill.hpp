#pragma once

// Which bytes of a track's file go next into the music's ring, where the
// ring is a long one (a DSi's: source/audio/Sound.arm.cpp, musicTick). The
// file is a header and then blocks (HlSound.hpp: StereoHeader), none of
// which begins on one of the card's sectors: read a block at a time, each is
// two reads of the card, the sectors it fills and the one it shares with the
// next. So the ring is filled in pieces that begin and end on sectors, some
// four blocks each, and a block is the ARM7's once all of it is there.
//
// Integer only, std-only, for the host tests.

#include <cstdint>

#include "HlStereoMusic.hpp"

namespace hldata
{
    class MusicFill
    {
    public:
        static constexpr std::uint32_t kBlockBytes = StereoMusic::kBlockWords * 2;
        static constexpr std::uint32_t kRingBlocks = 64; ///< 5.5 seconds
        static constexpr std::uint32_t kRingBytes = kRingBlocks * kBlockBytes;
        static constexpr std::uint32_t kSector = 512;
        static constexpr std::uint32_t kPiece = 16 * kSector; ///< the longest read of the card there is (kCardPiece)

        struct Piece
        {
            std::uint32_t file = 0;  ///< where in the file
            std::uint32_t ring = 0;  ///< where in the ring, in bytes
            std::uint32_t bytes = 0; ///< 0: nothing to read now
        };

        /// A track taken up at `block` of its `blocks`.
        void open(std::uint32_t block, std::uint32_t blocks)
        {
            file_ = sizeof(StereoHeader) + block * kBlockBytes;
            end_ = (blocks - block) * kBlockBytes;
            put_ = 0;
        }

        /// The next piece, the ARM7 being in the block `reading` (counted
        /// from where the track was taken up): none while there is no room
        /// for a whole one, or all of the file is in.
        Piece next(std::uint32_t reading) const
        {
            Piece piece;
            const std::uint32_t kept = put_ - reading * kBlockBytes; // (not negative: it plays what is there)
            if (put_ == end_ || kRingBytes - kept < kPiece)
                return piece;
            piece.file = file_ + put_;
            piece.ring = put_ % kRingBytes;
            // To the end of a sector, a piece's length on at most; or to the
            // ring's end, and the next goes on from its start.
            piece.bytes = kPiece - piece.file % kSector;
            if (piece.bytes > end_ - put_)
                piece.bytes = end_ - put_;
            if (piece.bytes > kRingBytes - piece.ring)
                piece.bytes = kRingBytes - piece.ring;
            return piece;
        }

        /// next()'s piece is in the ring: how many more blocks are whole.
        std::uint32_t took(std::uint32_t bytes)
        {
            const std::uint32_t before = put_ / kBlockBytes;
            put_ += bytes;
            return put_ / kBlockBytes - before;
        }

        /// Where in the file the next piece begins.
        std::uint32_t at() const { return file_ + put_; }
        /// Blocks of the file not yet whole in the ring.
        std::uint32_t left() const { return (end_ - put_ + kBlockBytes - 1) / kBlockBytes; }

    private:
        std::uint32_t file_ = 0; ///< where in the file it was taken up
        std::uint32_t end_ = 0;  ///< bytes from there to the file's end
        std::uint32_t put_ = 0;  ///< ... and how many are in the ring, all told
    };
} // namespace hldata
