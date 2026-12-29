// (Games between consoles: only in a program that has them, HlGameBuild.hpp.)
#include "HlGameBuild.hpp"
#if HLDS_WITH(NET)
#include "net/DlHost.hpp"

#ifndef HLDS_CHILD

#include <cstdlib>
#include <cstring>
#include <new>

#include <nds.h>
#include <sys/stat.h>

#include "HlLevel.hpp"
#include "game/Families.hpp"
#include "net/NetLink.hpp"

namespace hlrt::dlhost
{
    namespace
    {
        using namespace hldata;

        // (All of it in the DSi's memory, as MapShare.cpp's is.)
#define HL_TWL_TEXT(name, text) TWL_DATA const char name[] = text
        HL_TWL_TEXT(kRead, "rb");
        HL_TWL_TEXT(kWrite, "wb");
        HL_TWL_TEXT(kCommon, "common.npac");
        HL_TWL_TEXT(kProgram, "dlplay/");
        HL_TWL_TEXT(kFolder, "%sdlsend");
        HL_TWL_TEXT(kSums, "%sdlsend/sums");
        HL_TWL_TEXT(kKeys, "%sdlsend/%08lx.key");

        /// Read of a file in a frame, while there is some of it left: once,
        /// for the lobby's music (MapShare.cpp's kRead).
        constexpr std::size_t kSlice = 16 * 1024;

        struct Host
        {
            DlOffer offer;
            /// What is to be offered, as it was added: `at` of `count` found.
            struct
            {
                DlContent content;
                char path[kDlPathMost];
            } wanted[DlOffer::kMost];
            int count = 0, at = 0;
            std::FILE *file = nullptr; ///< wanted[at]'s, being read
            std::uint32_t bytes = 0, done = 0, when = 0, crc = 0;
            DlSums sums;
            bool sumsNew = false;
            bool ready = false;
            DlRandom random;
            DlGiving giving;
            int first = 1000; ///< how far the first demo is, of a thousand
            std::uint32_t slices = 0;
            std::uint8_t room[kSlice];
        };
        TWL_BSS Host *host;

        using Path = char[160];

        /// Where a file of the offer is on this card. (The families of the
        /// game are the ones made for the program that is sent, in this one.)
        HL_TWL_CODE const char *whereIs(const char *path, Path &out)
        {
            if (std::strncmp(path, kProgram, sizeof(kProgram) - 1) == 0)
            {
                for (int f = kFamilyBoss; f < kFamilyCount; ++f)
                {
                    const char *sent = families::sentPath(static_cast<GameFamily>(f));
                    if (sent != nullptr && std::strcmp(std::strrchr(sent, '/') + 1, path + sizeof(kProgram) - 1) == 0)
                        return sent;
                }
                return nullptr;
            }
            std::snprintf(out, sizeof(out), "%s%s", global.gameDir().c_str(), path);
            return out;
        }
        HL_TWL_CODE bool ofProgram(const char *path) { return std::strncmp(path, kProgram, sizeof(kProgram) - 1) == 0; }

        HL_TWL_CODE const char *keptIn(const char *format, Path &out, std::uint32_t guest = 0)
        {
            std::snprintf(out, sizeof(out), format, global.savesDir().c_str(), static_cast<unsigned long>(guest));
            return out;
        }
        HL_TWL_CODE int readWhole(const char *path, std::uint8_t *to, int most)
        {
            std::FILE *file = std::fopen(path, kRead);
            if (file == nullptr)
                return -1;
            const int got = static_cast<int>(std::fread(to, 1, static_cast<std::size_t>(most), file));
            std::fclose(file);
            return got;
        }
        HL_TWL_CODE bool writeWhole(const char *path, const std::uint8_t *from, int size)
        {
            Path folder;
            mkdir(keptIn(kFolder, folder), 0777);
            std::FILE *file = std::fopen(path, kWrite);
            if (file == nullptr)
                return false;
            const bool good = std::fwrite(from, 1, static_cast<std::size_t>(size), file) == static_cast<std::size_t>(size);
            return std::fclose(file) == 0 && good;
        }

