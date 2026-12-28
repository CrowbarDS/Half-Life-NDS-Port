// A mission of Decay's come back to (shared/HlMission.hpp): NetGame's part of
// it. The host keeps the second player's place and stands still, knows who
// comes by the secret it gave them, sends the mission as it stands and has
// it compared; the partner keeps the secret on its card, and lays what it is
// sent. (docs/TECHNICAL.md, "Two players in a mission".) A console sent
// the game by Download Play (HLDS_CHILD) is always the partner.

#include "HlGameBuild.hpp"

#if HLDS_WITH(DECAY)
#include "net/NetGame.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>
#include <ctime>

#include <nds.h>

#include <malloc.h>
#include <sys/stat.h>

#include "Global.hpp"
#include "HlMission.hpp"
#include "HlSave.hpp"
#include "data/LevelFile.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "game/SaveGame.hpp"
#include "net/NetLink.hpp"
#include "Overlay.hpp"
#include "Settings.hpp"
#include "render/Camera.hpp"

using namespace hldata;

namespace hlrt
{
#ifdef HLDS_DEV
    namespace
    {
        /// A development aid: debug_lose.txt, seconds: how long after each
        /// time the mission is begun, or gone back to, the host dies; on the
        /// partner's card, forgets the checkpoints it has. And what becomes
        /// of the checkpoints, in mission.txt.
        int loseAt = 0, loseNext = 0;
        void loseRead()
        {
            loseAt = 0;
            if (std::FILE *file = std::fopen(global.dataPath("debug_lose.txt").c_str(), "r"))
            {
                for (int n = 0, at = 0; n <= loseNext && std::fscanf(file, "%d", &at) == 1; ++n)
                    loseAt = n == loseNext ? at : 0;
                std::fclose(file);
            }
            ++loseNext;
        }
        /// Another: debug_fire.txt, lines of "<seconds> <name>", what the
        /// host's map is told by name so long after the mission is begun;
        /// "<seconds> @ <x> <y> <z> <yaw> <pitch>" puts whoever has the file
        /// there; "<seconds> god" keeps them alive, and minded by nobody;
        /// "<seconds> attack <tenths>" and "attack2" hold a trigger so long.
        void fireStep(std::uint32_t since, bool host)
        {
            static int done = 0;
            static std::uint32_t was = 0;
            if (since < was)
                done = 0;
            const bool look = since / 30 != was / 30;
            was = since;
            if (!look)
                return;
            std::FILE *file = done >= 0 ? std::fopen(global.dataPath("debug_fire.txt").c_str(), "r") : nullptr;
            if (file == nullptr)
            {
                done = -1;
                return;
            }
            int at = 0, n = 0;
            char name[40];
            while (std::fscanf(file, "%d %39s", &at, name) == 2)
            {
                int to[5] = {};
                const bool place = name[0] == '@' && std::fscanf(file, "%d %d %d %d %d", &to[0], &to[1], &to[2], &to[3], &to[4]) == 5;
                int tenths = 0;
                const bool second = std::strcmp(name, "attack2") == 0, trigger = second || std::strcmp(name, "attack") == 0;
                if (trigger && std::fscanf(file, "%d", &tenths) != 1)
                    break;
                if (n++ < done || static_cast<std::uint32_t>(at) * 60u > since)
                    continue;
                done = n;
                if (place)
                {
                    for (int k = 0; k < 3; ++k)
                        player.state.origin[k] = fxFromInt(to[k]);
                    camera.yaw = static_cast<std::uint16_t>(to[3] * 65536 / 360);
                    camera.pitch = to[4] * 65536 / 360;
                }
                else if (trigger)
                    game.debugHold[second ? 1 : 0] = tenths * 100;
                else if (std::strcmp(name, "god") == 0)
                    game.cheats.god = game.cheats.notarget = true;
                else if (host)
                {
                    const LogicWorld &w = game.logic;
                    for (std::uint32_t id = 1; w.nameHashes != nullptr && id < static_cast<std::uint32_t>(w.nameCount); ++id)
                        if (w.nameHashes[id] == nameHash(name))
                            logicFire(game.logic, player.state, static_cast<std::uint16_t>(id), -1, kUseToggle, 0);
                }
            }
            std::fclose(file);
        }
        void noted(const char *what, int a, int b = 0, int c = 0)
        {
            if (std::FILE *file = std::fopen(global.dataPath("mission.txt").c_str(), "a"))
            {
                std::fprintf(file, "%lu %s %d %d %d\n", static_cast<unsigned long>(Global::vblanks()), what, a, b, c);
                std::fclose(file);
            }
        }
        int sinceMs(std::uint64_t from) { return static_cast<int>((systemCounterGetTicks() - from) * 64 / 33514); }
    } // namespace
#else
    namespace
    {
        inline void noted(const char *, int, int = 0, int = 0) {}
    } // namespace
#endif

