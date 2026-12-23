// (In the DSi part of the program, as GuestFiles.twl.cpp is.)
//
// The demos a DSi host has to be kept on this console's SD card: asked for,
// the player asked, copied while a page says how far, and which one is to be
// played. The radio goes on under it all (NetGame's frame, which hands the
// host's frames to netFrame below); once a demo is played it is off.
#include "net/GuestFiles.hpp"

#include "Global.hpp"
#include "HlNetGame.hpp"
#include "HlUi.hpp"
#include "audio/Sound.hpp"
#include "net/NetGame.hpp"
#include "net/NetLink.hpp"
#include "render/BottomScreen.hpp"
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
        };
        Set *set = nullptr;
        bool answered = false;
        DlContent played[2]; ///< the demos that can be, after one was
        int playedCount = 0;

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
            netSay(netGame.match(), netEvent(NetEventType::MapHave, what, static_cast<std::int16_t>(permille)));
        }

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
            set->contents = 0;
            for (int n = 0; n < set->offer.count; ++n)
                set->contents |= static_cast<std::uint8_t>(1u << set->offer.files[n].content);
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
            const char *button[3] = {};
            int buttons = 0;
        };
        char shown[320];
        int pressed = -1;

        /// Two side by side; one, or a third below them, alone in its row.
        void buttonBox(const Page &page, int n, int &x, int &y, int &w)
        {
            const bool pair = page.buttons > 1 && n < 2;
            w = pair ? 120 : 160;
            x = pair ? 6 + n * 124 : 48;
            y = page.buttons == 3 && n < 2 ? kButtonY - kButtonH - 6 : kButtonY;
        }

        void draw(const Page &page, bool again)
        {
            char all[sizeof(shown)];
            std::snprintf(all, sizeof(all), "%s|%s|%s|%s|%s|%d|%s|%s|%s|%d", page.title, page.step, page.note, page.more[0],
                          page.more[1], page.percent, page.buttons > 0 ? page.button[0] : "", page.buttons > 1 ? page.button[1] : "",
                          page.buttons > 2 ? page.button[2] : "", pressed);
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
            page.title = netDemoTitle(demoOf(content));
            page.step = "Leaving the host";
            say(count > 1 || dlPermille(had(), offered()) == 1000 ? kMapHaveYes : kMapHaveGetting, dlPermille(had(), offered()));
            for (int n = 0; n < 20 && netGame.on(); ++n)
                turn(page);
            endSet();
            netGame.leave();
            return demoOf(content);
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
    } // namespace

    bool setAnswered() { return answered; }
    void setForget() { answered = false; }

    bool netFrame(const std::uint8_t *bytes, int size)
    {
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
        DlSets have;
        sets(have);
        std::uint32_t lacks = dlToCome(set->offer, have, kDlMatch);
        if (lacks != 0)
        {
            const std::uint64_t free = cardRoom();
            const int all = set->offer.count;
            // (Not room for them all: the first demo, if there is for that.)
            if (dlCardRoom(set->offer, have) > free)
            {
                const DlContent first = set->offer.files[1 < all ? 1 : 0].content;
                while (set->offer.count > 0 && set->offer.files[set->offer.count - 1].content > first)
                    --set->offer.count;
                lacks = dlToCome(set->offer, have, kDlMatch);
            }
            const bool fits = dlCardRoom(set->offer, have) <= free;
            char title[40], needs[48];
            Page page;
            std::snprintf(title, sizeof(title), "COPY %u MB", megabytes(lacks));
            page.title = title;
            page.step = "to this console's SD card?";
            // (Short: a line is some forty letters.)
            page.note = set->offer.count < all ? "Room for the first demo only." : demoNames(set->contents);
            page.more[0] = "Kept locked: only this host opens them.";
            page.more[1] = "NO: sent as you play, nothing is kept.";
            page.button[0] = "COPY";
            page.button[1] = "NO";
            page.buttons = 2;
            if (!fits)
            {
                std::snprintf(needs, sizeof(needs), "It needs %u MB, and has %u MB free.", megabytes(dlCardRoom(set->offer, have)),
                              static_cast<unsigned>(free >> 20));
                page.title = "SD CARD FULL";
                page.step = "No room for the demos";
                page.note = needs;
                page.more[0] = "Sent as you play: nothing is kept.";
                page.more[1] = "";
                page.button[0] = "PLAY";
                page.buttons = 1;
            }
            say(fits ? kMapHaveChecking : kMapHaveNoRoom, 0);
            int went = -1;
            while (went < 0)
            {
                went = turn(page);
                if (!netGame.on())
                    return gone();
                if (since(set->saidAt) >= 2 * kSayVblanks)
                    say(fits ? kMapHaveChecking : kMapHaveNoRoom, 0);
            }
            if (!fits || went != 0)
                return live(fits ? kMapHaveCannot : kMapHaveNoRoom);
            if (!known && !open(set->keys, set->contents))
                return live(kMapHaveCannot);
            clearLocked();
        }

        // Copied; and, a demo whole, it can be played while the next comes.
        set->stage = Set::Stage::Copy;
        const std::uint32_t begun = Global::vblanks(), hadFirst = had();
        bool good = true;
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
            page.percent = permille / 10;
            for (int n = 0; n < count; ++n)
                page.button[page.buttons++] = playName(can[n]);
            if (!good && count == 0)
                page.button[page.buttons++] = "PLAY FROM THE HOST";
            if (since(set->saidAt) >= kSayVblanks)
                say(whole ? kMapHaveYes : kMapHaveGetting, permille);
            const int went = turn(page);
            if (went >= 0 && went < count)
                return leaveFor(can[went], can, count);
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
        Page page;
        page.title = "DEMOS";
        page.step = "Which one?";
        page.note = "From this console's SD card.";
        for (int n = 0; n < playedCount; ++n)
            page.button[page.buttons++] = playName(played[n]);
        page.button[page.buttons++] = "JOIN";
        while (true)
        {
            const int went = turn(page);
            if (went >= 0 && went < playedCount)
                return demoOf(played[went]);
            if (went >= 0)
                break;
        }
        playedCount = 0;
        close();
        return 0;
    }
} // namespace hlrt::files
