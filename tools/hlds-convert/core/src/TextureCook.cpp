#include "hlds/TextureCook.hpp"
#include "hlds/TextureVariants.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <thread>

#include "HlLevel.hpp"
#include "hlds/AtomicWrite.hpp"
#include "hlds/SpriteCook.hpp"
#include "hlds/UiCook.hpp"

namespace hlds
{
    using hldata::TextureHeader;

    std::vector<std::uint8_t> packTexture(const CookedTexture &texture, std::uint32_t flags,
                                          std::uint32_t sourceHash)
    {
        TextureHeader header{};
        std::memcpy(header.magic, hldata::kTextureMagic, sizeof(header.magic));
        header.version = hldata::kTextureVersion;
        header.width = static_cast<std::uint16_t>(texture.width);
        header.height = static_cast<std::uint16_t>(texture.height);
        header.paletteColours = static_cast<std::uint16_t>(texture.paletteColours());
        header.texelBytes = static_cast<std::uint32_t>(texture.texels.size());
        header.indexBytes = static_cast<std::uint32_t>(texture.index.size());
        header.paletteBytes = (static_cast<std::uint32_t>(texture.palette.size()) + 3) & ~3u;
        // The format is the texture's own; a caller cannot contradict it.
        header.flags = (flags & ~(hldata::kTextureA3I5 | hldata::kTextureA5I3)) |
                       (texture.alphaFormat() ? hldata::kTextureA3I5 : 0u) |
                       (texture.format == TextureFormat::A5I3 ? hldata::kTextureA5I3 : 0u);
        header.sourceHash = sourceHash;

        std::vector<std::uint8_t> out(sizeof(header));
        std::memcpy(out.data(), &header, sizeof(header));
        out.insert(out.end(), texture.texels.begin(), texture.texels.end());
        out.insert(out.end(), texture.index.begin(), texture.index.end());
        out.insert(out.end(), texture.palette.begin(), texture.palette.end());
        out.resize(sizeof(header) + header.texelBytes + header.indexBytes + header.paletteBytes, 0);
        return out;
    }

    bool unpackTexture(const std::vector<std::uint8_t> &bytes, CookedTexture &texture,
                       TextureHeader &header)
    {
        if (bytes.size() < sizeof(header))
            return false;
        std::memcpy(&header, bytes.data(), sizeof(header));
        if (!hldata::textureHeaderValid(header, static_cast<std::uint32_t>(bytes.size())))
            return false;
        const std::uint8_t *p = bytes.data() + sizeof(header);
        texture.width = header.width;
        texture.height = header.height;
        texture.format = (header.flags & hldata::kTextureA5I3)   ? TextureFormat::A5I3
                         : (header.flags & hldata::kTextureA3I5) ? TextureFormat::A3I5
                                                                 : TextureFormat::Tex4x4;
        texture.texels.assign(p, p + header.texelBytes);
        p += header.texelBytes;
        texture.index.assign(p, p + header.indexBytes);
        p += header.indexBytes;
        texture.palette.assign(p, p + header.paletteColours * 2);
        return true;
    }

    namespace
    {
        /// `to` as the same file as `from` (a hard link, else a copy of
        /// `bytes`), whole or not at all.
        bool linkOrCopy(const std::filesystem::path &from, const std::filesystem::path &to,
                        const std::vector<std::uint8_t> &bytes)
        {
            // (A temporary name of writeFileAtomic's kind, one per call:
            // two maps cooked at once may put the same file in place.)
            static std::atomic<unsigned> calls{0};
            std::error_code ec;
            std::filesystem::path temp = to;
            temp += ".tmplink" + processTag() + "_" + std::to_string(calls++);
            std::filesystem::remove(temp, ec);
            ec.clear();
            std::filesystem::create_hard_link(from, temp, ec);
            if (!ec)
            {
                std::filesystem::rename(temp, to, ec);
                if (!ec)
                    return true;
                std::filesystem::remove(temp, ec);
            }
            std::string error;
            return writeFileAtomic(to, bytes, error);
        }

