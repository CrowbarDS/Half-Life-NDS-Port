// (In the DSi part of the program: the linker takes a *.twl.cpp there. In
// this folder, last of the build's, as what a header gives both this file and
// a DS guest's code is kept from the first that has it: child/build.py.)
#include "net/GuestFiles.hpp"

#include "Global.hpp"
#include "HlDlSaves.hpp"
#include "HlDlStore.hpp"
#include "HlSound.hpp"
#include "HlNpacBank.hpp"
#include "net/AirDevice.hpp"
#include "net/GuestLoad.hpp"
#include "net/NetGame.hpp"

#include <nds.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <malloc.h>
#include <new>
#include <sys/dirent.h>
#include <sys/statvfs.h>

// libnds's own file calls for the card (source/arm9/libc/fat_device.h), asked
// directly: by their usual names they would come with a part for a DS too.
extern "C"
{
    int fat_open(const char *path, int flags, mode_t mode);
    ssize_t fat_read(int fd, void *to, size_t size);
    ssize_t fat_write(int fd, const void *from, size_t size);
    off_t fat_lseek(int fd, off_t offset, int whence);
    int fat_fsync(int fd);
    int fat_close(int fd);
    int fat_unlink(const char *path);
    int fat_mkdir(const char *path, mode_t mode);
    void *fat_opendir(const char *path, DIR *dir);
    struct dirent *fat_readdir(DIR *dir);
    int fat_closedir(DIR *dir);
    int fat_rename(const char *from, const char *to);
    int fat_statvfs(const char *path, struct statvfs *about);
}

namespace hlrt::files
{
    namespace
    {
        /// The SD, as DlStore wants a card.
        struct Card
        {
            using Path = char[80];
            static constexpr std::uint32_t kSyncBytes = 512 * 1024;
            int taking = -1; ///< the file being taken
            std::uint32_t unsynced = 0;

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
            void removeFolder(const char *path) { remove(path); } // (FatFs: an empty one)
            void folder(const char *path)
            {
                Path at;
                fat_mkdir(whole(path, at), 0777);
            }
            bool create(const char *path)
            {
                Path at;
                unsynced = kSyncBytes; // (the first block's, at once: where it begins)
                taking = fat_open(whole(path, at), O_WRONLY | O_CREAT | O_TRUNC, 0666);
                return taking != -1;
            }
            bool append(const std::uint8_t *from, std::uint32_t size)
            {
                if (fat_write(taking, from, size) != static_cast<ssize_t>(size))
                    return false;
                // (What is written is the file's on the card now and then, not
                // at its end alone: cut off, its room is had back when it is
                // deleted, at the next start.)
                unsynced += size;
                if (unsynced < kSyncBytes)
                    return true;
                unsynced = 0;
                return fat_fsync(taking) == 0;
            }
            bool close()
            {
                const int fd = taking;
                taking = -1;
                return fd != -1 && fat_close(fd) == 0;
            }
            bool again(const char *path)
            {
                Path at;
                taking = fat_open(whole(path, at), O_RDONLY, 0);
                return taking != -1;
            }
            bool back(std::uint8_t *to, std::uint32_t size) { return fat_read(taking, to, size) == static_cast<ssize_t>(size); }
            void backDone() { close(); }
            int size(const char *path)
            {
                Path at;
                const int fd = fat_open(whole(path, at), O_RDONLY, 0);
                if (fd == -1)
                    return -1;
                const off_t bytes = fat_lseek(fd, 0, SEEK_END);
                fat_close(fd);
                return static_cast<int>(bytes);
            }
            bool rename(const char *from, const char *to)
            {
                Path at, then;
                return fat_rename(whole(from, at), whole(to, then)) == 0;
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
            hldata::DlSaves<Card> saves;
            alignas(4) std::uint8_t room[hldata::DlTaking::kRoom];
        };
        Files *held = nullptr;
        /// What the card has of every host's, for as long as a page asks.
        struct Shelf
        {
            Card card;
            hldata::DlShelf all;
            std::uint8_t mine[hldata::kDlIdBytes];
            std::uint8_t room[hldata::kDlSetMost];
        };
        Shelf *looked = nullptr;
        Reading common, music;
        std::uint8_t *commonTable = nullptr;
        std::uint8_t *map = nullptr; ///< the map's archive, behind its table
        /// ... or its table alone, the archive too long for what memory there
        /// is: its files are read from the card, as what every map shares is.
        Reading mapOnCard;
        constexpr std::uint32_t kOnCard = 0x40000000; ///< where those say they are: past any memory
        /// What was found right on the card, by its nonce, which no other copy
        /// has: not looked through again. (What every map shares; the last map.)
        hldata::DlNonce sure[2];
        constexpr const char *kCommon = "common.npac";
        bool spoilt = false; ///< a file read, and not what was written
        const char *whyNot = nullptr; ///< why the last map could not be begun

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

