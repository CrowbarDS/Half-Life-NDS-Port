// How another player's body moves (HlNetBody.hpp), and what the converter
// keeps of the player's model for it: which clip for what they do, the legs
// turned the way they go with the rest looking where it did, their steps as
// long as they go, their falls, and every weapon held its own way on a DSi
// (HlWeaponBundle.hpp).
//
// The rules are tried with no model at all; with HLDS_VALVE_DIR (a Half-Life
// valve folder), on the game's own player too.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "HlAnim.hpp"
#include "HlNetBody.hpp"
#include "HlWeaponBundle.hpp"
#include "hlds/EntityCook.hpp"
#include "hlds/MdlFile.hpp"
#include "hlds/ModelCook.hpp"

#include "TestBspBuilder.hpp"

using namespace hldata;
using namespace hldstest;

namespace
{
    /// Somebody seen: where they look and go, a frame at a time.
    struct Seen
    {
        ActorWorld world;
        ModelView model;
        ActorState actor;
        NetBody body;
        std::uint8_t pose = 0;
        NetPlayer heard;

        explicit Seen(const ModelView *of = nullptr)
        {
            if (of != nullptr)
            {
                model = *of;
                world.models = &model;
                world.modelCount = 1;
            }
            actor.active = true;
            heard.flags = kNetHere | kNetInGame | kNetAlive | kNetOnGround;
            heard.weapon = kWeaponMp5;
        }
        /// Going `forward` and `left` units a second, as they look.
        void go(int forward, int left, int up = 0)
        {
            const double angle = heard.yaw * 2 * M_PI / 65536;
            heard.velocity[0] = static_cast<std::int8_t>(std::lround((forward * std::cos(angle) - left * std::sin(angle)) / 8));
            heard.velocity[1] = static_cast<std::int8_t>(std::lround((forward * std::sin(angle) + left * std::cos(angle)) / 8));
            heard.velocity[2] = static_cast<std::int8_t>(up / 8);
        }
        void run(int ms, int step = 16)
        {
            for (int at = 0; at < ms; at += step)
                netBodyStep(world, nullptr, actor, body, pose, heard, step);
        }
        /// How far the legs are turned from where they look, degrees.
        double legs() const { return static_cast<std::int16_t>(actor.yaw - heard.yaw) * 360.0 / 65536; }
    };

    bool near(double a, double b, double within) { return std::fabs(a - b) <= within; }

