#pragma once

// What a console sent the game keeps of it on its own card (HlDlCache.hpp) is
// encrypted: of no use there, or on any other card, without its host, whose
// card has the key (DlGuestKeys) and who sends it at each session. It is
// never written on the guest's card. A lock on the files, not on the radio:
// the key is sent as everything else is.
//
// ChaCha20 (RFC 8439), from any byte of a file on: a file comes by radio in
// pieces, in any order, and is read back a member at a time. Two files are
// never given the same key and nonce (DlNonces).
//
// std-only: the host tests run it.

#include <cstddef>
#include <cstdint>
#include <cstring>

// (Where the console puts this code: the DSi's memory, where its users are.
// Defined before this is included; nothing, for the host tests.)
#ifndef HL_DL_CODE
#define HL_DL_CODE
#endif

namespace hldata
{
    inline constexpr int kDlKeyBytes = 32, kDlNonceBytes = 12, kDlCheckBytes = 8, kDlBlockBytes = 64;
    struct DlKey
    {
        std::uint8_t bytes[kDlKeyBytes] = {};
    };
    struct DlNonce
    {
        std::uint8_t bytes[kDlNonceBytes] = {};
    };

    namespace detail
    {
        inline std::uint32_t dlWord(const std::uint8_t *at)
        {
            return at[0] | at[1] << 8 | at[2] << 16 | static_cast<std::uint32_t>(at[3]) << 24;
        }
        inline void dlPutWord(std::uint8_t *at, std::uint32_t word)
        {
            for (int n = 0; n < 4; ++n)
                at[n] = static_cast<std::uint8_t>(word >> (8 * n));
        }
        inline std::uint32_t dlTurn(std::uint32_t word, int by) { return word << by | word >> (32 - by); }
        inline void dlQuarter(std::uint32_t &a, std::uint32_t &b, std::uint32_t &c, std::uint32_t &d)
        {
            a += b, d = dlTurn(d ^ a, 16);
            c += d, b = dlTurn(b ^ c, 12);
            a += b, d = dlTurn(d ^ a, 8);
            c += d, b = dlTurn(b ^ c, 7);
        }
    } // namespace detail

    /// `blocks` blocks of 64 bytes, `in` XOR the key's stream from block
    /// state[12] on, which is moved past them. `out` may be `in`.
    HL_DL_CODE inline void dlCipherBlocks(std::uint32_t state[16], const std::uint8_t *in, std::uint8_t *out,
                                          std::uint32_t blocks)
    {
        for (; blocks > 0; --blocks, in += kDlBlockBytes, out += kDlBlockBytes)
        {
            std::uint32_t x[16];
            std::memcpy(x, state, sizeof(x));
            for (int round = 0; round < 10; ++round)
            {
                for (int n = 0; n < 4; ++n)
                    detail::dlQuarter(x[n], x[4 + n], x[8 + n], x[12 + n]);
                for (int n = 0; n < 4; ++n)
                    detail::dlQuarter(x[n], x[4 + (n + 1) % 4], x[8 + (n + 2) % 4], x[12 + (n + 3) % 4]);
            }
            for (int n = 0; n < 16; ++n)
                detail::dlPutWord(out + 4 * n, detail::dlWord(in + 4 * n) ^ (x[n] + state[n]));
            ++state[12];
        }
    }

#ifdef HLDS_CHILD
    /// The same, quicker, both on a word (child/dsi/DlCipher.s: the DSi's).
    extern "C" void hlDlCipherWords(std::uint32_t state[16], const std::uint8_t *in, std::uint8_t *out, std::uint32_t blocks);
#endif

    /// One file's cipher: the same call encrypts and decrypts.
    struct DlCipher
    {
        std::uint32_t state[16] = {};

        HL_DL_CODE void begin(const DlKey &key, const DlNonce &nonce)
        {
            state[0] = 0x61707865, state[1] = 0x3320646E, state[2] = 0x79622D32, state[3] = 0x6B206574;
            for (int n = 0; n < 8; ++n)
                state[4 + n] = detail::dlWord(key.bytes + 4 * n);
            state[12] = 0;
            for (int n = 0; n < 3; ++n)
                state[13 + n] = detail::dlWord(nonce.bytes + 4 * n);
        }
        /// `size` bytes of the file, from its byte `at`, in place.
        HL_DL_CODE void crypt(std::uint32_t at, std::uint8_t *data, std::size_t size)
        {
            state[12] = at / kDlBlockBytes;
            const std::size_t into = at % kDlBlockBytes;
            if (into != 0 && size > 0)
            {
                const std::size_t some = kDlBlockBytes - into < size ? kDlBlockBytes - into : size;
                part(into, data, some);
                data += some;
                size -= some;
            }
            const std::uint32_t whole = static_cast<std::uint32_t>(size / kDlBlockBytes);
            blocks(data, whole);
            data += whole * static_cast<std::size_t>(kDlBlockBytes);
            size %= kDlBlockBytes;
            if (size > 0)
                part(0, data, size);
        }