        /// A texture's pixels: in the map, or in one of its WADs.
        bool sourceOf(const BspTexture &tex, const WadSet &wads, IndexedImage &source)
        {
            if (tex.embedded)
            {
                source.width = tex.width;
                source.height = tex.height;
                source.pixels = tex.pixels;
                source.palette = tex.palette;
                return true;
            }
            std::string ignored;
            return wads.read(tex.name, source, ignored);
        }

        /// Everything a cooked file depends on: what its header's hash is.
        /// `form`: 0 4x4, 1 A3I5, 3 light (which may be A5I3).
        std::uint32_t cookHash(const IndexedImage &source, const TextureSize &size, int colours, int form,
                               std::uint32_t version)
        {
            std::uint32_t hash =
                hldata::crc32(source.pixels.data(), static_cast<std::uint32_t>(source.pixels.size()));
            hash ^= hldata::crc32(source.palette.data(), static_cast<std::uint32_t>(source.palette.size())) * 31u;
            const std::uint32_t settings[] = {source.width,
                                              source.height,
                                              size.width,
                                              size.height,
                                              static_cast<std::uint32_t>(colours),
                                              static_cast<std::uint32_t>(form),
                                              version};
            hash ^= hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) * 131u;
            return hash;
        }

        /// Runs `job(i)` for i below `count` on as many threads as may encode.
        template <typename Job>
        void inParallel(std::size_t count, const Job &job)
        {
            std::atomic<std::size_t> next{0};
            auto worker = [&]()
            {
                for (std::size_t i = next.fetch_add(1); i < count; i = next.fetch_add(1))
                    job(i);
            };
            const unsigned threads = std::max(1u, std::min<unsigned>(encodeThreads(), static_cast<unsigned>(count)));
            std::vector<std::thread> pool;
            for (unsigned i = 1; i < threads; ++i)
                pool.emplace_back(worker);
            worker();
            for (std::thread &thread : pool)
                thread.join();
        }

