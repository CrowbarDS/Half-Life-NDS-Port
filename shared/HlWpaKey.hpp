#pragma once

// A WPA network's key, from its password and its name (PBKDF2 with
// HMAC-SHA-1, 4096 rounds, 32 bytes: IEEE 802.11i), a few rounds at a time.
// The wireless library works it out in one go on the ARM7, ahead of the sound,
// at every join: about five seconds with the music stuck. Made here, on the
// ARM9 and between frames, it is handed over ready (as the 64 hexadecimal
// digits a network also takes for a key) and kept for the next join.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hldata
{
    class WpaKey
    {
    public:
        /// Rounds in all: 4096 for each of the key's two parts.
        static constexpr int kRounds = 2 * 4096;

        /// `pass`: 8 to 63 characters. `ssid`: up to 32 bytes.
        void begin(const char *ssid, std::size_t ssidBytes, const char *pass, std::size_t passBytes)
        {
            std::uint32_t block[16];
            pad(block, pass, passBytes, 0x36363636u);
            start(inner_);
            mix(inner_, block);
            pad(block, pass, passBytes, 0x5C5C5C5Cu);
            start(outer_);
            mix(outer_, block);
            ssidBytes_ = ssidBytes < sizeof(ssid_) ? static_cast<std::uint8_t>(ssidBytes)
                                                   : static_cast<std::uint8_t>(sizeof(ssid_));
            std::memcpy(ssid_, ssid, ssidBytes_);
            done_ = 0;
        }

        /// `rounds` more of them; true once the key is there.
        bool step(int rounds)
        {
            for (; rounds > 0 && done_ < kRounds; --rounds, ++done_)
            {
                const int part = done_ >> 12;
                std::uint32_t block[16] = {};
                if ((done_ & 4095) == 0)
                {
                    // (The first: the network's name and the part's number.)
                    std::uint8_t text[64] = {};
                    std::memcpy(text, ssid_, ssidBytes_);
                    text[ssidBytes_ + 3] = static_cast<std::uint8_t>(part + 1);
                    text[ssidBytes_ + 4] = 0x80;
                    for (int i = 0; i < 15; ++i)
                        block[i] = word(text + i * 4);
                    block[15] = static_cast<std::uint32_t>(64 + ssidBytes_ + 4) * 8;
                }
                else
                    digest(block, last_);
                std::uint32_t state[5];
                std::memcpy(state, inner_, sizeof(state));
                mix(state, block);
                digest(block, state);
                std::memcpy(last_, outer_, sizeof(last_));
                mix(last_, block);
                std::uint32_t *sum = sum_[part];
                for (int i = 0; i < 5; ++i)
                    sum[i] = (done_ & 4095) == 0 ? last_[i] : sum[i] ^ last_[i];
            }
            return done_ == kRounds;
        }

        bool ready() const { return done_ == kRounds; }

        /// The key's 32 bytes as 64 hexadecimal digits (no end mark).
        void hex(char *out) const
        {
            for (int i = 0; i < 64; ++i)
            {
                const std::uint32_t w = i < 40 ? sum_[0][i >> 3] : sum_[1][(i - 40) >> 3];
                const int digit = static_cast<int>((w >> (28 - (i & 7) * 4)) & 15);
                out[i] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10);
            }
        }

    private:
        static std::uint32_t word(const std::uint8_t *b)
        {
            return static_cast<std::uint32_t>(b[0]) << 24 | static_cast<std::uint32_t>(b[1]) << 16 |
                   static_cast<std::uint32_t>(b[2]) << 8 | b[3];
        }

        static std::uint32_t turn(std::uint32_t v, int by) { return v << by | v >> (32 - by); }

        static void start(std::uint32_t *state)
        {
            state[0] = 0x67452301u;
            state[1] = 0xEFCDAB89u;
            state[2] = 0x98BADCFEu;
            state[3] = 0x10325476u;
            state[4] = 0xC3D2E1F0u;
        }

        static void pad(std::uint32_t *block, const char *key, std::size_t bytes, std::uint32_t with)
        {
            std::uint8_t text[64] = {};
            std::memcpy(text, key, bytes < sizeof(text) ? bytes : sizeof(text));
            for (int i = 0; i < 16; ++i)
                block[i] = word(text + i * 4) ^ with;
        }

        /// A digest as the last block of what follows one block of key.
        static void digest(std::uint32_t *block, const std::uint32_t *state)
        {
            std::memcpy(block, state, 5 * sizeof(std::uint32_t));
            std::memset(block + 5, 0, 10 * sizeof(std::uint32_t));
            block[5] = 0x80000000u;
            block[15] = (64 + 20) * 8;
        }

        /// SHA-1 over one block, whose words it uses up.
        [[gnu::noinline]] static void mix(std::uint32_t *state, std::uint32_t *w)
        {
            std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
            const auto round = [&](int i, std::uint32_t f, std::uint32_t k) {
                if (i >= 16)
                    w[i & 15] = turn(w[(i + 13) & 15] ^ w[(i + 8) & 15] ^ w[(i + 2) & 15] ^ w[i & 15], 1);
                const std::uint32_t next = turn(a, 5) + f + e + k + w[i & 15];
                e = d;
                d = c;
                c = turn(b, 30);
                b = a;
                a = next;
            };
            int i = 0;
            for (; i < 20; ++i)
                round(i, d ^ (b & (c ^ d)), 0x5A827999u);
            for (; i < 40; ++i)
                round(i, b ^ c ^ d, 0x6ED9EBA1u);
            for (; i < 60; ++i)
                round(i, (b & c) | (d & (b | c)), 0x8F1BBCDCu);
            for (; i < 80; ++i)
                round(i, b ^ c ^ d, 0xCA62C1D6u);
            state[0] += a;
            state[1] += b;
            state[2] += c;
            state[3] += d;
            state[4] += e;
        }

        std::uint32_t inner_[5] = {}, outer_[5] = {}, last_[5] = {}, sum_[2][5] = {};
        std::uint8_t ssid_[32] = {};
        std::uint8_t ssidBytes_ = 0;
        int done_ = 0;
    };
} // namespace hldata
