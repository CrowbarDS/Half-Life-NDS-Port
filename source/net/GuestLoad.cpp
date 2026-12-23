// (A console that was sent the game only: HLDS_CHILD.)
#ifdef HLDS_CHILD
#include "net/GuestLoad.hpp"
#include "net/GuestFiles.hpp"

#include "HlDsRoom.hpp"
#include "HlFullGuest.hpp"
#include "HlUi.hpp"

#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

#include <nds.h>

#include "Global.hpp"
#include "audio/Arm7Audio.hpp"
#include "data/LevelFile.hpp"
#include "HlAirBank.hpp"
#include "HlLevelReader.hpp"
#include "HlSound.hpp"
#include "HlStereoMusic.hpp"
#include "net/AirDevice.hpp"
#include "net/NetGame.hpp"
#include "net/NetLink.hpp"

namespace hlrt::guest
{
    namespace
    {
        struct Kept
        {
            char name[hldata::kGuestNameMost + 1];
            std::uint8_t *data;
            std::uint32_t size;
        };
        constexpr int kBaseMost = 160;
        Kept base[kBaseMost];
        int baseCount = 0;

        struct Offer
        {
            std::string map;
            const std::uint8_t *data = nullptr;
            std::uint32_t size = 0;
            std::string path; ///< or, the file on a card it is in
            bool air = false; ///< or, the host is sending it
            bool arena = false; ///< or, it is coming to the demo's memory
        };
        constexpr int kOffersMost = 4;
        Offer offers[kOffersMost];
        int offerCount = 0;

        // The map's stream, while it is being read: one at a time.
        MemorySupply mapSupply;
        FileSupply mapFile;
        hldata::GuestCursor *mapCursor = nullptr;
        alignas(4) std::uint8_t cursorRoom[sizeof(hldata::GuestCursor)];
        Held heldNow;

        // The stream being taken from the air: its pieces in a window of
        // their own, on the heap only while one is (38 KB).
        hldata::AirReceiver receiver;
        bool airLost = false;
        bool mapOnAir = false; ///< the map's cursor reads from the air
        char heldBase[hldata::kAirNameBytes] = {};
        /// The map last taken whole (to say so, if the host is still
        /// sending it to others), and its sending.
        char takenMap[hldata::kAirNameBytes] = {};
        std::uint16_t takenCharacter = 0;
        bool takenFull = false; ///< (a console in DSi mode) the match's map came at full quality
        std::uint16_t takenServe = 0;
        std::uint32_t takenLength = 0;
        std::uint8_t takenSkill = 2;
        /// (A console in DSi mode) the match's map's bank, had whole before
        /// the map (AirStream::MapBank): what that map asks for as it is
        /// played -- its guns, their sounds, the textures that stream --
        /// mounted with it (beginMap), as a demo's map's is. Kept until the
        /// next match's.
        std::uint8_t *bankData = nullptr;
        std::uint32_t bankSize = 0;
        char bankMap[hldata::kAirNameBytes] = {};
        std::uint16_t bankServe = 0;
        void bankDrop()
        {
            air::mountBank(nullptr, 0);
            std::free(bankData);
            bankData = nullptr;
            bankSize = 0;
            bankMap[0] = '\0';
            bankServe = 0;
        }
        /// How long (vblanks) a guest waits for the host to say anything.
        constexpr std::uint32_t kAirQuietVblanks = 600;
        constexpr std::uint32_t kAirStoppedVblanks = 240;
        /// The longest map bank a guest takes: more than a DSi has (a length
        /// near 4 GB, rounded up, would come to a few bytes).
        constexpr std::uint32_t kBankMostBytes = 16u * 1024 * 1024;
        std::uint32_t pumpedAt = 0; ///< when the radio was last listened to
        /// ... and how many times it says it has all of a stream once it
        /// has, before it goes back to the game's frames (one lost answer
        /// would otherwise leave the host waiting for it).
        constexpr int kAirLingerVblanks = 30;

        /// When the stream was last heard of, and when the host was last
        /// answered.
        volatile std::uint32_t quietSince = 0;
        std::uint32_t askedAt = 0;
        void (*mapProgress)(int) = nullptr;
        std::uint32_t streamSince = 0; ///< (when the stream being taken began)

        /// (The receiver is the interrupt's as well as this code's -- sinkTake
        /// -- so what is done to it here is done with interrupts held.)
        struct Hold
        {
            int ime = enterCriticalSection();
            ~Hold() { leaveCriticalSection(ime); }
        };

        volatile bool heardInIrq = false; ///< a piece taken by sinkTake since pump last looked

        /// A track of a demo's music, played as it comes (HlDemo.hpp's
        /// DemoMusicFeed): its pieces into a ring of their own, from the
        /// radio's interrupt as the map's are; handed on a block at a time
        /// into the ARM7's ring, which plays from it once a second of it is
        /// in. Both rings in the demo's room, and kept with it.
        constexpr std::uint32_t kMusicBlocks = 64; ///< the ARM7's ring: five and a half seconds
        constexpr std::uint32_t kMusicStartBlocks = 12;
        constexpr std::uint32_t kMusicRingBytes = (kMusicBlocks * hldata::DemoMusicFeed::kBlockBytes + 31u) & ~31u;
        constexpr std::uint32_t kMusicBytes = kMusicRingBytes + hldata::kAirWindow * hldata::kAirPiece;
        /// ... from the console's own card: a piece of it in the window's place.
        constexpr std::uint32_t kAloneMusicPiece = 8 * 1024;
        static_assert(hldata::kAirWindow * hldata::kAirPiece >= kAloneMusicPiece);
        HL_FULL_BSS std::uint32_t aloneMusicBytes, aloneMusicPairs;
        hldata::AirReceiver musicReceiver;
        std::uint8_t *musicRoom = nullptr; ///< the two rings (null: no music)
        hldata::DemoMusicFeed musicFeed;
        int musicTrackNow = 0;             ///< the track played (0: none)
        std::uint32_t musicHash = 0;
        std::uint32_t musicFirst = 0;      ///< the block it was taken up at
        bool musicOpened = false;          ///< the ARM7 told: it plays
        std::uint32_t musicWritten = 0;    ///< blocks into the ARM7's ring
        const std::uint8_t *musicPiece = nullptr; ///< the piece being handed on
        std::size_t musicPieceSize = 0, musicPieceUsed = 0;
        volatile bool heardMusic = false;  ///< a piece of it has come since the host was last answered
        volatile std::uint32_t musicQuiet = 0;
        std::uint32_t musicAskedAt = 0;
        std::uint32_t musicAnswered = 0;   ///< how far it had handed on, when the host was last answered
        bool musicTurn = false;

        /// What the radio's interrupt does with a frame of the host's: a
        /// piece of the stream being taken goes where it belongs, at once
        /// (a loader busy for a few frames would otherwise see the radio's
        /// ring overflow, and the piece sent again). Anything else -- the
        /// game's, another stream's, this one's before the host has been
        /// heard sending it -- to the ring, for whoever reads it.
        bool sinkTake(const std::uint8_t *bytes, int size)
        {
            // (No ring: frame takes nothing.)
            if ((!receiver.known && !musicReceiver.known) || size < 4 || bytes[3] != hldata::kNetFrameAirData)
                return false;
            hldata::AirHead head;
            if (!hldata::airRead(bytes, size, head))
                return false;
            // (A demo's track, as it is played, beside the map's stream.)
            if (musicReceiver.known && head.stream == musicReceiver.stream && head.serve == musicReceiver.serve &&
                musicReceiver.frame(head))
            {
                musicQuiet = Global::vblanks();
                heardMusic = true;
                return true;
            }
            if (!receiver.known || head.stream != receiver.stream || head.serve != receiver.serve)
                return false;
            receiver.frame(head);
            quietSince = Global::vblanks();
            heardInIrq = true;
            return true;
        }