    void testRules()
    {
        Seen seen;
        seen.heard.yaw = 10000;
        seen.run(16);
        check(seen.pose == kPoseIdle && seen.actor.yaw == 10000 && seen.actor.aimYaw == 0, "who stands stands as they look");

        // ---- which way the legs go
        static const struct
        {
            int forward, left;
            double legs;
        } kWays[] = {
            {300, 0, 0}, {200, 200, 45}, {0, 300, 90}, {0, -300, -90}, {-200, 200, -45}, {-200, -200, 45}, {-300, 0, 0},
        };
        for (const auto &way : kWays)
        {
            seen.go(way.forward, way.left);
            seen.run(1000);
            check(seen.pose == kPoseRun && near(seen.legs(), way.legs, 4) &&
                      static_cast<std::uint16_t>(seen.actor.yaw + seen.actor.aimYaw) == seen.heard.yaw,
                  "the legs turn the way they go, or away from it going back; the rest looks where it did");
        }
        // From one side straight to the other: through the front, never past what a spine turns.
        seen.go(0, 300);
        seen.run(1000);
        seen.go(0, -300);
        double most = 0;
        for (int n = 0; n < 60; ++n)
        {
            seen.run(16);
            most = std::max(most, std::fabs(seen.legs()));
        }
        check(near(seen.legs(), -90, 4) && most <= 121, "from one side to the other the legs come round, by the front");

        // ---- standing, the feet follow a turn a little late
        seen.go(0, 0);
        seen.run(3000);
        check(seen.pose == kPoseIdle && near(seen.legs(), 0, 2), "standing again, the legs come back under them");
        seen.heard.yaw = static_cast<std::uint16_t>(seen.heard.yaw + 16384);
        seen.run(16);
        check(seen.legs() < -70, "a turn on the spot is the upper body's first");
        seen.run(2000);
        check(near(seen.legs(), 0, 2), "... and the feet's in a moment");
        seen.heard.yaw = static_cast<std::uint16_t>(seen.heard.yaw + 32768);
        seen.run(16);
        check(std::fabs(seen.legs()) <= 121, "... at once, past what a spine turns");

        // ---- off the ground
        seen.run(3000);
        seen.heard.flags &= static_cast<std::uint8_t>(~kNetOnGround);
        seen.go(300, 0, -100);
        seen.run(32);
        check(seen.pose == kPoseRun, "who steps off something is not jumping");
        seen.go(0, 0, 200);
        seen.run(32);
        check(seen.pose == kPoseIdle, "... nor who climbs a ladder");
        seen.go(300, 0, 260);
        seen.run(32);
        check(seen.pose == kPoseJump && near(seen.legs(), 0, 4) && !netHolds(seen.pose), "a jump is the whole body's");
        seen.go(300, 0, 0);
        seen.run(100);
        check(seen.pose == kPoseJump, "... up to its top and over it");
        seen.heard.flags |= kNetOnGround;
        seen.run(32);
        check(seen.pose == kPoseRun, "... till they are down");

        // ---- shots
        check(seen.body.shotMs == kNetNoShot, "nothing shot yet");
        netBodyShot(seen.body, kWeaponMp5);
        seen.run(160);
        check(seen.body.shotMs == 160, "a shot's time runs");
        seen.heard.weapon = kWeaponCrowbar;
        seen.run(16);
        check(seen.body.shotMs == kNetNoShot, "... and is over with another weapon in hand");
        netBodyShot(seen.body, kWeaponCrowbar);
        seen.run(70000);
        check(seen.body.shotMs == kNetNoShot, "... and never comes round to another");
        seen.heard.weapon = kWeaponEgon;
        seen.heard.flags |= kNetFiring;
        seen.run(5000);
        check(seen.body.shotWith == kWeaponEgon && seen.body.shotMs < 1666, "the egon is shot for as long as it is held");
        seen.heard.flags &= static_cast<std::uint8_t>(~kNetFiring);
        seen.run(16);
        check(seen.body.shotMs == kNetNoShot, "... and no longer");

        // ---- how they fall
        PlayerState player;
        player.hurtKnown = true;
        player.hurtFrom[0] = fxFromInt(100);
        check(netDeathOf(player, 0, 0) == kDeathBackwards && netDeathOf(player, 32768, 0) == kDeathForwards &&
                  netDeathOf(player, 16384, 0) == kDeathSimple && netDeathOf(player, 49152, 2) == kDeathSimple,
              "a blow from ahead throws them back, one from behind forwards, one from a side neither");
        check(netDeathOf(player, 0, 1) == kDeathHead && netDeathOf(player, 0, 3) == kDeathStomach, "the head and the stomach have their own");
        player.hurtKnown = false;
        check(netDeathOf(player, 0, 0) == kDeathSimple, "... and a fall is only a fall");
        const std::uint16_t yaw = seen.heard.yaw;
        seen.heard.flags &= static_cast<std::uint8_t>(~kNetAlive);
        seen.run(16);
        check(seen.pose == kPoseDead && seen.body.lies == kDeathSimple && seen.actor.aimYaw == 0, "dead, before it is told how");
        seen.body.death = kDeathForwards;
        seen.heard.yaw = static_cast<std::uint16_t>(seen.heard.yaw + 5000);
        seen.run(16);
        check(seen.body.lies == kDeathForwards && seen.actor.yaw == yaw, "... and as it is told; their looking about turns no body");
        seen.heard.flags |= kNetAlive;
        seen.run(16);
        check(seen.pose != kPoseDead && seen.body.death == 0 && seen.body.lies == 0, "alive again, with the next death to come");
    }

    /// The hand of `model`, `twist` turned back at the spine and the whole
    /// turned as much the other way, holding `weapon` looking up `pitch`.
    BoneMatrix handOf(const ModelView &model, int weapon, int twist, std::int32_t pitch)
    {
        static BoneMatrix bones[kModelMaxBones], held[kModelMaxBones];
        ActorState actor;
        actor.kind = static_cast<std::uint8_t>(ActorKind::Player);
        actor.aimYaw = twist;
        std::int32_t controls[kModelControls];
        actorControls(actor, controls);
        poseModel(model, model.findClip(nameHash("run")), 0, bones, nullptr, 0);
        const int clip = holdClip(model, weapon, 0);
        overlayAimPose(model, bones, clip, clipBlend(model.clips[clip], pitch), held, 0, controls);
        return bones[model.header->handBone];
    }

