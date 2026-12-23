// (In the DSi part of the program: the linker takes a *.twl.cpp there. In
// this folder, last of the build's, as what a header gives both this file and
// a DS guest's code is kept from the first that has it: child/build.py.)
#include "net/GuestFiles.hpp"

#include "Global.hpp"
#include "HlDlStore.hpp"
#include "HlNpacBank.hpp"
#include "net/AirDevice.hpp"
#include "net/GuestLoad.hpp"

#include <nds.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <new>
#include <sys/dirent.h>

// libnds's own file calls for the card (source/arm9/libc/fat_device.h), asked
// directly: by their usual names they would come with a part for a DS too.
extern "C"
{
    int fat_open(const char *path, int flags, mode_t mode);
    ssize_t fat_read(int fd, void *to, size_t size);
    ssize_t fat_write(int fd, const void *from, size_t size);
    off_t fat_lseek(int fd, off_t offset, int whence);
    int fat_close(int fd);
    int fat_unlink(const char *path);
    int fat_mkdir(const char *path, mode_t mode);
    void *fat_opendir(const char *path, DIR *dir);
    struct dirent *fat_readdir(DIR *dir);
    int fat_closedir(DIR *dir);
}

namespace hlrt::files
{
    namespace
    {
        /// The SD, as DlStore wants a card.
        struct Card
        {
            using Path = char[80];
            int taking = -1; ///< the file being taken

            static const char *whole(const char *path, Path &out)
            {
                std::snprintf(out, sizeof(out), "sd:/%s", path);
                return out;
            }
            int read(const char *path, std::uint8_t *to, int most)
            {
                Path at;
                const int fd = fat_open(whole(path, at), O_RDONLY, 0);
                if (fd == -1)
                    return -1;
                const off_t size = fat_lseek(fd, 0, SEEK_END);
                const bool good = size >= 0 && size <= most && fat_lseek(fd, 0, SEEK_SET) == 0 &&
                                  fat_read(fd, to, static_cast<size_t>(size)) == size;
                fat_close(fd);
                return good ? static_cast<int>(size) : -1;
            }
            bool write(const char *path, const std::uint8_t *from, int size)
            {
                Path at;
                const int fd = fat_open(whole(path, at), O_WRONLY | O_CREAT | O_TRUNC, 0666);
                if (fd == -1)
                    return false;
                const bool good = fat_write(fd, from, static_cast<size_t>(size)) == size;
                return fat_close(fd) == 0 && good;
            }
            void remove(const char *path)
            {
                Path at;
                fat_unlink(whole(path, at));
            }
            void folder(const char *path)
            {
                Path at;
                fat_mkdir(whole(path, at), 0777);
            }
            bool create(const char *path)
            {
                Path at;
                taking = fat_open(whole(path, at), O_WRONLY | O_CREAT | O_TRUNC, 0666);
                return taking != -1;
            }
            bool append(const std::uint8_t *from, std::uint32_t size)
            {
                return fat_write(taking, from, size) == static_cast<ssize_t>(size);
            }
            bool close()
            {
                const int fd = taking;
                taking = -1;
                return fd != -1 && fat_close(fd) == 0;
            }
            template <class Name>
            void each(const char *path, Name &&name)
            {
                Path at;
                DIR dir{};
                dir.dp = fat_opendir(whole(path, at), &dir);
                if (dir.dp == nullptr)
                    return;
                while (const dirent *entry = fat_readdir(&dir))
                {
                    if (!name(entry->d_name))
                        break;
                }
                fat_closedir(&dir);
            }
        };

        /// One of the host's files, open.
        struct Reading
        {
            int fd = -1;
            std::uint32_t size = 0, crc = 0;
            hldata::DlCipher cipher;

            bool read(std::uint32_t at, std::uint8_t *to, std::uint32_t bytes)
            {
                if (fd == -1 || at > size || bytes > size - at || fat_lseek(fd, static_cast<off_t>(at), SEEK_SET) < 0 ||
                    fat_read(fd, to, bytes) != static_cast<ssize_t>(bytes))
                    return false;
                cipher.crypt(at, to, bytes);
                return true;
            }
            void close()
            {
                if (fd != -1)
                    fat_close(fd);
                fd = -1;
            }
        };