        bool ringOn(hldata::AirStream stream, const char *name)
        {
            streamSince = Global::vblanks();
            auto *ring = static_cast<std::uint8_t *>(std::malloc(hldata::kAirWindow * hldata::kAirPiece));
            std::uint8_t *was;
            {
                const Hold hold;
                was = receiver.direct ? nullptr : receiver.ring;
                receiver.want(stream, name, ring);
            }
            std::free(was);
            airLost = false;
            netlink::setSink(sinkTake);
            return ring != nullptr;
        }
        /// ... or into `room`, as long as the stream (a map's bank: kept
        /// whole, where it is written). (Not inlined: it installs the radio's
        /// handler, and tools/irq-divider.py knows it by name.)
        __attribute__((noinline)) void ringDirect(hldata::AirStream stream, const char *name, std::uint8_t *room, std::uint32_t length)
        {
            streamSince = Global::vblanks();
            std::uint8_t *was;
            {
                const Hold hold;
                was = receiver.direct ? nullptr : receiver.ring;
                receiver.wantDirect(stream, name, room, 0, length);
            }
            std::free(was);
            airLost = false;
            netlink::setSink(sinkTake);
        }
        void ringOff()
        {
            std::uint8_t *was;
            {
                const Hold hold;
                was = receiver.direct ? nullptr : receiver.ring;
                receiver.ring = nullptr;
            }
            std::free(was);
        }

        /// The host's frames, as many as have come: the stream's pieces
        /// kept, the rest let go (the game's: they are sent again). An
        /// answer once a vblank. False once the host has been quiet too long.
        bool pump()
        {
            // (Quiet is counted only while listening: a console busy elsewhere
            // -- a map's game being set up -- has its window full, and the
            // host has nothing to send it until it reads on.)
            const std::uint32_t now = Global::vblanks();
            if (now - pumpedAt > 2)
            {
                // (No later than now: heard while busy, it is sooner than the gap.)
                const std::uint32_t since = now - quietSince, busy = now - pumpedAt;
                quietSince = since > busy ? quietSince + busy : now;
            }
            pumpedAt = now;
            std::uint8_t frame[hldata::kNetCmdBytes];
            int from = 0;
            bool heard = false;
            for (int size; (size = netlink::take(frame, from)) > 0;)
            {
                heard = true;
                hldata::AirHead head;
                const Hold hold;
                if (hldata::airRead(frame, size, head) && receiver.frame(head))
                    quietSince = Global::vblanks();
            }
            heard = heard || heardInIrq;
            heardInIrq = false;
            // (An answer for a frame of the host's that has come, the latest
            // there is: answers sent with nothing to answer wait in a queue,
            // and what reaches the host is then old news.)
            if (heard && askedAt != Global::vblanks())
            {
                askedAt = Global::vblanks();
                std::uint8_t ask[hldata::kNetReplyBytes];
                int size;
                {
                    const Hold hold;
                    size = receiver.ask(ask);
                }
                if (size > 0)
                    netlink::send(ask, size);
            }
            // (Quiet too long -- or the host heard, but no longer sending: it
            // gave up, and said so in what is not read here.)
            const std::uint32_t quiet = Global::vblanks() - quietSince;
            if (quiet > kAirQuietVblanks || (heard && receiver.known && quiet > kAirStoppedVblanks))
                airLost = true;
            return !airLost;
        }
        /// It is all here: said for a while.
        void linger()
        {
            for (int n = 0; n < kAirLingerVblanks; ++n)
            {
                pump();
                Global::waitVBlank();
            }
        }

        /// The stream from the air, for a GuestCursor: waits (the radio
        /// heard all the while) for the next piece.
        struct AirSupply : hldata::GuestSupply
        {
            void (*progress)(int) = nullptr;
            int shown = -1;
            std::uint32_t shownAt = 0;
            bool more(const std::uint8_t *&out, std::size_t &length) override
            {
                // (Heard and answered once a vblank as the loaders read, not
                // only when they are waiting: a loader that has a window's
                // worth to go through would otherwise say nothing meanwhile,
                // and be left out.)
                if (askedAt != Global::vblanks() && !pump())
                    return false;
                while (true)
                {
                    // (How far, said as it changes -- no more than ten times
                    // a second, and the end always: the page is drawn again
                    // each time, and that is not free.)
                    const int percent = receiver.percent();
                    const std::uint32_t gap = Global::vblanks() - shownAt;
                    if (progress != nullptr &&
                        ((percent != shown && (shown < 0 || percent >= 100 || gap >= 6)) || gap >= 60))
                    {
                        shownAt = Global::vblanks();
                        progress(shown = percent);
                    }
                    bool got;
                    {
                        const Hold hold;
                        got = receiver.next(out, length);
                    }
                    if (got)
                        return true;
                    if (receiver.done() || !pump())
                        return false;
                    Global::waitVBlank();
                }
            }
        };
        AirSupply airSupply;

        // A demo (HlDemo.hpp): one block, had once before its first map and
        // kept until it ends. The stream comes to it, wherever the game is.
        constexpr std::uint32_t kDemoFolderBytes = 256 * 1024;
        constexpr std::uint32_t kDemoCrcBytes = 8 * 1024; ///< checked, of a stream come, as a frame goes
        constexpr std::uint32_t kDemoCheckBytes = 256 * 1024; ///< ... and a vblank's worth, while a map waits for it
        constexpr std::uint32_t kDemoAskVblanks = 120;
        constexpr std::uint32_t kDemoGiveUpVblanks = 3600;
        /// A track the host does not answer for: gone without.
        constexpr std::uint32_t kDemoTrackGiveUpVblanks = 600;
        /// What a full map needs beside its stream: its own blocks. (Its
        /// textures, sounds and weapons are in its stream's bank, and played
        /// or read where they lie.)
        constexpr std::uint32_t kDemoPlayBytes = 9 * 512 * 1024;
        constexpr int kDemoLinksMost = 8;
        std::uint8_t *demoRoom = nullptr;
        std::uint32_t demoRoomBytes = 0;
        bool demoOn = false;
        hldata::DemoArena demoArena;
        std::uint32_t demoMap = 0;    ///< the map played
        std::uint32_t demoTaking = 0; ///< the map the receiver is on
        std::uint32_t demoAskedAt = 0;
        std::uint32_t demoCrcAt = 0, demoCrcSoFar = 0;
        int demoSaidDone = 0;
        std::uint32_t demoLinks[kDemoLinksMost];
        int demoLinkCount = 0;
        bool demoLoadingNow = false;
        /// How far each place got, if it was left for something more urgent.
        std::uint32_t demoFrom[hldata::DemoArena::kPlaces] = {};
        std::uint32_t demoFromMap[hldata::DemoArena::kPlaces] = {};
        int demoTakingTrack = 0; ///< the family the receiver is on (kFamilyAsk on; 0: a map's stream)
        /// beginMap waits for all of the map: it checks what has come, not
        /// demoAnswer, and nothing else is asked for meanwhile.
        bool demoWaiting = false;
        const char *demoStepNow = nullptr;
        int demoRefetches = 0; ///< streams that came wrong and were asked for again (airStalled)
        std::uint32_t demoGuestEnd = 0; ///< where the map's .dsi.hgs ends in its stream
        std::uint32_t demoNeedKb = 0, demoHadKb = 0;

        // What is on its way to the host: in the block's first part, one after
        // the other, the first of them going. No heap: this is during play.
        struct DemoOut
        {
            std::uint32_t what, offset, size;
        };
        constexpr int kDemoOutMost = 8;
        DemoOut demoOut[kDemoOutMost];
        int demoOutCount = 0;
        std::uint32_t demoOutEnd = 0;
        hldata::DemoUpSender demoUp;
        bool demoFlip = false;
        std::uint8_t *demoCame = nullptr;
        std::uint32_t demoCameSize = 0;
        bool demoCameDone = false;

        HL_FULL_CODE void demoOutNext()
        {
            // (With no host: aloneFrame's.)
            if (demoOutCount > 0 && !demoUp.on && !netGame.alone())
                demoUp.begin(demoOut[0].what, demoRoom + demoOut[0].offset, demoOut[0].size);
        }