    void NetGame::heldTick(int ms) { tick(camera.yaw, camera.pitch, 0, game.lamp.on, ms); }

#ifndef HLDS_CHILD
    HL_OVL_GATED bool NetGame::hostSolo()
    {
#if HL_OVL_COUNT > 0
        ovl::load(ovl::Id::Front); // (hostBegun's)
#endif
        HL_OVL_GATE(Front);
        setOnline(false);
        turn_ = -1;
        if (!takeLinks())
            return false;
        solo_ = new (std::nothrow) CoopSolo;
        if (solo_ == nullptr)
        {
            dropLinks();
            return false;
        }
        coop_->solo = solo_;
        game.cheats = Cheats(); // (kept from here on, whatever mission is gone on to or back to)
        hostBegun(settings.playerName());
        soloNames();
        return true;
    }

    /// (What is said of the two names them as the game does.)
    void NetGame::soloNames()
    {
        for (int p = 0; p < kCoopPlayers; ++p)
            std::snprintf(match_.names[p], sizeof(match_.names[p]), "%s", playerRole(match_.seat(p)));
    }

    /// Whom the mission about to begin has the player as.
    void NetGame::soloSeats()
    {
        if (!solo())
            return;
        match_.rules.flags = static_cast<std::uint16_t>((match_.rules.flags & ~kRuleSwapped) | (swapped_ ? kRuleSwapped : 0));
        soloNames();
    }

    bool NetGame::soloSwitch()
    {
        if (!solo() || phase_ != Phase::Playing || player.noclip || !coopSoloMay(match_, game.logic, player.state))
            return false;
        std::swap(camera.yaw, coop_->yaw);
        std::swap(camera.pitch, coop_->pitch);
        std::swap(game.lamp.on, solo_->lampOn);
        std::swap(game.lamp.charge, solo_->lampCharge);
        coopSoloSwitch(match_, game.logic, player.state);
        swapped_ = match_.rules.has(kRuleSwapped);
        soloNames();
        eyeTaken();
        return true;
    }
#endif

    /// The player is someone, or somewhere, else: seen from there at once.
    void NetGame::eyeTaken()
    {
        camera.clampPitch();
        for (int k = 0; k < 3; ++k)
            camera.pos[k] = player.state.origin[k];
        camera.pos[2] += player.state.viewHeight;
        camera.kickPitch = camera.kickYaw = camera.roll = 0;
        camera.update();
        game.takenUp();
    }

    void NetGame::missionDrop()
    {
        std::free(missionData_);
        missionData_ = nullptr;
        missionBytes_ = 0;
    }

    /// What this card has of checkpoints: looked at once.
    void NetGame::missionList()
    {
        if (missionListed_)
            return;
        missionListed_ = true;
        std::vector<std::uint8_t> bytes;
        for (int n = 0; n < 2; ++n)
        {
            if (!SaveGame::readKept(kMissionFiles[n], bytes, sizeof(MissionFile) + sizeof(MissionHead)))
                bytes.clear();
            missionSlots_.read(n, bytes.data(), bytes.size());
        }
    }

    /// The mission just made or sent (missionData_), onto this card.
    void NetGame::missionWrite()
    {
        missionList();
        const int slot = missionSlots_.next();
        const MissionFile file = missionFile(missionSlots_.stamp());
        MissionHead head;
        std::memcpy(&head, missionData_, sizeof(head));
        auto *bytes = static_cast<std::uint8_t *>(std::malloc(sizeof(file) + missionBytes_));
        if (bytes == nullptr)
            return;
        std::memcpy(bytes, &file, sizeof(file));
        std::memcpy(bytes + sizeof(file), missionData_, missionBytes_);
        if (!SaveGame::keep(kMissionFiles[slot], bytes, sizeof(file) + missionBytes_))
        {
            // (Not all of it, or none: that file is no checkpoint now.)
            if (!SaveGame::busy())
                missionSlots_.failed(slot);
            return;
        }
        missionSlots_.wrote(slot, head, file.stamp);
        missionWriting_ = static_cast<std::int8_t>(slot);
    }

    /// The checkpoint in file `slot`, whole: it is what the mission begins from.
    bool NetGame::missionRead(int slot)
    {
        std::vector<std::uint8_t> bytes;
        MissionHead head;
        if (!SaveGame::readKept(kMissionFiles[slot], bytes, kMissionMost + sizeof(MissionFile)) || bytes.size() <= sizeof(MissionFile) ||
            !hldata::missionRead(bytes.data() + sizeof(MissionFile), bytes.size() - sizeof(MissionFile), head))
        {
            missionSlots_.failed(slot);
            return false;
        }
        missionDrop();
        missionBytes_ = static_cast<std::uint32_t>(bytes.size() - sizeof(MissionFile));
        missionData_ = static_cast<std::uint8_t *>(std::malloc(missionBytes_));
        if (missionData_ == nullptr)
        {
            missionBytes_ = 0;
            return false;
        }
        std::memcpy(missionData_, bytes.data() + sizeof(MissionFile), missionBytes_);
        missionSlots_.at = slot;
        return true;
    }

