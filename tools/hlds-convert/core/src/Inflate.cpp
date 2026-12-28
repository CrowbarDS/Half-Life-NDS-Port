#include "hlds/Inflate.hpp"

#include <array>

namespace hlds
{
    namespace
    {
        constexpr int kLongestCode = 15;

        /// The stream's bits, the lowest of each byte first.
        class Bits
        {
        public:
            Bits(const std::uint8_t *in, std::size_t size) : in_(in), size_(size) {}

            std::uint32_t take(int count)
            {
                fill(count);
                const std::uint32_t value = static_cast<std::uint32_t>(held_ & ((1ull << count) - 1));
                drop(count);
                return value;
            }
            /// The next fifteen bits, those past the end of the stream as nought.
            std::uint32_t peek()
            {
                fill(kLongestCode);
                return static_cast<std::uint32_t>(held_ & 0x7FFF);
            }
            void drop(int count)
            {
                held_ >>= count;
                if (count > have_)
                    ok_ = false;
                have_ -= count;
            }
            void toByte() { drop(have_ & 7); }
            bool ok() const { return ok_ && have_ >= 0; }

        private:
            void fill(int count)
            {
                while (have_ < count && at_ < size_)
                {
                    held_ |= static_cast<std::uint64_t>(in_[at_++]) << have_;
                    have_ += 8;
                }
            }

            const std::uint8_t *in_;
            std::size_t size_, at_ = 0;
            std::uint64_t held_ = 0;
            int have_ = 0;
            bool ok_ = true;
        };

        /// A Huffman code: what the next fifteen bits begin with, looked up whole.
        class Codes
        {
        public:
            /// False if the lengths make more codes than there is room for.
            bool make(const std::uint8_t *lengths, int count)
            {
                std::array<int, kLongestCode + 1> many{}, next{};
                for (int i = 0; i < count; ++i)
                    ++many[lengths[i]];
                many[0] = 0;
                int code = 0;
                for (int l = 1; l <= kLongestCode; ++l)
                {
                    code = (code + many[l - 1]) << 1;
                    next[l] = code;
                    if (code + many[l] > 1 << l)
                        return false;
                }
                table_.assign(1u << kLongestCode, 0);
                for (int i = 0; i < count; ++i)
                {
                    const int length = lengths[i];
                    if (length == 0)
                        continue;
                    const int mine = next[length]++;
                    int turned = 0;
                    for (int b = 0; b < length; ++b)
                        turned |= (mine >> b & 1) << (length - 1 - b);
                    for (std::size_t at = static_cast<std::size_t>(turned); at < table_.size(); at += 1u << length)
                        table_[at] = static_cast<std::uint16_t>(i << 4 | length);
                }
                return true;
            }
            /// The next symbol; -1 if the bits begin with none.
            int next(Bits &bits) const
            {
                const std::uint16_t found = table_[bits.peek()];
                if ((found & 15) == 0)
                    return -1;
                bits.drop(found & 15);
                return found >> 4;
            }

        private:
            std::vector<std::uint16_t> table_; ///< the symbol << 4 | its length (0: none)
        };

        constexpr std::uint16_t kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        constexpr std::uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                   2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        constexpr std::uint16_t kFarBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        constexpr std::uint8_t kFarExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