        const char *demoName(std::uint32_t map)
        {
            const char *const *maps = hldata::netDemoMaps(netGame.demo());
            for (int m = 0; m < hldata::kDemoMapsMost && maps[m] != nullptr; ++m)
            {
                if (hldata::nameHash(maps[m]) == map)
                    return maps[m];
            }
            return nullptr;
        }
        std::uint8_t *demoPlaceOf(std::uint32_t map)
        {
            const int place = demoArena.find(map);
            return place < 0 ? nullptr : demoRoom + demoArena.offsetOf(place);
        }
        /// The receiver on `map`, wanted now or for later, from as far as it got.
        void demoWant(std::uint32_t map, bool live)
        {
            const char *name = demoName(map);
            const int place = name == nullptr ? -1 : demoArena.take(map, 0, live ? hldata::DemoArena::Role::Current : hldata::DemoArena::Role::Next);
            if (place < 0)
                return;
            const int left = demoTaking != 0 && demoTakingTrack == 0 ? demoArena.find(demoTaking) : -1;
            std::uint32_t from;
            {
                const Hold hold;
                if (left >= 0)
                {
                    demoFrom[left] = receiver.base;
                    demoFromMap[left] = demoTaking;
                }
                from = demoFromMap[place] == map ? demoFrom[place] : 0;
                receiver.wantDirect(hldata::AirStream::MapFull, name, demoRoom + demoArena.offsetOf(place), from,
                                    demoArena.placeBytes);
            }
            demoTaking = map;
            demoTakingTrack = 0;
            streamSince = Global::vblanks();
            demoCrcAt = 0;
            demoCrcSoFar = hldata::kCrcStart;
            demoSaidDone = 0;
            quietSince = Global::vblanks();
            netlink::setSink(sinkTake);
            netGame.demoAsk(map, live, from);
            demoAskedAt = Global::vblanks();
        }

        /// The demo's map from its memory: what has come so far, and the radio
        /// heard while it waits for the rest.
        struct ArenaSupply : hldata::GuestSupply
        {
            void (*progress)(int) = nullptr;
            const std::uint8_t *data = nullptr;
            std::uint32_t map = 0;
            std::uint32_t at = 0;
            std::uint32_t end = 0; ///< where its .dsi.hgs ends (0: where the stream does)
            int shown = -1;
            std::uint32_t heardAt = 0;
            std::uint32_t since = 0;
            bool more(const std::uint8_t *&out, std::size_t &length) override
            {
                since = Global::vblanks();
                while (true)
                {
                    std::uint32_t come = 0, all = 0;
                    {
                        const Hold hold;
                        const int place = demoArena.find(map);
                        if (demoArena.isWhole(map))
                            come = all = demoArena.places[place].length;
                        else if (demoTaking == map && receiver.known)
                        {
                            all = receiver.length;
                            come = receiver.base * hldata::kAirPiece;
                        }
                    }
                    all = end != 0 && all > end ? end : all;
                    come = come > all ? all : come;
                    if (Global::vblanks() != heardAt)
                    {
                        heardAt = Global::vblanks();
                        netGame.frame();
                    }
                    if (!netGame.on() || (all != 0 && at >= all))
                        return false;
                    if (at < come)
                    {
                        out = data + at;
                        length = come - at < hldata::kAirPiece ? come - at : hldata::kAirPiece;
                        at += static_cast<std::uint32_t>(length);
                        const int percent = static_cast<int>(static_cast<std::uint64_t>(at) * 100 / all);
                        if (progress != nullptr && percent != shown)
                            progress(shown = percent);
                        return true;
                    }
                    if (Global::vblanks() - since > kDemoGiveUpVblanks)
                        return false;
                    Global::waitVBlank();
                }
            }
        };
        ArenaSupply arenaSupply;

        /// What has come of the stream being taken (all of it, at `data`),
        /// checked `step` bytes further: 0 not yet known, 1 right, -1 wrong.
        int demoCheck(const std::uint8_t *data, std::uint32_t step)
        {
            const std::uint32_t rest = receiver.length - demoCrcAt;
            const std::uint32_t n = rest < step ? rest : step;
            demoCrcSoFar = hldata::crc32Update(demoCrcSoFar, data + demoCrcAt, n);
            demoCrcAt += n;
            if (demoCrcAt < receiver.length)
                return 0;
            return hldata::crc32Finish(demoCrcSoFar) == receiver.crc ? 1 : -1;
        }

        /// The map's stream came wrong: all of it asked for again.
        void demoSpoiled(std::uint32_t map)
        {
            const int place = demoArena.find(map);
            if (place >= 0)
                demoFromMap[place] = 0;
            demoTaking = 0;
            ++demoRefetches;
            demoArena.spoiled(map);
            demoWant(map, map == demoMap);
        }

        /// How far what is being waited for has got, told now and then.
        struct Shown
        {
            int percent = -1;
            std::uint32_t at = 0;
            void tell()
            {
                std::uint32_t base, pieces;
                {
                    const Hold hold;
                    base = receiver.base;
                    pieces = receiver.known ? receiver.pieces() : 0;
                }
                const int now = pieces == 0 ? 0 : static_cast<int>(static_cast<std::uint64_t>(base) * 100 / pieces);
                // (And once a second all the same: a stream that stops says so.)
                const std::uint32_t gap = Global::vblanks() - at;
                if (mapProgress != nullptr && ((now != percent && (percent < 0 || gap >= 6)) || gap >= 60))
                {
                    at = Global::vblanks();
                    mapProgress(percent = now);
                }
            }
        };

        /// The most a family of the game's may come to (its stream is
        /// refused if longer): what the child's builds are, with room to grow.
        constexpr std::uint32_t kFamilyMostBytes = 128 * 1024;
        /// What a family of the game's is asked for by, to the host: past the
        /// music's track numbers.
        constexpr int kFamilyAsk = 0x100;

        /// Family `family`'s library for this program, from the host, into a
        /// block of its own (`data`, the caller's to free). False, with why.
        /// (Not folded into its caller: it puts the radio's sink in, which
        /// tools/irq-divider.py knows it for.)
        __attribute__((noinline)) bool demoGetFamily(hldata::GameFamily family, std::uint8_t *&data,
                                                     std::uint32_t &size, const char **why)
        {
            data = nullptr;
            size = 0;
            const char *named = hldata::kFamilyNames[family];
            const std::uint32_t hash = hldata::nameHash(named);
            auto *room = static_cast<std::uint8_t *>(std::malloc(kFamilyMostBytes));
            if (room == nullptr)
            {
                *why = "no room to receive it";
                return false;
            }
            const char *const before = demoStepNow;
            demoStepNow = "Receiving the game";
            bool had = false;
            for (int wrong = 0; wrong < 3 && !had;)
            {
                {
                    const Hold hold;
                    receiver.wantDirect(hldata::AirStream::Library, named, room, 0, kFamilyMostBytes);
                }
                demoTaking = hash;
                demoTakingTrack = kFamilyAsk + family;
                streamSince = demoAskedAt = Global::vblanks();
                quietSince = streamSince;
                demoCrcAt = 0;
                demoCrcSoFar = hldata::kCrcStart;
                demoSaidDone = 0;
                netlink::setSink(sinkTake);
                netGame.demoAsk(hash, true, 0, kFamilyAsk + family);
                Shown shown;
                std::uint32_t lastBase = 0, lastAt = Global::vblanks();
                int result = 0;
                while (result == 0)
                {
                    if (!netGame.on())
                        break;
                    bool done, refused;
                    std::uint32_t base;
                    {
                        const Hold hold;
                        done = receiver.done();
                        refused = receiver.refused;
                        base = receiver.base;
                    }
                    if (refused)
                        break;
                    if (done)
                        result = demoCheck(room, kDemoCheckBytes);
                    shown.tell();
                    if (base != lastBase)
                    {
                        lastBase = base;
                        lastAt = Global::vblanks();
                    }
                    else if (Global::vblanks() - lastAt > kDemoGiveUpVblanks)
                        break;
                    netGame.frame();
                    Global::waitVBlank();
                }
                if (result > 0)
                    had = true;
                else if (result < 0)
                    ++wrong;
                else
                    break; // (refused, or the host has gone quiet)
            }
            // (Nothing more written there: it is let go of, or handed on. A
            // receiver with no ring takes nothing, and the radio's thread is
            // not broken into.)
            receiver.ring = nullptr;
            // (Back to the map.)
            demoTaking = demoMap;
            demoTakingTrack = 0;
            demoSaidDone = 0;
            demoStepNow = before;
            if (!had)
            {
                std::free(room);
                *why = "not received from the host";
                return false;
            }
            data = room;
            size = receiver.length;
            return true;
        }

