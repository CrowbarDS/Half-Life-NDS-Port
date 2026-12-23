// The Download Play child's drives. It plays what the host sends it, from its
// own drive (net/AirDevice.cpp); libnds's file calls still name the card's and
// NitroFS's -- every open and stat asks them first whether a path is theirs --
// and bring their code in with them.
//
// NitroFS is not in a child: each of its calls answers as a drive that is not
// there. (The declarations are libnds's own, source/arm9/libc/fat_device.h and
// nitrofs_device.h.)
//
// The card is there on a DSi running the child in DSi mode, whose SD it may
// have. Its code is libnds's, put in the child's DSi part
// (tools/child_fat.py): over 20 KB a DS guest has no room for, and which is
// not in a DS guest's memory at all. So fat_isdrive(), here, is all that
// stands before it: libnds calls none of the rest but for a path that
// function took, or a file opened by one. It takes none until the SD is
// mounted. (A test build that reads the emulator's card,
// HLDS_CHILD_FROMCARD, has libnds's own of all this.)

#if defined(HLDS_CHILD) && !defined(HLDS_CHILD_FROMCARD)

#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <dirent.h>
#include <fat.h>
#include <nds.h>
#include <nds/disc_io.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "Global.hpp"
#include "platform/GuestCard.hpp"

namespace
{
    int none()
    {
        errno = ENODEV;
        return -1;
    }
} // namespace

extern "C"
{
    bool fat_isdrive(const char *name) { return global.guestCard && std::strcmp(name, "sd") == 0; }
    bool nitrofs_isdrive(const char *) { return false; }

    int nitrofs_open(const char *, int, mode_t) { return none(); }
    ssize_t nitrofs_read(int, void *, size_t) { return none(); }
    off_t nitrofs_lseek(int, off_t, int) { return none(); }
    int nitrofs_close(int) { return none(); }
    int nitrofs_stat(const char *, struct stat *) { return none(); }
    int nitrofs_fstat(int, struct stat *) { return none(); }
    int nitrofs_isatty(int) { return 0; }
    int nitrofs_access(const char *, int) { return none(); }
    void *nitrofs_opendir(const char *, DIR *)
    {
        errno = ENODEV;
        return nullptr;
    }
    int nitrofs_closedir(DIR *) { return none(); }
    struct dirent *nitrofs_readdir(DIR *)
    {
        errno = ENODEV;
        return nullptr;
    }
    void nitrofs_rewinddir(DIR *) {}
    void nitrofs_seekdir(DIR *, long) {}
    long nitrofs_telldir(DIR *) { return none(); }
}

// What the card's code asks for that this program has not got: all of it in
// the DSi's part too. No flashcard and no NAND: the DSi's SD alone.
extern "C"
{
    HL_TWL_CODE const DISC_INTERFACE *dldiGetInternal() { return nullptr; }
    HL_TWL_CODE const DISC_INTERFACE *get_io_dsinand() { return nullptr; }
    HL_TWL_CODE std::uint8_t *dldiGetStubDataEnd() { return nullptr; }
    HL_TWL_CODE std::uint8_t *dldiGetStubEnd() { return nullptr; }
    HL_TWL_CODE std::uint8_t nand_GetDiskStatus() { return 0; }
    HL_TWL_CODE void nand_WriteProtect(bool) {}

    // (tools/child_fat.py gives them these names. Paths are always whole, so
    // there is no folder to be in.)
    HL_TWL_CODE int guestCardChdir(const char *) { return 0; }
    HL_TWL_CODE char *guestCardStrdup(const char *text)
    {
        const std::size_t size = std::strlen(text) + 1;
        char *copy = static_cast<char *>(std::malloc(size));
        if (copy != nullptr)
            std::memcpy(copy, text, size);
        return copy;
    }
    /// A file's date, in seconds since 1970 (the console's clock has no zone).
    HL_TWL_CODE std::time_t guestCardMktime(std::tm *when)
    {
        // Years from March, so that a leap day is a year's last.
        const int month = when->tm_mon < 2 ? when->tm_mon + 10 : when->tm_mon - 2;
        const int year = when->tm_year + 1900 - (when->tm_mon < 2 ? 1 : 0);
        const std::time_t days = 365 * year + year / 4 - year / 100 + year / 400 + (153 * month + 2) / 5 +
                                 when->tm_mday - 1 - 719468;
        return days * 86400 + when->tm_hour * 3600 + when->tm_min * 60 + when->tm_sec;
    }
    /// The card's lock, waited on for as long as it takes: given up on after
    /// a second, a file call fails as if the card had (CardWait.cpp).
    HL_TWL_CODE bool guestCardLock(comutex_t *lock, std::uint32_t)
    {
        comutex_acquire(lock);
        return true;
    }
}

namespace hlrt
{
    HL_TWL_CODE bool mountGuestCard()
    {
        // (Where a program was started from decides which card must answer:
        // left there by whatever ran before, it would not be about this one.)
        __system_argv->argvMagic = 0;
        constexpr int kCachePages = 4; // 32 sectors, the FAT's and the folders'
        return fatInit(kCachePages, false);
    }
}

#endif