        struct Files
        {
            Card card;
            hldata::DlStore<Card> store;
            hldata::DlRandom random;
            alignas(4) std::uint8_t room[hldata::DlTaking::kRoom];
        };
        Files *held = nullptr;
        Reading common;
        std::uint8_t *commonTable = nullptr;
        std::uint8_t *map = nullptr; ///< the map's archive, behind its table

        constexpr std::uint32_t kLine = 32; ///< the cache's: what the card is best read to
        constexpr std::uint32_t kPiece = 64 * 1024;

        std::uint32_t rounded(std::uint32_t bytes) { return (bytes + kLine - 1) & ~(kLine - 1); }

        /// Not secret, but never twice the same: what a file is encrypted
        /// with is made from it (the keys are the host's to make).
        void stir()
        {
            const std::time_t now = std::time(nullptr);
            held->random.stir(&now, sizeof(now));
            while (!held->random.ready())
            {
                // (The timer that counts the CPU's cycles, against the card's
                // answer, which comes when it comes.)
                std::uint8_t byte[16];
                held->card.read("_nds/hl.none", byte, sizeof(byte));
                const std::uint64_t ticks = systemCounterGetTicks();
                held->random.stir(&ticks, sizeof(ticks));
            }
        }

        bool openFile(const char *path, Reading &file)
        {
            if (held == nullptr)
                return false;
            for (int c = 0; c < hldata::kDlContents; ++c)
            {
                const auto content = static_cast<hldata::DlContent>(c);
                char name[hldata::DlStore<Card>::kPath];
                if (!held->store.where(content, path, name, sizeof(name), file.cipher, file.size))
                    continue;
                const hldata::DlSet &set = held->store.sets[c];
                file.crc = set.files[set.find(path)].crc;
                Card::Path at;
                file.fd = fat_open(Card::whole(name, at), O_RDONLY, 0);
                // (The list says how long it is: one cut short is not it.)
                if (file.fd != -1 && fat_lseek(file.fd, 0, SEEK_END) == static_cast<off_t>(file.size))
                    return true;
                file.close();
                return false;
            }
            return false;
        }

        /// An archive's start, up to its members' data, malloc'd (`size` of
        /// it), and how many it has.
        std::uint8_t *readHead(Reading &file, std::uint32_t &size, std::uint32_t &count)
        {
            // (14 KB for what is shared, 30 for the longest map seen.)
            for (std::uint32_t most = kPiece; most <= 4 * kPiece; most *= 2)
            {
                size = std::min(most, file.size);
                auto *head = static_cast<std::uint8_t *>(std::malloc(size));
                if (head == nullptr || !file.read(0, head, size))
                {
                    std::free(head);
                    return nullptr;
                }
                count = hldata::npacFiles(head, size);
                if (count != 0)
                    return head;
                std::free(head);
                if (size == file.size)
                    break;
            }
            return nullptr;
        }

        bool openCommon()
        {
            std::uint32_t size, count;
            if (!openFile("common.npac", common))
                return false;
            std::uint8_t *head = readHead(common, size, count);
            if (head != nullptr)
                commonTable = static_cast<std::uint8_t *>(std::malloc(hldata::npacBankBytes(count)));
            if (commonTable != nullptr && !hldata::npacBank(commonTable, head, size, common.size, 0))
            {
                std::free(commonTable);
                commonTable = nullptr;
            }
            std::free(head);
            return commonTable != nullptr;
        }

        void mapPath(const char *name, char (&out)[hldata::kDlPathMost])
        {
            std::snprintf(out, sizeof(out), "maps/%s.npac", name);
        }

        void dropMap()
        {
            // (A map that came by radio, if that is what is mounted, stays.)
            if (map == nullptr)
                return;
            air::mountBank(nullptr, 0);
            std::free(map);
            map = nullptr;
        }

        void closeCommon()
        {
            common.close();
            std::free(commonTable);
            commonTable = nullptr;
        }

        /// `file`, whole, behind its table: a bank, `size` in all.
        bool readMap(Reading &file, std::uint32_t &size, void (*progress)(int))
        {
            std::uint32_t headSize, count;
            std::uint8_t *head = readHead(file, headSize, count);
            std::free(head);
            if (head == nullptr)
                return false;
            const std::uint32_t base = rounded(hldata::npacBankBytes(count));
            size = base + file.size;
            map = static_cast<std::uint8_t *>(memalign(kLine, rounded(size)));
            if (map == nullptr)
                return false;
            std::uint8_t *archive = map + base;
            std::uint32_t crc = hldata::kCrcStart;
            for (std::uint32_t at = 0; at < file.size;)
            {
                const std::uint32_t some = std::min(kPiece, file.size - at);
                if (!file.read(at, archive + at, some))
                    return false;
                crc = hldata::crc32Update(crc, archive + at, some);
                at += some;
                if (progress != nullptr)
                    progress(static_cast<int>(at / (file.size / 100 + 1)));
            }
            // (Anyone may have written to the card since.)
            return hldata::crc32Finish(crc) == file.crc && hldata::npacBank(map, archive, file.size, file.size, base);
        }
    } // namespace