        /// beginMap's, for a demo's map: all of its stream here and right, and
        /// its bank mounted. False: the host has gone quiet.
        bool demoAwait(std::uint32_t map)
        {
            struct Waiting
            {
                Waiting() { demoWaiting = true; }
                ~Waiting()
                {
                    demoWaiting = false;
                    demoStepNow = nullptr;
                }
            } waiting;
            Shown shown;
            std::uint32_t lastBase = ~0u, lastAt = Global::vblanks();
            while (!demoArena.isWhole(map))
            {
                if (!netGame.on() || demoArena.find(map) < 0)
                    return false;
                if (demoTaking != map || demoTakingTrack != 0)
                    demoWant(map, true);
                bool done;
                std::uint32_t base;
                {
                    const Hold hold;
                    done = receiver.done();
                    base = receiver.base;
                }
                if (done)
                {
                    const int result = demoCheck(demoPlaceOf(map), kDemoCheckBytes);
                    if (result > 0)
                    {
                        demoArena.places[demoArena.find(map)].length = receiver.length;
                        demoArena.arrived(map);
                        demoSaidDone = 0;
                        break;
                    }
                    if (result < 0)
                        demoSpoiled(map);
                }
                shown.tell();
                if (base != lastBase)
                {
                    lastBase = base;
                    lastAt = Global::vblanks();
                }
                else if (Global::vblanks() - lastAt > kDemoGiveUpVblanks)
                    return false;
                netGame.frame();
                Global::waitVBlank();
            }
            if (mapProgress != nullptr)
                mapProgress(100);
            // Its bank: after its .dsi.hgs, whose header says how long that is.
            std::uint8_t *place = demoPlaceOf(map);
            const std::uint32_t length = demoArena.places[demoArena.find(map)].length;
            hldata::GuestHeader header;
            if (place == nullptr || length < sizeof(header))
                return false;
            std::memcpy(&header, place, sizeof(header));
            if (header.streamBytes > length)
                return false;
            demoGuestEnd = header.streamBytes;
            const std::uint32_t bankAt = hldata::demoBankAt(header.streamBytes);
            if (bankAt < length)
                air::mountBank(place + bankAt, length - bankAt);
            // (The tracks it plays come as they are played: demoMusicStart.)
            return true;
        }

        /// Every member of a stream, each into a block of its own, handed to
        /// `keep` (which owns it from then on, or frees it). (Its cursor in
        /// the map's room, not on the stack: its window is 4 KB. No map's
        /// stream is being read while one of these is.)
        template <class Keep>
        bool receiveWhole(hldata::GuestSupply &supply, Keep keep)
        {
            endMap();
            hldata::GuestCursor &cursor = *new (cursorRoom) hldata::GuestCursor(supply);
            bool ok = cursor.start();
            while (ok && cursor.next())
            {
                const std::uint32_t size = cursor.member().rawSize;
                auto *block = static_cast<std::uint8_t *>(std::malloc(size > 0 ? size : 1));
                if (block == nullptr || cursor.read(block, size) != size)
                {
                    std::free(block);
                    ok = false;
                    break;
                }
                keep(cursor.name(), block, size);
            }
            ok = ok && cursor.ended();
            cursor.~GuestCursor();
            return ok;
        }
    } // namespace

    bool FileSupply::more(const std::uint8_t *&out, std::size_t &length)
    {
        if (file == nullptr)
            return false;
        length = std::fread(piece, 1, sizeof(piece), file);
        out = piece;
        return length > 0;
    }

    bool MemorySupply::more(const std::uint8_t *&out, std::size_t &length)
    {
        if (at >= size)
            return false;
        out = data + at;
        length = size - at < piece ? size - at : piece;
        at += static_cast<std::uint32_t>(length);
        return true;
    }

    bool receiveCommon(hldata::GuestSupply &supply)
    {
        return receiveWhole(supply, [](const char *name, std::uint8_t *block, std::uint32_t size)
                            {
                                // (The pistol PROFILE's suit holds: a DSi's alone.)
                                const bool gun = std::strcmp(name, hldata::kProfileGunModelFile) == 0 ||
                                                 std::strcmp(name, hldata::kProfileGunSkinFile) == 0;
                                if ((gun && !hldata::fullGuest()) || !air::putOwned(name, block, size))
                                    std::free(block);
                            });
    }

    void dropCommon() { air::dropOwned(); }

    bool receiveBase(hldata::GuestSupply &supply)
    {
        return receiveWhole(supply, [](const char *name, std::uint8_t *block, std::uint32_t size)
                            {
                                if (baseCount == kBaseMost)
                                {
                                    std::free(block);
                                    return;
                                }
                                Kept &kept = base[baseCount++];
                                std::strncpy(kept.name, name, sizeof(kept.name) - 1);
                                kept.name[sizeof(kept.name) - 1] = '\0';
                                kept.data = block;
                                kept.size = size;
                                heldNow.baseBytes += size;
                            });
    }

    bool borrow(const char *name, const std::uint8_t *&data, std::uint32_t &size)
    {
        for (int i = 0; i < baseCount; ++i)
        {
            if (std::strcmp(base[i].name, name) == 0)
            {
                data = base[i].data;
                size = base[i].size;
                return true;
            }
        }
        // (A demo's map's bank, where its sounds lie.)
        return air::bankMember(name, data, size);
    }

    void offerMap(const std::string &map, const std::uint8_t *data, std::uint32_t size)
    {
        if (offerCount < kOffersMost)
            offers[offerCount++] = Offer{map, data, size, std::string()};
    }

    void offerMapFile(const std::string &map, const std::string &path)
    {
        if (offerCount < kOffersMost)
            offers[offerCount++] = Offer{map, nullptr, 0, path};
    }

    bool offered(const std::string &map)
    {
        if (demoOn)
            return demoName(hldata::nameHash(map.c_str())) != nullptr;
        if (global.guestCard && files::hasMap(map.c_str()))
            return true;
        for (int i = 0; i < offerCount; ++i)
        {
            if (offers[i].map == map)
                return true;
        }
        return false;
    }

    int offeredCount() { return offerCount; }
    std::string offeredName(int index) { return index >= 0 && index < offerCount ? offers[index].map : std::string(); }

    bool beginMap(const std::string &map)
    {
        // (A load that failed left its cursor: let go of by endMap, not read
        // on -- the receiver has the next map's stream now, which it would
        // eat.)
        if (mapCursor != nullptr)
        {
            air::stream(nullptr);
            mapOnAir = false;
        }
        endMap();
        // (The last map's weapons, kept packed, go with it; and its bank.)
        air::dropMapFiles();
        air::mountBank(nullptr, 0);
        // (A console in DSi mode: the match's map's bank, had before it.)
        if (bankData != nullptr && map == bankMap)
            air::mountBank(bankData, bankSize);
        for (std::uint32_t &bytes : heldNow.mapBytes)
            bytes = 0;
        // (Or its files on its card.)
        if (global.guestCard && files::hasMap(map.c_str()))
            return files::beginMap(map.c_str(), mapProgress);
        if (demoOn && offerCount > 0)
            offers[0].map = map;
        for (int i = 0; i < offerCount; ++i)
        {
            if (offers[i].map != map)
                continue;
            hldata::GuestSupply *supply = &mapSupply;
            if (offers[i].arena)
            {
                const std::uint32_t hash = hldata::nameHash(map.c_str());
                demoArena.changeTo(hash, 0);
                demoMap = hash;
                demoLinkCount = 0;
                demoLoadingNow = true;
                if (!demoArena.isWhole(hash))
                {
                    // (On its way for later already: now said to be wanted now.)
                    if (demoTaking == hash)
                    {
                        netGame.demoAsk(hash, true, receiver.base);
                        demoAskedAt = Global::vblanks();
                    }
                    else
                        demoWant(hash, true);
                }
                else
                    netGame.demoAsk(hash, true, 0xFFFFFFFFu); // (for whose textures)
                // All of it before any is read: its bank, which its files are
                // read from as the map loads, and its music.
                if (demoPlaceOf(hash) == nullptr || !demoAwait(hash))
                    return false;
                arenaSupply = ArenaSupply();
                arenaSupply.progress = nullptr;
                arenaSupply.map = hash;
                arenaSupply.data = demoPlaceOf(hash);
                arenaSupply.end = demoGuestEnd;
                if (arenaSupply.data == nullptr)
                    return false;
                supply = &arenaSupply;
            }
            else if (offers[i].air)
            {
                // (Begun when the host's first frame of it was heard:
                // airFrame.)
                if ((receiver.stream != hldata::AirStream::Map && receiver.stream != hldata::AirStream::MapFull) ||
                    receiver.ring == nullptr ||
                    map != receiver.name)
                    return false;
                airSupply.progress = mapProgress;
                airSupply.shown = -1;
                supply = &airSupply;
                mapOnAir = true;
            }
            else if (!offers[i].path.empty())
            {
                mapFile.file = std::fopen(offers[i].path.c_str(), "rb");
                if (mapFile.file == nullptr)
                    return false;
                supply = &mapFile;
            }
            else
            {
                mapSupply = MemorySupply();
                mapSupply.data = offers[i].data;
                mapSupply.size = offers[i].size;
            }
            mapCursor = new (cursorRoom) hldata::GuestCursor(*supply);
            if (!mapCursor->start())
            {
                endMap();
                return false;
            }
            air::stream(mapCursor);
            return true;
        }
        return false;
    }