        /// What keys are made from: when the consoles come, when the card and
        /// the radio answer, counted in the CPU's cycles.
        HL_TWL_CODE void stir()
        {
            struct
            {
                std::uint64_t ticks;
                std::uint32_t frame;
                netlink::DlCounts radio;
                touchPosition touch;
            } now;
            std::memset(&now, 0, sizeof(now));
            now.ticks = systemCounterGetTicks();
            now.frame = Global::vblanks();
            now.radio = netlink::dlCounts();
            touchRead(&now.touch);
            host->random.stir(&now, sizeof(now));
        }

        /// wanted[at] is known: into the offer, and the next.
        HL_TWL_CODE void next(bool good, std::uint32_t crc)
        {
            if (host->file != nullptr)
                std::fclose(host->file);
            host->file = nullptr;
            const auto &one = host->wanted[host->at++];
            if (good)
                host->offer.add(one.content, one.path, host->bytes, crc);
        }

        /// The next file opened -- or known already. False: none left.
        HL_TWL_CODE bool openNext()
        {
            if (host->at >= host->count)
                return false;
            const char *name = host->wanted[host->at].path;
            Path path;
            const char *at = whereIs(name, path);
            struct stat about{};
            if (at == nullptr || stat(at, &about) != 0 || about.st_size <= 0)
            {
                next(false, 0);
                return true;
            }
            host->bytes = static_cast<std::uint32_t>(about.st_size);
            host->when = static_cast<std::uint32_t>(about.st_mtime);
            host->done = 0;
            host->crc = kCrcStart;
            std::uint32_t known = 0;
            // (The program's own have no date of theirs, and are short.)
            if (!ofProgram(name) && host->sums.find(name, host->bytes, host->when, known))
            {
                next(true, known);
                return true;
            }
            host->file = std::fopen(at, kRead);
            if (host->file == nullptr)
                next(false, 0);
            else
                std::setvbuf(host->file, nullptr, _IONBF, 0);
            return true;
        }

        HL_TWL_CODE void allKnown()
        {
            if (host->sumsNew)
            {
                static TWL_BSS std::uint8_t bytes[kDlSumsBytes];
                Path path;
                dlSumsWrite(host->sums, bytes);
                writeWhole(keptIn(kSums, path), bytes, sizeof(bytes));
                host->sumsNew = false;
            }
            for (int n = 0; n < host->offer.count; ++n)
            {
                if (host->offer.files[n].content != kDlCommon)
                {
                    host->first = dlPermilleOf(host->offer, host->offer.files[n].content);
                    break;
                }
            }
            host->ready = true;
        }
    } // namespace

    // (In both consoles' memory: asked on a DS too, which has none of the rest.)
    bool on() { return isDSiMode() && host != nullptr; }

    HL_TWL_CODE bool begin()
    {
        end();
        if (!isDSiMode())
            return false;
        void *room = std::malloc(sizeof(Host));
        if (room == nullptr)
            return false;
        host = new (room) Host();
        Path path;
        int size = readWhole(keptIn(kSums, path), host->room, sizeof(host->room));
        if (!dlSumsRead(host->room, size, host->sums))
            host->sums = DlSums();
        host->giving.begin(Global::vblanks());
        add(kDlCommon, kCommon);
        return true;
    }

    HL_TWL_CODE void add(DlContent content, const char *path)
    {
        if (host == nullptr || host->count >= DlOffer::kMost)
            return;
        for (int n = 0; n < host->count; ++n)
        {
            if (std::strcmp(host->wanted[n].path, path) == 0)
                return;
        }
        auto &one = host->wanted[host->count++];
        one.content = content;
        std::snprintf(one.path, sizeof(one.path), "%s", path);
    }

    HL_TWL_CODE void end()
    {
        if (host == nullptr)
            return;
        if (host->file != nullptr)
            std::fclose(host->file);
        // (The keys' beginnings do not stay in memory.)
        std::memset(static_cast<void *>(host), 0, sizeof(Host));
        std::free(host);
        host = nullptr;
    }