    bool open(const hldata::DlGuestKeys &keys, std::uint8_t contents)
    {
        close();
        if (!global.guestCard)
            return false;
        void *room = std::malloc(sizeof(Files));
        if (room == nullptr)
            return false;
        held = new (room) Files();
        stir();
        const std::uint32_t day = static_cast<std::uint32_t>(std::time(nullptr) / 86400) - 10957; // (since 2000: dlDay)
        if (!held->store.open(held->card, keys, contents, day, held->random, held->room))
        {
            close();
            return false;
        }
        held->store.seen();
        openCommon();
        return true;
    }

    void close()
    {
        dropMap();
        closeCommon();
        if (held == nullptr)
            return;
        held->store.stop();
        held->~Files();
        std::free(held);
        held = nullptr;
    }

    bool hasMap(const char *name)
    {
        char path[hldata::kDlPathMost];
        mapPath(name, path);
        if (held == nullptr || commonTable == nullptr)
            return false;
        for (const hldata::DlSet &set : held->store.sets)
        {
            if (set.find(path) >= 0 && held->store.have[set.head.content] == hldata::DlStore<Card>::Have::Open)
                return true;
        }
        return false;
    }

    bool beginMap(const char *name, void (*progress)(int percent))
    {
        dropMap();
        char path[hldata::kDlPathMost];
        mapPath(name, path);
        Reading file;
        std::uint32_t size = 0;
        const bool good = openFile(path, file) && readMap(file, size, progress);
        file.close();
        if (!good)
        {
            dropMap();
            return false;
        }
        air::mountBank(map, size);
        return true;
    }

    bool family(hldata::GameFamily which, std::uint8_t *&data, std::uint32_t &size)
    {
        char path[hldata::kDlPathMost];
        std::snprintf(path, sizeof(path), "dlplay/%s.dsl", hldata::kFamilyNames[which]);
        Reading file;
        if (!openFile(path, file))
            return false;
        size = file.size;
        data = static_cast<std::uint8_t *>(memalign(kLine, rounded(size)));
        const bool good = data != nullptr && file.read(0, data, size) && hldata::crc32(data, size) == file.crc;
        file.close();
        if (!good)
        {
            std::free(data);
            data = nullptr;
        }
        return good;
    }

    bool commonFind(std::uint32_t name, hldata::AirBankEntry &entry)
    {
        return hldata::airBankFind(commonTable, ~0u, name, entry);
    }

    std::uint8_t *commonRead(std::uint32_t offset, std::uint32_t size)
    {
        auto *data = static_cast<std::uint8_t *>(memalign(kLine, rounded(size)));
        if (data != nullptr && common.read(offset, data, size))
            return data;
        std::free(data);
        return nullptr;
    }

#ifdef HLDS_CHILD_SDSET
    void testStart()
    {
        // (test.txt: the map, then debug_start.txt's numbers.)
        static std::uint8_t start[128];
        std::uint8_t bytes[hldata::kDlKeysBytes];
        hldata::DlGuestKeys keys;
        Card card;
        if (card.read("_nds/dl_hl_nds/test.key", bytes, sizeof(bytes)) != static_cast<int>(sizeof(bytes)) ||
            !hldata::dlKeysRead(bytes, sizeof(bytes), keys) || !open(keys, 0xFF))
            return;
        const int size = card.read("_nds/dl_hl_nds/test.txt", start, sizeof(start) - 1);
        char *text = reinterpret_cast<char *>(start), *end = std::strchr(text, '\n');
        if (size <= 0 || end == nullptr)
            return;
        *end = '\0';
        guest::offerMapFile(text, "");
        const std::uint32_t line = static_cast<std::uint32_t>(end + 1 - text);
        air::put("debug_start.txt", start + line, static_cast<std::uint32_t>(size) - line);
    }
#endif
} // namespace hlrt::files