        /// The two codes a block of its own codes begins with.
        bool readCodes(Bits &bits, Codes &symbols, Codes &fars)
        {
            constexpr std::uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            const int symbolCount = static_cast<int>(bits.take(5)) + 257, farCount = static_cast<int>(bits.take(5)) + 1;
            const int lengthCount = static_cast<int>(bits.take(4)) + 4;
            std::array<std::uint8_t, 19> small{};
            for (int i = 0; i < lengthCount; ++i)
                small[kOrder[i]] = static_cast<std::uint8_t>(bits.take(3));
            Codes lengths;
            if (!bits.ok() || !lengths.make(small.data(), 19))
                return false;
            std::array<std::uint8_t, 288 + 32> all{};
            for (int at = 0; at < symbolCount + farCount;)
            {
                const int symbol = lengths.next(bits);
                if (symbol < 0 || !bits.ok())
                    return false;
                if (symbol < 16)
                {
                    all[at++] = static_cast<std::uint8_t>(symbol);
                    continue;
                }
                if (symbol == 16 && at == 0)
                    return false;
                const std::uint8_t value = symbol == 16 ? all[at - 1] : std::uint8_t{0};
                int times = symbol == 16   ? 3 + static_cast<int>(bits.take(2))
                            : symbol == 17 ? 3 + static_cast<int>(bits.take(3))
                                           : 11 + static_cast<int>(bits.take(7));
                if (at + times > symbolCount + farCount)
                    return false;
                while (times-- > 0)
                    all[at++] = value;
            }
            return symbols.make(all.data(), symbolCount) && fars.make(all.data() + symbolCount, farCount);
        }
    } // namespace

    bool inflateZlib(const std::uint8_t *in, std::size_t bytes, std::size_t size, std::vector<std::uint8_t> &out)
    {
        out.clear();
        // (Its two bytes of heading: deflate, no dictionary, their check.)
        if (bytes < 6 || (in[0] & 15) != 8 || (in[1] & 32) != 0 || (in[0] * 256 + in[1]) % 31 != 0)
            return false;
        // (Deflate makes at most 1032 bytes of one: a size past that is a
        // damaged file's, and no memory is asked for on its word.)
        if (size / 1032 > bytes)
            return false;
        out.reserve(size);
        Bits bits(in + 2, bytes - 2);
        for (bool last = false; !last;)
        {
            last = bits.take(1) != 0;
            const std::uint32_t kind = bits.take(2);
            if (!bits.ok() || kind == 3)
                return false;
            if (kind == 0)
            {
                bits.toByte();
                const std::uint32_t length = bits.take(16), check = bits.take(16);
                if (!bits.ok() || (length ^ 0xFFFF) != check || out.size() + length > size)
                    return false;
                for (std::uint32_t i = 0; i < length; ++i)
                    out.push_back(static_cast<std::uint8_t>(bits.take(8)));
                if (!bits.ok())
                    return false;
                continue;
            }
            Codes symbols, fars;
            if (kind == 1)
            {
                std::array<std::uint8_t, 288> lengths;
                for (int i = 0; i < 288; ++i)
                    lengths[i] = static_cast<std::uint8_t>(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
                std::array<std::uint8_t, 32> five;
                five.fill(5);
                symbols.make(lengths.data(), 288);
                fars.make(five.data(), 32);
            }
            else if (!readCodes(bits, symbols, fars))
                return false;
            while (true)
            {
                const int symbol = symbols.next(bits);
                if (symbol < 0 || symbol > 285 || !bits.ok())
                    return false;
                if (symbol == 256)
                    break;
                if (symbol < 256)
                {
                    if (out.size() == size)
                        return false;
                    out.push_back(static_cast<std::uint8_t>(symbol));
                    continue;
                }
                const std::size_t length = kLengthBase[symbol - 257] + bits.take(kLengthExtra[symbol - 257]);
                const int far = fars.next(bits);
                if (far < 0 || far > 29)
                    return false;
                const std::size_t back = kFarBase[far] + bits.take(kFarExtra[far]);
                if (!bits.ok() || back > out.size() || out.size() + length > size)
                    return false;
                for (std::size_t i = 0; i < length; ++i)
                    out.push_back(out[out.size() - back]);
            }
        }
        bits.toByte();
        std::uint32_t sum = 0;
        for (int i = 0; i < 4; ++i)
            sum = sum << 8 | bits.take(8);
        std::uint32_t a = 1, b = 0;
        for (const std::uint8_t byte : out)
        {
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
        }
        return bits.ok() && out.size() == size && sum == (b << 16 | a);
    }
} // namespace hlds
