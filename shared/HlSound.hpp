#pragma once

// Sound: the file a cooked sound is in, the sounds every map has, and how
// the game says "this was heard, here".
//
// A cooked sound (.hsn, under snd/ on the card) is IMA-ADPCM exactly as the
// DS's sound hardware plays it: a four-byte header (the first sample and the
// step it starts at) and then four bits a sample. The hardware loops it too,
// from a point given in words (four bytes, eight samples).
//
// The game's shared code does not play anything. Where something happens
// that is heard -- a door starts, a shot is fired, a headcrab lands -- it
// puts a SoundEvent on a queue; the console empties the queue each frame
// into its sixteen channels, and the host tests read it to see that what
// should have been heard was.
//
// std-only: shared with the converter and the tests.

#include "HlGameBuild.hpp"
#include <cstdint>
#include <cstring>

#include "HlLevel.hpp"

namespace hldata
{
    inline constexpr char kSoundMagic[4] = {'H', 'L', 'S', 'N'};
    inline constexpr std::uint16_t kSoundVersion = 1;
    inline constexpr std::uint32_t kSoundNoLoop = 0xFFFFFFFFu;
    /// What sounds are cooked at, unless a map is short of room for them.
    inline constexpr int kSoundRate = 11025;

    struct SoundHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t rate;        ///< samples a second
        std::uint32_t dataBytes;   ///< the ADPCM, its four-byte header included; a multiple of 4
        std::uint32_t loopWord;    ///< where it loops from, in words of the data; kSoundNoLoop
        std::uint32_t samples;     ///< how long it is
        std::uint32_t sourceHash;  ///< of what it was made from, and how
    };
    static_assert(sizeof(SoundHeader) == 24);

    inline bool soundHeaderValid(const SoundHeader &h, std::uint32_t fileSize)
    {
        return std::memcmp(h.magic, kSoundMagic, 4) == 0 && h.version == kSoundVersion &&
               h.rate >= 4000 && h.rate <= 32768 && h.dataBytes >= 8 && (h.dataBytes & 3) == 0 &&
               h.dataBytes == fileSize - sizeof(SoundHeader) &&
               (h.loopWord == kSoundNoLoop || (h.loopWord >= 1 && h.loopWord < h.dataBytes / 4)) &&
               h.samples <= (h.dataBytes - 4) * 2;
    }

    // Music (.hsd, under music/ on the card, read off it as it plays): two
    // channels of ADPCM at half the DSi's high rate, as the ARM7 unpacks it
    // (HlStereoMusic.hpp), on a DS and a DSi alike. Blocks of
    // kMusicBlockWords words, each after four words that are both decoders'
    // states at its start (left sample, left step, right sample, right step)
    // -- so that a track can be taken up at any block.
    inline constexpr char kStereoMagic[4] = {'H', 'L', 'S', 'D'};
    inline constexpr int kStereoRate = 23802;      ///< 47,605 / 2
    inline constexpr int kMusicBlockWords = 1024;  ///< 2048 pairs: 86 ms
    struct StereoHeader
    {
        char magic[4];
        std::uint16_t version; ///< kSoundVersion
        std::uint16_t rate;
        std::uint32_t blocks;
        std::uint32_t pairs;   ///< samples a channel, in all
    };
    static_assert(sizeof(StereoHeader) == 16);

    /// The file a track of the game's music is in, under music/.
    inline void musicFileName(int track, char *out, std::size_t size)
    {
        // Two digits: tracks are numbered 2 to 28.
        const char name[] = {'t', 'r', 'a', 'c', 'k', static_cast<char>('0' + (track / 10) % 10),
                             static_cast<char>('0' + track % 10), '.', 'h', 's', 'd', '\0'};
        std::size_t i = 0;
        for (; i + 1 < size && name[i] != '\0'; ++i)
            out[i] = name[i];
        out[i] = '\0';
    }

    /// The sounds every map's Sounds section begins with, in this order (a
    /// map that has no use for one leaves its name empty).
    enum class CommonSound : std::uint16_t
    {
        Step1,
        Step2,
        Step3,
        Step4,
        Pain,
        CrowbarMiss,
        CrowbarHit,
        CrowbarFlesh,
        Pistol,
        Shotgun,
        Reload,
        ShotgunReload,
        Click,
        GunPickup,
        AmmoPickup,
        MedKit,
        Charge,
        GrenadeBounce,
        Explode,
        HeadcrabAlert,
        HeadcrabAttack,
        HeadcrabPain,
        HeadcrabDie,
        HeadcrabBite,
        ZombieAlert,
        ZombieAttack,
        ZombiePain,
        ClawStrike,
        ClawMiss,
        BarnacleAlert,
        BarnacleChew,
        BarnacleDie,
        SlaveAlert,
        SlaveZap,
        SlavePain,
        SlaveDie,
        SquidAlert,
        SquidSpit,
        SquidBite,
        SquidPain,
        SquidDie,
        SpitHit,
        HoundAlert,
        HoundAttack,
        HoundBlast,
        HoundPain,
        HoundDie,
        TurretAlert,
        TurretDeploy,
        TurretPing,
        SentryFire,   ///< a miniturret's and a sentry's shot
        TurretDie,
        TurretFire,   ///< the big turret's, and its barrels getting going and stopping
        TurretSpinUp,
        TurretSpinDown,
        BodySplat, ///< something coming apart
        Mp5Fire,   ///< the player's MP5, and its launcher
        Launcher,
        PythonFire, ///< the .357, and its reload
        PythonReload,
        MineActivate, ///< a tripmine's beam coming on
        GruntFire1,   ///< a soldier's gun, his reload, and what he says of being hurt and killed
        GruntFire2,
        GruntReload,
        GruntPain1,
        GruntPain2,
        GruntDie1,
        GruntDie2,
        Ricochet1, ///< a shot glancing off a wall (and Ricochet3..5)
        Ricochet2,
        FallPain,  ///< landing too hard
        Shell,     ///< a spent casing on the floor
        BulletFlesh, ///< a round going into something that bleeds
        Ladder1,   ///< the player's hands and feet on a ladder's rungs
        Ladder2,
        Ladder3,
        Ladder4,
        Wade1,     ///< ... through water up to the waist or over it, and going in and out of it
        Wade2,
        Wade3,
        Wade4,
        Slosh1,    ///< ... through water that is only round the feet
        Slosh2,
        Slosh3,
        Slosh4,
        JumpLand,  ///< coming down hard, but not hard enough to be hurt
        ScientistPain, ///< what a scientist and a guard say of being hurt and killed
        ScientistDie,
        GuardPain,
        GuardDie,
        Metal1,    ///< the player's step on metal, dirt, a vent, a grate, tiles (HlMaterial.hpp)
        Metal2,
        Metal3,
        Metal4,
        Dirt1,
        Dirt2,
        Dirt3,
        Dirt4,
        Duct1,
        Duct2,
        Duct3,
        Duct4,
        Grate1,
        Grate2,
        Grate3,
        Grate4,
        Tile1,
        Tile2,
        Tile3,
        Tile4,
        NpcStep1,  ///< somebody else's footsteps (their models say when: HlModel.hpp)
        NpcStep2,
        NpcStep3,
        NpcStep4,
        CrowbarHit2,   ///< the crowbar's other clang, and its other two thuds
        CrowbarFlesh2,
        CrowbarFlesh3,
        WoodHit1,      ///< what wood, and glass, sound like struck
        WoodHit2,
        WoodHit3,
        GlassHit1,
        GlassHit2,
        GlassHit3,
        // The guns' other sounds, as the game has them (where a map has the
        // gun to be held): the shotgun's both barrels, its pump and its
        // other shell going in; the MP5's other shot and other launch; the
        // .357's other shot; a grenade's other two knocks.
        ShotgunDouble,
        ShotgunPump,
        ShotgunReload3,
        Mp5Fire1,
        Launcher2,
        PythonFire2,
        GrenadeBounce2,
        GrenadeBounce3,
        PushBox1, ///< a box pushed along a floor (where a map has one to push)
        PushBox2,
        PushBox3,
        // The weapons that came after the first six (where a map has them):
        // a map converted before these were has none of them (and its
        // sounds after PushBox3 are its own: kCommonSoundsBefore30).
        XbowFire,     ///< the crossbow, its bolt into a wall and into flesh, its reload
        XbowHit,
        XbowHitBody,
        XbowReload,
        MineDeploy,   ///< a tripmine put on a wall, and charging
        MineCharge,
        SatchelBounce, ///< a satchel charge knocking along the floor
        SnarkDeploy,  ///< a snark let go, hunting, and bursting
        SnarkHunt1,
        SnarkHunt2,
        SnarkHunt3,
        SnarkBlast,
        // ... and the last four (from level version 31: kCommonSoundsBefore31).
        RocketFire,   ///< the RPG, and its rocket's flight
        RocketFly,
        GaussFire,    ///< the gauss: a shot, its charging hum, the sparks of a discharge
        GaussCharge,
        Electro4,
        Electro5,
        Electro6,
        EgonWindup,   ///< the egon: starting, running, stopping
        EgonRun,
        EgonOff,
        HornetFire1,  ///< the hornetgun, and its hornets buzzing and stinging
        HornetFire2,
        HornetFire3,
        HornetBuzz1,
        HornetBuzz2,
        HornetBuzz3,
        HornetHit1,
        HornetHit2,
        HornetHit3,
        // ... and the rest of what the people cry out, and a guard's pistol
        // (from level version 32: kCommonSoundsBefore32).
        ScientistPain2,
        ScientistPain3,
        ScientistPain4,
        ScientistPain5,
        GuardPain2,
        GuardPain3,
        GuardDie2,
        GuardDie3,
        GuardShot,
        // ... and round 3's monsters (from level version 33:
        // kCommonSoundsBefore33). (The alien grunt's gun is the hornetgun's,
        // above; the snark's are the snark's.)
        RoachWalk,
        RoachSmash,
        RoachDie,
        LeechBite,
        LeechAlert,
        AgruntIdle1,
        AgruntIdle2,
        AgruntAlert1,
        AgruntAlert2,
        AgruntAttack,
        AgruntPain1,
        AgruntPain2,
        AgruntDie1,
        AgruntDie2,
        ControllerIdle,
        ControllerAlert,
        ControllerAttack,
        ControllerPain1,
        ControllerPain2,
        ControllerDie,
        // ... and round 4's (from level version 34: kCommonSoundsBefore34),
        // each kind's together.
        OspreyRotor,
        MortarHit,
        GargIdle,
        GargAlert,
        GargPain,
        GargAttack,
        GargStep,
        GargBreathe,
        GargStomp,
        GargFlameRun,
        GargFlameOff,
        IckyIdle,
        IckyAlert,
        IckyAttack,
        IckyBite,
        IckyPain,
        IckyDie,
        AssassinShot1,
        AssassinShot2,
        // ... and round 5's (from level version 35: kCommonSoundsBefore35).
        TentacleAlert,
        TentacleSing,
        TentacleStrike,
        TentacleRoar,
        TentacleSearch,
        TentacleMove,
        Flies,
        Squirm,
        ApacheRotor,
        MommaAlert,
        MommaPain,
        MommaAttack,
        MommaBirth,
        MommaSack,
        MommaDie,
        MommaStep,
        BeamStart,
        NihilAttack,
        NihilBall,
        NihilRecharge,
        NihilLaugh,
        NihilPain,
        NihilDie,
        BoidIdle,
        BoidAlert,
        // ... and a shotgun shell's ring (from version 37: kCommonSoundsBefore37).
        ShotShell,
        // ... and a body falling to the floor (from version 43: kCommonSoundsBefore43).
        BodyDrop3,
        BodyDrop4,
        // ... and swimming, a track train setting off, and what a grenade's
        // blast throws up (from version 54: kCommonSoundsBefore54).
        Swim1,
        Swim2,
        Swim3,
        Swim4,
        TrainStart,
        Debris1,
        Debris2,
        Debris3,
        // ... and an air tank giving its air (from version 55: kCommonSoundsBefore55).
        AirTank,
        // ... and the rest of a round's glancing whines, its other sound in
        // what bleeds, and a computer's sparks (from version 73:
        // kCommonSoundsBefore73).
        Ricochet3,
        Ricochet4,
        Ricochet5,
        BulletFlesh2,
        Spark5,
        Spark6,
        // ... and what breaks, by what it is made of: metal and flesh and
        // concrete struck (glass and wood struck are WoodHit, GlassHit), and
        // each one breaking, two ways (a ceiling tile one) (from version 74:
        // kCommonSoundsBefore74).
        DebrisMetal1,
        DebrisMetal3,
        DebrisFlesh1,
        DebrisFlesh2,
        DebrisFlesh3,
        DebrisFlesh5,
        DebrisFlesh6,
        DebrisFlesh7,
        DebrisConcrete1,
        DebrisConcrete2,
        DebrisConcrete3,
        BustGlass1,
        BustGlass2,
        BustCrate1,
        BustCrate2,
        BustMetal1,
        BustMetal2,
        BustFlesh1,
        BustFlesh2,
        BustConcrete1,
        BustConcrete2,
        BustCeiling,
        // ... and Otis's Desert Eagle (from version 85: kCommonSoundsBefore85).
        EagleShot,
        // ... and the soldiers of the player's side, Opposing Force's (from
        // version 87: kCommonSoundsBefore87): hurt, killed; their SAW.
        AllyPain1,
        AllyPain2,
        AllyPain3,
        AllyPain4,
        AllyPain5,
        AllyPain6,
        AllyDie1,
        AllyDie2,
        AllyDie3,
        AllyDie4,
        AllyDie5,
        AllyDie6,
        SawFire1,
        SawFire2,
        SawFire3,
        SawReload,
        // ... and their medic (from version 88: kCommonSoundsBefore88): his
        // Desert Eagle's reload, his needle, his "medical", and a soldier's
        // call for him.
        EagleReload,
        MedicShot,
        MedicComing,
        MedicCall,
        // ... and Opposing Force's pipe wrench (from version 89:
        // kCommonSoundsBefore89): its swings at the air, its ring off a
        // wall, its blows to flesh, and its big swing's.
        WrenchMiss1,
        WrenchMiss2,
        WrenchHit1,
        WrenchHit2,
        WrenchFlesh1,
        WrenchFlesh2,
        WrenchFlesh3,
        WrenchBigMiss,
        WrenchBigFlesh1,
        WrenchBigFlesh2,
        // ... and its knife (from version 90: kCommonSoundsBefore90): its
        // three swings, its blows to flesh and off a wall.
        KnifeSwing1,
        KnifeSwing2,
        KnifeSwing3,
        KnifeFlesh1,
        KnifeFlesh2,
        KnifeWall1,
        KnifeWall2,
        // ... and the Desert Eagle's laser sight, on and off (from version
        // 91: kCommonSoundsBefore91).
        EagleSight,
        EagleSight2,
        // ... and a shock roach's bolt landing (from version 93:
        // kCommonSoundsBefore93).
        ShockImpact,
        // ... and the shock trooper's: his shot, his pain, and his spore
        // bouncing and bursting (from version 94: kCommonSoundsBefore94).
        ShockFire,
        TrooperPain1,
        TrooperPain2,
        TrooperPain3,
        TrooperPain4,
        TrooperPain5,
        SporeBounce,
        SporeImpact,
        // ... and the bite of his roach (from version 95:
        // kCommonSoundsBefore95).
        RoachBite,
        // ... and the shock rifle's charge coming back, and all of it let go
        // under water (from version 96: kCommonSoundsBefore96).
        ShockRecharge,
        ShockDischarge,
        // ... and a sniper rifle's shot (a male assassin's: from version 97,
        // kCommonSoundsBefore97).
        SniperFire,
        // ... and a pit drone's alerts and pains (from version 98:
        // kCommonSoundsBefore98).
        DroneAlert1,
        DroneAlert2,
        DroneAlert3,
        DronePain1,
        DronePain2,
        DronePain3,
        DronePain4,
        // ... and a gonome's idles and pains (from version 99:
        // kCommonSoundsBefore99).
        GonomeIdle1,
        GonomeIdle2,
        GonomeIdle3,
        GonomePain1,
        GonomePain2,
        GonomePain3,
        GonomePain4,
        // ... and the displacer's ball: where it lands, its going off, and
        // the player taken away by it (from version 100:
        // kCommonSoundsBefore100).
        DisplacerImpact,
        DisplacerTeleport,
        DisplacerSelf,
        // ... and the displacer's: wound up for the ball, or to take the
        // player away; its shot; and its refusal (from version 101:
        // kCommonSoundsBefore101).
        DisplacerSpin,
        DisplacerSpin2,
        DisplacerFire,
        DisplacerDeny,
        // The spore launcher's: its rocket, its grenade, a spore loaded,
        // and the pet in its fidget (from version 103:
        // kCommonSoundsBefore103).
        SporeFire,
        SporeAltFire,
        SporeReload,
        SporePet,
        // A spore plant's, taken (from version 104: kCommonSoundsBefore104).
        SporeAmmo,
        // A voltigore's alerts and pains, and its bolt charging (from
        // version 105: kCommonSoundsBefore105).
        VoltigoreAlert1,
        VoltigoreAlert2,
        VoltigoreAlert3,
        VoltigorePain1,
        VoltigorePain2,
        VoltigorePain3,
        VoltigorePain4,
        VoltigoreCharge,
        // The barnacle grapple's: shot out, stuck, pulling, let go, and its
        // cough; and a barnacle's other two chews, the grapple's bite
        // (from version 106: kCommonSoundsBefore106).
        GrappleFire,
        GrappleImpact,
        GrapplePull,
        GrappleRelease,
        GrappleCough,
        BarnacleChew2,
        BarnacleChew3,
        // The pit worm's: its cries, its swipes and their landing, its
        // eye's beam (from version 107: kCommonSoundsBefore107).
        PitWormAlert,
        PitWormEyeblast,
        PitWormSwipe1,
        PitWormSwipe2,
        PitWormSwipe3,
        PitWormFlinch1,
        PitWormFlinch2,
        PitWormDeath,
        ClawStrike2,
        ClawStrike3,
        TentacleStrike2,
        BeamStart3,
        BeamStart8,
        // The M249 closed on its belt (from version 108:
        // kCommonSoundsBefore108).
        SawReload2,
        // The sniper rifle's bolt, its two reloads and its sight (from
        // version 109: kCommonSoundsBefore109).
        SniperBolt1,
        SniperBolt2,
        SniperReload1,
        SniperReload2,
        SniperZoom,
        // A baby voltigore's call as it strikes and its grunts as it runs
        // (from version 110: kCommonSoundsBefore110).
        VoltigoreAttack1,
        VoltigoreAttack2,
        VoltigoreRun1,
        VoltigoreRun2,
        // A rope taken hold of, and its creaks as it swings (from version
        // 115: kCommonSoundsBefore115).
        RopeGrab,
        RopeCreak1,
        RopeCreak2,
        RopeCreak3,
        // The gene worm's idle cries (from version 122:
        // kCommonSoundsBefore122).
        GeneWormIdle1,
        GeneWormIdle2,
        GeneWormIdle3,
        GeneWormIdle4,
        // Opposing Force's nuclear bomb: its timer's ticking (round and
        // round), its button turned off and on (from version 123:
        // kCommonSoundsBefore123).
        NukeTicking,
        NukeOff,
        NukeOn,
        // They Hunger's zombies' other voices (the map's "message", which
        // names the folder in place of "zombie"): each one's alert, attack
        // and pain, as a zombie's -- the cop's, the woman's, the new one's
        // and the nurse's (from version 127: kCommonSoundsBefore127).
        ZombieCopAlert,
        ZombieCopAttack,
        ZombieCopPain,
        ZombieWomanAlert,
        ZombieWomanAttack,
        ZombieWomanPain,
        ZombieNewAlert,
        ZombieNewAttack,
        ZombieNewPain,
        ZombieNurseAlert,
        ZombieNurseAttack,
        ZombieNursePain,
        // They Hunger's guns: the AP9's shot and the Taurus's (from version
        // 132: kCommonSoundsBefore132).
        Ap9Fire,
        TaurusFire,
        // ... and their rifles' (from version 133: kCommonSoundsBefore133).
        ThSniperFire,
        // ... and their chaingun's: spun up, a burst, spun down (from
        // version 134: kCommonSoundsBefore134).
        ChaingunSpinUp,
        ChaingunFire,
        ChaingunSpinDown,
        // ... and their medkit's, with no charge left (Half-Life's health
        // charger's; from version 135: kCommonSoundsBefore135).
        MedkitDeny,
        // ... and their flamethrower's (from version 136:
        // kCommonSoundsBefore136).
        FlameFire,
        // ... and its skeletons' (the alien slave's place): a round in one,
        // one of two, and a blow of the crowbar, the shovel or the spanner,
        // one of three (from version 137: kCommonSoundsBefore137).
        KellyBullet1,
        KellyBullet2,
        KellyHit1,
        KellyHit2,
        KellyHit3,
        // ... and its headcrabs in other shapes: the chicken's, two of
        // each, and the hand's leap and bite, which the chicken's are too
        // (from version 138: kCommonSoundsBefore138).
        ChickenIdle1,
        ChickenIdle2,
        ChickenAlert1,
        ChickenAlert2,
        ChickenPain1,
        ChickenPain2,
        ChickenAttack1,
        ChickenAttack2,
        ChickenDie1,
        ChickenDie2,
        HandAttack,
        HandBite,
        // ... and its zombie bull's: its whip as it bites, its gore as it
        // throws, three each; its idles, alerts (four), pains and deaths
        // (from version 139: kCommonSoundsBefore139).
        BullWhip1,
        BullWhip2,
        BullWhip3,
        BullGore1,
        BullGore2,
        BullGore3,
        BullIdle1,
        BullIdle2,
        BullIdle3,
        BullAlert1,
        BullAlert2,
        BullAlert3,
        BullAlert4,
        BullPain1,
        BullPain2,
        BullPain3,
        BullDie1,
        BullDie2,
        BullDie3,
        // ... and its baby kelly's: its alert, pain and death, as the alien
        // slave's are one each (from version 140: kCommonSoundsBefore140).
        BabyKellyAlert,
        BabyKellyPain,
        BabyKellyDie,
        // ... and its houndeye's bite (all its houndeyes are of those that
        // bite and do not blast, map flag 256).
        HoundBite1,
        HoundBite2,
        HoundBite3,
        // ... and its Cyber Franklin's voice (from version 141:
        // kCommonSoundsBefore141).
        FranklinAlert,
        FranklinAttack,
        FranklinPain1,
        FranklinPain2,
        FranklinDie1,
        FranklinDie2,
        FranklinDie3,
        // Otis's own shot, not the player's Eagle's (from version 145:
        // kCommonSoundsBefore145).
        OtisShot,
        // Capture the Flag's (from version 149: kCommonSoundsBefore149): a
        // flag taken by Black Mesa and by Opposing Force, and a capture by
        // each, heard everywhere; the regeneration's and the portable HEV's
        // charging, going round; the backpack's round, the jump pack's leap.
        CtfFlagTakenBm,
        CtfFlagTakenOf,
        CtfCaptureBm,
        CtfCaptureOf,
        CtfHealthCharge,
        CtfArmorCharge,
        CtfBackpack,
        CtfBigJump,
        Count,
        /// What an alien slave the player is charges with: Decay's, in the
        /// place of one its displacer has no use for (commonSoundPath).
        VortiCharge = DisplacerSpin2,
    };
    /// How many of these a map of level version 29 or before has.
    inline constexpr std::uint16_t kCommonSoundsBefore30 = static_cast<std::uint16_t>(CommonSound::XbowFire);

    /// Each gun's own sounds, by the model it is held as: the converter keeps
    /// them for a map where the gun can be held (EntityCook), and leaves them
    /// out of what a console sent the map is given where it cannot (Pack).
    /// `item` (and `other`, its ammunition): what lying about on a map gives
    /// one of the guns that came after the first six; None for those six,
    /// which a map has to be held or not.
    struct GunSounds
    {
        const char *viewModel;
        ItemKind item;
        ItemKind other;
        CommonSound first;
        CommonSound last;
    };
    inline constexpr GunSounds kGunSounds[] = {
        {"v_9mmar", ItemKind::None, ItemKind::None, CommonSound::Mp5Fire, CommonSound::Launcher},
        {"v_9mmar", ItemKind::None, ItemKind::None, CommonSound::Mp5Fire1, CommonSound::Launcher2},
        {"v_357", ItemKind::None, ItemKind::None, CommonSound::PythonFire, CommonSound::PythonReload},
        {"v_357", ItemKind::None, ItemKind::None, CommonSound::PythonFire2, CommonSound::PythonFire2},
        {"v_shotgun", ItemKind::None, ItemKind::None, CommonSound::ShotgunDouble, CommonSound::ShotgunReload3},
        {"v_grenade", ItemKind::None, ItemKind::None, CommonSound::GrenadeBounce2, CommonSound::GrenadeBounce3},
        {"v_crossbow", ItemKind::Crossbow, ItemKind::Bolts, CommonSound::XbowFire, CommonSound::XbowReload},
        {"v_tripmine", ItemKind::Tripmine, ItemKind::None, CommonSound::MineDeploy, CommonSound::MineCharge},
        {"v_tripmine", ItemKind::Tripmine, ItemKind::None, CommonSound::MineActivate, CommonSound::MineActivate},
        {"v_satchel", ItemKind::Satchel, ItemKind::None, CommonSound::SatchelBounce, CommonSound::SatchelBounce},
        {"v_squeak", ItemKind::Snark, ItemKind::None, CommonSound::SnarkDeploy, CommonSound::SnarkBlast},
        {"v_rpg", ItemKind::Rpg, ItemKind::RpgClip, CommonSound::RocketFire, CommonSound::RocketFly},
        {"v_gauss", ItemKind::Gauss, ItemKind::GaussClip, CommonSound::GaussFire, CommonSound::Electro6},
        {"v_egon", ItemKind::Egon, ItemKind::None, CommonSound::EgonWindup, CommonSound::EgonOff},
        {"v_hgun", ItemKind::Hornetgun, ItemKind::None, CommonSound::HornetFire1, CommonSound::HornetHit3},
        // (Opposing Force's: only in its own program, HlGameBuild.hpp.)
#if HLDS_WITH(OPFOR)
        {"v_pipe_wrench", ItemKind::PipeWrench, ItemKind::None, CommonSound::WrenchMiss1, CommonSound::WrenchBigFlesh2},
        {"v_knife", ItemKind::Knife, ItemKind::None, CommonSound::KnifeSwing1, CommonSound::KnifeWall2},
        {"v_desert_eagle", ItemKind::Eagle, ItemKind::EagleClip, CommonSound::EagleShot, CommonSound::EagleShot},
        {"v_desert_eagle", ItemKind::Eagle, ItemKind::EagleClip, CommonSound::EagleReload, CommonSound::EagleReload},
        {"v_desert_eagle", ItemKind::Eagle, ItemKind::EagleClip, CommonSound::EagleSight, CommonSound::EagleSight2},
        {"v_shock", ItemKind::ShockRifle, ItemKind::None, CommonSound::ShockFire, CommonSound::ShockFire},
        {"v_shock", ItemKind::ShockRifle, ItemKind::None, CommonSound::ShockImpact, CommonSound::ShockImpact},
        {"v_shock", ItemKind::ShockRifle, ItemKind::None, CommonSound::ShockRecharge, CommonSound::ShockDischarge},
        {"v_displacer", ItemKind::Displacer, ItemKind::GaussClip, CommonSound::DisplacerImpact,
         CommonSound::DisplacerDeny},
        {"v_spore_launcher", ItemKind::SporeLauncher, ItemKind::None, CommonSound::SporeFire, CommonSound::SporePet},
        {"v_spore_launcher", ItemKind::SporeLauncher, ItemKind::None, CommonSound::SporeBounce, CommonSound::SporeImpact},
        {"v_bgrap", ItemKind::Grapple, ItemKind::None, CommonSound::GrappleFire, CommonSound::BarnacleChew3},
        {"v_saw", ItemKind::M249, ItemKind::Ammo556, CommonSound::SawFire1, CommonSound::SawReload},
        {"v_saw", ItemKind::M249, ItemKind::Ammo556, CommonSound::SawReload2, CommonSound::SawReload2},
        {"v_m40a1", ItemKind::Sniper, ItemKind::Ammo762, CommonSound::SniperFire, CommonSound::SniperFire},
        {"v_m40a1", ItemKind::Sniper, ItemKind::Ammo762, CommonSound::SniperBolt1, CommonSound::SniperZoom},
        // (A penguin's are the snark's.)
        {"v_penguin", ItemKind::Penguin, ItemKind::None, CommonSound::SnarkDeploy, CommonSound::SnarkBlast},
#endif
#if HLDS_WITH(HUNGER)
        // (They Hunger's TNT bounces as the grenade does.)
        {"v_tnt", ItemKind::None, ItemKind::None, CommonSound::GrenadeBounce2, CommonSound::GrenadeBounce3},
        {"v_ap9", ItemKind::Ap9, ItemKind::Ap9Clip, CommonSound::Ap9Fire, CommonSound::Ap9Fire},
        {"v_taurus", ItemKind::Taurus, ItemKind::TaurusClip, CommonSound::TaurusFire, CommonSound::TaurusFire},
        {"v_hkg36", ItemKind::Hkg36, ItemKind::RifleRounds, CommonSound::ThSniperFire, CommonSound::ThSniperFire},
        {"v_tfc_sniper", ItemKind::Einar1, ItemKind::RifleRounds, CommonSound::ThSniperFire, CommonSound::ThSniperFire},
        // (... its reload's cock: the shotgun's.)
        {"v_tfc_sniper", ItemKind::Einar1, ItemKind::RifleRounds, CommonSound::ShotgunReload3, CommonSound::ShotgunReload3},
        {"v_tfac", ItemKind::Chaingun, ItemKind::None, CommonSound::ChaingunSpinUp, CommonSound::ChaingunSpinDown},
        // (... its reload's cock too.)
        {"v_tfac", ItemKind::Chaingun, ItemKind::None, CommonSound::ShotgunReload3, CommonSound::ShotgunReload3},
        // (The medkit's heal is the charger's, which every map has.)
        {"v_tfc_medkit", ItemKind::Medkit, ItemKind::None, CommonSound::MedkitDeny, CommonSound::MedkitDeny},
        // (The flamethrower is the egon's model: Half-Life's egon row is
        // not They Hunger's, EntityCook.)
        {"v_egon", ItemKind::Flamethrower, ItemKind::Gas, CommonSound::FlameFire, CommonSound::FlameFire},
#endif
    };

    /// The model a weapon lying about is held as, once taken up (nothing for
    /// what is only ammunition).
    inline const char *itemViewModel(ItemKind item)
    {
        switch (item)
        {
        case ItemKind::Crowbar: return "v_crowbar";
        case ItemKind::Glock: return "v_9mmhandgun";
        case ItemKind::Shotgun: return "v_shotgun";
        case ItemKind::Grenades: return "v_grenade";
        case ItemKind::Mp5: return "v_9mmar";
        case ItemKind::Python: return "v_357";
        case ItemKind::Crossbow: return "v_crossbow";
        case ItemKind::Satchel: return "v_satchel";
        case ItemKind::Tripmine: return "v_tripmine";
        case ItemKind::Snark: return "v_squeak";
        case ItemKind::Rpg: return "v_rpg";
        case ItemKind::Gauss: return "v_gauss";
        case ItemKind::Egon: return "v_egon";
        case ItemKind::Hornetgun: return "v_hgun";
#if HLDS_WITH(DECAY) && !HLDS_WITH(OPFOR)
        case ItemKind::Displacer: return "v_displacer";
#endif
#if HLDS_WITH(OPFOR)
        case ItemKind::PipeWrench: return "v_pipe_wrench";
        case ItemKind::Knife: return "v_knife";
        case ItemKind::Eagle: return "v_desert_eagle";
        case ItemKind::ShockRifle: return "v_shock";
        case ItemKind::Displacer: return "v_displacer";
        case ItemKind::SporeLauncher: return "v_spore_launcher";
        case ItemKind::Grapple: return "v_bgrap";
        case ItemKind::M249: return "v_saw";
        case ItemKind::Sniper: return "v_m40a1";
        case ItemKind::Penguin: return "v_penguin";
#endif
#if HLDS_WITH(HUNGER)
        case ItemKind::Shovel: return "v_shovel";
        case ItemKind::Spanner: return "v_tfc_spanner";
        case ItemKind::Ap9: return "v_ap9";
        case ItemKind::Taurus: return "v_taurus";
        case ItemKind::Hkg36: return "v_hkg36";
        case ItemKind::Einar1: return "v_tfc_sniper";
        case ItemKind::Medkit: return "v_tfc_medkit";
        case ItemKind::Chaingun: return "v_tfac";
        case ItemKind::Flamethrower: return "v_egon";
        case ItemKind::SilencedGlock: return "v_9mmhandgun";
#endif
        default: return nullptr;
        }
    }
    /// ... and of version 30.
    inline constexpr std::uint16_t kCommonSoundsBefore31 = static_cast<std::uint16_t>(CommonSound::RocketFire);
    /// ... and of version 31.
    inline constexpr std::uint16_t kCommonSoundsBefore32 = static_cast<std::uint16_t>(CommonSound::ScientistPain2);
    /// ... and of version 32.
    inline constexpr std::uint16_t kCommonSoundsBefore33 = static_cast<std::uint16_t>(CommonSound::RoachWalk);
    /// ... and of version 33.
    inline constexpr std::uint16_t kCommonSoundsBefore34 = static_cast<std::uint16_t>(CommonSound::OspreyRotor);
    /// ... and of version 34.
    inline constexpr std::uint16_t kCommonSoundsBefore35 = static_cast<std::uint16_t>(CommonSound::TentacleAlert);
    /// ... and of versions 35 and 36.
    inline constexpr std::uint16_t kCommonSoundsBefore37 = static_cast<std::uint16_t>(CommonSound::ShotShell);
    /// ... and of versions 37 to 42.
    inline constexpr std::uint16_t kCommonSoundsBefore43 = static_cast<std::uint16_t>(CommonSound::BodyDrop3);
    inline constexpr std::uint16_t kCommonSoundsBefore54 = static_cast<std::uint16_t>(CommonSound::Swim1);
    inline constexpr std::uint16_t kCommonSoundsBefore55 = static_cast<std::uint16_t>(CommonSound::AirTank);
    inline constexpr std::uint16_t kCommonSoundsBefore73 = static_cast<std::uint16_t>(CommonSound::Ricochet3);
    inline constexpr std::uint16_t kCommonSoundsBefore74 = static_cast<std::uint16_t>(CommonSound::DebrisMetal1);
    inline constexpr std::uint16_t kCommonSoundsBefore85 = static_cast<std::uint16_t>(CommonSound::EagleShot);
    inline constexpr std::uint16_t kCommonSoundsBefore87 = static_cast<std::uint16_t>(CommonSound::AllyPain1);
    inline constexpr std::uint16_t kCommonSoundsBefore88 = static_cast<std::uint16_t>(CommonSound::EagleReload);
    inline constexpr std::uint16_t kCommonSoundsBefore89 = static_cast<std::uint16_t>(CommonSound::WrenchMiss1);
    inline constexpr std::uint16_t kCommonSoundsBefore90 = static_cast<std::uint16_t>(CommonSound::KnifeSwing1);
    inline constexpr std::uint16_t kCommonSoundsBefore91 = static_cast<std::uint16_t>(CommonSound::EagleSight);
    inline constexpr std::uint16_t kCommonSoundsBefore93 = static_cast<std::uint16_t>(CommonSound::ShockImpact);
    inline constexpr std::uint16_t kCommonSoundsBefore94 = static_cast<std::uint16_t>(CommonSound::ShockFire);
    inline constexpr std::uint16_t kCommonSoundsBefore95 = static_cast<std::uint16_t>(CommonSound::RoachBite);
    inline constexpr std::uint16_t kCommonSoundsBefore96 = static_cast<std::uint16_t>(CommonSound::ShockRecharge);
    inline constexpr std::uint16_t kCommonSoundsBefore97 = static_cast<std::uint16_t>(CommonSound::SniperFire);
    inline constexpr std::uint16_t kCommonSoundsBefore98 = static_cast<std::uint16_t>(CommonSound::DroneAlert1);
    inline constexpr std::uint16_t kCommonSoundsBefore99 = static_cast<std::uint16_t>(CommonSound::GonomeIdle1);
    inline constexpr std::uint16_t kCommonSoundsBefore100 = static_cast<std::uint16_t>(CommonSound::DisplacerImpact);
    inline constexpr std::uint16_t kCommonSoundsBefore101 = static_cast<std::uint16_t>(CommonSound::DisplacerSpin);
    inline constexpr std::uint16_t kCommonSoundsBefore103 = static_cast<std::uint16_t>(CommonSound::SporeFire);
    inline constexpr std::uint16_t kCommonSoundsBefore104 = static_cast<std::uint16_t>(CommonSound::SporeAmmo);
    inline constexpr std::uint16_t kCommonSoundsBefore105 = static_cast<std::uint16_t>(CommonSound::VoltigoreAlert1);
    inline constexpr std::uint16_t kCommonSoundsBefore106 = static_cast<std::uint16_t>(CommonSound::GrappleFire);
    inline constexpr std::uint16_t kCommonSoundsBefore107 = static_cast<std::uint16_t>(CommonSound::PitWormAlert);
    inline constexpr std::uint16_t kCommonSoundsBefore108 = static_cast<std::uint16_t>(CommonSound::SawReload2);
    inline constexpr std::uint16_t kCommonSoundsBefore109 = static_cast<std::uint16_t>(CommonSound::SniperBolt1);
    inline constexpr std::uint16_t kCommonSoundsBefore110 = static_cast<std::uint16_t>(CommonSound::VoltigoreAttack1);
    inline constexpr std::uint16_t kCommonSoundsBefore115 = static_cast<std::uint16_t>(CommonSound::RopeGrab);
    inline constexpr std::uint16_t kCommonSoundsBefore122 = static_cast<std::uint16_t>(CommonSound::GeneWormIdle1);
    inline constexpr std::uint16_t kCommonSoundsBefore123 = static_cast<std::uint16_t>(CommonSound::NukeTicking);
    inline constexpr std::uint16_t kCommonSoundsBefore127 = static_cast<std::uint16_t>(CommonSound::ZombieCopAlert);
    inline constexpr std::uint16_t kCommonSoundsBefore132 = static_cast<std::uint16_t>(CommonSound::Ap9Fire);
    inline constexpr std::uint16_t kCommonSoundsBefore133 = static_cast<std::uint16_t>(CommonSound::ThSniperFire);
    inline constexpr std::uint16_t kCommonSoundsBefore134 = static_cast<std::uint16_t>(CommonSound::ChaingunSpinUp);
    inline constexpr std::uint16_t kCommonSoundsBefore135 = static_cast<std::uint16_t>(CommonSound::MedkitDeny);
    inline constexpr std::uint16_t kCommonSoundsBefore136 = static_cast<std::uint16_t>(CommonSound::FlameFire);
    inline constexpr std::uint16_t kCommonSoundsBefore137 = static_cast<std::uint16_t>(CommonSound::KellyBullet1);
    inline constexpr std::uint16_t kCommonSoundsBefore138 = static_cast<std::uint16_t>(CommonSound::ChickenIdle1);
    inline constexpr std::uint16_t kCommonSoundsBefore139 = static_cast<std::uint16_t>(CommonSound::BullWhip1);
    inline constexpr std::uint16_t kCommonSoundsBefore140 = static_cast<std::uint16_t>(CommonSound::BabyKellyAlert);
    inline constexpr std::uint16_t kCommonSoundsBefore141 = static_cast<std::uint16_t>(CommonSound::FranklinAlert);
    inline constexpr std::uint16_t kCommonSoundsBefore145 = static_cast<std::uint16_t>(CommonSound::OtisShot);
    inline constexpr std::uint16_t kCommonSoundsBefore149 = static_cast<std::uint16_t>(CommonSound::CtfFlagTakenBm);
    /// How many of them a map of level version `version` has (its sounds
    /// after those are its own): a row a version that added some, the first
    /// version with more and how many came before it, in order; the last
    /// row's count is the latest. (A table, not a chain of tests, so that a
    /// version that adds sounds adds a row and leaves the code as it was --
    /// a longer chain, inlined where it is used, moved code in every game.)
    struct CommonsStep
    {
        std::uint16_t from;  ///< the first version with more than ...
        std::uint16_t count; ///< ... these
    };
    inline constexpr std::uint16_t kCommonsStepsEnd = 0xFFFF;
    inline constexpr CommonsStep kCommonsSteps[] = {
#ifndef ARM9
        // (A console reads no level older than kLevelMinVersion: the steps
        // before it are the host's, which reads and tests any.)
        {30, kCommonSoundsBefore30}, {31, kCommonSoundsBefore31}, {32, kCommonSoundsBefore32},
        {33, kCommonSoundsBefore33}, {34, kCommonSoundsBefore34}, {35, kCommonSoundsBefore35},
        {37, kCommonSoundsBefore37}, {43, kCommonSoundsBefore43}, {54, kCommonSoundsBefore54},
        {55, kCommonSoundsBefore55}, {73, kCommonSoundsBefore73}, {74, kCommonSoundsBefore74},
#endif
        {85, kCommonSoundsBefore85}, {87, kCommonSoundsBefore87}, {88, kCommonSoundsBefore88},
        {89, kCommonSoundsBefore89}, {90, kCommonSoundsBefore90}, {91, kCommonSoundsBefore91},
        {93, kCommonSoundsBefore93}, {94, kCommonSoundsBefore94}, {95, kCommonSoundsBefore95},
        {96, kCommonSoundsBefore96}, {97, kCommonSoundsBefore97}, {98, kCommonSoundsBefore98},
        {99, kCommonSoundsBefore99}, {100, kCommonSoundsBefore100}, {101, kCommonSoundsBefore101},
        {103, kCommonSoundsBefore103}, {104, kCommonSoundsBefore104}, {105, kCommonSoundsBefore105},
        {106, kCommonSoundsBefore106}, {107, kCommonSoundsBefore107}, {108, kCommonSoundsBefore108},
        {109, kCommonSoundsBefore109}, {110, kCommonSoundsBefore110}, {115, kCommonSoundsBefore115},
        {122, kCommonSoundsBefore122}, {123, kCommonSoundsBefore123}, {127, kCommonSoundsBefore127},
        {132, kCommonSoundsBefore132}, {133, kCommonSoundsBefore133}, {134, kCommonSoundsBefore134},
        {135, kCommonSoundsBefore135}, {136, kCommonSoundsBefore136}, {137, kCommonSoundsBefore137},
        {138, kCommonSoundsBefore138}, {139, kCommonSoundsBefore139}, {140, kCommonSoundsBefore140},
        {141, kCommonSoundsBefore141}, {145, kCommonSoundsBefore145}, {149, kCommonSoundsBefore149},
        {kCommonsStepsEnd, static_cast<std::uint16_t>(CommonSound::Count)},
    };