    void endMap()
    {
        air::drain();
        air::stream(nullptr);
        if (mapCursor != nullptr)
            mapCursor->~GuestCursor();
        mapCursor = nullptr;
        if (mapFile.file != nullptr)
            std::fclose(mapFile.file);
        mapFile.file = nullptr;
        // A map from the air: all of it here, which the host is told. (Not
        // one only begun to be heard: the map about to be read from it lets
        // go of whatever was mounted first.)
        if (mapOnAir && (receiver.stream == hldata::AirStream::Map || receiver.stream == hldata::AirStream::MapFull) &&
            receiver.ring != nullptr)
        {
            // (The last piece read let go of: then it is all handed on --
            // and what the cursor did not ask for, there being no more of
            // it, waited for, as receiveAir does. Left unheard, the host would
            // go on sending it for ever.)
            const std::uint8_t *rest;
            std::size_t size;
            while (!receiver.done() && airSupply.more(rest, size))
            {
            }
            if (receiver.done())
            {
                std::strncpy(takenMap, receiver.name, sizeof(takenMap) - 1);
                takenServe = receiver.serve;
                takenFull = receiver.stream == hldata::AirStream::MapFull;
                takenLength = receiver.length;
                takenSkill = receiver.skill;
                linger();
            }
            ringOff();
            receiver.stream = hldata::AirStream::None;
        }
        mapOnAir = false;
    }

    void airWant(hldata::AirStream stream)
    {
        ringOn(stream, "");
        quietSince = Global::vblanks();
    }

    bool airFrame(const std::uint8_t *bytes, int size, std::uint8_t *reply, int &replySize, hldata::AirHead &head)
    {
        replySize = 0;
        if (!hldata::airRead(bytes, size, head))
            return false;
        // A demo's map, a track of its music, a family of the game's: where
        // it belongs (the first heard of it, sinkTake from then on), and
        // never a match's to load.
        if (netGame.demo() != 0 && (head.stream == hldata::AirStream::Map || head.stream == hldata::AirStream::MapFull ||
                                    head.stream == hldata::AirStream::Music || head.stream == hldata::AirStream::Library))
        {
            const Hold hold;
            if (receiver.direct && receiver.frame(head))
                quietSince = Global::vblanks();
            else if (musicReceiver.ring != nullptr && musicReceiver.frame(head))
            {
                musicQuiet = Global::vblanks();
                heardMusic = true;
            }
            return false;
        }
        // The match's map's bank: for a console in DSi mode alone, whole,
        // into memory of its own (held already, from this sending: said so).
        // No room for it: said to be held, and what the map asks for in play
        // is fetched as before.
        if (head.stream == hldata::AirStream::MapBank)
        {
            if (!global.twlChild)
                return false;
            if (bankData != nullptr && std::strcmp(head.name, bankMap) == 0 && head.serve == bankServe)
            {
                replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
                return false;
            }
            // (The last map still loaded, its bank with it: not heard yet. The
            // host sends it again, for as long as it waits for this console.)
            if (bankData != nullptr && level.loaded())
                return false;
            bankDrop();
            auto *room = head.length != 0 && head.length <= kBankMostBytes
                             ? static_cast<std::uint8_t *>(memalign(32, (head.length + 31u) & ~31u))
                             : nullptr;
            if (room == nullptr)
            {
                replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
                return false;
            }
            ringDirect(head.stream, head.name, room, head.length);
            {
                const Hold hold;
                receiver.frame(head);
            }
            quietSince = Global::vblanks();
            return true;
        }
        // At full quality: for a console in DSi mode alone. It has all it
        // needs of the map then, and the others' base and map go by.
        if (head.stream == hldata::AirStream::MapFull && !global.twlChild)
            return false;
        if (takenFull && (head.stream == hldata::AirStream::Base || head.stream == hldata::AirStream::Map))
            return false;
        if (receiver.stream == hldata::AirStream::MapFull && receiver.ring != nullptr &&
            (head.stream == hldata::AirStream::Base || head.stream == hldata::AirStream::Map))
            return false;
        if (head.stream == hldata::AirStream::MapFull && std::strcmp(head.name, takenMap) == 0 && head.serve == takenServe)
        {
            replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
            return false;
        }
        // What is held already: said so, and nothing taken.
        if (head.stream == hldata::AirStream::Base && std::strcmp(head.name, heldBase) == 0)
        {
            replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
            return false;
        }
        if (head.stream == hldata::AirStream::Map && std::strcmp(head.name, takenMap) == 0 && head.serve == takenServe)
        {
            replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
            return false;
        }
        // Who another chose to be: taken only if there is room for it, twice
        // over for the moment it is read -- else said to be held, and they
        // stay the suit here. (Taken already: the same.) At its finest, for a
        // console in DSi mode alone; the others', once that has it, go by.
        if (head.stream == hldata::AirStream::CharacterFull && !global.twlChild)
            return false;
        if (head.stream == hldata::AirStream::Character && takenFull)
            return false;
        if (head.stream == hldata::AirStream::Character || head.stream == hldata::AirStream::CharacterFull)
        {
            if (head.serve == takenCharacter || global.heapHeadroom() < head.length * 2 + hldata::kGuestPlayBytes)
            {
                replySize = hldata::airHave(head.stream, head.serve, head.length, reply);
                return false;
            }
        }
        // (The common stream, to a console that came later: this one has it.)
        else if (head.stream != hldata::AirStream::Base && head.stream != hldata::AirStream::Map &&
                 head.stream != hldata::AirStream::MapFull)
            return false;
        if (!ringOn(head.stream, head.name))
            return false;
        {
            const Hold hold;
            receiver.frame(head);
        }
        quietSince = Global::vblanks();
        return true;
    }

    namespace
    {
        /// The match's map's bank (taken by airFrame, into its own memory):
        /// heard until it is all here, then kept for the map (beginMap).
        bool receiveBank(void (*progress)(int percent))
        {
            int shown = -1;
            bool ok = false;
            for (;;)
            {
                bool done;
                std::uint32_t have, pieces;
                {
                    const Hold hold;
                    done = receiver.done();
                    have = receiver.base;
                    pieces = receiver.pieces();
                }
                if (done)
                {
                    ok = true;
                    break;
                }
                if (!pump())
                    break;
                // (Hundredths of it: once a frame, out of the game's loop.)
                const int percent = pieces != 0 ? static_cast<int>((static_cast<std::uint64_t>(have) * 100u) / pieces) : 0;
                if (progress != nullptr && percent != shown)
                {
                    shown = percent;
                    progress(percent);
                }
                Global::waitVBlank();
            }
            // (All here: said for a while -- the memory still the stream's
            // -- then the memory the bank's.)
            if (ok)
                linger();
            std::uint8_t *room;
            {
                const Hold hold;
                room = receiver.ring;
                receiver.ring = nullptr;
                receiver.stream = hldata::AirStream::None;
            }
            if (!ok)
            {
                std::free(room);
                return false;
            }
            bankData = room;
            bankSize = receiver.length;
            std::strncpy(bankMap, receiver.name, sizeof(bankMap) - 1);
            bankMap[sizeof(bankMap) - 1] = '\0';
            bankServe = receiver.serve;
            return true;
        }
    } // namespace

