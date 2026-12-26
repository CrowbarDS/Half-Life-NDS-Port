// (In the DSi part of the program, as GuestFiles.twl.cpp is.)
//
// The demos a DSi host has to be kept on this console's SD card: asked for,
// the player asked, copied while a page says how far, and which one is to be
// played. The radio goes on under it all (NetGame's frame, which hands the
// host's frames to netFrame below); once a demo is played it is off.
#include "net/GuestFiles.hpp"

#include "Global.hpp"
#include "HlGameBuild.hpp"
#include "HlMissionGrade.hpp"
#include "HlNetGame.hpp"
#include "HlUi.hpp"
#include "audio/Sound.hpp"
#include "net/NetGame.hpp"
#include "net/NetLink.hpp"
#include "data/LevelFile.hpp"
#include "render/BottomScreen.hpp"
#include "ui/Menu.hpp"
#include "ui/TouchCanvas.hpp"

#include <nds.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace hlrt::files
{
    namespace
    {
        using namespace hldata;

        constexpr std::uint32_t kAskVblanks = 90, kSayVblanks = 60, kQuietVblanks = 180;

        /// What is being done about the host's files.
        struct Set
        {
            enum class Stage : std::uint8_t
            {
                List, ///< what the host has
                Keys, ///< this console's, from it
                Copy, ///< the files, in turn
                Off,  ///< nothing (more) is asked of the host
            } stage = Stage::List;
            bool none = false; ///< the host has none to give
            bool keyed = false;
            std::uint32_t askedAt = 0, saidAt = 0, heardAt = 0;

            // The list, as it comes.
            FetchTaking listTaking;
            std::uint8_t *listRoom = nullptr;
            DlOffer offer;
            DlGuestKeys keys;
            std::uint8_t contents = 0; ///< the offer's
            bool stale = false;        ///< the host's files have changed since
            bool heard = false;        ///< a piece, not answered yet
            std::uint8_t said = 0;     ///< the last the host was told, and
            int saidMille = -1;        ///< how far (-1: nothing yet)

            // A match's (matchTurn).
            bool match = false;
            bool opened = false;    ///< the files here, with the keys
            bool cleared = false;   ///< this offer is to be copied: asked, and room for it
            std::uint32_t wait = 0; ///< until the list is asked for again
        };
        Set *set = nullptr;
        /// What outlives a map of a match's: until the game is left.
        struct Matches
        {
            bool no = false;      ///< not on the card: refused, or it can't be
            bool allowed = false; ///< its player has said yes
            bool mine = false;    ///< the match begun is played from the card
            bool went = false;    ///< ... and its map handed to be loaded
            std::uint8_t skill = 2;
            std::uint32_t hash = 0; ///< the map it was begun on
        } matches;
        /// Decay: the map last played, whose files stay open: a console that
        /// lost the link comes back to it while the host, in the mission, has
        /// no list to give and no keys.
        char kept[kDlPathMost] = {};
        bool matchOver = false; ///< left: the files to be closed, once no map is up
        bool answered = false;
        DlContent played[2]; ///< the demos that can be, after one was
        int playedCount = 0;
        std::uint8_t playedFrom[kDlIdBytes]; ///< their host's

        std::uint32_t since(std::uint32_t at) { return Global::vblanks() - at; }

        std::uint32_t whoIsThis()
        {
            std::uint8_t mac[6];
            netlink::address(mac);
            return mac[2] | mac[3] << 8 | mac[4] << 16 | static_cast<std::uint32_t>(mac[5]) << 24;
        }

        void ask(FetchFrom from, std::uint32_t what)
        {
            set->askedAt = Global::vblanks();
            netSay(netGame.match(), netEvent(NetEventType::Fetch, static_cast<int>(from), static_cast<std::int16_t>(what & 0xFFFF),
                                             static_cast<std::int16_t>(what >> 16)));
        }
        /// All of it is here: said so that it is heard (netAnswer's frames may
        /// not be).
        void sayWhole(const FetchTaking &take)
        {
            netSay(netGame.match(), netEvent(NetEventType::FetchHave, take.id, static_cast<std::int16_t>(take.pieces)));
        }
        void say(std::uint8_t what, int permille)
        {
            set->saidAt = Global::vblanks();
            set->said = what;
            set->saidMille = permille;
            // (Which map, for a match's: the lobby may be for another by now.)
            const std::uint32_t hash = set->match ? netGame.match().rules.mapHash : 0;
            netSay(netGame.match(), netEvent(NetEventType::MapHave, what, static_cast<std::int16_t>(permille),
                                             static_cast<std::int16_t>(hash & 0xFFFF), static_cast<std::int16_t>(hash >> 16)));
        }
        /// The map a match's offer is of. Empty: of none.
        void offerMap(char (&name)[kDlPathMost])
        {
            name[0] = '\0';
            for (int n = 0; n < set->offer.count; ++n)
            {
                // (A mission's music is with it.)
                if (set->offer.files[n].content != kDlMatch || std::strncmp(set->offer.files[n].path, "maps/", 5) != 0)
                    continue;
                // (maps/<name>.npac)
                const char *const path = set->offer.files[n].path, *const slash = std::strrchr(path, '/');
                std::snprintf(name, sizeof(name), "%s", slash != nullptr ? slash + 1 : path);
                if (char *const dot = std::strrchr(name, '.'))
                    *dot = '\0';
            }
        }
        /// What a player knows a map by: Decay's missions have names.
        const char *mapTitle(const char *name)
        {
#if HLDS_WITH(DECAY)
            const int mission = decay::missionOf(name);
            if (mission >= 0)
                return decay::kMissionNames[mission];
#endif
            return name;
        }
        bool offerIsLobbys()
        {
            char name[kDlPathMost];
            offerMap(name);
            return nameHash(name) == netGame.match().rules.mapHash;
        }
        /// A page of a match's lobby is not to wait on: the match has begun
        /// without this console's copy, or the lobby is for another map.
        bool overtaken() { return set != nullptr && set->match && !matches.mine && (netGame.starting() || !offerIsLobbys()); }

        void dropList()
        {
            std::free(set->listRoom);
            set->listRoom = nullptr;
            set->listTaking = FetchTaking();
            set->listTaking.want(FetchFrom::SetList, 0);
        }
        void endSet()
        {
            if (set == nullptr)
                return;
            std::free(set->listRoom);
            std::memset(static_cast<void *>(set), 0, sizeof(Set)); // (its keys)
            std::free(set);
            set = nullptr;
        }

        /// The contents there are files of in the offer -- that `but` has not.
        std::uint8_t offeredContents(const DlSets *but = nullptr)
        {
            unsigned all = 0;
            for (int n = 0; n < set->offer.count; ++n)
                all |= but != nullptr && dlHolds(set->offer.files[n], *but) ? 0 : 1u << set->offer.files[n].content;
            return static_cast<std::uint8_t>(all);
        }
        void listHeard(const FetchHead &head)
        {
            FetchTaking &take = set->listTaking;
            if (set->stage != Set::Stage::List || !take.isFor(head) || take.whole())
                return;
            if (take.needsRoom(head))
            {
                std::free(set->listRoom);
                set->listRoom = head.packed <= static_cast<std::uint32_t>(kDlOfferMostBytes)
                                    ? static_cast<std::uint8_t *>(std::malloc(head.packed + 1))
                                    : nullptr;
                take.known = false;
                if (set->listRoom == nullptr)
                    return;
                take.begin(head);
            }
            take.piece(head, set->listRoom);
            if (!take.whole())
                return;
            sayWhole(take);
            if (crc32(set->listRoom, take.packed) != take.crc ||
                !dlOfferRead(set->listRoom, static_cast<int>(take.packed), set->offer) || set->offer.count == 0)
            {
                dropList(); // (asked for again)
                return;
            }
            set->contents = offeredContents();
            set->stage = set->keyed ? Set::Stage::Off : Set::Stage::Keys;
            set->askedAt = Global::vblanks() - kAskVblanks;
        }

        // ---------------------------------------------------------------- the page

        constexpr int kButtonY = 148, kButtonH = 34;
        struct Page
        {
            const char *title = "", *step = "", *note = "";
            const char *more[2] = {"", ""}; ///< under the note
            int percent = -1;               ///< -1: no bar
            const char *button[4] = {};
            int buttons = 0;
        };
        char shown[320];
        int pressed = -1;

        /// Two side by side, and two below; one, or a third, alone in its row.
        void buttonBox(const Page &page, int n, int &x, int &y, int &w)
        {
            const bool pair = page.buttons > 1 && (n < 2 || page.buttons == 4);
            w = pair ? 120 : 160;
            x = pair ? 6 + n % 2 * 124 : 48;
            y = page.buttons > 2 && n < 2 ? kButtonY - kButtonH - 6 : kButtonY;
        }

        void draw(const Page &page, bool again)
        {
            char all[sizeof(shown)];
            std::snprintf(all, sizeof(all), "%s|%s|%s|%s|%s|%d|%s|%s|%s|%s|%d", page.title, page.step, page.note, page.more[0],
                          page.more[1], page.percent, page.buttons > 0 ? page.button[0] : "", page.buttons > 1 ? page.button[1] : "",
                          page.buttons > 2 ? page.button[2] : "", page.buttons > 3 ? page.button[3] : "", pressed);
            // (Only what has changed: it would blink.)
            if (!again && std::strcmp(all, shown) == 0)
                return;
            std::memcpy(shown, all, sizeof(shown));
            touchCanvas.pageOff();
            bottomScreen.showProgress(page.title, page.step, page.note, page.percent < 0 ? 0 : page.percent,
                                      page.percent < 0 ? 0 : 100, false, true);
            Canvas &canvas = touchCanvas.canvas();
            const FontView &medium = touchCanvas.font(kFontMedium), &small = touchCanvas.font(kFontSmall);
            for (int n = 0; n < 2; ++n)
                drawTextCentred(canvas, small, 128, 106 + n * 14, page.more[n], inkFor(small, kUiGrey));
            for (int n = 0; n < page.buttons; ++n)
            {
                int x, y, w;
                buttonBox(page, n, x, y, w);
                const FontView &font = textWidth(medium, page.button[n]) <= w - 8 ? medium : small;
                canvas.button(x, y, w, kButtonH, pressed == n);
                drawTextCentred(canvas, font, x + w / 2, y + (kButtonH - font.height()) / 2, page.button[n],
                                inkFor(font, pressed == n ? kUiWhite : kUiOrange));
            }
            touchCanvas.pageOn();
        }

        int buttonAt(const Page &page, int px, int py)
        {
            for (int n = 0; n < page.buttons; ++n)
            {
                int x, y, w;
                buttonBox(page, n, x, y, w);
                if (px >= x && px < x + w && py >= y - 3 && py < y + kButtonH + 3)
                    return n;
            }
            return -1;
        }

        /// A frame of a page: drawn, the radio heard, the buttons looked at.
        /// The one pressed (A: the first); -1: none.
        int turn(const Page &page)
        {
            static bool down = false;
            static int over = -1;
            draw(page, false);
            Global::waitVBlank();
            sound.frame();
            netGame.frame();
            // (The host still told, whatever the page.)
            if (set != nullptr && set->saidMille >= 0 && since(set->saidAt) >= 2 * kSayVblanks)
                say(set->said, set->saidMille);
            scanKeys();
            int went = -1;
            if ((keysHeld() & KEY_TOUCH) != 0)
            {
                touchPosition touch;
                touchRead(&touch);
                const int at = buttonAt(page, touch.px, touch.py);
                over = !down || at == over ? at : -1;
                down = true;
            }
            else if (down)
            {
                down = false;
                went = over;
                over = -1;
            }
            pressed = down ? over : -1;
            if (page.buttons > 0 && (keysDown() & KEY_A) != 0)
                went = 0;
            if (went >= 0)
                sound.ui(kUiSoundPress);
            return went;
        }

        const char *playName(DlContent content)
        {
            return content == kDlUplink ? "PLAY UPLINK" : content == kDlBootCamp ? "PLAY BOOT CAMP" : "HAZARD COURSE";
        }
        /// The demos among `contents`: a host's card may lack one's maps.
        const char *demoNames(unsigned contents)
        {
            const bool uplink = (contents & 1u << kDlUplink) != 0, hazard = (contents & 1u << kDlHazard) != 0;
            return uplink && hazard ? "UPLINK and HAZARD COURSE" : uplink ? "UPLINK" : hazard ? "HAZARD COURSE" : "BOOT CAMP";
        }
        int demoOf(DlContent content)
        {
            return content == kDlUplink ? kDemoUplink : content == kDlBootCamp ? kDemoBootCamp : kDemoHazard;
        }

        /// The demos of the offer that are whole here.
        int playable(DlContent (&out)[2])
        {
            DlSets have;
            sets(have);
            int count = 0;
            for (const DlContent content : {kDlUplink, kDlHazard, kDlBootCamp})
            {
                if (count < 2 && dlReady(set->offer, have, content))
                    out[count++] = content;
            }
            return count;
        }

        std::uint32_t offered()
        {
            std::uint32_t all = 0;
            for (int n = 0; n < set->offer.count; ++n)
                all += set->offer.files[n].bytes;
            return all;
        }
        unsigned megabytes(std::uint64_t bytes) { return static_cast<unsigned>((bytes + 0xFFFFF) >> 20); }

        /// A frame of the copying: a block written, what comes next asked for.
        /// False: the card would not take it.
        bool copy()
        {
            const std::uint32_t now = Global::vblanks();
            if (set->stale)
            {
                // (What the host has is another now: its list again.)
                takeStop();
                set->stale = false;
                dropList();
                set->stage = Set::Stage::List;
                set->askedAt = now - kAskVblanks;
                return true;
            }
            if (takeIndex() < 0)
            {
                DlSets have;
                sets(have);
                const int next = dlNextWanted(set->offer, have);
                if (next < 0)
                {
                    set->stage = Set::Stage::Off;
                    return true;
                }
                if (!takeBegin(set->offer.files[next], next))
                    return false;
                ask(FetchFrom::SetFile, static_cast<std::uint32_t>(next));
                set->heardAt = now;
            }
            const FetchTaking was = taking().take;
            switch (takeStep())
            {
            case DlTaking::Step::Whole:
                sayWhole(was);
                break;
            case DlTaking::Step::Wrong:
                sayWhole(was);
                ask(FetchFrom::SetFile, was.what);
                break;
            case DlTaking::Step::NoCard:
                return false;
            default:
                if (since(set->heardAt) > kQuietVblanks && since(set->askedAt) > kQuietVblanks)
                    ask(FetchFrom::SetFile, was.what);
                break;
            }
            return true;
        }

        /// Bytes of the offer that are here.
        std::uint32_t had()
        {
            DlSets have;
            sets(have);
            std::uint32_t there = 0;
            dlToCome(set->offer, have, kDlMatch, &there);
            return there + (takeIndex() >= 0 ? taking().written : 0);
        }

        /// Said for a moment, for what was last said to be heard; the session
        /// left; the demo's number.
        int leaveFor(DlContent content, const DlContent *all, int count)
        {
            takeStop();
            playedCount = count;
            for (int n = 0; n < count; ++n)
                played[n] = all[n];
            Page page;
            std::memcpy(playedFrom, set->keys.id, sizeof(playedFrom));
            page.title = netDemoTitle(demoOf(content));
            page.step = "Leaving the host";
            say(count > 1 || dlPermille(had(), offered()) == 1000 ? kMapHaveYes : kMapHaveGetting, dlPermille(had(), offered()));
            for (int n = 0; n < 20 && netGame.on(); ++n)
                turn(page);
            endSet();
            netGame.leave();
            return demoOf(content);
        }

        constexpr const char *kFilesButton = "SD CARD FILES";

        /// KEEP first: what A presses.
        bool sure(const char *what)
        {
            const bool with = netGame.on();
            Page page;
            page.title = "DELETE?";
            page.step = what;
            page.note = "Your saved games stay.";
            page.button[0] = "KEEP";
            page.button[1] = "DELETE";
            page.buttons = 2;
            int went = -1;
            while (went < 0)
            {
                went = turn(page);
                if (with != netGame.on() || netGame.starting())
                    return false;
            }
            if (went != 1)
                return false;
            page.title = "DELETING";
            page.note = "";
            page.buttons = 0;
            turn(page);
            return true;
        }

        /// What the card has, a host's demo at a time, for the player to
        /// delete. `mine`: the host's whose files are in use.
        void filesPage(const std::uint8_t *whose)
        {
            // (Its own copy: the game left, the set goes.)
            std::uint8_t mine[kDlIdBytes];
            std::memcpy(mine, whose, sizeof(mine));
            const bool with = netGame.on();
            static constexpr const char *kNames[kDlContents] = {"SHARED FILES", "UPLINK", "HAZARD COURSE", "BOOT CAMP", HLDS_WITH(DECAY) ? "MISSIONS" : "MATCH MAPS"};
            if (!shelfOpen(mine))
                return;
            int at = 0;
            while (true)
            {
                // The at-th: each content of each host's, but for what they
                // share, which goes with the last of them.
                int count = 0, host = 0, content = 0;
                for (int n = 0; n < shelf().count; ++n)
                {
                    const unsigned there = shelf().hosts[n].there;
                    for (int c = there == 1u << kDlCommon ? 0 : 1; c < kDlContents; ++c)
                    {
                        if ((there >> c & 1) == 0)
                            continue;
                        if (count++ == at)
                        {
                            host = n;
                            content = c;
                        }
                    }
                }
                if (count == 0)
                    break;
                if (at >= count)
                {
                    at = 0;
                    continue;
                }
                const DlShelfHost &from = shelf().hosts[host];
                const std::uint8_t bit = static_cast<std::uint8_t>(1u << content);
                char step[40], note[48], when[32];
                if ((from.later & bit) != 0)
                    std::snprintf(step, sizeof(step), "%s", kNames[content]);
                else
                    std::snprintf(step, sizeof(step), "%s, %u MB", kNames[content], megabytes(from.bytes(from.with(bit))));
                const std::uint32_t now = today(), seen = from.day();
                if (from.is(mine))
                    std::snprintf(when, sizeof(when), "This host's");
                else if ((from.later & bit) != 0)
                    std::snprintf(when, sizeof(when), "A later version's");
                else if (seen >= now)
                    std::snprintf(when, sizeof(when), "Host seen today");
                else
                    std::snprintf(when, sizeof(when), "Host seen %u day%s ago", static_cast<unsigned>(now - seen), now - seen == 1 ? "" : "s");
                std::snprintf(note, sizeof(note), "%s (%d of %d)", when, at + 1, count);
                Page page;
                page.title = kFilesButton;
                page.step = step;
                page.note = note;
                page.button[page.buttons++] = "DELETE";
                if (count > 1)
                    page.button[page.buttons++] = "NEXT";
                page.button[page.buttons++] = "BACK";
                const int went = turn(page);
                if (with != netGame.on() || netGame.starting())
                    break;
                if (went == 0)
                {
                    if (sure(step))
                        shelfForget(host, bit);
                }
                else if (went == page.buttons - 1)
                    break;
                else if (went > 0)
                    ++at;
            }
            shelfClose();
        }

        /// The player asked, before anything is written -- and with nothing to
        /// copy, not. `opened`: this host's files are open. 1: copied; 0: as
        /// it is played, `why` told the host; -1: the host gone.
        int allow(bool opened, std::uint8_t &why)
        {
            const bool match = set->match;
            const std::uint8_t *const mine = set->keys.id;
            const bool looked = shelfOpen(mine);
            why = kMapHaveCannot;
            int went = -1;
            while (went < 0)
            {
                DlSets have;
                sets(have);
                std::uint32_t lacks = dlToCome(set->offer, have, kDlMatch);
                if (lacks == 0)
                {
                    went = 1;
                    break;
                }
                // (Not room for them all, even with the other hosts' gone: the
                // first demo, if there is for that.)
                const std::uint64_t free = cardRoom();
                const std::uint64_t could = free + (looked ? shelf().others(mine) : 0);
                const int all = set->offer.count;
                if (dlCardRoom(set->offer, have) > could)
                {
                    const DlContent first = set->offer.files[1 < all ? 1 : 0].content;
                    while (set->offer.count > 0 && set->offer.files[set->offer.count - 1].content > first)
                        --set->offer.count;
                    lacks = dlToCome(set->offer, have, kDlMatch);
                }
                const std::uint64_t need = dlCardRoom(set->offer, have);
                const bool fits = need <= could, first = set->offer.count < all;
                // Another host's: sent again by this one, or let go of.
                const std::uint32_t theirs = !opened && looked && need <= free ? shelf().others(mine, set->contents) : 0;
                char title[40], note[48];
                Page page;
                std::snprintf(title, sizeof(title), "COPY %u MB", megabytes(lacks));
                page.title = title;
                page.step = "to this console's SD card?";
                // (Short: a line is some forty letters.)
                // (What they share alone: said to be of them all.)
                const std::uint8_t come = offeredContents(&have);
                char map[kDlPathMost];
                if (match)
                    offerMap(map);
                page.note = first   ? "Room for the first demo only."
                            : match ? (come != 1u << kDlCommon ? mapTitle(map) : "What the maps share")
                                    : demoNames(come != 1u << kDlCommon ? come : offeredContents());
                page.button[page.buttons++] = "COPY";
                int dropped = -1;
                if (!fits)
                {
                    std::snprintf(note, sizeof(note), "It needs %u MB, and has %u MB free.", megabytes(need), static_cast<unsigned>(free >> 20));
                    page.title = "SD CARD FULL";
                    page.step = HLDS_WITH(DECAY) ? "No room for the mission" : match ? "No room for the map" : "No room for the demos";
                    page.note = note;
                    page.more[0] = HLDS_WITH(DECAY) ? "Decay is played from the SD card."
                                   : match          ? "Sent for this match: nothing is kept."
                                                    : "Sent as you play: nothing is kept.";
                    page.button[0] = match ? "OK" : "PLAY";
                }
                else if (theirs != 0)
                {
                    std::snprintf(note, sizeof(note), "%u MB here are locked by another host.", megabytes(theirs));
                    page.note = note;
                    page.button[0] = "SEND AGAIN";
                    dropped = page.buttons;
                    page.button[page.buttons++] = "DELETE THEM";
                    page.button[page.buttons++] = "NO";
                }
                else
                {
                    page.more[0] = need > free          ? "Older copies are deleted to make room."
                                   : opened && locked() ? "The copies here no longer open."
                                                        : "Kept locked: only this host opens them.";
                    page.more[1] = HLDS_WITH(DECAY) ? "NO: you leave the host's game."
                                   : match          ? "NO: sent for each match, nothing is kept."
                                                    : "NO: sent as you play, nothing is kept.";
                    page.button[page.buttons++] = "NO";
                }
                why = fits ? kMapHaveCannot : kMapHaveNoRoom;
                say(fits ? kMapHaveChecking : kMapHaveNoRoom, 0);
                int press = -1;
                while (press < 0 && netGame.on() && !overtaken())
                    press = turn(page);
                // (Left meanwhile, a match's set is gone.)
                if (press < 0 || !netGame.on())
                    break;
                if (press == dropped)
                {
                    std::snprintf(title, sizeof(title), "Another host's %s, %u MB", HLDS_WITH(DECAY) ? "missions" : match ? "maps" : "demos", megabytes(theirs));
                    const bool yes = sure(title);
                    if (!netGame.on())
                        break;
                    if (yes)
                    {
                        for (int n = shelf().count - 1; n >= 0; --n)
                        {
                            if (!shelf().hosts[n].is(mine))
                                shelfForget(n, static_cast<std::uint8_t>(set->contents & ~(1u << kDlCommon)));
                        }
                    }
                    continue;
                }
                if (!fits || press != 0)
                {
                    went = 0;
                    break;
                }
                if (need > free)
                {
                    page.title = "MAKING ROOM";
                    page.step = "Deleting older copies";
                    page.note = page.more[0] = page.more[1] = "";
                    page.buttons = 0;
                    turn(page);
                    if (!netGame.on())
                        break;
                    if (!shelfRoom(need))
                        continue;
                }
                went = opened || open(set->keys, set->contents) ? 1 : 0;
                if (went == 1)
                    clearLocked();
            }
            shelfClose();
            return went;
        }

        /// No copy: as the demo comes from the host, as it is played.
        int live(std::uint8_t why)
        {
            say(why, 0);
            endSet();
            close();
            answered = true;
            return 0;
        }

        // ---------------------------------------------------------------- a match's

        constexpr const char *kJoining = HLDS_WITH(DECAY) ? "JOINING THE MISSION" : "JOINING THE MATCH";

        /// No copy: its maps by radio, as a console with no card has them.
        /// (Decay is not played that way: the game left.)
        void byRadio(std::uint8_t why)
        {
            const bool begun = matches.mine || HLDS_WITH(DECAY);
            say(why, 0);
            takeStop();
            endSet();
            close();
            matches.no = true;
            matches.mine = false;
            // (Counted on by the host, which sends it nothing.)
            if (begun)
                netGame.giveUp(HLDS_WITH(DECAY) ? "The mission is not on the SD card." : "The map is not on the SD card.");
        }

        /// This offer looked at: what it lacks asked for, if it was not yet.
        void clearOffer()
        {
            if (!set->opened)
            {
                set->opened = knows(set->keys);
                if (set->opened && !open(set->keys, set->contents))
                {
                    byRadio(kMapHaveCannot);
                    return;
                }
            }
            DlSets have;
            sets(have);
            bool good = set->opened && matches.allowed && !locked();
            if (good)
            {
                const std::uint64_t need = dlCardRoom(set->offer, have);
                good = need == 0 || need <= cardRoom();
            }
            if (!good)
            {
                std::uint8_t why;
                shown[0] = 0;
                const int may = allow(set->opened, why);
                const bool asked = shown[0] != 0;
                if (asked && netGame.on())
                    menu.openLobby();
                if (set == nullptr || !netGame.on() || may < 0)
                    return; // (the game left; or asked again, in the next lobby)
                if (may == 0)
                {
                    byRadio(why);
                    return;
                }
                matches.allowed = matches.allowed || asked;
                set->opened = true;
            }
            set->cleared = true;
            set->stage = Set::Stage::Copy;
            set->saidMille = -1;
        }

        /// A frame of it. True: the lobby's map is all here.
        bool matchStep()
        {
            if (set->none)
            {
                // (A DS's; or a host still in its last match: later.)
                set->none = false;
                set->wait = 4 * kAskVblanks;
            }
            if (set->stage == Set::Stage::List)
            {
                if (since(set->askedAt) >= set->wait)
                {
                    ask(FetchFrom::SetList, 0);
                    set->wait = kAskVblanks;
                }
                return false;
            }
            if (set->stage == Set::Stage::Keys)
                return false;
            if (!offerIsLobbys() || set->stale)
            {
                takeStop();
                dropList();
                set->stale = set->cleared = false;
                set->saidMille = -1;
                set->stage = Set::Stage::List;
                set->askedAt = Global::vblanks();
                set->wait = kAskVblanks / 3;
                return false;
            }
            if (!set->cleared)
            {
                // (Not over which hand, nor over a match begun without it.)
                if (matches.mine || (menu.onLobby() && !netGame.starting()))
                    clearOffer();
                return false;
            }
            if (set->stage == Set::Stage::Copy && !copy())
            {
                byRadio(kMapHaveCannot);
                return false;
            }
            const bool whole = set->stage == Set::Stage::Off;
            const std::uint8_t what = whole ? kMapHaveYes : kMapHaveGetting;
            if (set->saidMille < 0 || what != set->said || since(set->saidAt) >= (whole ? 4 : 1) * kSayVblanks)
                say(what, whole ? 1000 : dlPermille(had(), offered()));
            return whole;
        }
    } // namespace

    void showLoading(const char *map, int percent)
    {
        char step[16 + kDlPathMost];
        std::snprintf(step, sizeof(step), "Loading %s", mapTitle(map));
        bottomScreen.showProgress(kJoining, step, "From this console's SD card", percent, percent < 0 ? 0 : 100, false, true);
    }

    bool mayPlay() { return set == nullptr || !set->match || matches.mine; }

    void matchStart(int cards, int skill, std::uint32_t map)
    {
        matches.hash = map;
        matches.mine = (cards >> netGame.match().me & 1) != 0;
        matches.went = false;
        matches.skill = static_cast<std::uint8_t>(skill);
    }

    void matchEnd()
    {
        // (A demo's: its own to end.)
        if (set != nullptr && !set->match)
            return;
        // (The map may be up yet, its sounds read where they lie: the files
        // closed once it is not.)
        matchOver = matchOver || set != nullptr || kept[0] != 0;
        if (HLDS_WITH(DECAY) && set != nullptr && matches.went)
            offerMap(kept);
        if (set != nullptr)
            takeStop();
        endSet();
        matches = Matches();
    }

    bool matchLine(char *line, int room)
    {
        if (set == nullptr || !set->match || !set->cleared || set->saidMille < 0)
            return false;
        char name[kDlPathMost];
        offerMap(name);
        if (set->said == kMapHaveGetting)
            std::snprintf(line, static_cast<std::size_t>(room), "Copying %s to this console's SD card: %d%%", mapTitle(name), set->saidMille / 10);
        else if (matches.allowed && since(set->heardAt) < 8 * 60)
            std::snprintf(line, static_cast<std::size_t>(room), "%s is on this console's SD card. SELECT: the files there.", mapTitle(name));
        else
            return false;
        return true;
    }

    bool matchTurn(AirHead &head)
    {
        if (matchOver && !level.loaded())
        {
            matchOver = false;
            if (kept[0] != 0 && hasMap(kept))
                letMapGo(); // (the files stay open: `kept`)
            else
            {
                kept[0] = 0;
                close();
            }
        }
        if (!netGame.on() || netGame.phase() != NetGame::Phase::Lobby || netGame.demo() != 0 || matchOver)
            return false;
        if (!netGame.starting())
            matches.went = matches.mine = false;
        if (matches.went || (matches.no && !matches.mine))
            return false;
        if (matches.no)
        {
            netGame.giveUp("The map is not on the SD card.");
            return false;
        }
        if (netGame.starting() && !matches.mine)
        {
            // (By radio, this one: the last one's memory is wanted.)
            if (!level.loaded())
                letMapGo();
            return false;
        }
        // (Back in the mission the link was lost in.)
        if (HLDS_WITH(DECAY) && matches.mine && kept[0] != 0 && nameHash(kept) == matches.hash &&
            (set == nullptr || !set->cleared) && hasMap(kept))
        {
            matches.went = true;
            head = AirHead();
            head.stream = AirStream::Map;
            head.skill = matches.skill;
            std::memcpy(head.name, kept, sizeof(head.name) - 1);
            return true;
        }
        if (set == nullptr)
        {
            void *room = std::malloc(sizeof(Set));
            if (room == nullptr)
            {
                matches.no = true;
                return false;
            }
            set = new (room) Set();
            set->match = true;
            dropList();
        }
        // (What the card has, for the player to delete, nothing being copied:
        // what is lacking then is asked for again.)
        if (set->cleared && set->stage == Set::Stage::Off && !matches.mine && menu.onLobby() && (keysDown() & KEY_SELECT) != 0)
        {
            shown[0] = 0;
            filesPage(set->keys.id);
            if (netGame.on())
                menu.openLobby();
            if (set == nullptr)
                return false;
            set->cleared = matches.allowed = false;
            return false;
        }
        shown[0] = 0;
        while (true)
        {
            const bool whole = matchStep();
            if (set == nullptr || !netGame.on() || !matches.mine)
                return false;
            char name[kDlPathMost];
            offerMap(name);
            if (whole)
            {
                matches.went = true;
                head = AirHead();
                head.stream = AirStream::Map;
                head.skill = matches.skill;
                std::memcpy(head.name, name, sizeof(head.name) - 1); // (its end: AirHead())
                if (hasMap(head.name))
                    return true;
                byRadio(kMapHaveCannot);
                return false;
            }
            // (Begun before it was all here: the others wait for it.)
            char step[16 + kDlPathMost];
            Page page;
            std::snprintf(step, sizeof(step), "Copying %s", mapTitle(name));
            page.title = kJoining;
            page.step = set->cleared ? step : "Asking the host...";
            page.note = "To this console's SD card";
            page.percent = set->cleared && set->saidMille > 0 ? set->saidMille / 10 : 0;
            turn(page);
            if (netGame.on() && !netGame.starting())
            {
                // (The host gave it up.)
                matches.mine = false;
                menu.openLobby();
                return false;
            }
            if (set == nullptr || !netGame.on())
                return false;
        }
    }

    bool setAnswered() { return answered; }
    void setForget() { answered = false; }

    bool netFrame(const std::uint8_t *bytes, int size)
    {
        // (The map as it is sent to the others: not for one that has it.)
        if (size > 3 && bytes[3] == kNetFrameAirData && matches.mine)
            return true;
        if (size <= 3 || (bytes[3] != kNetFrameDlKey && bytes[3] != kNetFrameFetchData))
            return false;
        if (bytes[3] == kNetFrameDlKey)
        {
            std::uint8_t contents = 0;
            if (set != nullptr && set->stage == Set::Stage::Keys && dlKeyRead(bytes, size, whoIsThis(), contents, set->keys) &&
                (contents & set->contents) == set->contents)
            {
                set->keyed = true;
                set->stage = Set::Stage::Off;
            }
            return true;
        }
        FetchHead head;
        if (!fetchRead(bytes, size, head) || (head.from != FetchFrom::SetList && head.from != FetchFrom::SetFile))
            return false;
        if (set == nullptr)
            return true;
        set->heard = true;
        if (head.from == FetchFrom::SetList)
            listHeard(head);
        else if (set->stage == Set::Stage::Copy && takeIndex() >= 0 && taking().take.isFor(head))
        {
            set->heardAt = Global::vblanks();
            set->stale = !taking().heard(head) || set->stale;
        }
        return true;
    }

    int netAnswer(std::uint8_t *reply)
    {
        if (set == nullptr)
            return 0;
        if (set->stage == Set::Stage::Keys && since(set->askedAt) >= kAskVblanks / 3)
        {
            set->askedAt = Global::vblanks();
            return dlAskWrite(set->contents, reply, kNetReplyBytes);
        }
        const FetchTaking *take = set->stage == Set::Stage::List                      ? &set->listTaking
                                  : set->stage == Set::Stage::Copy && takeIndex() >= 0 ? &taking().take
                                                                                       : nullptr;
        // (For a frame that has come: said with nothing to answer, it waits and
        // reaches the host as old news, and what has come is sent again.)
        if (take == nullptr || !take->known || !set->heard)
            return 0;
        set->heard = false;
        return fetchHaveWrite(take->id, take->base, take->have, reply);
    }

    void setNone()
    {
        if (set != nullptr && set->stage == Set::Stage::List)
            set->none = true;
    }

    int demoSet()
    {
        void *room = std::malloc(sizeof(Set));
        if (room == nullptr)
        {
            answered = true;
            return 0;
        }
        set = new (room) Set();
        shown[0] = 0;
        dropList();
        set->askedAt = Global::vblanks() - kAskVblanks;
        const auto gone = []()
        {
            takeStop();
            endSet();
            close();
            return -1;
        };

        // What the host has, and this console's keys.
        Page wait;
        wait.title = "DEMOS";
        wait.step = "Asking the host...";
        while (set->stage == Set::Stage::List || set->stage == Set::Stage::Keys)
        {
            if (set->stage == Set::Stage::List && since(set->askedAt) >= kAskVblanks)
                ask(FetchFrom::SetList, 0);
            turn(wait);
            if (!netGame.on())
                return gone();
            // (A DS's: it sends a demo as it is played, and has no list.)
            if (set->none)
            {
                endSet();
                answered = true;
                return 0;
            }
        }

        // Asked, before anything is written (and with nothing to copy, not).
        const bool known = knows(set->keys);
        if (known && !open(set->keys, set->contents))
            return live(kMapHaveCannot);
        std::uint8_t why;
        if (const int may = allow(known, why); may <= 0)
            return may < 0 ? gone() : live(why);

        // Copied; and, a demo whole, it can be played while the next comes.
        set->stage = Set::Stage::Copy;
        std::uint32_t begun = Global::vblanks(), hadFirst = had();
        bool good = true;
        DlSets have;
        while (true)
        {
            if (!good)
                ; // (the card would not take it: no more is written)
            else if (set->stage == Set::Stage::Copy)
                good = copy();
            else if (set->stage == Set::Stage::List && since(set->askedAt) >= kAskVblanks)
                ask(FetchFrom::SetList, 0);
            else if (set->stage == Set::Stage::Off && set->offer.count > 0)
            {
                // (The list had again after a change: on with it.)
                sets(have);
                if (dlNextWanted(set->offer, have) >= 0)
                    set->stage = Set::Stage::Copy;
            }
            const std::uint32_t here = had(), all = offered();
            const int permille = dlPermille(here, all);
            const bool whole = set->stage == Set::Stage::Off && permille == 1000;
            DlContent can[2];
            const int count = playable(can);
            char step[48], note[64];
            Page page;
            page.title = whole ? "DEMOS" : "COPYING";
            const int at = takeIndex();
            std::snprintf(step, sizeof(step), "%s", !good    ? "The SD card would not take it"
                                                    : whole  ? "All here"
                                                    : at < 0 ? "Asking the host..."
                                                    : set->offer.files[at].content == kDlCommon ? "What the demos share"
                                                                : netDemoTitle(demoOf(set->offer.files[at].content)));
            const std::uint32_t seconds = since(begun) / 60;
            const std::uint32_t came = here > hadFirst ? here - hadFirst : 0;
            const unsigned rate = seconds >= 4 ? came / 1024 / seconds : 0;
            if (rate != 0 && !whole)
                std::snprintf(note, sizeof(note), "%u of %u MB, %u KB/s, %u min left", static_cast<unsigned>(here >> 20),
                              megabytes(all), rate, static_cast<unsigned>((all - here) / 1024 / rate / 60 + 1));
            else
                std::snprintf(note, sizeof(note), "%u of %u MB", whole ? megabytes(all) : static_cast<unsigned>(here >> 20), megabytes(all));
            page.step = step;
            page.note = note;
            page.percent = whole ? -1 : permille / 10;
            for (int n = 0; n < count; ++n)
                page.button[page.buttons++] = playName(can[n]);
            if (!good && count == 0)
                page.button[page.buttons++] = "PLAY FROM THE HOST";
            const int files = whole ? page.buttons : -1;
            if (whole)
                page.button[page.buttons++] = kFilesButton;
            if (since(set->saidAt) >= kSayVblanks)
                say(whole ? kMapHaveYes : kMapHaveGetting, permille);
            const int went = turn(page);
            if (went >= 0 && went < count)
                return leaveFor(can[went], can, count);
            if (went >= 0 && went == files)
            {
                // (Of what this host sent, some let go of: asked again.)
                filesPage(set->keys.id);
                if (!netGame.on())
                    continue;
                if (const int may = allow(true, why); may <= 0)
                    return may < 0 ? gone() : live(why);
                begun = Global::vblanks();
                hadFirst = had();
                continue;
            }
            if (went >= 0)
                return live(kMapHaveCannot);
            if (!netGame.on())
            {
                // (The host gone: what is here can be played without it.)
                if (count == 0)
                    return gone();
                leaveFor(can[0], can, count);
                const int next = demoAgain();
                return next > 0 ? next : -1;
            }
        }
    }

    int demoAgain()
    {
        if (playedCount == 0)
            return 0;
        shown[0] = 0;
        while (playedCount > 0)
        {
            Page page;
            page.title = "DEMOS";
            page.step = "Which one?";
            page.note = "From this console's SD card.";
            for (int n = 0; n < playedCount; ++n)
                page.button[page.buttons++] = playName(played[n]);
            page.button[page.buttons++] = "JOIN";
            page.button[page.buttons++] = kFilesButton;
            const int went = turn(page);
            if (went >= 0 && went < playedCount)
                return demoOf(played[went]);
            if (went == playedCount)
                break;
            if (went < 0)
                continue;
            filesPage(playedFrom);
            // (Those still there.)
            DlSets have;
            sets(have);
            int left = 0;
            for (int n = 0; n < playedCount; ++n)
            {
                if (have[played[n]] != nullptr && have[played[n]]->head.held != 0)
                    played[left++] = played[n];
            }
            playedCount = left;
        }
        playedCount = 0;
        close();
        return 0;
    }
} // namespace hlrt::files
