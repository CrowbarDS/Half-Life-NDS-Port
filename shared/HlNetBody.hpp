#pragma once

// How another player's body moves (HlNetGame.hpp has where they are): the
// clip their legs are in, which way those face, how long ago they shot, and
// how they fell. Their upper body -- how they hold what they hold, and shoot
// it -- is laid over the legs as it is drawn (HlWeaponBundle.hpp's holdClip,
// HlAnim.hpp's overlayAimPose).
//
// Nearly all of it is told by what a console says of its player anyway: where
// they look, how fast they go and which way. Only a shot and a death are said
// in so many words (NetEventType::Shot, Died).

#include <cstdint>

#include "HlActors.hpp"
#include "HlLevel.hpp"
#include "HlMovers.hpp"
#include "HlNet.hpp"
#include "HlPlayerMove.hpp"

namespace hldata
{
    inline constexpr std::uint8_t kPoseIdle = 1;
    inline constexpr std::uint8_t kPoseWalk = 2;
    inline constexpr std::uint8_t kPoseRun = 3;
    inline constexpr std::uint8_t kPoseCrouch = 4;
    inline constexpr std::uint8_t kPoseCrawl = 5;
    // (From here on the whole body's: nothing is laid over it, but a shot.)
    inline constexpr std::uint8_t kPoseJump = 6;
    inline constexpr std::uint8_t kPoseDead = 7;
    inline constexpr std::uint8_t kPoseLongJump = 8;
    inline constexpr std::uint8_t kPoseSwim = 9;
    inline constexpr std::uint8_t kPoseTread = 10;

    inline constexpr std::uint16_t kNetNoShot = 0xFFFF;
    struct NetBody
    {
        std::uint32_t stride = 0;          ///< the legs' frames (Q16) to a unit gone; 0: at their clip's own pace
        std::uint16_t feet = 0;            ///< which way the legs face
        std::uint16_t shotMs = kNetNoShot; ///< since they last shot
        std::uint8_t shotWith = 0;         ///< ... and what with (kWeapon*)
        std::uint8_t death = 0;            ///< how they died (kDeath*), once told; 0: not
        std::uint8_t lies = 0;             ///< ... and how they are seen to
    };

    inline constexpr std::uint8_t kDeathSimple = 1;
    inline constexpr std::uint8_t kDeathBackwards = 2;
    inline constexpr std::uint8_t kDeathForwards = 3;
    inline constexpr std::uint8_t kDeathHead = 4;
    inline constexpr std::uint8_t kDeathStomach = 5;
    inline constexpr int kDeathCount = 5;

    /// How a player looking along `yaw` falls, by where the blow landed
    /// (`group`: its hit group, 0 none) and where it came from: away from
    /// it, if it came from within some 70 degrees of ahead or of behind.
    HL_COLD_FAMILY [[gnu::noinline]] inline std::uint8_t netDeathOf(const PlayerState &player, std::uint16_t yaw, int group)
    {
        if (group == 1)
            return kDeathHead;
        if (group == 3)
            return kDeathStomach;
        if (!player.hurtKnown)
            return kDeathSimple;
        const std::uint16_t way = fxVecToYawTurns(player.hurtFrom[1] - player.origin[1], player.hurtFrom[0] - player.origin[0]);
        const int off = static_cast<std::int16_t>(way - yaw);
        const int away = off < 0 ? -off : off;
        constexpr int kSide = 13205; // (72.5 degrees: a cosine of 0.3)
        return away < kSide ? kDeathBackwards : away > 32768 - kSide ? kDeathForwards : kDeathSimple;
    }

    /// They shot `weapon`, just now.
    inline void netBodyShot(NetBody &body, std::uint8_t weapon)
    {
        body.shotMs = 0;
        body.shotWith = weapon;
    }

    /// Whether what they hold is seen in the way they hold it: not where the
    /// whole body does something else.
    inline bool netHolds(std::uint8_t pose) { return pose < kPoseJump; }