        struct Job
        {
            std::string name;
            std::filesystem::path path;
            RgbaImage image;
            int colours = 0;
            TextureFormat format = TextureFormat::Tex4x4;
            std::uint32_t flags = 0;
            std::uint32_t hash = 0;
            /// A3I5 or A5I3, whichever is nearer the picture (spriteAtlasError).
            bool eitherAlpha = false;
            std::string error;
            bool ok = false;
        };
    } // namespace

    bool cookTextures(const BspFile &bsp, const WadSet &wads, const TexturePlan &plan,
                      ITextureEncoder &encoder, const std::filesystem::path &texDir,
                      TextureCookReport &report, std::string &error)
    {
        report = TextureCookReport();

        // First, in order and on this thread: find each texture's pixels and
        // decide whether the card already has it. What is left is a list of
        // independent jobs.
        std::vector<Job> jobs;
        for (std::size_t t = 0; t < bsp.textures.size(); ++t)
        {
            const bool wantsLight = t < plan.lightSizes.size() && plan.lightSizes[t].width != 0;
            if (plan.sizes[t].width == 0 && plan.alphaSizes[t].width == 0 && !wantsLight)
                continue;
            const BspTexture &tex = bsp.textures[t];

            IndexedImage source;
            if (!sourceOf(tex, wads, source))
            {
                report.missing.push_back(tex.name);
                continue;
            }

            const bool keyed = !tex.name.empty() && tex.name[0] == '{';
            // Each form the plan asks for. In the opaque form a '{' texture's
            // index 255 is just a colour, as it is on a wall in the game; in
            // the A3I5 form it is a hole; in the light form (an additive
            // brush's) it is a colour again, and brightness is alpha.
            for (int form = 0; form < 3; ++form)
            {
                const bool a3i5 = form != 0;
                const bool light = form == 2;
                const TextureSize size = light ? (wantsLight ? plan.lightSizes[t] : TextureSize{})
                                         : a3i5 ? plan.alphaSizes[t] : plan.sizes[t];
                if (size.width == 0)
                    continue;
                const int colours = a3i5 ? hldata::kA3I5Colours : plan.paletteColours[t];

                // Everything the output depends on. (3: the light form,
                // since it may be A5I3.)
                const std::uint32_t hash = cookHash(source, size, colours, light ? 3 : form, encoder.version());

                char fileName[40];
                hldata::textureFileName(tex.name.c_str(), size.width, size.height, a3i5,
                                        fileName, light);
                // (A 4x4 one under a name that says its colours: two maps
                // may want it with different palettes. TextureVariants.hpp.)
                const std::filesystem::path path =
                    texDir / (a3i5 ? std::string(fileName) : stagedTextureName(fileName, colours));
                if (!a3i5)
                    report.variants[fileName] = colours;

                std::vector<std::uint8_t> existing;
                std::string ignored;
                CookedTexture old;
                TextureHeader oldHeader;
                if (readFile(path, existing, ignored) &&
                    unpackTexture(existing, old, oldHeader) && oldHeader.sourceHash == hash)
                {
                    ++report.reused;
                    continue;
                }
                // (A stage from before the names: the plain file, if it is
                // the same, is put under its new name, not encoded again.)
                if (!a3i5 && readFile(texDir / fileName, existing, ignored) &&
                    unpackTexture(existing, old, oldHeader) && oldHeader.sourceHash == hash &&
                    linkOrCopy(texDir / fileName, path, existing))
                {
                    ++report.reused;
                    continue;
                }

                Job job;
                job.name = tex.name;
                job.path = path;
                job.image = resample(toRgba(source, a3i5 && !light), size.width, size.height, a3i5);
                brighten(job.image);
                if (light)
                    lightToAlpha(job.image);
                job.colours = colours;
                job.format = a3i5 ? TextureFormat::A3I5 : TextureFormat::Tex4x4;
                job.flags = (keyed ? hldata::kTextureColourKey : 0u) |
                            (a3i5 ? hldata::kTextureA3I5 : 0u) | (light ? hldata::kTextureLight : 0u);
                job.hash = hash;
                // (Light is mostly one hue fading out: often nearer in A5I3.)
                job.eitherAlpha = light;
                jobs.push_back(std::move(job));
            }
        }

        // Then the encoding, which is nearly all of a cook's time and is one
        // external process per texture: spread over the machine's cores. Each
        // worker takes the next job off a shared counter.
        std::atomic<std::size_t> next{0};
        auto worker = [&]()
        {
            for (;;)
            {
                const std::size_t i = next.fetch_add(1);
                if (i >= jobs.size())
                    return;
                Job &job = jobs[i];
                CookedTexture encoded, other;
                std::string otherError;
                if (!encoder.encode(job.image, job.colours, job.format, encoded, job.error))
                    continue;
                if (job.eitherAlpha &&
                    encoder.encode(job.image, hldata::kA5I3Colours, TextureFormat::A5I3, other, otherError))
                {
                    const double a3i5 = spriteAtlasError(job.image, encoded);
                    const double a5i3 = spriteAtlasError(job.image, other);
                    if (a5i3 >= 0 && (a3i5 < 0 || a5i3 < a3i5))
                        encoded = std::move(other);
                }
                job.ok = writeFileAtomic(job.path, packTexture(encoded, job.flags, job.hash),
                                         job.error);
            }
        };
        // (No more than may encode at once: a thread more would only wait.)
        const unsigned threads =
            std::max(1u, std::min<unsigned>(encodeThreads(), static_cast<unsigned>(jobs.size())));
        std::vector<std::thread> pool;
        for (unsigned i = 1; i < threads; ++i)
            pool.emplace_back(worker);
        worker();
        for (std::thread &thread : pool)
            thread.join();

        for (const Job &job : jobs)
        {
            if (!job.ok)
            {
                error = "texture '" + job.name + "': " + job.error;
                return false;
            }
            ++report.encoded;
        }
        return true;
    }

    std::vector<int> curveCaps(int cap, int texels)
    {
        // (No block has more than four colours of its own: past that a cap
        // changes nothing.)
        const int most = std::min(512, std::max(2, texels / 4)) & ~1;
        const int least = std::min(16, cap);
        std::vector<int> caps;
        // (Half and twice: a finer curve bought a quarter more of the gain
        // for half as many encodes again -- palette_study, 29 Nov 2026.)
        for (const int c : {cap / 2, cap, cap * 2})
            caps.push_back(std::clamp(c & ~1, least, std::max(least, most)));
        caps.push_back(cap); // (today's, whatever the bounds)
        std::sort(caps.begin(), caps.end());
        caps.erase(std::unique(caps.begin(), caps.end()), caps.end());
        return caps;
    }

    bool measureColourCurves(const BspFile &bsp, const WadSet &wads, const TexturePlan &plan,
                             ITextureEncoder &encoder, const std::filesystem::path &texDir,
                             std::vector<ColourCurve> &curves, ColourCurveReport &report, std::string &error)
    {
        report = ColourCurveReport();
        curves.assign(bsp.textures.size(), ColourCurve());
        struct Point
        {
            std::size_t texture;
            std::size_t slot;
            std::filesystem::path path;
            std::uint32_t hash;
            std::uint32_t flags;
            bool encode = false;
            bool ok = false;
            std::string error;
        };
        std::vector<RgbaImage> pictures(bsp.textures.size());
        std::vector<Point> points;
        for (std::size_t t = 0; t < bsp.textures.size() && t < plan.sizes.size(); ++t)
        {
            const TextureSize size = plan.sizes[t];
            if (size.width == 0 || t >= plan.paletteColours.size() || plan.paletteColours[t] <= 0)
                continue;
            const BspTexture &tex = bsp.textures[t];
            IndexedImage source;
            if (!sourceOf(tex, wads, source))
                continue; // (cookTextures says it is missing)
            pictures[t] = resample(toRgba(source, false), size.width, size.height, false);
            brighten(pictures[t]);
            char fileName[40];
            hldata::textureFileName(tex.name.c_str(), size.width, size.height, false, fileName);
            ColourCurve &curve = curves[t];
            curve.texels = static_cast<int>(size.width) * size.height;
            curve.today = plan.paletteColours[t];
            const bool keyed = !tex.name.empty() && tex.name[0] == '{';
            for (const int cap : curveCaps(curve.today, curve.texels))
            {
                ColourPoint point;
                point.cap = cap;
                curve.points.push_back(point);
                Point job;
                job.texture = t;
                job.slot = curve.points.size() - 1;
                job.path = texDir / stagedTextureName(fileName, cap);
                job.hash = cookHash(source, size, cap, 0, encoder.version());
                job.flags = keyed ? hldata::kTextureColourKey : 0u;
                points.push_back(std::move(job));
            }
            ++report.textures;
        }

        // Each point: its file if the stage has it already, else encoded
        // and kept there (today's is then cookTextures' own, found again).
        inParallel(points.size(),
                   [&](std::size_t i)
                   {
                       Point &job = points[i];
                       ColourPoint &point = curves[job.texture].points[job.slot];
                       std::vector<std::uint8_t> bytes;
                       CookedTexture cooked;
                       hldata::TextureHeader header;
                       std::string ignored;
                       if (!(readFile(job.path, bytes, ignored) && unpackTexture(bytes, cooked, header) &&
                             header.sourceHash == job.hash))
                       {
                           job.encode = true;
                           if (!encoder.encode(pictures[job.texture], point.cap, TextureFormat::Tex4x4, cooked,
                                               job.error))
                               return;
                           bytes = packTexture(cooked, job.flags, job.hash);
                           if (!writeFileAtomic(job.path, bytes, job.error))
                               return;
                       }
                       RgbaImage decoded;
                       if (!decodeTexture(cooked, decoded, job.error))
                           return;
                       const RgbaImage &picture = pictures[job.texture];
                       double sum = 0;
                       for (std::size_t p = 0; p + 3 < picture.rgba.size(); p += 4)
                           for (int c = 0; c < 3; ++c)
                           {
                               const double d = double(picture.rgba[p + c]) - decoded.rgba[p + c];
                               sum += d * d;
                           }
                       point.colours = cooked.paletteColours();
                       point.bytes = static_cast<std::uint32_t>((cooked.palette.size() + 3) & ~std::size_t(3));
                       point.error = sum;
                       point.fileBytes = bytes.size();
                       job.ok = true;
                   });
        for (const Point &job : points)
        {
            if (!job.ok)
            {
                error = "texture '" + bsp.textures[job.texture].name + "': " + job.error;
                return false;
            }
            ++(job.encode ? report.encoded : report.reused);
            const ColourPoint &point = curves[job.texture].points[job.slot];
            report.stageBytes += point.fileBytes;
            if (point.cap != curves[job.texture].today)
                report.extraBytes += point.fileBytes;
        }
        return true;
    }

    /// An 8-bit, uncompressed Windows bitmap: what the game's sky
    /// pictures are.
    bool readBmp8(const std::filesystem::path &path, RgbaImage &out, std::string &error)
    {
        std::vector<std::uint8_t> bytes;
        if (!readFile(path, bytes, error))
            return false;
        auto u32 = [&](std::size_t at) -> std::uint32_t
        {
            return bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) |
                   (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
        };
        if (bytes.size() < 54 || bytes[0] != 'B' || bytes[1] != 'M')
        {
            error = path.filename().string() + " is not a bitmap";
            return false;
        }
        const std::uint32_t pixels = u32(10);
        const std::uint32_t headerSize = u32(14);
        const auto width = static_cast<std::int32_t>(u32(18));
        const auto rawHeight = static_cast<std::int32_t>(u32(22));
        const int height = rawHeight < 0 ? -rawHeight : rawHeight;
        const int bits = bytes[28] | (bytes[29] << 8);
        const std::uint32_t compression = u32(30);
        const std::size_t palette = 14 + headerSize;
        const std::size_t stride = (static_cast<std::size_t>(width) + 3) & ~std::size_t(3);
        if (bits != 8 || compression != 0 || width <= 0 || height <= 0 || width > 1024 ||
            height > 1024 || palette + 1024 > bytes.size() ||
            pixels + stride * height > bytes.size())
        {
            error = path.filename().string() + " is not an 8-bit uncompressed bitmap";
            return false;
        }
        out.width = width;
        out.height = height;
        out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
        for (int y = 0; y < height; ++y)
        {
            // Rows are stored bottom to top unless the height is negative.
            const std::size_t row = pixels + stride * (rawHeight < 0 ? y : height - 1 - y);
            for (int x = 0; x < width; ++x)
            {
                const std::uint8_t *colour = &bytes[palette + bytes[row + x] * 4];
                std::uint8_t *to = out.at(x, y);
                to[0] = colour[2];
                to[1] = colour[1];
                to[2] = colour[0];
                to[3] = 255;
            }
        }
        return true;
    }

    namespace
    {
        std::string lowerName(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

        /// `name` in `dir` in any mix of cases (a disc's may be GFX/ENV);
        /// `dir / name` if there is none.
        std::filesystem::path inNoCase(const std::filesystem::path &dir, const std::string &name)
        {
            std::error_code ec;
            const std::string want = lowerName(name);
            for (const auto &entry : std::filesystem::directory_iterator(dir, ec))
            {
                if (lowerName(entry.path().filename().string()) == want)
                    return entry.path();
            }
            return dir / name;
        }

        /// A side's picture: the 8-bit bitmap most skies have, else the TGA
        /// some have only (xen8, xen10...), as the game looks for both.
        std::filesystem::path skyPath(const std::filesystem::path &gameDir, const std::string &name,
                                      const char *side)
        {
            const std::filesystem::path folder = inNoCase(inNoCase(gameDir, "gfx"), "env");
            const std::filesystem::path bmp = inNoCase(folder, name + side + ".bmp");
            std::error_code ec;
            if (std::filesystem::is_regular_file(bmp, ec))
                return bmp;
            return inNoCase(folder, name + side + ".tga");
        }

        bool readSkySide(const std::filesystem::path &path, RgbaImage &image, std::string &error)
        {
            if (lowerName(path.extension().string()) != ".tga")
                return readBmp8(path, image, error);
            std::vector<std::uint8_t> bytes;
            if (!readFile(path, bytes, error))
                return false;
            if (!readTga(bytes, image, error))
            {
                error = path.filename().string() + ": " + error;
                return false;
            }
            return true;
        }
    } // namespace

    bool skyExists(const std::filesystem::path &gameDir, const std::string &name)
    {
        if (name.empty())
            return false;
        for (const char *side : kSkySides)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(skyPath(gameDir, name, side), ec))
                return false;
        }
        return true;
    }

    int plainSkySides(const std::filesystem::path &gameDir, const std::string &name)
    {
        int plain = 0;
        for (int n = 0; n < 6; ++n)
        {
            RgbaImage image;
            std::string ignored;
            if (!readSkySide(skyPath(gameDir, name, kSkySides[n]), image, ignored) || image.rgba.size() < 4)
                continue;
            bool same = true;
            for (std::size_t i = 4; i + 3 < image.rgba.size() && same; i += 4)
                same = std::equal(&image.rgba[i], &image.rgba[i] + 3, &image.rgba[0]);
            plain |= same ? 1 << n : 0;
        }
        return plain;
    }

    bool cookSky(const std::filesystem::path &gameDir, const std::string &name,
                 ITextureEncoder &encoder, const std::filesystem::path &texDir, std::string &error,
                 bool finer, int plain)
    {
        // (Each side at the sky's size; then, with `finer`, the ones round
        // the horizon at twice that.)
        const int sides = 6 + (finer ? hldata::kSkyFinerSides : 0);
        for (int n = 0; n < sides; ++n)
        {
            const char *side = kSkySides[n % 6];
            const bool one = ((plain >> (n % 6)) & 1) != 0;
            if (one && n >= 6)
                continue;
            const int size = one ? kSkyPlainSize : n < 6 ? kSkySize : 2 * kSkySize;
            RgbaImage image;
            if (!readSkySide(skyPath(gameDir, name, side), image, error))
                return false;
            const std::uint32_t settings[] = {static_cast<std::uint32_t>(size),
                                              encoder.version()};
            const std::uint32_t hash =
                hldata::crc32(image.rgba.data(), static_cast<std::uint32_t>(image.rgba.size())) ^
                hldata::crc32(reinterpret_cast<const std::uint8_t *>(settings), sizeof(settings)) *
                    131u;
            char fileName[40];
            hldata::textureFileName((name + side).c_str(), size, size, false, fileName);
            const std::filesystem::path path = texDir / fileName;

            std::vector<std::uint8_t> existing;
            std::string ignored;
            CookedTexture old;
            TextureHeader oldHeader;
            if (readFile(path, existing, ignored) && unpackTexture(existing, old, oldHeader) &&
                oldHeader.sourceHash == hash)
                continue;

            CookedTexture encoded;
            if (!encoder.encode(resample(image, size, size), 256, TextureFormat::Tex4x4,
                                encoded, error) ||
                !writeFileAtomic(path, packTexture(encoded, hldata::kTextureSky, hash), error))
                return false;
        }
        return true;
    }
} // namespace hlds