    /// The host: the mission is lost: which checkpoint the next begins from.
    void NetGame::missionBack()
    {
        // (Not one that is itself the trouble: HlSave.hpp.)
        DeathLoop loop;
        loop.quick = missionQuick_;
        const int choice = deathChoice(loop, static_cast<int>((Global::vblanks() - missionBackAt_) / 60 * 1000));
        missionQuick_ = loop.quick;
        missionFrom_ = static_cast<std::int8_t>(choice == kBackStart ? -1 : missionSlots_.back(missionSecret_, choice == kBackArrival));
        noted("lost: choice, file", choice, missionFrom_);
    }

    /// The host: the mission on `map` is to begin: from the checkpoint it is
    /// to go back to, whose number this is, or (0) from its start.
    int NetGame::missionStart(std::uint32_t map)
    {
        const int from = missionFrom_;
        missionFrom_ = -1;
        missionDrop();
        missionTheirs_ = 0;
        missionResumes_ = false;
#ifndef HLDS_CHILD
        soloSeats();
#endif
        if (from < 0 || missionSlots_.one[from].map != map)
            return 0;
        // (Damaged: the other, if it is this mission's.)
        const int other = missionSlots_.back(missionSecret_, true) == 1 - from ? 1 - from : -1;
        if (!missionRead(from) && (other < 0 || !missionRead(other)))
            return 0;
        missionResumes_ = true;
        missionSerial_ = missionSlots_.one[missionSlots_.at].number;
        swapped_ = missionSlots_.one[missionSlots_.at].swapped;
#ifndef HLDS_CHILD
        soloSeats();
#endif
        noted("begins from checkpoint, file", missionSerial_, missionSlots_.at);
        // (Said before the start: the partner looks for that mission's on
        // its card, whichever it played last.)
        missionSecret_ = missionSlots_.one[missionSlots_.at].secret;
        netSay(match_, netEvent(NetEventType::CoopKey, 0, static_cast<std::int16_t>(missionSecret_ & 0xFFFF),
                                static_cast<std::int16_t>(missionSecret_ >> 16)));
        return missionSerial_;
    }

    /// The partner: the host goes on from checkpoint `number`: this card's.
    bool NetGame::missionToStart(std::int16_t number)
    {
        missionList();
        const int slot = missionSlots_.find(missionKeyRead(), number);
        const bool have = slot >= 0 && missionRead(slot);
        noted("told to begin from checkpoint, file, have", number, slot, have);
        return have;
    }

#ifndef HLDS_CHILD
    /// The host, both maps up: whether the two came out unlike -- they never
    /// go on so: the mission is begun again, from its start.
    bool NetGame::missionUnlike()
    {
        if (!missionResumes_ || (missionDigest_ != 0 && missionTheirs_ == missionDigest_))
            return false;
        noted("unlike", static_cast<int>(missionDigest_), static_cast<int>(missionTheirs_));
        const std::string map = pendingMap_;
        abortMatch();
        toLobbyFromLoad();
        missionDrop();
        missionResumes_ = false;
        nextMap_ = map;
        nextAt_ = Global::vblanks();
        cancelled_ = true;
        return true;
    }
#endif

    // ------------------------------------------------------------ the lobby

    namespace
    {
        std::string missionBookPath() { return global.gameSavesDir() + "missions.dat"; }
        std::uint32_t missionBookCrc(const MissionBook &book)
        {
            std::uint8_t bytes[sizeof(book) - 4];
            std::memcpy(bytes, &book, sizeof(bytes));
            return crc32(bytes, sizeof(bytes));
        }
        /// (The one written beside it is there only if a console was switched
        /// off before it took the other's place.)
        bool missionBookFrom(const std::string &path, MissionBook &book)
        {
            std::FILE *file = std::fopen(path.c_str(), "rb");
            if (file == nullptr)
                return false;
            MissionBook read;
            const bool whole = std::fread(&read, sizeof(read), 1, file) == 1 && std::memcmp(read.magic, book.magic, 4) == 0 &&
                               read.version == book.version && read.crc == missionBookCrc(read);
            std::fclose(file);
            if (whole)
                book = read;
            return whole;
        }
    } // namespace

    const MissionBook &NetGame::missionBook()
    {
        if (!missionBookRead_)
        {
            missionBookRead_ = true;
            const std::string path = missionBookPath();
            if (!missionBookFrom(path, missionBook_))
                missionBookFrom(path + ".new", missionBook_);
        }
        return missionBook_;
    }

    int NetGame::missionNow() const
    {
        for (int i = 0; i < decay::kMissionCount; ++i)
            if (pendingMap_ == decay::kMissions[i])
                return i;
        return -1;
    }