    /// `ms` more of it, for `actor`, already where they are: `pose` is what
    /// they were doing (kPose*; 0: they were not there), and is brought up to
    /// what they do now.
    HL_COLD_FAMILY [[gnu::noinline]] inline void netBodyStep(const ActorWorld &a, const MoveWorld *world, ActorState &actor,
                                                             NetBody &body, std::uint8_t &pose, const NetPlayer &heard,
                                                             int ms)
    {
        const bool alive = (heard.flags & kNetAlive) != 0;
        const bool crouched = (heard.flags & kNetCrouched) != 0;
        const bool aloft = (heard.flags & kNetOnGround) == 0;
        // (Eight units a second each, as they are told; their length to
        // within a fourteenth.)
        const int across[2] = {heard.velocity[0] < 0 ? -heard.velocity[0] : heard.velocity[0],
                               heard.velocity[1] < 0 ? -heard.velocity[1] : heard.velocity[1]};
        const int speed = across[0] > across[1] ? across[0] + across[1] * 3 / 8 : across[1] + across[0] * 3 / 8;
        const int up = heard.velocity[2];

        // ---- what they are doing. Off the ground they jump if they go up
        // faster than a ladder is climbed, and till they are down again or
        // the clip is over; who only steps off something walks on.
        const bool leapt = pose == kPoseJump || pose == kPoseLongJump;
        std::uint8_t now = crouched ? (speed > 2 ? kPoseCrawl : kPoseCrouch)
                           : speed > 22 ? kPoseRun
                           : speed > 2  ? kPoseWalk
                                        : kPoseIdle;
        if (!alive)
            now = kPoseDead;
        else if (aloft && world != nullptr && isLiquid(pointContents(*world, actor.pos)))
            now = speed > 2 ? kPoseSwim : kPoseTread;
        else if (aloft && (up > 25 || up < -25 || (leapt && !actor.finished)))
            now = leapt ? pose : speed > 58 ? kPoseLongJump : kPoseJump;
        static constexpr std::uint32_t kClips[] = {
            0,
            nameHash("look_idle"), nameHash("walk"),       nameHash("run"),       nameHash("crouch_idle"), nameHash("crawl"),
            nameHash("jump"),      nameHash("die_simple"), nameHash("long_jump"), nameHash("swim"),        nameHash("treadwater"),
        };
        static constexpr std::uint32_t kDeaths[kDeathCount] = {nameHash("die_simple"), nameHash("die_backwards"),
                                                               nameHash("die_forwards"), nameHash("headshot"),
                                                               nameHash("gutshot")};
        const ModelView *model = actorModel(a, actor);
        // (A DS's model has neither the water's nor the long jump's.)
        if (now >= kPoseLongJump && now != pose && (model == nullptr || model->findClip(kClips[now]) < 0))
            now = kPoseJump;
        const bool fresh = pose == 0;
        if (now != pose || (now == kPoseDead && body.death != 0 && body.death != body.lies))
        {
            const bool strides = (pose == kPoseWalk || pose == kPoseRun) && (now == kPoseWalk || now == kPoseRun);
            const std::uint32_t frame = actor.frame;
            const bool once = now >= kPoseJump && now <= kPoseLongJump;
            if (now == kPoseDead)
            {
                // (How, as they tell it: that may come after they are seen dead.)
                if (pose != kPoseDead)
                    actor.yaw = heard.yaw;
                body.lies = body.death != 0 ? body.death : kDeathSimple;
                if (!actorPlay(a, actor, kDeaths[body.lies - 1], true))
                    actorPlay(a, actor, kClips[kPoseDead], true);
            }
            else
            {
                actorPlay(a, actor, kClips[now], once);
                if (pose == kPoseDead)
                    body.death = body.lies = 0;
            }
            // Legs that go somewhere go as fast as they do: the clip says how
            // far a round of it takes them.
            body.stride = 0;
            if (model != nullptr && actor.clip >= 0 && (now == kPoseWalk || now == kPoseRun || now == kPoseCrawl))
            {
                const ModelClip &clip = model->clips[actor.clip];
                const int travel = fxToInt(clip.travel[0]);
                if (travel > 0 && clip.frameCount > 1)
                    body.stride = ((clip.frameCount - 1u) << 16) / static_cast<std::uint32_t>(travel);
                // (From a walk to a run on the same foot.)
                if (strides)
                    actor.frame = frame;
            }
            actor.frozen = body.stride != 0;
            pose = now;
        }
        if (!alive)
        {
            actor.aimYaw = 0;
            body.shotMs = kNetNoShot;
            return;
        }

        // ---- which way the legs face: the way they go -- backwards, if that
        // is mostly behind them -- while the rest looks where it did
        // (`aimYaw`: how far the spine turns back, actorControls). Standing,
        // the feet follow a turn a little late.
        const bool walks = now == kPoseWalk || now == kPoseRun || now == kPoseCrawl;
        constexpr int kMost = 65536 / 3; // (a third of a circle: the spine's four joints, 30 degrees each)
        int wanted = 0;
        bool back = false;
        if (walks)
        {
            wanted = static_cast<std::int16_t>(heard.yaw - fxVecToYawTurns(heard.velocity[1], heard.velocity[0]));
            back = wanted > kMost || wanted < -kMost;
            if (back)
                wanted += wanted > 0 ? -32768 : 32768;
        }
        int twist = fresh ? wanted : static_cast<std::int16_t>(heard.yaw - body.feet);
        const int share = ms * (netHolds(now) && !walks ? 16 : 48);
        twist += ((wanted - twist) * (share > 4096 ? 4096 : share)) >> 12;
        twist = twist > kMost ? kMost : twist < -kMost ? -kMost : twist;
        body.feet = static_cast<std::uint16_t>(heard.yaw - twist);
        actor.yaw = body.feet;
        actor.aimYaw = twist;
        if (body.stride != 0 && model != nullptr && actor.clip >= 0)
        {
            const std::uint32_t end = (model->clips[actor.clip].frameCount - 1u) << 8;
            // (At most 100 ms of 1,400 units a second, of a walk's 27,000: 32 bits.)
            std::uint32_t on = (static_cast<std::uint32_t>(speed * 8 * (ms > 100 ? 100 : ms)) * body.stride / 1000u) >> 8;
            on = on < end ? on : end;
            const std::uint32_t frame = actor.frame < end ? actor.frame : 0;
            actor.frame = back ? (frame >= on ? frame - on : frame + end - on) : frame + on < end ? frame + on : frame + on - end;
        }

        // ---- since their last shot. (The egon goes on as long as it is
        // fired: round its clip, five thirds of a second.)
        const bool beam = heard.weapon == kWeaponEgon && (heard.flags & kNetFiring) != 0;
        const int since = body.shotMs + ms;
        if (beam && (body.shotWith != kWeaponEgon || since >= 1666))
            netBodyShot(body, kWeaponEgon);
        else if (since >= kNetNoShot || body.shotWith != heard.weapon || (heard.weapon == kWeaponEgon && !beam))
            body.shotMs = kNetNoShot;
        else
            body.shotMs = static_cast<std::uint16_t>(since);
    }
} // namespace hldata
