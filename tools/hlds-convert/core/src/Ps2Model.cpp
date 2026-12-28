#include "hlds/Ps2Model.hpp"

#include <cstring>

#include "hlds/Ps2Picture.hpp"

namespace hlds
{
    namespace
    {
        constexpr std::size_t kHeader = 244, kLengthAt = 72, kTextureCountAt = 180, kTexturesAt = 184, kTextureSize = 80;

        std::int32_t int32At(const std::vector<std::uint8_t> &in, std::size_t at)
        {
            std::int32_t v = 0;
            if (at + 4 <= in.size())
                std::memcpy(&v, in.data() + at, 4);
            return v;
        }
        void setInt32(std::vector<std::uint8_t> &out, std::size_t at, std::int32_t v)
        {
            std::memcpy(out.data() + at, &v, 4);
        }
    } // namespace

    bool ps2ModelToMdl(std::vector<std::uint8_t> &bytes, std::string &why)
    {
        if (bytes.size() >= 8 && std::memcmp(bytes.data(), "IDSQ\x0A\0\0\0", 8) == 0)
            return true; // (sequences alone: the same in both)
        if (bytes.size() < kHeader || std::memcmp(bytes.data(), "IDST\x0A\0\0\0", 8) != 0)
        {
            why = "not a version 10 studio model";
            return false;
        }
        const std::int32_t count = int32At(bytes, kTextureCountAt);
        const std::size_t table = static_cast<std::uint32_t>(int32At(bytes, kTexturesAt));
        if (count < 0 || count > 256 || table > bytes.size() || static_cast<std::size_t>(count) * kTextureSize > bytes.size() - table)
        {
            why = "its table of textures is not in the file";
            return false;
        }
        // Each is written again where it is: its palette comes to 768 bytes
        // of 1024 and goes after its texels, so there is always the room.
        for (std::int32_t t = 0; t < count; ++t)
        {
            const std::size_t record = table + static_cast<std::size_t>(t) * kTextureSize;
            const std::int32_t width = int32At(bytes, record + 68), height = int32At(bytes, record + 72);
            std::size_t at = static_cast<std::uint32_t>(int32At(bytes, record + 76));
            const auto headed = [&](std::size_t from)
            {
                return from + 32 <= bytes.size() && int32At(bytes, from + 20) == 2 &&
                       int32At(bytes, from + 24) == (width | height << 16);
            };
            // (One texture of the disc's, a chumtoad's eye, begins a few bytes
            // after where it is said to.)
            for (std::size_t on = 4; on < 32 && !headed(at); on += 4)
            {
                if (headed(at + on))
                    at += on;
            }
            const std::size_t size = width > 0 && height > 0 ? static_cast<std::size_t>(width) * static_cast<std::size_t>(height) : 0;
            if (width > 1024 || height > 1024 || size == 0 || !headed(at) || at + 32 + 1024 + size > bytes.size())
            {
                why = "a texture of it is damaged";
                return false;
            }
            Ps2Picture picture;
            ps2Palette(&bytes[at + 32], picture, true);
            std::memmove(&bytes[at], &bytes[at + 32 + 1024], size);
            std::memcpy(&bytes[at + size], picture.palette.data(), picture.palette.size());
            setInt32(bytes, record + 76, static_cast<std::int32_t>(at));
        }
        setInt32(bytes, kLengthAt, static_cast<std::int32_t>(bytes.size()));
        return true;
    }
} // namespace hlds