    void NetGame::missionWon()
    {
        if (isHost() && match_.isCoop() && !coop_->result.on)
            coopWon(match_, game.logic);
    }

    /// Won, and what the two did is known: put down on this card.
    void NetGame::missionTake()
    {
        missionTaken_ = true;
        missionWonAt_ = Global::vblanks();
        missionNews_ = 0;
        const CoopResult &result = coop_->result;
        const int mission = missionNow();
        missionBook();
        if (mission >= 0)
        {
            // (The book's are Gina's and Colette's, whoever played them.)
            // (With the cheats let through, it is won, and that is all.)
            const bool graded = result.graded && !(solo() && settings.cheats);
            const MissionGrades hers[2] = {result.grades[match_.seat(0)], result.grades[match_.seat(1)]};
            for (int w = 0; graded && w < 2; ++w)
                missionNews_ |= hers[w].whole < missionBook_.best[mission][w] ? 1u << w : 0u;
            missionNews_ |= missionBook_.won(mission, graded ? hers : nullptr) ? 4u : 0u;
            missionBook_.crc = missionBookCrc(missionBook_);
            const std::string path = missionBookPath(), beside = path + ".new";
            global.makeGameSaves();
            if (std::FILE *file = std::fopen(beside.c_str(), "wb"))
            {
                const bool whole = std::fwrite(&missionBook_, sizeof(missionBook_), 1, file) == 1;
                if (std::fclose(file) == 0 && whole)
                {
                    std::remove(path.c_str());
                    std::rename(beside.c_str(), path.c_str());
                }
            }
        }
        noted("won: mission, grades, news", mission, result.graded ? result.grades[0].whole * 10 + result.grades[1].whole : -1, missionNews_);
        missionDone();
    }

    /// What it could be gone back to is of no more use.
    void NetGame::missionDone()
    {
        missionSlots_ = MissionSlots();
        missionListed_ = true;
        // (Nor one about to be made, or on its way here: it would be kept
        // after these are gone.)
        missionDue_ = false;
        missionKeep_ = 0;
        for (const char *name : kMissionFiles)
            SaveGame::dropKept(name);
        noted("won: none kept", 0);
    }

    /// Whether this card has the map called that.
    bool NetGame::missionHere(std::uint32_t map) const
    {
        for (const std::string &name : maps_)
        {
            if (nameHash(name.c_str()) == map)
                return true;
        }
        return false;
    }
    bool NetGame::missionAny() const
    {
        const int last = missionSlots_.latest();
        return (last >= 0 && missionHere(missionSlots_.one[last].map)) || missionTheirsNewer();
    }
    bool NetGame::missionTheirsNewer() const { return missionNewer(missionSlots_, missionOffer_) && missionHere(missionOffer_.map); }

    void NetGame::missionOpen()
    {
        missionList();
        const int last = missionSlots_.latest();
        missionChoice_ = last >= 0 && missionHere(missionSlots_.one[last].map) ? kMissionOwn : kMissionNew;
    }

    bool NetGame::missionTurn(int step)
    {
        const int last = missionSlots_.latest();
        const bool there[3] = {true, last >= 0 && missionHere(missionSlots_.one[last].map), missionTheirsNewer()};
        for (int n = 1; n < 3; ++n)
        {
            const int next = (missionChoice_ + (step < 0 ? 3 - n : n)) % 3;
            if (!there[next])
                continue;
            missionChoice_ = next;
            if (next == kMissionTheirs)
                missionWant();
            return true;
        }
        return false;
    }

    std::uint32_t NetGame::missionMap() const
    {
        const int last = missionSlots_.latest();
        return missionChoice_ == kMissionTheirs ? missionOffer_.map
               : missionChoice_ == kMissionOwn && last >= 0 ? missionSlots_.one[last].map
                                                            : 0;
    }

    void NetGame::missionSays(char *out, std::size_t size) const
    {
        const int last = missionSlots_.latest();
        if (missionChoice_ == kMissionTheirs)
        {
            const std::uint32_t total = missionTaker_.total;
            std::snprintf(out, size, "partner's, %u%%", static_cast<unsigned>(total != 0 ? missionTaker_.upTo / (total / 100 + 1) : 0));
            return;
        }
        if (missionChoice_ != kMissionOwn || last < 0)
        {
            std::snprintf(out, size, missionAny() ? "no" : "none");
            return;
        }
        const std::time_t made = static_cast<std::time_t>(missionSlots_.one[last].made);
        const std::tm *when = std::localtime(&made);
        if (made == 0 || when == nullptr)
            std::snprintf(out, size, "yes");
        else
            std::snprintf(out, size, "%02d/%02d %02d:%02d", when->tm_mday, when->tm_mon + 1, when->tm_hour, when->tm_min);
    }