    private:
        HL_DL_CODE void blocks(std::uint8_t *data, std::uint32_t count)
        {
#ifdef HLDS_CHILD
            if ((reinterpret_cast<std::uintptr_t>(data) & 3) == 0)
                return hlDlCipherWords(state, data, data, count);
#endif
            dlCipherBlocks(state, data, data, count);
        }
        /// Some of the next block, from its byte `into`.
        HL_DL_CODE void part(std::size_t into, std::uint8_t *data, std::size_t size)
        {
            alignas(4) std::uint8_t block[kDlBlockBytes] = {};
            std::memcpy(block + into, data, size);
            blocks(block, 1);
            std::memcpy(data, block + into, size);
        }
    };

    /// What a key can be told by, without saying anything of it: whether the
    /// one the host sends is the one a set of files was written with. (Its
    /// nonce is no file's: DlNonces counts from 1.)
    HL_DL_CODE inline void dlKeyCheck(const DlKey &key, std::uint8_t out[kDlCheckBytes])
    {
        DlCipher cipher;
        cipher.begin(key, DlNonce());
        std::memset(out, 0, kDlCheckBytes);
        cipher.crypt(0, out, kDlCheckBytes);
    }

    /// Bytes nobody can guess, from what a console has that nobody can: when
    /// its keys were pressed, to the tick, its microphone's and its radio's
    /// noise, its clock. Each is stirred in; what is taken says nothing of
    /// what was taken before, nor of what is left.
    struct DlRandom
    {
        /// Few of them alone say little: a key wants this many.
        static constexpr int kStirsLeast = 32;
        DlKey pool;
        int stirs = 0;

        HL_DL_CODE void stir(const void *what, std::size_t size)
        {
            const std::uint8_t *from = static_cast<const std::uint8_t *>(what);
            // (Its length first: "a" then "b" is not "ab".)
            pool.bytes[0] ^= static_cast<std::uint8_t>(size);
            for (std::size_t n = 0; n < size; ++n)
            {
                pool.bytes[1 + n % (kDlKeyBytes - 1)] ^= from[n];
                if (n % (kDlKeyBytes - 1) == kDlKeyBytes - 2 && n + 1 < size)
                    turn(nullptr);
            }
            turn(nullptr);
            stirs += stirs < kStirsLeast ? 1 : 0;
        }
        bool ready() const { return stirs >= kStirsLeast; }
        /// False, and nothing given, before enough was stirred in.
        HL_DL_CODE bool take(void *out, std::size_t size)
        {
            if (!ready())
                return false;
            std::uint8_t *to = static_cast<std::uint8_t *>(out);
            while (size > 0)
            {
                std::uint8_t fresh[kDlKeyBytes];
                turn(fresh);
                const std::size_t some = size < sizeof(fresh) ? size : sizeof(fresh);
                std::memcpy(to, fresh, some);
                to += some;
                size -= some;
            }
            return true;
        }

    private:
        /// The pool put through the cipher: half a block is the next pool,
        /// the other half what is given.
        HL_DL_CODE void turn(std::uint8_t *fresh)
        {
            DlCipher cipher;
            cipher.begin(pool, DlNonce());
            std::uint8_t block[kDlBlockBytes] = {};
            dlCipherBlocks(cipher.state, block, block, 1);
            std::memcpy(pool.bytes, block, kDlKeyBytes);
            if (fresh != nullptr)
                std::memcpy(fresh, block + kDlKeyBytes, kDlKeyBytes);
        }
    };

    /// A guest's nonces, no two alike: this session's eight bytes, then a
    /// count. A file written again takes another.
    struct DlNonces
    {
        std::uint8_t session[kDlNonceBytes - 4] = {};
        std::uint32_t count = 0;

        HL_DL_CODE bool begin(DlRandom &random)
        {
            count = 0;
            return random.take(session, sizeof(session));
        }
        HL_DL_CODE DlNonce next()
        {
            DlNonce nonce;
            std::memcpy(nonce.bytes, session, sizeof(session));
            detail::dlPutWord(nonce.bytes + sizeof(session), ++count);
            return nonce;
        }
    };
} // namespace hldata
