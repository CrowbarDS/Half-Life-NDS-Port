#pragma once

// The host's files a console sent the game keeps on its SD card, encrypted
// (HlDlCache.hpp, HlDlStore.hpp), and the game played from them: a DSi's in
// DSi mode alone (Global::guestCard). With its keys, which only the host has,
// they are read as the host's own card is:
//
//  - a map's archive whole, decrypted into memory as the map is loaded, and
//    mounted as a bank of the "air:" drive's (HlNpacBank.hpp): the card is not
//    waited for in play, but for what comes next;
//  - what every map shares (common.npac) stays on the card, its index in
//    memory: a file of it is read whole when it is first read from.
//
// All of it is in the program's DSi part, which a DS has not got: a DS
// guest's code asks Global::guestCard before any call.

#ifdef HLDS_CHILD
#include <cstdint>

#include "HlAirBank.hpp"
#include "HlDemoSave.hpp"
#include "HlDlSend.hpp"
#include "HlDlShelf.hpp"
#include "HlNetAir.hpp"

namespace hlrt::files
{
    /// The files of the host whose keys these are, and of the contents it
    /// sent keys for (a bit each, DlContent). False: no memory, or no card.
    bool open(const hldata::DlGuestKeys &keys, std::uint8_t contents);
    void close();

    bool hasMap(const char *map);
    /// `map` in memory, its files the "air:" drive's. (The last map's let go
    /// of first: nothing of it may still be loaded.) False: not had, no
    /// memory, or not read as it was written.
    bool beginMap(const char *map, void (*progress)(int percent));
    /// Why it was false, if the card is to blame (one found wrong is let go
    /// of, to be copied again). Null: it is not.
    const char *mapWhyNot();
    /// Its memory, once it is not loaded.
    void letMapGo();

    /// A family of the game's (dlplay/<family>.dsl), whole: malloc'd, the
    /// caller's.
    bool family(hldata::GameFamily family, std::uint8_t *&data, std::uint32_t &size);

    /// A file of what every map shares -- or of the map, if it is too long
    /// for memory -- by its path's hash (nameHash).
    bool commonFind(std::uint32_t name, hldata::AirBankEntry &entry);
    /// Its bytes as it is stored, malloc'd: the caller's. Null: no memory, or
    /// the card would not.
    std::uint8_t *commonRead(std::uint32_t offset, std::uint32_t size);

    // ------------------------------------------- the files, as they are sent
    /// Whether this host has sent files here before: its folder is there.
    bool knows(const hldata::DlGuestKeys &keys);
    /// What the card has room for.
    std::uint64_t cardRoom();
    /// What is held of each content whose key is held.
    void sets(hldata::DlSets &out);
    /// Whether there is any under another key, or from a later version; and
    /// that let go of: it is to be sent again.
    bool locked();
    void clearLocked();
    /// A file of the offer, its pieces to come in (`taking`); once a frame, a
    /// block of it written (DlStore::step); no more of it.
    bool takeBegin(const hldata::DlOffered &file, int which);
    int takeIndex(); ///< (-1: none)
    hldata::DlTaking &taking();
    hldata::DlTaking::Step takeStep();
    void takeStop();

    // -------------------------------------- all the card has, of any host's
    // (HlDlShelf.hpp.)
    /// Read; and what goes by itself gone: what was cut short, and a host's
    /// not seen for a month. `mine`: the host that is there now. False: no
    /// memory.
    bool shelfOpen(const std::uint8_t *mine);
    const hldata::DlShelf &shelf();
    /// Contents of the n-th host's let go of (a bit each).
    void shelfForget(int n, std::uint8_t contents);
    /// The oldest hosts' let go of until there is room for `need`. False: it
    /// can't be made.
    bool shelfRoom(std::uint64_t need);
    void shelfClose();
    /// Days since 2000, by the console's clock (dlDay).
    std::uint32_t today();

    // --------------------------------------- a demo played from them, no host
    // (HlDlSaves.hpp: its progress, on the card beside them.)
    void savesBegin(int demo);
    /// A block a frame of file `what`; true once it is over with.
    bool saveStep(std::uint32_t what, const std::uint8_t *data, std::uint32_t size);
    /// Whole, malloc'd: the caller's. False: there is none.
    bool saveRead(std::uint32_t what, std::uint8_t *&data, std::uint32_t &size);
    void saveBack(int slot);
    void saveAgain();
    /// Whether there is one to go on from, and what each slot holds.
    bool savesHeld(std::uint16_t (&slots)[hldata::kDemoSlots]);
    /// A track of the demo's music, open: its length, and its pairs.
    bool musicOpen(int track, std::uint32_t &length, std::uint32_t &pairs);
    std::uint32_t musicRead(std::uint32_t at, std::uint8_t *to, std::uint32_t most);
    void musicClose();

    // --------------------------------------------- its pages (GuestSet.twl.cpp)
    /// Whether the player has said if the SD card may be used, since the
    /// program was started; and the page that asks, until it is answered.
    bool cardAnswered();
    void cardAsk();
    /// In a demo's session, once: what its host has to be kept is asked for,
    /// copied if the SD card may be used, and played. The demo to play, the
    /// host left; 0: as it comes from the host, as before; -1: the host gone.
    int demoSet();
    /// After a demo played from the card: which next. 0: none, the card let
    /// go of.
    int demoAgain();
    /// Whether demoSet has been answered in this session; out of it, forgotten.
    bool setAnswered();
    void setForget();
    // A match's map, for a console with a card: in the host's lobby, copied
    // there as a demo is, if the SD card may be used, with what every
    // map shares, and played from there.
    /// Once a frame out of a map. True: a match has begun, and its map is
    /// here to be loaded (`head`, as if it came by radio).
    bool matchTurn(hldata::AirHead &head);
    /// A match begun: `cards`, whose maps the host takes to be on their cards
    /// (a bit a player); how hard (kSkill*); on which map (its hash).
    void matchStart(int cards, int skill, std::uint32_t map);
    /// The game left.
    void matchEnd();
    /// The lobby's map is all here, and what goes with it.
    bool matchWhole();
    /// How the copy stands, for the lobby. False: nothing to say.
    bool matchLine(char *line, int room);
    /// Whether a map on the card may be played: a demo's; a match's when the
    /// host counts on it.
    bool mayPlay();
    /// A match's map read from the card: how far (-1: not known).
    void showLoading(const char *map, int percent);
    /// A frame of the host's that is for it (true: heard), and what to answer
    /// in place of the game's (its length; 0: nothing).
    bool netFrame(const std::uint8_t *bytes, int size);
    int netAnswer(std::uint8_t *reply);
    /// The host has no such list (NetEventType::FetchNone).
    void setNone();

#ifdef HLDS_CHILD_SDSET
    /// A test's (child/build.py): the files on the card with the keys, the
    /// map to start in and where in it beside them.
    void testStart();
#endif
} // namespace hlrt::files
#endif