    bool NetGame::missionSwapped() const
    {
        const int last = missionSlots_.latest();
        return phase_ != Phase::Hosting               ? swapped_
               : missionChoice_ == kMissionTheirs     ? missionOffer_.swapped
               : missionChoice_ == kMissionOwn && last >= 0 ? missionSlots_.one[last].swapped
                                                            : swapped_;
    }

    bool NetGame::missionSeatTurn()
    {
        if (match_.rules.has(kRuleSeatsSet))
            return false;
        if (isHost())
        {
            swapped_ = !swapped_;
            hostChanged();
        }
        else if (phase_ == Phase::Lobby && !starting_ && netPlaced(match_))
            netSay(match_, netEvent(NetEventType::CoopSeat, 0, match_.seat(match_.me)));
        return true;
    }

    /// The host: the partner would be Gina, or Colette.
    void NetGame::missionSeatAsked(const NetEvent &event)
    {
        if (!isHost() || event.from != 1 || phase_ != Phase::Hosting || missionChoice_ != kMissionNew)
            return;
        swapped_ = event.v[0] != 0;
        sayRules();
    }

    void NetGame::missionPick()
    {
        swapped_ = missionSwapped();
        missionFrom_ = -1;
        missionQuick_ = 0;
        const int last = missionSlots_.latest();
        if (missionChoice_ != kMissionOwn || last < 0)
            return;
        missionFrom_ = static_cast<std::int8_t>(last);
        missionSlots_.at = last;
        missionSecret_ = missionSlots_.one[last].secret;
    }

    /// No more of a checkpoint between the two, either way. (The partner's
    /// own is held for it, and goes with it: before another is read.)
    void NetGame::missionUpStop()
    {
        if (missionUp_.data != nullptr)
            missionDrop();
        missionUp_ = DemoUpSender();
        std::free(missionTaker_.room);
        missionTaker_ = DemoUpTaker();
    }

    /// Each frame out of a match: the partner says what its card has, once
    /// each time it is in the lobby; the host asks for it until it comes.
    void NetGame::missionLobby()
    {
        const std::uint32_t now = Global::vblanks();
        if (isHost())
        {
            if (phase_ == Phase::Hosting && (netlink::clients() & 2u) != 0)
            {
                if (missionChoice_ == kMissionTheirs && now - missionWantAt_ >= 3 * 60)
                    missionWant();
                return;
            }
            if (missionOffer_.on || missionTaker_.room != nullptr)
            {
                missionUpStop();
                missionOffer_ = MissionOffer();
            }
            if (missionChoice_ == kMissionTheirs)
                missionOpen();
            return;
        }
        if (phase_ != Phase::Lobby || starting_ || !netPlaced(match_))
        {
            missionTold_ = false;
            if (missionUp_.on)
                missionUpStop();
            return;
        }
        if (missionTold_)
            return;
        missionTold_ = true;
        missionList();
        const int last = missionSlots_.latest();
        if (last < 0)
            return;
        const MissionSlots::One &one = missionSlots_.one[last];
        netSay(match_, netEvent(NetEventType::CoopOffer, one.swapped ? 1 : 0, static_cast<std::int16_t>(one.secret & 0xFFFF),
                                static_cast<std::int16_t>(one.secret >> 16), static_cast<std::int16_t>(one.map & 0xFFFF),
                                static_cast<std::int16_t>(one.map >> 16), static_cast<std::int16_t>(one.made & 0xFFFF),
                                static_cast<std::int16_t>(one.made >> 16)));
    }

    /// The host: the partner's checkpoint is to come.
    void NetGame::missionWant()
    {
        missionWantAt_ = Global::vblanks();
        const MissionOffer &one = missionOffer_;
        netSay(match_, netEvent(NetEventType::CoopOffer, one.swapped ? 1 : 0, static_cast<std::int16_t>(one.secret & 0xFFFF),
                                static_cast<std::int16_t>(one.secret >> 16), static_cast<std::int16_t>(one.map & 0xFFFF),
                                static_cast<std::int16_t>(one.map >> 16), static_cast<std::int16_t>(one.made & 0xFFFF),
                                static_cast<std::int16_t>(one.made >> 16)));
    }