    HL_TWL_CODE void frame()
    {
        if (host == nullptr)
            return;
        stir();
        // (Those whose sums are known already are passed by, as many as a
        // frame has time for.)
        const std::uint32_t frame = Global::vblanks();
        while (host->file == nullptr && !host->ready && Global::vblanks() == frame)
        {
            if (!openNext())
                allKnown();
        }
        if (host->file == nullptr)
            return;
        const std::size_t got = std::fread(host->room, 1, kSlice, host->file);
        host->crc = crc32Update(host->crc, host->room, got);
        host->done += static_cast<std::uint32_t>(got);
        if (got == kSlice && host->done < host->bytes)
            return;
        const bool good = host->done == host->bytes;
        const std::uint32_t crc = crc32Finish(host->crc);
        const char *name = host->wanted[host->at].path;
        if (good && !ofProgram(name))
        {
            host->sums.put(name, host->bytes, host->when, crc);
            host->sumsNew = true;
        }
        next(good, crc);
    }

    HL_TWL_CODE bool ready() { return host != nullptr && host->ready; }

    HL_TWL_CODE int percent()
    {
        if (host == nullptr || host->count == 0)
            return 0;
        const std::uint32_t part = host->file != nullptr && host->bytes >= 100 ? host->done / (host->bytes / 100) : 0;
        return (host->at * 100 + static_cast<int>(part < 100 ? part : 100)) / host->count;
    }

    HL_TWL_CODE std::uint32_t list(std::uint8_t *&data)
    {
        data = ready() ? static_cast<std::uint8_t *>(std::malloc(kDlOfferMostBytes)) : nullptr;
        return data != nullptr ? static_cast<std::uint32_t>(dlOfferWrite(host->offer, data, kDlOfferMostBytes)) : 0;
    }

    HL_TWL_CODE std::FILE *file(std::uint32_t index, const DlOffered *&offered)
    {
        if (!ready() || index >= static_cast<std::uint32_t>(host->offer.count))
            return nullptr;
        offered = &host->offer.files[index];
        Path path;
        const char *at = whereIs(offered->path, path);
        std::FILE *file = at != nullptr ? std::fopen(at, kRead) : nullptr;
        if (file != nullptr)
            std::setvbuf(file, nullptr, _IONBF, 0);
        return file;
    }

    HL_TWL_CODE int keys(std::uint32_t guest, std::uint8_t contents, std::uint8_t *frame, int size)
    {
        if (host == nullptr || guest == 0)
            return 0;
        Path path;
        std::uint8_t bytes[kDlKeysBytes];
        DlGuestKeys keys;
        keptIn(kKeys, path, guest);
        if (!dlKeysRead(bytes, readWhole(path, bytes, sizeof(bytes)), keys))
        {
            // (Read back: keys the card has not kept would leave the console
            // files that nothing opens.)
            if (!keys.make(host->random))
                return 0;
            dlKeysWrite(keys, bytes);
            if (!writeWhole(path, bytes, sizeof(bytes)) || !dlKeysRead(bytes, readWhole(path, bytes, sizeof(bytes)), keys))
                return 0;
        }
        return dlKeyWrite(guest, contents, keys, frame, size);
    }

    HL_TWL_CODE void present(unsigned consoles)
    {
        if (host != nullptr)
            host->giving.frame(consoles, host->first, Global::vblanks());
    }

    HL_TWL_CODE void heard(int console, std::uint8_t what, int permille)
    {
        if (host != nullptr)
            host->giving.heard(console, what, permille);
    }

    HL_TWL_CODE std::uint8_t stands(int console, int &permille)
    {
        if (host == nullptr || console < 1 || console >= kNetPlayers)
            return DlGiving::kUnheard;
        permille = host->giving.permille[console];
        return host->giving.says[console];
    }

    HL_TWL_CODE bool playable(int permille) { return host != nullptr && permille >= host->first; }

    HL_TWL_CODE bool done() { return host != nullptr && host->giving.done(Global::vblanks()); }
} // namespace hlrt::dlhost
#endif
#endif // HLDS_WITH(NET)