    void testModel(const std::string &valve)
    {
        hlds::Entity start;
        start.pairs.emplace_back("classname", "info_player_deathmatch");
        std::vector<hlds::ModelNeed> needs;
        hlds::addMultiplayerNeeds({start}, needs);
        hlds::MdlFile mdl;
        std::string error;
        const bool opened = !needs.empty() && mdl.load(valve + "/" + needs[0].file, error);
        check(opened, "the game's player opens");
        if (!opened)
            return;
        std::vector<std::string> ds, dsi;
        hlds::modelClips(mdl, needs[0], ds, dsi);
        std::vector<std::uint8_t> bytes[2];
        ModelView views[2];
        for (int k = 0; k < 2; ++k)
        {
            hlds::CookedModel cooked;
            hlds::ModelCookReport report;
            check(hlds::cookModel(mdl, k == 0 ? ds : dsi, cooked, report, error, 128 * 128) &&
                      hlds::writeModel(cooked, bytes[k], error) && views[k].open(bytes[k].data(), bytes[k].size()),
                  "... and cooks, for a DS and for a DSi");
            check(report.missingClips.empty(), "with every clip asked for");
        }
        std::printf("test_netbody: the player is %zu bytes on a DS (%d clips), %zu on a DSi (%d)\n", bytes[0].size(),
                    views[0].header->clipCount, bytes[1].size(), views[1].header->clipCount);
        check(bytes[0].size() < 126 * 1024, "a DS's no bigger than it was, but for a swing");

        // ---- every weapon held, and shot
        for (int weapon = 1; weapon <= kWeaponHornetgun; ++weapon)
        {
            for (int how = 0; how < 4; ++how)
            {
                check(holdClip(views[1], weapon, how) == views[1].findClip(hldata::detail::kHoldHashes.of[kHoldOf[weapon]][how]) &&
                          holdClip(views[1], weapon, how) >= 0,
                      "a DSi has each weapon's own way, standing and crouched");
            }
            check(holdClip(views[0], weapon, kHoldCrouches) == views[0].findClip(hldata::detail::kHoldHashes.of[kAimOf[weapon]][0]) &&
                      holdClip(views[0], weapon, 0) >= 0,
                  "a DS has one near it");
            const bool swings = kAimOf[weapon] == 0;
            check((holdClip(views[0], weapon, kHoldShoots) >= 0) == swings, "... and the swing of what is swung");
        }

        for (const ModelView &view : views)
        {
            // ---- the spine turns back as far as the legs turn
            const BoneMatrix straight = handOf(view, kWeaponMp5, 0, 0);
            for (int twist : {-21845, -16384, -8192, 8192, 16384, 21845})
            {
                const BoneMatrix hand = handOf(view, kWeaponMp5, twist, 0);
                const double angle = -twist * 2 * M_PI / 65536; // (the legs' turn, and the whole model's)
                for (int c = 0; c < 3; ++c)
                {
                    const double x = hand.r[c] * std::cos(angle) - hand.r[3 + c] * std::sin(angle);
                    const double y = hand.r[c] * std::sin(angle) + hand.r[3 + c] * std::cos(angle);
                    check(near(x / 16384, straight.r[c] / 16384.0, 0.1) && near(y / 16384, straight.r[3 + c] / 16384.0, 0.1) &&
                              near(hand.r[6 + c] / 16384.0, straight.r[6 + c] / 16384.0, 0.1),
                          "whichever way the legs go, the gun points where it did");
                }
            }
            // ---- up is up (the hand's own x is along the gun, near enough)
            for (int weapon : {kWeaponGlock, kWeaponMp5, kWeaponRpg})
            {
                const double level = std::asin(handOf(view, weapon, 0, 0).r[6] / 16384.0);
                const double up = std::asin(handOf(view, weapon, 0, 6000).r[6] / 16384.0);
                const double down = std::asin(handOf(view, weapon, 0, -6000).r[6] / 16384.0);
                check(up > level + 0.3 && down < level - 0.3, "looking up they aim up, and looking down down");
            }

            // ---- steps as long as they go: a round of the clip its travel
            Seen seen(&view);
            seen.go(240, 0);
            seen.run(16);
            const ModelClip &clip = view.clips[seen.actor.clip];
            check(clip.name == nameHash("run") && seen.actor.frozen, "they run, their legs by how far they go");
            const double each = 240 * 0.016 * (clip.frameCount - 1) * 256 / (clip.travel[0] / static_cast<double>(kFxOne));
            std::uint32_t was = seen.actor.frame;
            seen.run(16);
            check(near(static_cast<double>(seen.actor.frame) - was, each, 3), "... so many frames of it");
            seen.go(-240, 0);
            seen.run(16);
            was = seen.actor.frame;
            seen.run(16);
            const double end = (clip.frameCount - 1) * 256.0;
            check(near(std::fmod(was + end - seen.actor.frame, end), each, 3), "... and as many back, going back");
            was = seen.actor.frame;
            seen.go(120, 0);
            seen.run(16);
            check(view.clips[seen.actor.clip].name == nameHash("walk") && seen.actor.frame > 0, "a walk goes on from the run's step");
            seen.go(0, 0);
            seen.run(16);
            check(view.clips[seen.actor.clip].name == nameHash("look_idle") && !seen.actor.frozen, "standing, at the clip's own pace");
            seen.heard.flags &= static_cast<std::uint8_t>(~(kNetAlive | kNetOnGround));
            for (std::uint8_t death = 1; death <= kDeathCount; ++death)
            {
                static const char *const kNames[] = {"die_simple", "die_backwards", "die_forwards", "headshot", "gutshot"};
                seen.body.death = death;
                seen.run(16);
                check(view.clips[seen.actor.clip].name == nameHash(kNames[death - 1]) && seen.actor.once, "each fall has its clip");
            }
        }
        check(views[0].findClip(nameHash("swim")) < 0 && views[1].findClip(nameHash("swim")) >= 0, "only a DSi's swims");
    }
} // namespace

int main()
{
    testRules();
    if (const char *valve = std::getenv("HLDS_VALVE_DIR"))
        testModel(valve);
    else
        std::printf("test_netbody: HLDS_VALVE_DIR is not set: the player's model not tried\n");
    if (g_failures == 0)
        std::printf("test_netbody: ok\n");
    return g_failures == 0 ? 0 : 1;
}