    /// The host: what the partner's card has. The partner: that is wanted.
    void NetGame::missionOffered(const NetEvent &event)
    {
        const auto word = [&](int n) {
            return static_cast<std::uint16_t>(event.v[n]) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(event.v[n + 1])) << 16;
        };
        const MissionOffer said{true, word(0), word(2), word(4), event.a != 0};
        if (isHost())
        {
            if (event.from == 1)
                missionOffer_ = said;
            noted("the partner has one: newer", missionTheirsNewer());
            return;
        }
        const int slot = missionSlots_.madeAt(said.secret, said.made);
        if (phase_ != Phase::Lobby || starting_ || missionUp_.on || slot < 0 || !missionRead(slot))
            return;
        missionUp_.begin(kMissionUpFile, missionData_, missionBytes_);
        noted("sends the host its own: bytes", static_cast<int>(missionBytes_));
    }

    int NetGame::missionUpFrame(std::uint8_t *reply) { return missionUp_.frame(reply, kNetReplyBytes); }

    void NetGame::missionUpHeard(int from, const std::uint8_t *bytes, int size)
    {
        DemoUpHead head;
        if (from != 1 || phase_ != Phase::Hosting || !demoUpRead(bytes, size, head) || head.what != kMissionUpFile ||
            head.total > kMissionMost)
            return;
        missionWantAt_ = Global::vblanks();
        if (!missionTaker_.taking(head))
        {
            // (Not chosen any more: not answered, and it stops with the lobby.)
            if (missionChoice_ != kMissionTheirs)
                return;
            std::free(missionTaker_.room);
            missionTaker_ = DemoUpTaker();
            auto *room = static_cast<std::uint8_t *>(std::malloc(head.total > 0 ? head.total : 1));
            if (room == nullptr)
                return;
            missionTaker_.open(head, room);
        }
        if (missionTaker_.take(head))
        {
            // Whole: onto this card, and it is this one's last from now on.
            MissionHead whole;
            std::uint8_t *room = missionTaker_.room;
            missionTaker_.room = nullptr;
            const bool good = hldata::missionRead(room, head.total, whole);
            missionDrop();
            missionData_ = room;
            missionBytes_ = head.total;
            missionSlots_.at = missionSlots_.latest();
            if (good)
                missionWrite();
            missionDrop();
            missionOffer_ = MissionOffer();
            if (missionChoice_ == kMissionTheirs)
                missionOpen();
            noted("the partner's came: good, file", good, missionSlots_.latest());
        }
        std::uint8_t ack[32];
        const int length = demoAckWrite(from, head.what, head.crc, missionTaker_.whole ? head.total : missionTaker_.upTo, ack, sizeof(ack));
        if (length > 0)
            netlink::send(ack, length);
    }

    /// The map is up and the mission begins (`resumes`: goes on, from what was laid).
    void NetGame::missionBegun(bool resumes)
    {
        match_.resumes = false;
#ifdef HLDS_DEV
        loseRead();
        noted("begun: resumes, digest", resumes, static_cast<int>(missionDigest_), loseAt);
#endif
        missionResumes_ = missionWait_ = missionDue_ = missionTaken_ = false;
        missionDigest_ = 0;
        missionBackAt_ = Global::vblanks();
        missionList();
        if (resumes)
        {
            if (missionEquip_)
                hldata::detail::netEquip(game.logic, player.state, match_.profiles[match_.me].team);
            missionEquip_ = false;
            MissionHead head;
            std::memcpy(&head, missionData_, sizeof(head));
            coopDoneBefore(match_, game.logic, head);
        }
#ifndef HLDS_CHILD
        if (isHost())
        {
            // Whose mission it is, for the partner to keep: the same, gone back to.
            MissionHead head;
            if (resumes)
            {
                std::memcpy(&head, missionData_, sizeof(head));
                missionSecret_ = head.secret;
                for (int k = 0; k < 3; ++k)
                    coop_->partner.origin[k] = head.origin[k];
                coopKept(*coop_, player.state);
                if (solo())
                    coopSoloBegin(*coop_, &head);
            }
            else
            {
                if (solo())
                    coopSoloBegin(*coop_);
                missionSecret_ = (Global::vblanks() * 2654435761u ^ (match_.seed << 16) ^ matchHash_) | 1u;
                missionSerial_ = 0;
                missionSlots_.at = -1;
            }
            netSay(match_, netEvent(NetEventType::CoopKey, 0, static_cast<std::int16_t>(missionSecret_ & 0xFFFF),
                                    static_cast<std::int16_t>(missionSecret_ >> 16)));
        }
#endif
        missionDrop();
    }

    /// Each step of the match: a checkpoint, if it is time for one. (Made
    /// between two steps: missionFrame.)
    void NetGame::missionStep(int ms)
    {
        if (missionWriting_ >= 0 && !SaveGame::busy())
        {
            if (!SaveGame::keptWell())
                missionSlots_.failed(missionWriting_);
            noted("written: file, well", missionWriting_, SaveGame::keptWell());
            missionWriting_ = -1;
        }
#ifdef HLDS_DEV
        if (loseAt != 0 && Global::vblanks() - missionBackAt_ > static_cast<std::uint32_t>(loseAt) * 60u)
        {
            loseAt = 0;
            if (isHost())
                player.state.health = 0;
            else
                missionSlots_.failed(0), missionSlots_.failed(1);
        }
        fireStep(Global::vblanks() - missionBackAt_, isHost());
#endif
        if (!missionTaken_ && missionResult() != nullptr)
            missionTake();
        // (Nor while the player flies through walls: there is no coming back
        // to a place inside one.)
        if (isHost() && match_.isCoop() && !player.noclip && !coopHeld(match_) && !SaveGame::busy() && coopKeepDue(match_, game.logic, player.state, ms))
            missionDue_ = true;
    }

    /// The host has made checkpoint `number`: asked for (fetchTick). Or the
    /// partner has it: no need to hold it any more.
    void NetGame::missionKept(std::int16_t number)
    {
#ifndef HLDS_CHILD
        if (isHost())
        {
            if (number == missionSerial_ && away_ == 0 && backStage_[1] == 0)
                missionDrop();
            return;
        }
#endif
        missionKeep_ = number;
        missionAskAt_ = Global::vblanks();
    }