        hldata::DlNonce &sureOf(const char *path) { return sure[std::strcmp(path, kCommon) == 0 ? 0 : 1]; }
        const hldata::DlNonce *nonceOf(const char *path)
        {
            for (const hldata::DlSet &set : held->store.sets)
            {
                const int n = set.find(path);
                if (n >= 0)
                    return &set.files[n].nonce;
            }
            return nullptr;
        }
        bool isSure(const char *path)
        {
            const hldata::DlNonce *const nonce = nonceOf(path);
            return nonce != nullptr && std::memcmp(nonce, &sureOf(path), sizeof(*nonce)) == 0;
        }
        void makeSure(const char *path)
        {
            if (const hldata::DlNonce *const nonce = nonceOf(path))
                sureOf(path) = *nonce;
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
            if (!openFile(kCommon, common))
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

        void sayRead(const char *name, std::uint32_t at, std::uint32_t size, void (*progress)(int))
        {
            const int percent = static_cast<int>(at / (size / 100 + 1));
            if (netGame.on() && !netGame.alone())
                showLoading(name, percent);
            else if (progress != nullptr)
                progress(percent);
        }

        void dropMap()
        {
            mapOnCard.close();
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

        /// The map can't be begun: `path` let go of, if it is wrong there.
        bool spoil(const char *path)
        {
            dropMap();
            whyNot = "The SD card could not be read.";
            if (!spoilt)
                return false;
            whyNot = "Damaged copy. Join to copy it again.";
            if (std::strcmp(path, kCommon) == 0)
                closeCommon();
            for (int c = 0; c < hldata::kDlContents; ++c)
                held->store.forgetFile(static_cast<hldata::DlContent>(c), path);
            return false;
        }

        bool isRight(std::uint32_t crc, const Reading &file)
        {
            const bool good = hldata::crc32Finish(crc) == file.crc;
            spoilt = spoilt || !good;
            return good;
        }

        /// All of `file` looked through: what every map is before it is first
        /// played, as one left on the card is read a file at a time with
        /// nothing said of what is wrong in it. (Three seconds for the longest.)
        bool right(Reading &file, const char *name, void (*progress)(int))
        {
            auto *room = static_cast<std::uint8_t *>(memalign(kLine, kPiece));
            std::uint32_t crc = hldata::kCrcStart, at = 0;
            while (room != nullptr && at < file.size)
            {
                const std::uint32_t some = std::min(kPiece, file.size - at);
                if (!file.read(at, room, some))
                    break;
                crc = hldata::crc32Update(crc, room, some);
                at += some;
                sayRead(name, at, file.size, progress);
            }
            std::free(room);
            // (No memory, or the card refused: nothing said of the file.)
            return at == file.size && isRight(crc, file);
        }

        /// `file`, whole, behind its table: a bank, `size` in all. Too long for
        /// that, with all its files undone beside it: its table alone, and it
        /// stays open.
        bool readMap(Reading &file, std::uint32_t &size, const char *name, bool known, void (*progress)(int))
        {
            const bool match = netGame.on() && !netGame.alone();
            std::uint32_t headSize, count = 0;
            std::uint8_t *head = readHead(file, headSize, count);
            const std::uint32_t base = rounded(hldata::npacBankBytes(count));
            if (head != nullptr)
                map = static_cast<std::uint8_t *>(memalign(kLine, base));
            const bool good = map != nullptr && hldata::npacBank(map, head, headSize, file.size, kOnCard);
            std::free(head);
            if (!good)
            {
                // (Its start wrong: whether what is on the card is.)
                if (!known)
                    right(file, name, progress);
                return false;
            }
            hldata::AirBankHeader about;
            std::memcpy(&about, map, sizeof(about));
            std::uint32_t wants = base + file.size;
            for (int n = 0; n < about.count; ++n)
                wants += reinterpret_cast<const hldata::AirBankEntry *>(map + sizeof(about))[n].raw;
            if (wants > global.heapHeadroom() + mallinfo().fordblks)
            {
                if (!known && !right(file, name, progress))
                    return false;
                if (match)
                    showLoading(name, -1);
                size = base;
                mapOnCard = file;
                file.fd = -1;
                return true;
            }
            std::free(map);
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
                sayRead(name, at, file.size, progress);
            }
            // (Anyone may have written to the card since.)
            return isRight(crc, file) && hldata::npacBank(map, archive, file.size, file.size, base);
        }
    } // namespace