    bool receiveAir(void (*progress)(int percent))
    {
        if (receiver.ring == nullptr)
            return false;
        if (receiver.stream == hldata::AirStream::MapBank)
            return receiveBank(progress);
        airSupply.progress = progress;
        airSupply.shown = -1;
        bool ok = false;
        if (receiver.stream == hldata::AirStream::Common)
            ok = receiveCommon(airSupply);
        else if (receiver.stream == hldata::AirStream::Character || receiver.stream == hldata::AirStream::CharacterFull)
        {
            takenCharacter = receiver.serve;
            ok = receiveWhole(airSupply, [](const char *name, std::uint8_t *block, std::uint32_t size)
                              {
                                  if (!air::putMapFile(name, block, size))
                                      std::free(block);
                              });
        }
        else if (receiver.stream == hldata::AirStream::Base)
        {
            // (One base at a time: the last group's goes.)
            for (int i = 0; i < baseCount; ++i)
                std::free(base[i].data);
            baseCount = 0;
            heldBase[0] = '\0';
            heldNow.baseBytes = 0;
            ok = receiveBase(airSupply);
            if (ok)
                std::strncpy(heldBase, receiver.name, sizeof(heldBase) - 1);
        }
        // (What the cursor did not ask for, there being no more of it.)
        const std::uint8_t *rest;
        std::size_t size;
        while (ok && !receiver.done() && airSupply.more(rest, size))
        {
        }
        ok = ok && receiver.done();
        if (ok)
            linger();
        ringOff();
        if (ok)
            receiver.stream = hldata::AirStream::None;
        return ok;
    }

    HL_FULL_CODE bool demoBegin(std::uint32_t longest, const char *map)
    {
        // This map and the next, and the rings its music comes through, if
        // there is the room; else this map and the music (the next comes as
        // it is gone to); else this map alone. Kept once had: a block this
        // size let go of may not be had again, and it is wanted again by a
        // console that comes back. (Its places on 32-byte boundaries: the
        // bank's sounds are played where they lie.)
        // (From this console's card, no map is held here: `longest` is 0.)
        longest = (longest + 31u) & ~31u;
        const struct
        {
            std::uint32_t places, music;
        } ways[] = {{2, kMusicBytes}, {1, kMusicBytes}, {1, 0}};
        demoNeedKb = demoHadKb = 0;
        // (Uplink's maps have the bosses' and the soldiers' monsters: room
        // left for a family as it comes -- received whole, then loaded beside
        // that -- one at a time, the last let go first. The hazard course's
        // have none.)
        const std::uint32_t familyRoom =
            netGame.demo() == hldata::kDemoUplink ? kFamilyMostBytes + hldata::kDsFamilyBytes[hldata::kFamilyBoss] : 0;
        for (const auto &way : ways)
        {
            if (demoOn)
                break;
            const std::uint32_t bytes = kDemoFolderBytes + way.places * longest + way.music;
            const std::uint32_t arena = bytes - way.music;
            if (demoRoom != nullptr && demoRoomBytes >= bytes)
            {
                demoArena.plan(arena, kDemoFolderBytes, longest);
                musicRoom = way.music != 0 ? demoRoom + arena : nullptr;
                demoOn = true;
                break;
            }
            std::free(demoRoom);
            demoRoom = nullptr;
            demoRoomBytes = 0;
            // (What was let go of counts as well as what was never had.)
            const struct mallinfo info = mallinfo();
            const std::size_t free = global.heapHeadroom() + info.fordblks;
            if (demoNeedKb == 0 || bytes + kDemoPlayBytes + familyRoom < demoNeedKb * 1024u)
            {
                demoNeedKb = (bytes + kDemoPlayBytes + familyRoom) / 1024;
                demoHadKb = static_cast<std::uint32_t>(free / 1024);
            }
            if (free < bytes + kDemoPlayBytes + familyRoom)
                continue;
            demoRoom = static_cast<std::uint8_t *>(memalign(32, bytes));
            if (demoRoom != nullptr)
            {
                demoRoomBytes = bytes;
                demoArena.plan(arena, kDemoFolderBytes, longest);
                musicRoom = way.music != 0 ? demoRoom + arena : nullptr;
                demoOn = true;
            }
        }
        if (!demoOn)
            return false;
        demoTakingTrack = 0;
        for (std::uint32_t &at : demoFromMap)
            at = 0;
        demoUp = hldata::DemoUpSender();
        demoOutCount = 0;
        demoOutEnd = 0;
        demoTaking = demoMap = 0;
        demoLinkCount = 0;
        offerCount = 0;
        offers[offerCount++] = Offer{map, nullptr, 0, std::string(), false, true};
        return true;
    }

    void demoEnd()
    {
        if (!demoOn)
            return;
        air::mountBank(nullptr, 0);
        demoMusicStop();
        demoTakingTrack = 0;
        {
            const Hold hold;
            receiver = hldata::AirReceiver();
        }
        demoOn = false;
        demoUp = hldata::DemoUpSender();
        demoOutCount = 0;
        demoOutEnd = 0;
        demoArena = hldata::DemoArena();
        demoTaking = demoMap = 0;
        demoLinkCount = 0;
        demoLoadingNow = false;
        offerCount = 0;
    }

    bool demoPlaying() { return demoOn; }

    HL_FULL_CODE bool demoMusicStart(int track, std::uint32_t block)
    {
        demoMusicStop();
        if (!demoOn || musicRoom == nullptr || track < 2 || track > 99)
            return false;
        char named[hldata::kAirNameBytes];
        hldata::demoTrackName(track, named, sizeof(named));
        musicTrackNow = track;
        musicHash = hldata::nameHash(named);
        musicFirst = block;
        const std::uint32_t from = musicFeed.start(block);
        if (netGame.alone())
        {
            if (!files::musicOpen(track, aloneMusicBytes, aloneMusicPairs))
            {
                musicTrackNow = 0;
                return false;
            }
        }
        else
        {
            const Hold hold;
            musicReceiver.wantFrom(hldata::AirStream::Music, named, musicRoom + kMusicRingBytes, from);
            heardMusic = false;
        }
        musicPiece = nullptr;
        musicPieceSize = musicPieceUsed = 0;
        musicOpened = false;
        musicWritten = 0;
        musicAnswered = from;
        musicQuiet = musicAskedAt = Global::vblanks();
        // (What was played before is not this track's: counted from here.)
        arm7Audio.musicPrepare();
        netGame.demoAsk(musicHash, true, from, musicTrackNow);
        return true;
    }

    HL_FULL_CODE bool demoMusicTick(int volume)
    {
        if (musicTrackNow == 0)
            return false;
        const bool alone = netGame.alone();
        bool known;
        std::uint32_t length, pairs, base;
        {
            const Hold hold;
            known = alone || musicReceiver.known;
            length = alone ? aloneMusicBytes : musicReceiver.length;
            pairs = alone ? aloneMusicPairs : musicReceiver.crc;
            base = musicReceiver.base;
        }
        // (Nothing coming: the host has not heard, or has lost track of this
        // console, and hears again.)
        const std::uint32_t now = Global::vblanks();
        if (!alone && now - musicQuiet >= kDemoAskVblanks && now - musicAskedAt >= kDemoAskVblanks)
        {
            musicAskedAt = now;
            netGame.demoAsk(musicHash, true, base, musicTrackNow);
        }
        if (!known)
            return true;
        const std::uint32_t blocks = hldata::DemoMusicFeed::blocksOf(length);
        if (musicFirst >= blocks)
            return false; // (taken up past its end)
        // What has come, into the ARM7's ring, as far as it has played.
        std::uint8_t *const ring = musicRoom;
        const std::uint32_t reading = musicOpened ? arm7Audio.musicRead() / hldata::StereoMusic::kPairsPerBlock : 0;
        // (From the card: a piece of it a frame, once it has been begun.)
        int reads = musicOpened ? 1 : 4;
        while (musicWritten < reading + kMusicBlocks && musicFirst + musicWritten < blocks)
        {
            if ((musicPiece == nullptr || musicPieceUsed == musicPieceSize) && alone)
            {
                musicPiece = musicRoom + kMusicRingBytes;
                musicPieceUsed = 0;
                musicPieceSize = reads-- > 0 ? files::musicRead(musicFeed.at, musicRoom + kMusicRingBytes, kAloneMusicPiece) : 0;
                if (musicPieceSize == 0)
                {
                    musicPiece = nullptr;
                    break;
                }
            }
            if (musicPiece == nullptr || musicPieceUsed == musicPieceSize)
            {
                const std::uint8_t *data;
                std::size_t size;
                bool came;
                {
                    const Hold hold;
                    came = musicReceiver.next(data, size);
                }
                musicPiece = came ? data : nullptr;
                musicPieceSize = came ? size : 0;
                musicPieceUsed = 0;
                if (!came)
                    break;
            }
            std::uint8_t *slot = ring + (musicWritten % kMusicBlocks) * hldata::DemoMusicFeed::kBlockBytes;
            bool whole;
            musicPieceUsed += musicFeed.take(musicPiece + musicPieceUsed, musicPieceSize - musicPieceUsed, slot, whole);
            if (whole)
            {
                DC_FlushRange(slot, hldata::DemoMusicFeed::kBlockBytes);
                arm7Audio.musicWrote(1);
                ++musicWritten;
            }
        }
        // Played once a second of it is in (or all there is): from there on,
        // what has not come is silence, and it goes on when it comes.
        if (!musicOpened && musicWritten != 0 &&
            (musicWritten >= kMusicStartBlocks || musicFirst + musicWritten >= blocks))
        {
            const std::uint32_t skipped = musicFirst * hldata::StereoMusic::kPairsPerBlock;
            arm7Audio.musicOpen(ring, kMusicBlocks, hldata::kStereoRate, pairs > skipped ? pairs - skipped : 0, volume);
            musicOpened = true;
        }
        return !(musicOpened && arm7Audio.musicOver());
    }