#ifndef HLDS_CHILD
    /// The host: the mission as it stands, for the partner.
    bool NetGame::missionMake()
    {
        missionDrop();
        const std::string *map = nullptr;
        for (const std::string &name : maps_)
        {
            if (nameHash(name.c_str()) == matchHash_)
                map = &name;
        }
        // (Four times over at the most, as it is made.)
        if (map == nullptr || !level.loaded() || global.heapHeadroom() + mallinfo().fordblks < 4u * game.storedBytes() + 128u * 1024u)
            return false;
        MissionHead head = coopPartnerKept(*coop_, game.logic);
        head.secret = missionSecret_;
        head.map = matchHash_;
        head.made = static_cast<std::uint32_t>(std::time(nullptr));
        head.level = level.view.header->crc32;
        head.number = missionSerial_ = static_cast<std::int16_t>(missionSerial_ >= 0x7FFF ? 1 : missionSerial_ + 1);
        const SaveData now = game.snapshot(*map);
        head.digest = savedMapCrc(now.state);
        const std::vector<std::uint8_t> save = SaveGame::bytesOf(now);
        missionSeal(head, save);
        missionData_ = static_cast<std::uint8_t *>(std::malloc(sizeof(head) + save.size()));
        if (missionData_ == nullptr)
            return false;
        std::memcpy(missionData_, &head, sizeof(head));
        std::memcpy(missionData_ + sizeof(head), save.data(), save.size());
        missionBytes_ = static_cast<std::uint32_t>(sizeof(head) + save.size());
        return true;
    }

    /// The host: a console has linked while a mission is on. The one place is
    /// the second's, and it is to say its key.
    void NetGame::missionKnock(int c)
    {
        const std::uint32_t now = Global::vblanks();
        match_.strangers |= 1u << c;
        match_.knocking = static_cast<std::uint8_t>(match_.knocking & ~(1u << c));
        doorTicket_[c] = 0;
        if (c != 1 || !(away_ & 2u))
        {
            // (The partner's old link may be there yet, nobody at its other
            // end: let go, and whoever this is comes again.)
            if (c != 1 && !(away_ & 2u) && coop_->hold.deaf)
                netlink::kick(1);
            kickAt_[c] = now + 30;
            return;
        }
        knockAt_ = now | 1u;
    }

    void NetGame::missionKeyHeard(int c, std::uint32_t key)
    {
        if (c != 1 || knockAt_ == 0 || !matchOn() || !match_.isCoop())
            return;
        knockAt_ = 0;
        const std::uint32_t console = match_.host().clients[c].console;
        // (Nor once it is won: they come to the lobby, where the host will be.)
        if (coop_->result.on || key != missionSecret_ || (!online() && (console == 0 || console != awayConsole_[c])))
        {
            turnAway(c, kNetRefuseMission);
            return;
        }
        if (!missionMake())
        {
            turnAway(c, kNetRefuseUnlike);
            return;
        }
        away_ &= ~(1u << c);
        match_.strangers = static_cast<std::uint8_t>(match_.strangers & ~(1u << c));
        missionTries_ = 0;
        char name[kNetTextBytes];
        std::memcpy(name, match_.knockNames[c], sizeof(name));
        hldata::detail::netWelcome(match_, c, name);
        tellMap(c);
        doorSet();
    }

    /// The host: the partner's map is up, as the mission was sent, and comes
    /// to `digest`. False: not as this one's; it is sent again.
    bool NetGame::missionReady(int c, std::uint32_t digest)
    {
        if (digest != 0 && digest == game.stateDigest())
            return true;
        if (++missionTries_ >= 3)
        {
            turnAway(c, kNetRefuseUnlike);
            return false;
        }
        match_.host().out.add(netEvent(NetEventType::Cancel));
        againAt_ = (Global::vblanks() + 150) | 1u;
        return false;
    }

    /// The host, once a frame: who has not said its key; and the mission sent again.
    void NetGame::missionFrame()
    {
        const std::uint32_t now = Global::vblanks();
        if (missionDue_)
        {
            missionDue_ = false;
#ifdef HLDS_DEV
            const std::uint64_t from = systemCounterGetTicks();
#endif
            if (matchOn() && away_ == 0 && backStage_[1] == 0 && missionMake())
            {
#ifdef HLDS_DEV
                const int made = sinceMs(from);
                missionWrite();
                noted("made: bytes, ms, ms to the thread", static_cast<int>(missionBytes_), made, sinceMs(from) - made);
#else
                missionWrite();
#endif
                netSay(match_, netEvent(NetEventType::CoopKept, 0, missionSerial_));
                if (solo())
                    missionDrop(); // (nobody to send it to)
            }
            // (Or not, for want of room: not tried again at once.)
            coopKept(*coop_, player.state);
        }
        if (knockAt_ != 0 && now - knockAt_ >= 8 * 60 && static_cast<std::int32_t>(now - knockAt_) > 0)
        {
            knockAt_ = 0;
            turnAway(1, kNetRefuseMission);
        }
        if (againAt_ != 0 && static_cast<std::int32_t>(now - againAt_) >= 0)
        {
            againAt_ = 0;
            if (backStage_[1] == 1 && matchOn())
            {
                if (missionMake())
                    tellMap(1);
                else
                    turnAway(1, kNetRefuseUnlike);
            }
        }
    }
