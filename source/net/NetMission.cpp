// A mission of Decay's come back to (shared/HlMission.hpp): NetGame's part of
// it. The host keeps the second player's place and stands still, knows who
// comes by the secret it gave them, sends the mission as it stands and has
// it compared; the partner keeps the secret on its card, and lays what it is
// sent. (docs/TECHNICAL.md, "Two players in a mission".)

#include "HlGameBuild.hpp"

#if HLDS_WITH(DECAY)
#include "net/NetGame.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <nds.h>

#include <malloc.h>
#include <sys/stat.h>

#include "Global.hpp"
#include "HlMission.hpp"
#include "data/LevelFile.hpp"
#include "game/Game.hpp"
#include "game/Player.hpp"
#include "game/SaveGame.hpp"
#include "net/NetLink.hpp"
#include "render/Camera.hpp"

using namespace hldata;

namespace hlrt
{
    void NetGame::heldTick(int ms) { tick(camera.yaw, camera.pitch, 0, game.lamp.on, ms); }

    void NetGame::missionDrop()
    {
        std::free(missionData_);
        missionData_ = nullptr;
        missionBytes_ = 0;
    }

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
        MissionHead head = coopPartnerKept(*coop_);
        head.secret = missionSecret_;
        head.level = level.view.header->crc32;
        head.digest = game.stateDigest();
        const std::vector<std::uint8_t> save = SaveGame::bytesOf(game.snapshot(*map));
        missionSeal(head, save);
        missionData_ = static_cast<std::uint8_t *>(std::malloc(sizeof(head) + save.size()));
        if (missionData_ == nullptr)
            return false;
        std::memcpy(missionData_, &head, sizeof(head));
        std::memcpy(missionData_ + sizeof(head), save.data(), save.size());
        missionBytes_ = static_cast<std::uint32_t>(sizeof(head) + save.size());
        missionSerial_ = static_cast<std::int16_t>(missionSerial_ >= 0x7FFF ? 1 : missionSerial_ + 1);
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
        if (key != missionSecret_ || (!online() && (console == 0 || console != awayConsole_[c])))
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

    /// The partner: the mission has come (`data`: this one's to let go).
    void NetGame::missionCame(std::uint8_t *data, std::uint32_t bytes)
    {
        MissionHead head;
        if (!missionWait_ || !missionRead(data, bytes, head))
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
        game.lamp = LampState();
        missionEquip_ = !missionPlace(head, player.state, game.lamp.on, game.lamp.charge);
        camera.yaw = head.yaw;
        camera.pitch = head.pitch;
        camera.clampPitch();
        // (Seen from there at once: it stands still a while yet, and nothing
        // else places the eye until it goes on.)
        for (int k = 0; k < 3; ++k)
            camera.pos[k] = player.state.origin[k];
        camera.pos[2] += player.state.viewHeight;
        camera.kickPitch = camera.kickYaw = camera.roll = 0;
        camera.update();
        game.takenUp();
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
        mkdir(global.gameSavesDir().c_str(), 0777);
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