    HL_FULL_CODE void demoMusicStop()
    {
        if (musicTrackNow == 0)
            return;
        if (netGame.alone())
            files::musicClose();
        // (The host lets it go, and sends the next map instead.)
        netGame.demoAsk(musicHash, true, 0xFFFFFFFFu, musicTrackNow);
        {
            const Hold hold;
            musicReceiver = hldata::AirReceiver();
            heardMusic = false;
        }
        musicTrackNow = 0;
        musicPiece = nullptr;
        musicOpened = false;
    }

    HL_FULL_CODE std::uint32_t demoMusicPlayed()
    {
        return musicOpened ? arm7Audio.musicRead() : 0;
    }

    const char *demoStep() { return demoStepNow; }

    HL_FULL_CODE void demoRoomSaid(std::uint32_t &needKb, std::uint32_t &hadKb)
    {
        needKb = demoNeedKb;
        hadKb = demoHadKb;
    }

    namespace
    {
        /// What is on its way, moved down to the block's beginning, one after
        /// the other, the room after them in one piece. (The first, going: the
        /// sender is told where it is now.)
        HL_FULL_CODE void demoOutPack()
        {
            std::uint32_t at = 0;
            for (int n = 0; n < demoOutCount; ++n)
            {
                DemoOut &out = demoOut[n];
                if (out.offset != at)
                {
                    std::memmove(demoRoom + at, demoRoom + out.offset, out.size);
                    if (n == 0 && demoUp.on)
                        demoUp.data = demoRoom + at;
                    out.offset = at;
                }
                at += out.size;
            }
            demoOutEnd = at;
        }
        /// The n'th (not the first: it is going) let go of.
        HL_FULL_CODE void demoOutDrop(int n)
        {
            for (int m = n; m + 1 < demoOutCount; ++m)
                demoOut[m] = demoOut[m + 1];
            --demoOutCount;
            demoOutEnd = demoOutCount > 0 ? demoOut[demoOutCount - 1].offset + demoOut[demoOutCount - 1].size : 0;
        }
    } // namespace

    HL_FULL_CODE std::uint8_t *demoSendRoom(std::uint32_t what, std::uint32_t size, bool mayWait)
    {
        if (!demoOn || size > kDemoFolderBytes)
            return nullptr;
        // A later one of what has not begun to go: only the later is sent --
        // unless a slot's save goes between them, which is made of what went
        // up before it.
        int slotAt = 0;
        for (int n = 1; n < demoOutCount; ++n)
            slotAt = hldata::demoSlotFile(demoOut[n].what) ? n : slotAt;
        for (int n = slotAt + 1; n < demoOutCount; ++n)
        {
            if (demoOut[n].what == what)
            {
                demoOutDrop(n);
                break;
            }
        }
        const auto fits = [size]() { return demoOutCount < kDemoOutMost && demoOutEnd + size <= kDemoFolderBytes; };
        if (!fits())
            demoOutPack();
        // In play, the game is not held up: the game's own save, not yet
        // going, makes way (another is made at the next map). Not the save
        // of the map's arrival, which a death goes back to.
        for (int n = demoOutCount - 1; n >= 1 && !fits(); --n)
        {
            if (demoOut[n].what == hldata::kDemoFileAuto)
            {
                demoOutDrop(n);
                demoOutPack();
            }
        }
        // A map's state or a slot's save, behind a curtain: what is before
        // it goes first.
        const std::uint32_t since = Global::vblanks();
        while (mayWait && !fits())
        {
            if (Global::vblanks() - since > 30 * 60 || !netGame.on())
                return nullptr;
            netGame.frame();
            Global::waitVBlank();
            demoOutPack();
        }
        return fits() ? demoRoom + demoOutEnd : nullptr;
    }

    HL_FULL_CODE void demoSendReady(std::uint32_t what, std::uint8_t *at, std::uint32_t size)
    {
        // (Room for it, at the end of the rest: demoSendRoom.)
        if (demoOutCount == kDemoOutMost)
            return;
        demoOut[demoOutCount++] = DemoOut{what, static_cast<std::uint32_t>(at - demoRoom), size};
        demoOutEnd = static_cast<std::uint32_t>(at - demoRoom) + size;
        demoOutNext();
    }

    HL_FULL_CODE void demoAck(const std::uint8_t *bytes, int size)
    {
        if (demoUp.heard(bytes, size, netGame.match().me))
        {
            for (int m = 0; m + 1 < demoOutCount; ++m)
                demoOut[m] = demoOut[m + 1];
            --demoOutCount;
            demoOutNext();
        }
    }

    HL_FULL_CODE void aloneFrame()
    {
        if (demoOutCount == 0)
            return;
        const DemoOut out = demoOut[0];
        if (!files::saveStep(out.what, demoRoom + out.offset, out.size))
            return;
        for (int m = 0; m + 1 < demoOutCount; ++m)
            demoOut[m] = demoOut[m + 1];
        --demoOutCount;
        if (demoOutCount == 0)
            demoOutEnd = 0;
        if (hldata::demoSlotFile(out.what) && demoOutCount == 0)
            netGame.aloneLook();
    }

    HL_FULL_CODE void demoSent()
    {
        const std::uint32_t since = Global::vblanks();
        while (demoOutCount > 0 && netGame.on() && Global::vblanks() - since < 10 * 60)
        {
            netGame.frame();
            Global::waitVBlank();
        }
    }

    HL_FULL_CODE void demoFileCame(std::uint8_t *data, std::uint32_t size)
    {
        demoCame = data;
        demoCameSize = size;
        demoCameDone = true;
    }

    HL_FULL_CODE bool demoFetch(std::uint32_t what, std::uint8_t *&data, std::uint32_t &size)
    {
        data = nullptr;
        size = 0;
        const std::uint32_t since = Global::vblanks();
        const auto waited = [&]() { return Global::vblanks() - since > 30 * 60 || !netGame.on(); };
        while (demoOutCount > 0)
        {
            if (waited())
                return false;
            netGame.frame();
            Global::waitVBlank();
        }
        if (netGame.alone())
            return files::saveRead(what, data, size);
        demoCameDone = false;
        netGame.demoFile(what);
        while (!demoCameDone)
        {
            if (waited())
                return false;
            netGame.frame();
            Global::waitVBlank();
        }
        data = demoCame;
        size = demoCameSize;
        demoCame = nullptr;
        return data != nullptr;
    }

    HL_FULL_CODE bool demoMapHere() { return netGame.alone() || demoArena.isWhole(demoMap) || (demoTaking == demoMap && receiver.done()); }

    bool familyFetch(hldata::GameFamily family, std::uint8_t *&data, std::uint32_t &size, const char **why)
    {
        data = nullptr;
        size = 0;
        // (Its own card's, if it has it.)
        if (global.guestCard && files::family(family, data, size))
            return true;
        // (Only a demo's maps need one: no game between consoles is played
        // on a map with monsters of a family's.)
        if (!demoOn)
        {
            *why = "a game between consoles has none";
            return false;
        }
        return demoGetFamily(family, data, size, why);
    }