#endif

    /// The partner: the mission has come (`data`: this one's to let go).
    void NetGame::missionCame(std::uint8_t *data, std::uint32_t bytes)
    {
        MissionHead head;
        // (A checkpoint, in play: for this card.)
        if (missionKeep_ != 0 && phase_ == Phase::Playing)
        {
            if (hldata::missionRead(data, bytes, head) && head.number == missionKeep_ && head.secret == missionKey_)
            {
                missionDrop();
                missionData_ = data;
                missionBytes_ = bytes;
                missionWrite();
                noted("kept the host's: number, bytes", missionKeep_, static_cast<int>(bytes));
                missionDrop();
                netSay(match_, netEvent(NetEventType::CoopKept, 0, missionKeep_));
                missionKeep_ = 0;
                return;
            }
            std::free(data);
            missionAskAt_ = Global::vblanks() + 60;
            return;
        }
        noted("sent the mission: bytes", static_cast<int>(bytes));
        if (!missionWait_ || !hldata::missionRead(data, bytes, head))
        {
            std::free(data);
            missionAskAt_ = Global::vblanks() + 60;
            return;
        }
        missionDrop();
        missionData_ = data;
        missionBytes_ = bytes;
        missionWait_ = false;
        missionResumes_ = true;
    }

    bool NetGame::missionSave(SaveData &out) const
    {
        return missionData_ != nullptr && missionBytes_ > sizeof(MissionHead) &&
               SaveGame::fromBytes(missionData_ + sizeof(MissionHead), missionBytes_ - sizeof(MissionHead), out);
    }

    void NetGame::missionLaid()
    {
        MissionHead head;
        std::memcpy(&head, missionData_, sizeof(head));
        // (As it was laid, and not the word sent with it.)
        missionDigest_ = game.laidDigest;
        // (The host is where the save itself has it: placeFromSave.)
        if (!isHost())
        {
            game.lamp = LampState();
            missionEquip_ = !missionPlace(head, player.state, game.lamp.on, game.lamp.charge);
            camera.yaw = head.yaw;
            camera.pitch = head.pitch;
        }
        // (It stands still a while yet, and nothing else places the eye
        // until it goes on.)
        eyeTaken();
    }

    namespace
    {
        /// The partner's key, on its card: what it says after its console was
        /// switched off.
        struct MissionKeyFile
        {
            char magic[4];
            std::uint32_t key, crc;
        };
        std::string missionKeyPath() { return global.gameSavesDir() + "mission.key"; }
    } // namespace

    void NetGame::missionKeyKeep(std::uint32_t key)
    {
        if (key == 0 || key == missionKey_)
            return;
        missionKey_ = key;
        MissionKeyFile kept{{'H', 'L', 'D', 'K'}, key, 0};
        kept.crc = crc32(reinterpret_cast<const std::uint8_t *>(&kept), 8);
        global.makeGameSaves();
        if (std::FILE *file = std::fopen(missionKeyPath().c_str(), "wb"))
        {
            std::fwrite(&kept, sizeof(kept), 1, file);
            std::fclose(file);
        }
    }

    std::uint32_t NetGame::missionKeyRead()
    {
        if (missionKey_ != 0)
            return missionKey_;
        if (std::FILE *file = std::fopen(missionKeyPath().c_str(), "rb"))
        {
            MissionKeyFile kept{};
            if (std::fread(&kept, sizeof(kept), 1, file) == 1 && std::memcmp(kept.magic, "HLDK", 4) == 0 &&
                kept.crc == crc32(reinterpret_cast<const std::uint8_t *>(&kept), 8))
                missionKey_ = kept.key;
            std::fclose(file);
        }
        return missionKey_;
    }
} // namespace hlrt
#endif