    std::uint32_t today() { return static_cast<std::uint32_t>(std::time(nullptr) / 86400) - 10957; }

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
        if (!held->store.open(held->card, keys, contents, today(), held->random, held->room))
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
        music.close();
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
        if (held == nullptr || commonTable == nullptr || !mayPlay())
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
        whyNot = nullptr;
        // (Each twice: a card gets a read wrong now and then. One wrong both
        // times is let go of, to be copied again: it would be each time.)
        bool good = false;
        for (int n = 0; n < 2 && !good; ++n)
        {
            spoilt = false;
            good = isSure(kCommon) || right(common, name, progress);
        }
        if (!good)
            return spoil(kCommon);
        makeSure(kCommon);
        good = false;
        for (int n = 0; n < 2 && !good; ++n)
        {
            dropMap();
            // (In its list, and not there or cut short: as good as wrong.)
            spoilt = !openFile(path, file);
            good = !spoilt && readMap(file, size, name, isSure(path), progress);
            file.close();
        }
        if (!good)
            return spoil(path);
        makeSure(path);
        air::mountBank(map, size);
        return true;
    }

    const char *mapWhyNot() { return whyNot; }

    void letMapGo() { dropMap(); }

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
        return (mapOnCard.fd != -1 && hldata::airBankFind(map, ~0u, name, entry)) ||
               hldata::airBankFind(commonTable, ~0u, name, entry);
    }

    std::uint8_t *commonRead(std::uint32_t offset, std::uint32_t size)
    {
        auto *data = static_cast<std::uint8_t *>(memalign(kLine, rounded(size)));
        if (data != nullptr && (offset >= kOnCard ? mapOnCard.read(offset - kOnCard, data, size) : common.read(offset, data, size)))
            return data;
        std::free(data);
        return nullptr;
    }

    // ----------------------------------------------- the files, as they are sent

    bool knows(const hldata::DlGuestKeys &keys)
    {
        char name[hldata::kDlNameMost];
        hldata::dlFolderName(keys.id, name);
        Card::Path at;
        std::snprintf(at, sizeof(at), "sd:/%s/%s", hldata::kDlFolder, name);
        DIR dir{};
        dir.dp = fat_opendir(at, &dir);
        if (dir.dp == nullptr)
            return false;
        fat_closedir(&dir);
        return true;
    }

    std::uint64_t cardRoom()
    {
        struct statvfs about{};
        if (fat_statvfs("sd:/", &about) != 0)
            return 0;
        return static_cast<std::uint64_t>(about.f_bavail) * about.f_frsize;
    }

    void sets(hldata::DlSets &out)
    {
        for (const hldata::DlSet *&set : out)
            set = nullptr;
        if (held != nullptr)
            held->store.view(out);
    }

    namespace
    {
        bool locked(int c)
        {
            const auto have = held->store.have[c];
            return have == hldata::DlStore<Card>::Have::WrongKey || have == hldata::DlStore<Card>::Have::Newer;
        }
    } // namespace
    bool locked()
    {
        for (int c = 0; held != nullptr && c < hldata::kDlContents; ++c)
        {
            if (locked(c))
                return true;
        }
        return false;
    }
    void clearLocked()
    {
        for (int c = 0; c < hldata::kDlContents; ++c)
        {
            if (locked(c))
                held->store.forget(static_cast<hldata::DlContent>(c));
        }
    }