#ifdef ARM9
    static_assert(kLevelMinVersion >= 74, "the console's steps start at 74");
#endif
    [[gnu::noinline]] inline constexpr std::uint16_t commonsOf(std::uint16_t version)
    {
        const CommonsStep *step = kCommonsSteps;
        while (step->from != kCommonsStepsEnd && version >= step->from)
            ++step;
        return step->count;
    }
    inline constexpr std::uint16_t kNoSound = 0xFFFF;

    /// What something that breaks sounds of, by what it is made of (a
    /// func_breakable's "material": 0 glass, 1 wood, 2 metal, 3 flesh, 4
    /// cinder block, 5 ceiling tile, 6 computer, 7 the glass that never
    /// breaks, 8 rock, 9 none): struck, one of `struckCount` from `struck`;
    /// broken, one of `bustCount` from `bust`. A computer struck sounds of
    /// glass, or (half the time) of metal: `orMetal`. (The game's
    /// CBreakable::DamageSound and Die: wood is what one of no material
    /// sounds of struck, and it breaks without a sound.)
    struct BreakSounds
    {
        CommonSound struck = CommonSound::Count;
        std::uint8_t struckCount = 0;
        CommonSound bust = CommonSound::Count;
        std::uint8_t bustCount = 0;
        bool orMetal = false;
    };
    inline BreakSounds breakSounds(std::uint32_t material)
    {
        switch (material)
        {
        case 0:
        case 7: return {CommonSound::GlassHit1, 3, CommonSound::BustGlass1, 2, false};
        case 2: return {CommonSound::DebrisMetal1, 2, CommonSound::BustMetal1, 2, false};
        case 3: return {CommonSound::DebrisFlesh1, 6, CommonSound::BustFlesh1, 2, false};
        case 4:
        case 8: return {CommonSound::DebrisConcrete1, 3, CommonSound::BustConcrete1, 2, false};
        case 5: return {CommonSound::Count, 0, CommonSound::BustCeiling, 1, false};
        case 6: return {CommonSound::GlassHit1, 3, CommonSound::BustMetal1, 2, true};
        case 9: return {CommonSound::WoodHit1, 3, CommonSound::Count, 0, false};
        default: return {CommonSound::WoodHit1, 3, CommonSound::BustCrate1, 2, false};
        }
    }
    /// ... and what each of its pieces sounds of landing (the game's
    /// break flags, and its client's bounce sounds): `count` from `first`,
    /// none (0) for a ceiling tile's and one of no material's. A
    /// computer's are metal's.
    inline void shardSounds(std::uint32_t material, CommonSound &first, int &count)
    {
        const BreakSounds sounds = breakSounds(material);
        first = sounds.orMetal ? CommonSound::DebrisMetal1 : sounds.struck;
        count = material == 5 || material == 9 ? 0 : (sounds.orMetal ? 2 : sounds.struckCount);
    }

    /// Where each of them is in the game's sound folder.
    inline const char *commonSoundPath(CommonSound sound)
    {
#if HLDS_WITH(DECAY)
        if (activeGame == kGameDecay && sound == CommonSound::VortiCharge)
            return "debris/zap1.wav";
#endif
#if HLDS_WITH(DECAY) && !HLDS_WITH(OPFOR)
        // (Of those that came for Opposing Force, Decay's own.)
        switch (sound)
        {
        case CommonSound::DisplacerTeleport: return "weapons/displacer_teleport.wav";
        case CommonSound::DisplacerSpin: return "weapons/displacer_spin.wav";
        case CommonSound::DisplacerFire: return "weapons/displacer_fire.wav";
        case CommonSound::VoltigoreCharge: return "debris/beamstart2.wav";
        case CommonSound::ClawStrike2: return "zombie/claw_strike2.wav";
        case CommonSound::ClawStrike3: return "zombie/claw_strike3.wav";
        default: break;
        }
#endif
        static const char *const kPaths[] = {
            "player/pl_step1.wav",    "player/pl_step2.wav",     "player/pl_step3.wav",
            "player/pl_step4.wav",    "player/pl_pain2.wav",     "weapons/cbar_miss1.wav",
            "weapons/cbar_hit1.wav",  "weapons/cbar_hitbod1.wav", "weapons/pl_gun3.wav",
            "weapons/sbarrel1.wav",   "items/9mmclip1.wav",      "weapons/reload1.wav",
            "weapons/357_cock1.wav",  "items/gunpickup2.wav",    "items/9mmclip1.wav",
            "items/smallmedkit1.wav", "items/medshot4.wav",
            "weapons/grenade_hit1.wav", "weapons/explode3.wav",  "headcrab/hc_alert1.wav",
            "headcrab/hc_attack1.wav", "headcrab/hc_pain1.wav",  "headcrab/hc_die1.wav",
            "headcrab/hc_headbite.wav", "zombie/zo_alert10.wav", "zombie/zo_attack1.wav",
            "zombie/zo_pain1.wav",    "zombie/claw_strike1.wav", "zombie/claw_miss1.wav",
            "barnacle/bcl_alert2.wav", "barnacle/bcl_chew1.wav", "barnacle/bcl_die1.wav",
            "aslave/slv_alert1.wav",  "weapons/electro4.wav",    "aslave/slv_pain1.wav",
            "aslave/slv_die1.wav",    "bullchicken/bc_attackgrowl.wav", "bullchicken/bc_attack1.wav",
            "bullchicken/bc_bite1.wav", "bullchicken/bc_pain1.wav", "bullchicken/bc_die1.wav",
            "bullchicken/bc_spithit1.wav", "houndeye/he_alert1.wav", "houndeye/he_attack1.wav",
            "houndeye/he_blast1.wav", "houndeye/he_pain1.wav",   "houndeye/he_die1.wav",
            "turret/tu_alert.wav",    "turret/tu_deploy.wav",    "turret/tu_ping.wav",
            "weapons/hks1.wav",       "turret/tu_die.wav",       "turret/tu_fire1.wav",
            "turret/tu_spinup.wav",   "turret/tu_spindown.wav",  "common/bodysplat.wav",
            "weapons/hks2.wav",       "weapons/glauncher.wav",   "weapons/357_shot1.wav",
            "weapons/357_reload1.wav", "weapons/mine_activate.wav", "hgrunt/gr_mgun1.wav",
            "hgrunt/gr_mgun2.wav",    "hgrunt/gr_reload1.wav",   "hgrunt/gr_pain1.wav",
            "hgrunt/gr_pain3.wav",    "hgrunt/gr_die1.wav",      "hgrunt/gr_die2.wav",
            "weapons/ric1.wav",       "weapons/ric4.wav",        "player/pl_fallpain3.wav",
            "player/pl_shell1.wav",   "weapons/bullet_hit1.wav", "player/pl_ladder1.wav",
            "player/pl_ladder2.wav",  "player/pl_ladder3.wav",   "player/pl_ladder4.wav",
            "player/pl_wade1.wav",    "player/pl_wade2.wav",     "player/pl_wade3.wav",
            "player/pl_wade4.wav",    "player/pl_slosh1.wav",    "player/pl_slosh2.wav",
            "player/pl_slosh3.wav",   "player/pl_slosh4.wav",    "player/pl_jumpland2.wav",
            "scientist/sci_pain1.wav", "scientist/sci_die1.wav", "barney/ba_pain1.wav",
            "barney/ba_die1.wav",     "player/pl_metal1.wav",    "player/pl_metal2.wav",
            "player/pl_metal3.wav",   "player/pl_metal4.wav",    "player/pl_dirt1.wav",
            "player/pl_dirt2.wav",    "player/pl_dirt3.wav",     "player/pl_dirt4.wav",
            "player/pl_duct1.wav",    "player/pl_duct2.wav",     "player/pl_duct3.wav",
            "player/pl_duct4.wav",    "player/pl_grate1.wav",    "player/pl_grate2.wav",
            "player/pl_grate3.wav",   "player/pl_grate4.wav",    "player/pl_tile1.wav",
            "player/pl_tile2.wav",    "player/pl_tile3.wav",     "player/pl_tile4.wav",
            "common/npc_step1.wav",   "common/npc_step2.wav",    "common/npc_step3.wav",
            "common/npc_step4.wav",   "weapons/cbar_hit2.wav",   "weapons/cbar_hitbod2.wav",
            "weapons/cbar_hitbod3.wav", "debris/wood1.wav",      "debris/wood2.wav",
            "debris/wood3.wav",       "debris/glass1.wav",       "debris/glass2.wav",
            "debris/glass3.wav",      "weapons/dbarrel1.wav",    "weapons/scock1.wav",
            "weapons/reload3.wav",    "weapons/hks1.wav",        "weapons/glauncher2.wav",
            "weapons/357_shot2.wav",  "weapons/grenade_hit2.wav", "weapons/grenade_hit3.wav",
            "debris/pushbox1.wav",    "debris/pushbox2.wav",     "debris/pushbox3.wav",
            "weapons/xbow_fire1.wav", "weapons/xbow_hit1.wav",   "weapons/xbow_hitbod1.wav",
            "weapons/xbow_reload1.wav", "weapons/mine_deploy.wav", "weapons/mine_charge.wav",
            "weapons/g_bounce1.wav",  "squeek/sqk_deploy1.wav",  "squeek/sqk_hunt1.wav",
            "squeek/sqk_hunt2.wav",   "squeek/sqk_hunt3.wav",    "squeek/sqk_blast1.wav",
            "weapons/rocketfire1.wav", "weapons/rocket1.wav",    "weapons/gauss2.wav",
            "ambience/pulsemachine.wav", "weapons/electro4.wav", "weapons/electro5.wav",
            "weapons/electro6.wav",   "weapons/egon_windup2.wav", "weapons/egon_run3.wav",
            "weapons/egon_off1.wav",  "agrunt/ag_fire1.wav",     "agrunt/ag_fire2.wav",
            "agrunt/ag_fire3.wav",    "hornet/ag_buzz1.wav",     "hornet/ag_buzz2.wav",
            "hornet/ag_buzz3.wav",    "hornet/ag_hornethit1.wav", "hornet/ag_hornethit2.wav",
            "hornet/ag_hornethit3.wav", "scientist/sci_pain2.wav", "scientist/sci_pain3.wav",
            "scientist/sci_pain4.wav",  "scientist/sci_pain5.wav", "barney/ba_pain2.wav",
            "barney/ba_pain3.wav",      "barney/ba_die2.wav",      "barney/ba_die3.wav",
            "barney/ba_attack2.wav",
            "roach/rch_walk.wav",       "roach/rch_smash.wav",     "roach/rch_die.wav",
            "leech/leech_bite1.wav",    "leech/leech_alert1.wav",  "agrunt/ag_idle1.wav",
            "agrunt/ag_idle3.wav",      "agrunt/ag_alert1.wav",    "agrunt/ag_alert4.wav",
            "agrunt/ag_attack1.wav",    "agrunt/ag_pain1.wav",     "agrunt/ag_pain3.wav",
            "agrunt/ag_die1.wav",       "agrunt/ag_die4.wav",      "controller/con_idle1.wav",
            "controller/con_alert1.wav", "controller/con_attack1.wav", "controller/con_pain1.wav",
            "controller/con_pain2.wav", "controller/con_die1.wav",
            "apache/ap_rotor4.wav",     "weapons/mortarhit.wav",   "garg/gar_idle1.wav",
            "garg/gar_alert1.wav",      "garg/gar_pain1.wav",      "garg/gar_attack1.wav",
            "garg/gar_step1.wav",       "garg/gar_breathe1.wav",   "garg/gar_stomp1.wav",
            "garg/gar_flamerun1.wav",   "garg/gar_flameoff1.wav",  "ichy/ichy_idle1.wav",
            "ichy/ichy_alert2.wav",     "ichy/ichy_attack1.wav",   "ichy/ichy_bite1.wav",
            "ichy/ichy_pain2.wav",      "ichy/ichy_die2.wav",      "weapons/pl_gun1.wav",
            "weapons/pl_gun2.wav",      "tentacle/te_alert1.wav",  "tentacle/te_sing1.wav",
            "tentacle/te_strike1.wav",  "tentacle/te_roar1.wav",   "tentacle/te_search1.wav",
            "tentacle/te_move1.wav",    "ambience/flies.wav",      "ambience/squirm2.wav",
            "apache/ap_rotor2.wav",     "gonarch/gon_alert1.wav",  "gonarch/gon_pain2.wav",
            "gonarch/gon_attack1.wav",  "gonarch/gon_birth1.wav",  "gonarch/gon_sack1.wav",
            "gonarch/gon_die1.wav",     "gonarch/gon_step1.wav",   "debris/beamstart7.wav",
            "x/x_attack1.wav",          "x/x_ballattack1.wav",     "x/x_recharge1.wav",
            "x/x_laugh1.wav",           "x/x_pain1.wav",           "x/x_die1.wav",
            "boid/boid_idle1.wav",      "boid/boid_alert1.wav",
            "weapons/sshell1.wav",      "common/bodydrop3.wav",    "common/bodydrop4.wav",
            "player/pl_swim1.wav",      "player/pl_swim2.wav",     "player/pl_swim3.wav",
            "player/pl_swim4.wav",      "plats/ttrain_start1.wav", "weapons/debris1.wav",
            "weapons/debris2.wav",      "weapons/debris3.wav",     "doors/aliendoor3.wav",
            "weapons/ric2.wav",         "weapons/ric3.wav",        "weapons/ric5.wav",
            "weapons/bullet_hit2.wav",  "buttons/spark5.wav",      "buttons/spark6.wav",
            "debris/metal1.wav",        "debris/metal3.wav",       "debris/flesh1.wav",
            "debris/flesh2.wav",        "debris/flesh3.wav",       "debris/flesh5.wav",
            "debris/flesh6.wav",        "debris/flesh7.wav",       "debris/concrete1.wav",
            "debris/concrete2.wav",     "debris/concrete3.wav",    "debris/bustglass1.wav",
            "debris/bustglass2.wav",    "debris/bustcrate1.wav",   "debris/bustcrate2.wav",
            "debris/bustmetal1.wav",    "debris/bustmetal2.wav",   "debris/bustflesh1.wav",
            "debris/bustflesh2.wav",    "debris/bustconcrete1.wav", "debris/bustconcrete2.wav",
            "debris/bustceiling.wav",
            // (Opposing Force's, after: only in its own program -- the
            // others have no name for them: HlGameBuild.hpp.)
#if HLDS_WITH(OPFOR)
            "weapons/desert_eagle_fire.wav",
            "fgrunt/pain1.wav",         "fgrunt/pain2.wav",        "fgrunt/pain3.wav",
            "fgrunt/pain4.wav",         "fgrunt/pain5.wav",        "fgrunt/pain6.wav",
            "fgrunt/death1.wav",        "fgrunt/death2.wav",       "fgrunt/death3.wav",
            "fgrunt/death4.wav",        "fgrunt/death5.wav",       "fgrunt/death6.wav",
            "weapons/saw_fire1.wav",    "weapons/saw_fire2.wav",   "weapons/saw_fire3.wav",
            "weapons/saw_reload.wav",
            "weapons/desert_eagle_reload.wav", "fgrunt/medic_give_shot.wav", "fgrunt/medical.wav",
            "fgrunt/medic.wav",
            "weapons/pwrench_miss1.wav",      "weapons/pwrench_miss2.wav",   "weapons/pwrench_hit1.wav",
            "weapons/pwrench_hit2.wav",       "weapons/pwrench_hitbod1.wav", "weapons/pwrench_hitbod2.wav",
            "weapons/pwrench_hitbod3.wav",    "weapons/pwrench_big_miss.wav", "weapons/pwrench_big_hitbod1.wav",
            "weapons/pwrench_big_hitbod2.wav",
            "weapons/knife1.wav",             "weapons/knife2.wav",          "weapons/knife3.wav",
            "weapons/knife_hit_flesh1.wav",   "weapons/knife_hit_flesh2.wav", "weapons/knife_hit_wall1.wav",
            "weapons/knife_hit_wall2.wav",
            "weapons/desert_eagle_sight.wav", "weapons/desert_eagle_sight2.wav",
            "weapons/shock_impact.wav",
            "weapons/shock_fire.wav",
            "shocktrooper/shock_trooper_pain1.wav", "shocktrooper/shock_trooper_pain2.wav",
            "shocktrooper/shock_trooper_pain3.wav", "shocktrooper/shock_trooper_pain4.wav",
            "shocktrooper/shock_trooper_pain5.wav",
            "weapons/splauncher_bounce.wav",  "weapons/splauncher_impact.wav",
            "shockroach/shock_bite.wav",
            "weapons/shock_recharge.wav",     "weapons/shock_discharge.wav",
            "weapons/sniper_fire.wav",
            "pitdrone/pit_drone_alert1.wav",  "pitdrone/pit_drone_alert2.wav",
            "pitdrone/pit_drone_alert3.wav",  "pitdrone/pit_drone_pain1.wav",
            "pitdrone/pit_drone_pain2.wav",   "pitdrone/pit_drone_pain3.wav",
            "pitdrone/pit_drone_pain4.wav",
            "gonome/gonome_idle1.wav",        "gonome/gonome_idle2.wav",
            "gonome/gonome_idle3.wav",        "gonome/gonome_pain1.wav",
            "gonome/gonome_pain2.wav",        "gonome/gonome_pain3.wav",
            "gonome/gonome_pain4.wav",
            "weapons/displacer_impact.wav",   "weapons/displacer_teleport.wav",
            "weapons/displacer_self.wav",
            "weapons/displacer_spin.wav",     "weapons/displacer_spin2.wav",
            "weapons/displacer_fire.wav",     "buttons/button11.wav",
            "weapons/splauncher_fire.wav",    "weapons/splauncher_altfire.wav",
            "weapons/splauncher_reload.wav",  "weapons/splauncher_pet.wav",
            "weapons/spore_ammo.wav",
            "voltigore/voltigore_alert1.wav", "voltigore/voltigore_alert2.wav",
            "voltigore/voltigore_alert3.wav", "voltigore/voltigore_pain1.wav",
            "voltigore/voltigore_pain2.wav",  "voltigore/voltigore_pain3.wav",
            "voltigore/voltigore_pain4.wav",  "debris/beamstart2.wav",
            "weapons/bgrapple_fire.wav",      "weapons/bgrapple_impact.wav",
            "weapons/bgrapple_pull.wav",      "weapons/bgrapple_release.wav",
            "weapons/bgrapple_cough.wav",     "barnacle/bcl_chew2.wav",
            "barnacle/bcl_chew3.wav",
            "pitworm/pit_worm_alert.wav",     "pitworm/pit_worm_attack_eyeblast.wav",
            "pitworm/pit_worm_attack_swipe1.wav", "pitworm/pit_worm_attack_swipe2.wav",
            "pitworm/pit_worm_attack_swipe3.wav", "pitworm/pit_worm_flinch1.wav",
            "pitworm/pit_worm_flinch2.wav",   "pitworm/pit_worm_death.wav",
            "zombie/claw_strike2.wav",        "zombie/claw_strike3.wav",
            "tentacle/te_strike2.wav",        "debris/beamstart3.wav",
            "debris/beamstart8.wav",
            "weapons/saw_reload2.wav",
            "weapons/sniper_bolt1.wav",       "weapons/sniper_bolt2.wav",
            "weapons/sniper_reload_first_seq.wav", "weapons/sniper_reload_second_seq.wav",
            "weapons/sniper_zoom.wav",
            "voltigore/voltigore_attack_melee1.wav", "voltigore/voltigore_attack_melee2.wav",
            "voltigore/voltigore_run_grunt1.wav",    "voltigore/voltigore_run_grunt2.wav",
            "items/grab_rope.wav",            "items/rope1.wav",
            "items/rope2.wav",                "items/rope3.wav",
            "geneworm/geneworm_idle1.wav",    "geneworm/geneworm_idle2.wav",
            "geneworm/geneworm_idle3.wav",    "geneworm/geneworm_idle4.wav",
            "common/nuke_ticking.wav",        "buttons/button4.wav",
            "buttons/button6.wav",
#endif
        };
#if HLDS_WITH(HUNGER)
        static const char *const kHungerPaths[] = {
            "zombiecop/zo_alert10.wav", "zombiecop/zo_attack1.wav", "zombiecop/zo_pain1.wav",
            "zfemale/zo_alert10.wav",   "zfemale/zo_attack1.wav",   "zfemale/zo_pain1.wav",
            "zombienew/zo_alert10.wav", "zombienew/zo_attack1.wav", "zombienew/zo_pain1.wav",
            "znurse/zo_alert10.wav",    "znurse/zo_attack1.wav",    "znurse/zo_pain1.wav",
            "weapons/ap9_fire.wav",     "weapons/tau_fire.wav",     "weapons/sniper.wav",
            "weapons/asscan1.wav",      "weapons/asscan2.wav",      "weapons/asscan3.wav",
            "items/medshotno1.wav",     "weapons/flmfire2.wav",     "kelly/bullet_kelly1.wav",
            "kelly/bullet_kelly2.wav",  "kelly/cbar_hitkelly1.wav", "kelly/cbar_hitkelly2.wav",
            "kelly/cbar_hitkelly3.wav", "chicken/ch_idle1.wav",     "chicken/ch_idle2.wav",
            "chicken/ch_alert1.wav",    "chicken/ch_alert2.wav",    "chicken/ch_pain1.wav",
            "chicken/ch_pain2.wav",     "chicken/ch_attack1.wav",   "chicken/ch_attack2.wav",
            "chicken/ch_die1.wav",      "chicken/ch_die2.wav",      "thehand/hnd_attack1.wav",
            "thehand/hnd_headbite.wav", "bull/bu_whip1.wav",       "bull/bu_whip2.wav",
            "bull/bu_whip3.wav",        "bull/bu_gore1.wav",        "bull/bu_gore2.wav",
            "bull/bu_gore3.wav",        "bull/bu_idle1.wav",        "bull/bu_idle2.wav",
            "bull/bu_idle3.wav",        "bull/bu_alert1.wav",       "bull/bu_alert2.wav",
            "bull/bu_alert3.wav",       "bull/bu_alert4.wav",       "bull/bu_pain1.wav",
            "bull/bu_pain2.wav",        "bull/bu_pain3.wav",        "bull/bu_die1.wav",
            "bull/bu_die2.wav",         "bull/bu_die3.wav",         "babykelly/slv_alert1.wav",
            "babykelly/slv_pain1.wav",  "babykelly/slv_die1.wav",   "houndeye/rex_bite1.wav",
            "houndeye/rex_bite2.wav",   "houndeye/rex_bite3.wav",   "franklin/alert1.wav",
            "franklin/attack1.wav",     "franklin/pain1.wav",       "franklin/pain2.wav",
            "franklin/death1.wav",      "franklin/death2.wav",      "franklin/death3.wav",
        };
        static_assert(sizeof(kHungerPaths) / sizeof(kHungerPaths[0]) ==
                      static_cast<std::size_t>(kCommonSoundsBefore145) - kCommonSoundsBefore127);
        if (static_cast<int>(sound) >= kCommonSoundsBefore127 && static_cast<int>(sound) < kCommonSoundsBefore145)
            return kHungerPaths[static_cast<int>(sound) - kCommonSoundsBefore127];
#endif
#if HLDS_WITH(OPFOR)
        // (Opposing Force's again, after They Hunger's.)
        static const char *const kOpforLatePaths[] = {
            "weapons/de_shot1.wav",
            "ctf/bm_flagtaken.wav",
            "ctf/soldier_flagtaken.wav",
            "ctf/civ_flag_capture.wav",
            "ctf/marine_flag_capture.wav",
            "ctf/pow_health_charge.wav",
            "ctf/pow_armor_charge.wav",
            "ctf/pow_backpack.wav",
            "ctf/pow_big_jump.wav",
        };
        static_assert(sizeof(kOpforLatePaths) / sizeof(kOpforLatePaths[0]) ==
                      static_cast<std::size_t>(CommonSound::Count) - kCommonSoundsBefore145);
        if (static_cast<int>(sound) >= kCommonSoundsBefore145)
            return static_cast<int>(sound) < static_cast<int>(CommonSound::Count)
                       ? kOpforLatePaths[static_cast<int>(sound) - kCommonSoundsBefore145]
                       : "";
#endif
#if !HLDS_WITH(OPFOR)
        static_assert(sizeof(kPaths) / sizeof(kPaths[0]) == kCommonSoundsBefore85);
        if (static_cast<int>(sound) >= kCommonSoundsBefore85)
            return "";
#else
        static_assert(sizeof(kPaths) / sizeof(kPaths[0]) == kCommonSoundsBefore127);
#if !HLDS_WITH(HUNGER)
        if (static_cast<int>(sound) >= kCommonSoundsBefore127)
            return "";
#endif
#endif
        return kPaths[static_cast<int>(sound)];
    }

    /// What a sound is called on the card: from its path in the game's
    /// sound folder ("weapons/ric1.wav"), its rate in thousands of samples a
    /// second and whether it loops -- "weapons_ric1.11k". In lower case,
    /// and what is not a letter, a digit, '_' or '-' made '_'; one too long
    /// for a SoundRef keeps its end, the part that tells sounds apart. (The
    /// converter names what it cooks so; the console the common sounds,
    /// which a level does not name, from their stems: kCommonStemsFile.)
    ///
    /// Its stem first: the path so, without ".wav" or the rate. `out`
    /// holds `size`; false if it is too long for it.
    inline bool soundCardStem(const char *gamePath, char *out, std::size_t size)
    {
        std::size_t length = std::strlen(gamePath);
        if (length > 4 && std::strcmp(gamePath + length - 4, ".wav") == 0)
            length -= 4;
        if (length + 1 > size)
            return false;
        for (std::size_t i = 0; i < length; ++i)
        {
            char c = gamePath[i];
            c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
            const bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
            out[i] = plain ? c : '_';
        }
        out[length] = '\0';
        return true;
    }
    /// ... and the name of a stem at a rate. `out` holds
    /// sizeof(SoundRef::name).
    inline void soundCardNameOfStem(const char *stem, int rateK, bool loops, char *out)
    {
        char tail[8];
        int t = 0;
        tail[t++] = '.';
        if (rateK >= 10)
            tail[t++] = static_cast<char>('0' + (rateK / 10) % 10);
        tail[t++] = static_cast<char>('0' + rateK % 10);
        tail[t++] = loops ? 'l' : 'k';
        const std::size_t length = std::strlen(stem);
        const std::size_t most = sizeof(SoundRef::name) - 1 - static_cast<std::size_t>(t);
        const std::size_t from = length > most ? length - most : 0;
        std::size_t n = 0;
        for (std::size_t i = from; i < length; ++i)
            out[n++] = stem[i];
        for (int k = 0; k < t; ++k)
            out[n++] = tail[k];
        out[n] = '\0';
    }
    inline void soundCardName(const char *gamePath, int rateK, bool loops, char *out)
    {
        char stem[256];
        if (!soundCardStem(gamePath, stem, sizeof(stem)))
            stem[0] = '\0';
        soundCardNameOfStem(stem, rateK, loops, out);
    }

    /// The common sounds' stems, on the card (the common archive's): so a
    /// DS need not carry a table of their paths in its program. A
    /// CommonStemsHeader, then `count` records of `recordBytes`, each a
    /// stem (soundCardStem), in CommonSound's order. Stored, not
    /// compressed: one record is read at a time.
    inline constexpr char kCommonStemsFile[] = "snd/commons.hcs";
    inline constexpr char kCommonStemsMagic[4] = {'H', 'C', 'S', 'N'};
    /// (Version 2: records of 40 -- Opposing Force's shock trooper's pains,
    /// "shocktrooper/shock_trooper_pain1", are 32 before their end.)
    inline constexpr std::uint16_t kCommonStemsVersion = 2;
    inline constexpr std::uint16_t kCommonStemBytes = 40;
    struct CommonStemsHeader
    {
        char magic[4];
        std::uint16_t version;
        std::uint16_t count;
        std::uint16_t recordBytes;
        std::uint16_t pad;
    };
    static_assert(sizeof(CommonStemsHeader) == 12);

    /// Whether it is cooked to go round (where its file says, if it says):
    /// then it is only ever played with kSoundLoopOn and kSoundLoopOff. The
    /// egon's hum, for as long as it fires; a nuclear bomb's ticking, for as
    /// long as it is on.
    inline constexpr bool commonSoundLoops(CommonSound sound)
    {
        return sound == CommonSound::EgonRun || sound == CommonSound::NukeTicking ||
               sound == CommonSound::CtfHealthCharge || sound == CommonSound::CtfArmorCharge;
    }

    // How far a sound carries, as the game has it: full volume at the
    // source, nothing at the radius, a straight line between.
    inline constexpr int kRadiusEverywhere = 0; ///< as loud wherever the listener is
    inline constexpr int kRadiusSmall = 500;
    inline constexpr int kRadiusMedium = 800;
    inline constexpr int kRadiusLarge = 1250;

    /// How loud (0..127) something of loudness `volume` (0..127) is, heard
    /// `distance` whole units away, if it carries `radius` units.
    inline int soundGain(int volume, int distance, int radius)
    {
        if (radius <= 0)
            return volume;
        if (distance >= radius)
            return 0;
        return (volume * (radius - distance)) / radius;
    }

    /// Which of a level's sounds are kept in memory while it is played:
    /// `kept[i]` for each of `soundCount`. The common ones, and whatever a
    /// logic record plays. The rest are words of spoken lines, which are
    /// long and said once: those are read off the card as they are spoken.
    inline void soundsKept(const LogicRecord *logic, std::uint32_t logicCount,
                           const LogicSound *logicSounds, std::uint32_t logicSoundCount,
                           std::uint32_t soundCount, bool *kept, const ModelSound *modelSounds = nullptr,
                           std::uint32_t modelSoundCount = 0, const SoundRef *sounds = nullptr,
                           std::uint32_t commons = static_cast<std::uint32_t>(CommonSound::Count))
    {
        for (std::uint32_t i = 0; i < soundCount; ++i)
            kept[i] = false;
        // (`commons`: how many of the map's sounds are the common ones --
        // commonsOf its version. In a map cooked before the latest were
        // common, what comes after its own common ones is its own.)
        for (std::uint32_t i = 0; i < soundCount && i < commons; ++i)
            kept[i] = true;
        for (std::uint32_t i = 0; i < logicCount; ++i)
        {
            if (logic[i].kind == static_cast<std::uint8_t>(LogicKind::Ambient) &&
                logic[i].extra[3] == 0 && logic[i].extra[0] < soundCount)
                kept[logic[i].extra[0]] = true;
            // (A spark's sounds, two to a word.)
            if (logic[i].kind == static_cast<std::uint8_t>(LogicKind::Spark))
            {
                for (std::uint32_t n = 0; n < logic[i].extra[3] && n < 6; ++n)
                {
                    const std::uint32_t sound = (logic[i].extra[n / 2] >> (n % 2 * 16)) & 0xFFFF;
                    if (sound < soundCount)
                        kept[sound] = true;
                }
            }
        }
        // (What the map's models sound like as they move.)
        for (std::uint32_t i = 0; modelSounds != nullptr && i < modelSoundCount; ++i)
        {
            if (modelSounds[i].sound < soundCount)
                kept[modelSounds[i].sound] = true;
        }
        for (std::uint32_t i = 0; i < logicSoundCount; ++i)
        {
            // (An ambient_generic's is its AmbientRamp: its sound is its own
            // record's, above.)
            if (i < logicCount && logic[i].kind == static_cast<std::uint8_t>(LogicKind::Ambient))
                continue;
            if (logicSounds[i].move < soundCount)
                kept[logicSounds[i].move] = true;
            if (logicSounds[i].stop < soundCount)
                kept[logicSounds[i].stop] = true;
            if (logicSounds[i].locked < soundCount)
                kept[logicSounds[i].locked] = true;
            if (logicSounds[i].unlocked < soundCount)
                kept[logicSounds[i].unlocked] = true;
        }
        // (Not a weapon's the map has not: read when it is first played.)
        for (std::uint32_t i = 0; sounds != nullptr && i < soundCount; ++i)
        {
            if (soundLazy(sounds[i]))
                kept[i] = false;
        }
    }

    /// What kind of thing a sound is: each kind has its own share of the
    /// voices, its own place in the order of who gives way to whom, and its
    /// own volume (HlMixer.hpp). The music is beside these.
    enum class SoundLayer : std::uint8_t
    {
        Player,   ///< the player's own: their gun, their pain, what they pick up
        World,    ///< monsters, doors, blasts: whatever has a place
        Voice,    ///< spoken lines
        Ambience, ///< the loops of a place
        Ui,       ///< the menu
        Count
    };

    struct SoundEvent
    {
        std::uint16_t sound = kNoSound; ///< into the level's Sounds; or a sentence, with kSoundSentence
        std::uint8_t volume = 127;
        std::uint8_t flags = 0;         ///< kSound*
        std::int16_t radius = kRadiusLarge;
        fx pos[3] = {0, 0, 0};
        SoundLayer layer = SoundLayer::World;
        std::uint8_t pitch = 100; ///< percent of the speed it was recorded at
        std::uint16_t tag = 0;    ///< with kSoundLoopOn / kSoundLoopOff: whose loop it is
    };
    inline constexpr std::uint8_t kSoundHere = 1;     ///< at the listener: no place, no fading
    inline constexpr std::uint8_t kSoundSentence = 2; ///< `sound` is an index into Sentences
    /// What something makes for as long as it moves: goes round (if the
    /// sound is one that does) until kSoundLoopOff is heard with its tag.
    inline constexpr std::uint8_t kSoundLoopOn = 4;
    inline constexpr std::uint8_t kSoundLoopOff = 8; ///< `sound` is not looked at
    /// The first sound of where a round lands (HlMonsters.hpp's
    /// bulletImpact): the sounds of no more than kMaxImpactSounds of those
    /// are heard a tick.
    inline constexpr std::uint8_t kSoundImpact = 16;
    inline constexpr int kMaxImpactSounds = 2;
    /// Played once by a logic record (an ambient_generic): `tag` is the
    /// record's, for the sound's own use alone (its pitch and volume may
    /// move as it plays: HlSoundRamp.hpp).
    inline constexpr std::uint8_t kSoundLogic = 32;
    /// `sound` (into Sounds, not a sentence) is a line its speaker (`tag`,
    /// kSoundTagActor) says on their voice: a word of a scene (a model's
    /// 1008 event, the game's CHAN_VOICE), said as a one-word line -- not a
    /// world sound, which any other could take the place of.
    inline constexpr std::uint8_t kSoundSpoken = 64;
    /// The player's own line (the suit's): no one else's takes its place.
    inline constexpr std::uint8_t kSoundOwn = 128;
    /// A loop's tag is its logic record's; one an actor makes as it goes
    /// (an osprey's rotors) is this and the actor's number. Heard again while
    /// it goes round, a loop is moved to where it is now, not started again.
    inline constexpr std::uint16_t kSoundTagActor = 0x8000;
    /// An egon's sounds (its wind-up, which a let-go cuts short, and its
    /// hum): 0x7FE0 and on, two for each firer -- 0 this console's player,
    /// 1 + n player n of a match. Past any logic record's number.
    inline constexpr std::uint16_t soundTagEgon(int owner, bool hum)
    {
        return static_cast<std::uint16_t>(0x7FE0 + owner * 2 + (hum ? 1 : 0));
    }
    /// The charging of this console's player's power-up, health's or
    /// armour's (Capture the Flag): just before the egons'.
    inline constexpr std::uint16_t soundTagCharge(bool armour) { return armour ? 0x7FDF : 0x7FDE; }

    inline constexpr int kMaxSoundEvents = 24;

    /// What has been heard since the queue was last emptied. More than it
    /// holds in one tick are dropped: nobody hears the twenty-fifth thing.
    /// But a loop's start or stop is never what is dropped while there is
    /// a sound heard once to give up for it: a lost stop goes round for ever.
    struct SoundQueue
    {
        SoundEvent events[kMaxSoundEvents];
        int count = 0;
        /// How many of the CommonSounds the map has (an older map has fewer:
        /// kCommonSoundsBefore30); one it has not is not heard.
        std::uint16_t commons = static_cast<std::uint16_t>(CommonSound::Count);
        /// How many have been lost to a full queue since the map began: the
        /// one too many, or the one given up for a loop's (the readout).
        std::uint32_t dropped = 0;

        void add(std::uint16_t sound, const fx *pos, int volume, int radius, std::uint8_t flags = 0,
                 int pitch = 100, std::uint16_t tag = 0)
        {
            if (sound == kNoSound && !(flags & kSoundLoopOff))
                return;
            if (count >= kMaxSoundEvents)
            {
                ++dropped;
                if (!makeRoom(flags))
                    return;
            }
            SoundEvent &event = events[count++];
            event.sound = sound;
            event.volume = static_cast<std::uint8_t>(volume < 0 ? 0 : (volume > 127 ? 127 : volume));
            event.flags = pos == nullptr ? static_cast<std::uint8_t>(flags | kSoundHere) : flags;
            event.radius = static_cast<std::int16_t>(radius);
            for (int i = 0; i < 3; ++i)
                event.pos[i] = pos != nullptr ? pos[i] : 0;
            // (0: not said, which is as it was recorded.)
            event.pitch = static_cast<std::uint8_t>(pitch <= 0 ? 100 : (pitch > 255 ? 255 : pitch));
            event.tag = tag;
            // What is spoken is a voice; what is heard at the listener is
            // the player's own; the rest is the world's.
            event.layer = (flags & (kSoundSentence | kSoundSpoken)) ? SoundLayer::Voice
                                                   : (pos == nullptr ? SoundLayer::Player : SoundLayer::World);
        }
        void add(CommonSound sound, const fx *pos, int volume = 127, int radius = kRadiusLarge, int pitch = 100)
        {
            if (static_cast<std::uint16_t>(sound) >= commons)
                return;
            add(static_cast<std::uint16_t>(sound), pos, volume, radius, 0, pitch);
        }
        /// Full, and something with `flags` to be put in: the latest sound
        /// heard once is given up for a loop's start or stop -- or, for a
        /// stop, the latest start if there is nothing else. What comes after
        /// it moves up one, so a stop still comes after its own start.
        bool makeRoom(std::uint8_t flags)
        {
            if (!(flags & (kSoundLoopOn | kSoundLoopOff)))
                return false;
            constexpr std::uint8_t kKept = kSoundLoopOn | kSoundLoopOff | kSoundSentence | kSoundSpoken;
            int gone = count - 1;
            while (gone >= 0 && (events[gone].flags & kKept))
                --gone;
            if (gone < 0 && (flags & kSoundLoopOff))
            {
                gone = count - 1;
                while (gone >= 0 && !(events[gone].flags & kSoundLoopOn))
                    --gone;
            }
            if (gone < 0)
                return false;
            for (int i = gone; i + 1 < count; ++i)
                events[i] = events[i + 1];
            --count;
            return true;
        }
        bool heard(std::uint16_t sound) const
        {
            for (int i = 0; i < count; ++i)
            {
                if (events[i].sound == sound && !(events[i].flags & kSoundSentence))
                    return true;
            }
            return false;
        }
        bool heard(CommonSound sound) const { return heard(static_cast<std::uint16_t>(sound)); }
        /// Whether the sounds of another impact can be heard this tick
        /// (kSoundImpact).
        bool impactRoom() const
        {
            int impacts = 0;
            for (int i = 0; i < count; ++i)
                impacts += (events[i].flags & kSoundImpact) ? 1 : 0;
            return impacts < kMaxImpactSounds;
        }
    };
} // namespace hldata