    bool demoLoading() { return demoLoadingNow; }

    HL_FULL_CODE void demoLoaded(const hldata::LevelView &view)
    {
        demoLoadingNow = false;
        // Where its ways out lead, those further on in the demo first.
        const char *const *maps = hldata::netDemoMaps(netGame.demo());
        int here = 0;
        for (int m = 0; m < hldata::kDemoMapsMost && maps[m] != nullptr; ++m)
            here = hldata::nameHash(maps[m]) == demoMap ? m : here;
        demoLinkCount = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int m = 0; m < hldata::kDemoMapsMost && maps[m] != nullptr; ++m)
            {
                if ((pass == 0) != (m > here) || m == here)
                    continue;
                const std::uint32_t hash = hldata::nameHash(maps[m]);
                for (std::uint32_t i = 0; i < view.logicCount && demoLinkCount < kDemoLinksMost; ++i)
                {
                    if (static_cast<hldata::LogicKind>(view.logic[i].kind) == hldata::LogicKind::ChangeLevel &&
                        hldata::nameHash(view.strings + view.logic[i].extra[0]) == hash)
                    {
                        demoLinks[demoLinkCount++] = hash;
                        break;
                    }
                }
            }
        }
    }

    HL_FULL_CODE int demoAnswer(std::uint8_t *reply)
    {
        if (!demoOn)
            return 0;
        // The track's answer, in turn with the rest, once some of it has come
        // or been handed on: what it has room for is what the host sends it.
        if (musicTrackNow != 0 && (musicTurn = !musicTurn))
        {
            const Hold hold;
            if (musicReceiver.known && (heardMusic || musicReceiver.given != musicAnswered))
            {
                heardMusic = false;
                musicAnswered = musicReceiver.given;
                return musicReceiver.ask(reply);
            }
        }
        // (Its progress, in turn with how the map is coming.)
        demoFlip = !demoFlip;
        if (demoUp.on && (demoFlip || demoTaking == 0))
        {
            const int size = demoUp.frame(reply, hldata::kNetReplyBytes);
            if (size > 0)
                return size;
        }
        if (demoTaking == 0)
            return 0;
        bool done;
        {
            const Hold hold;
            done = receiver.done();
        }
        if (!done)
        {
            // (Nothing coming: the host has not heard, or has lost track of
            // this console, and hears again.)
            const std::uint32_t now = Global::vblanks();
            if (now - quietSince >= kDemoAskVblanks && now - demoAskedAt >= kDemoAskVblanks)
            {
                demoAskedAt = now;
                netGame.demoAsk(demoTaking, demoTaking == demoMap || demoTakingTrack != 0, receiver.base, demoTakingTrack);
                return 0;
            }
            // (An answer for a frame that has come, as pump's: said with
            // nothing to answer, it waits in a queue and reaches the host as
            // old news, and what has come is sent again.)
            if (!heardInIrq)
                return 0;
            heardInIrq = false;
            const Hold hold;
            return receiver.known ? receiver.ask(reply) : 0;
        }
        // All here: is it what was sent? A little at a time: the game is on.
        // (A map being waited for, or a track: checked by who waits.)
        if (!demoWaiting && demoTakingTrack == 0 && !demoArena.isWhole(demoTaking))
        {
            const int result = demoCheck(demoPlaceOf(demoTaking), kDemoCrcBytes);
            if (result > 0)
            {
                demoArena.places[demoArena.find(demoTaking)].length = receiver.length;
                demoArena.arrived(demoTaking);
            }
            else if (result < 0)
            {
                demoSpoiled(demoTaking);
                return 0;
            }
        }
        // (Said for a while: one lost answer would keep the host sending.)
        if (demoSaidDone < kAirLingerVblanks)
        {
            ++demoSaidDone;
            const Hold hold;
            return receiver.ask(reply);
        }
        // Then what is wanted next: what comes after this map, or the rest of
        // one left for it.
        if (!demoWaiting && demoTakingTrack == 0 && demoArena.isWhole(demoTaking))
        {
            for (int n = 0; n < demoLinkCount; ++n)
            {
                if (!demoArena.isWhole(demoLinks[n]) && demoArena.find(demoLinks[n]) >= 0)
                {
                    demoWant(demoLinks[n], false);
                    return 0;
                }
            }
            if (const std::uint32_t next = hldata::netDemoPrefetch(demoArena, demoLinks, demoLinkCount))
                demoWant(next, false);
        }
        return 0;
    }

    void offerAir(const std::string &map)
    {
        for (int i = 0; i < offerCount; ++i)
        {
            if (offers[i].air)
            {
                offers[i].map = map;
                return;
            }
        }
        if (offerCount < kOffersMost)
            offers[offerCount++] = Offer{map, nullptr, 0, std::string(), true};
    }

    void onMapProgress(void (*progress)(int percent)) { mapProgress = progress; }

    bool bootParam(hldata::NetDlParam &param)
    {
        static hldata::NetDlParam kept;
        static int known = -1;
        if (known < 0)
        {
            known = 0;
            // (The same place of the memory the loader wrote in: where that is
            // depends on how much of it was mapped then, and is now.)
            for (const std::uintptr_t at : {std::uintptr_t(0x027FFBE0), std::uintptr_t(0x02FFFBE0), std::uintptr_t(0x023FFBE0)})
            {
                if (hldata::netDlRead(reinterpret_cast<const std::uint8_t *>(at), kept))
                {
                    known = 1;
                    break;
                }
            }
        }
        param = kept;
        return known == 1;
    }

    void forgetTaken()
    {
        // (The bank of a map still loaded -- the next match's start heard
        // at the last one's scores -- is what its models and sounds are
        // read from: only no longer said to be held. It goes once the map
        // has: airFrame.)
        if (!level.loaded())
            bankDrop();
        bankMap[0] = 0;
        bankServe = 0;
        takenMap[0] = 0;
        takenCharacter = 0;
        takenFull = false;
    }

    void hear()
    {
        if (receiver.direct)
        {
            netGame.frame();
            return;
        }
        if (mapOnAir && receiver.ring != nullptr)
            pump();
    }

    std::uint32_t airLength() { return receiver.known ? receiver.length : 0; }

    int airRate()
    {
        const std::uint32_t frames = Global::vblanks() - streamSince;
        return frames < 30 ? 0 : static_cast<int>(static_cast<std::uint64_t>(receiver.direct ? receiver.base : receiver.given) * hldata::kAirPiece * 60 / 1024 / frames);
    }

    const char *baseGroup() { return heldBase; }

    void airStatus(char *line, int room)
    {
        std::uint32_t base, pieces;
        bool refused;
        int kind;
        {
            const Hold hold;
            base = receiver.base;
            pieces = receiver.known ? receiver.pieces() : 0;
            refused = receiver.refused;
            kind = static_cast<int>(receiver.stream);
        }
        // (k kind, name, pieces had of all, r refused, c re-fetches, q quiet s.)
        std::snprintf(line, static_cast<std::size_t>(room), "k%d %.*s %lu/%lu r%d c%d q%lu", kind,
                      static_cast<int>(hldata::kAirNameBytes) - 1, receiver.name, static_cast<unsigned long>(base),
                      static_cast<unsigned long>(pieces), refused ? 1 : 0, demoRefetches,
                      static_cast<unsigned long>((Global::vblanks() - quietSince) / 60));
    }

    bool airStalled(char *line, int room)
    {
        static std::uint32_t lastBase = ~0u, lastAt = 0;
        const std::uint32_t base = receiver.base, now = Global::vblanks();
        if (base != lastBase)
        {
            lastBase = base;
            lastAt = now;
        }
        if (receiver.stream == hldata::AirStream::None || (now - lastAt < 120 && !receiver.refused))
            return false;
        airStatus(line, room);
        return true;
    }
    const char *airMap() { return takenMap; }
    int airSkill() { return takenSkill; }

    void count(hldata::GuestKind kind, std::uint32_t bytes) { heldNow.mapBytes[static_cast<int>(kind)] += bytes; }

    const Held &held() { return heldNow; }
} // namespace hlrt::guest
#endif