    bool takeBegin(const hldata::DlOffered &file, int which) { return held != nullptr && held->store.begin(file, which); }
    int takeIndex() { return held != nullptr ? held->store.index : -1; }
    hldata::DlTaking &taking() { return held->store.taking; }
    hldata::DlTaking::Step takeStep()
    {
        const hldata::DlTaking::Step went = held->store.step();
        if (went != hldata::DlTaking::Step::Whole)
            return went;
        // (Read back as it was put there. What every map shares: read from now on.)
        const char *const path = held->store.taking.file.path;
        if (std::strcmp(path, kCommon) == 0 || std::strncmp(path, "maps/", 5) == 0)
            makeSure(path);
        if (commonTable == nullptr)
            openCommon();
        return went;
    }
    void takeStop()
    {
        if (held != nullptr)
            held->store.stop();
    }

    // ------------------------------------------ all the card has, of any host's

    bool shelfOpen(const std::uint8_t *mine)
    {
        shelfClose();
        void *room = std::malloc(sizeof(Shelf));
        if (room == nullptr)
            return false;
        looked = new (room) Shelf();
        std::memcpy(looked->mine, mine, sizeof(looked->mine));
        looked->all.read(looked->card, looked->room);
        looked->all.clean(looked->card, today(), looked->mine);
        return true;
    }

    const hldata::DlShelf &shelf() { return looked->all; }

    void shelfForget(int n, std::uint8_t contents)
    {
        const hldata::DlShelfHost &host = looked->all.hosts[n];
        // (The host's whose files are open: out of what is held of them too.)
        if (held != nullptr && host.is(held->store.keys.id))
        {
            const std::uint8_t gone = host.with(contents);
            if ((gone >> hldata::kDlCommon & 1) != 0)
                closeCommon();
            for (int c = 0; c < hldata::kDlContents; ++c)
            {
                if ((gone >> c & 1) != 0)
                    held->store.forget(static_cast<hldata::DlContent>(c));
            }
        }
        looked->all.forget(looked->card, n, contents, looked->mine);
    }

    bool shelfRoom(std::uint64_t need)
    {
        while (true)
        {
            const std::uint64_t free = cardRoom();
            if (free >= need)
                return true;
            const int oldest = looked != nullptr ? looked->all.roomFrom(need, free, looked->mine) : -1;
            if (oldest < 0)
                return false;
            shelfForget(oldest, hldata::kDlContentsMask);
        }
    }

    void shelfClose()
    {
        std::free(looked);
        looked = nullptr;
    }

    // ------------------------------------------- a demo played from them, no host

    void savesBegin(int demo) { held->saves.begin(held->card, demo); }

    bool saveStep(std::uint32_t what, const std::uint8_t *data, std::uint32_t size)
    {
        bool good;
        return held->saves.step(what, data, size, good);
    }

    bool saveRead(std::uint32_t what, std::uint8_t *&data, std::uint32_t &size)
    {
        const int bytes = held->saves.size(what);
        if (bytes <= 0 || bytes > static_cast<int>(hldata::kDemoFileMost))
            return false;
        size = static_cast<std::uint32_t>(bytes);
        data = static_cast<std::uint8_t *>(std::malloc(size));
        if (data != nullptr && held->saves.read(what, data, bytes))
            return true;
        std::free(data);
        data = nullptr;
        return false;
    }

    void saveBack(int slot) { held->saves.back(slot); }
    void saveAgain() { held->saves.again(); }

    bool savesHeld(std::uint16_t (&slots)[hldata::kDemoSlots])
    {
        for (int n = 0; n < hldata::kDemoSlots; ++n)
            slots[n] = held->saves.word(n);
        return held->saves.size(hldata::kDemoFileAuto) > 0;
    }

    bool musicOpen(int track, std::uint32_t &length, std::uint32_t &pairs)
    {
        music.close();
        char path[hldata::kDlPathMost], name[16];
        hldata::musicFileName(track, name, sizeof(name));
        std::snprintf(path, sizeof(path), "music/%s", name);
        hldata::StereoHeader header;
        if (!openFile(path, music) || !music.read(0, reinterpret_cast<std::uint8_t *>(&header), sizeof(header)) ||
            std::memcmp(header.magic, hldata::kStereoMagic, 4) != 0 || header.version != hldata::kSoundVersion)
        {
            music.close();
            return false;
        }
        length = music.size;
        pairs = header.pairs;
        return true;
    }

    std::uint32_t musicRead(std::uint32_t at, std::uint8_t *to, std::uint32_t most)
    {
        const std::uint32_t some = at >= music.size ? 0 : std::min(most, music.size - at);
        return some != 0 && music.read(at, to, some) ? some : 0;
    }

    void musicClose() { music.close(); }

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
