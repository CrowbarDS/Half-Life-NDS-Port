#pragma once

// How hard Opposing Force is: the three columns of its skillopfor.cfg (read
// by the game after skill.cfg, whose numbers it keeps), every number of it,
// by the name it has there. Its own people, Race X and its weapons; what
// Half-Life has of the rest is HlSkill.hpp's.
//
// Only the Opposing Force families (HlOpfor.hpp) include it: none of it is
// in a DS's program. Typed in from gearbox/skillopfor.cfg; test_skill checks
// it against the file.
// std-only and inline: the host tests run it.

#include "HlSkill.hpp"

namespace hldata
{
    struct SkillOpfor
    {
        int otisHealth = 0; ///< sk_otis_health
        int pitdroneHealth = 0; ///< sk_pitdrone_health
        int pitdroneDmgBite = 0; ///< sk_pitdrone_dmg_bite
        int pitdroneDmgWhip = 0; ///< sk_pitdrone_dmg_whip
        int pitdroneDmgSpit = 0; ///< sk_pitdrone_dmg_spit
        int hgruntAllyHealth = 0; ///< sk_hgrunt_ally_health
        int hgruntAllyKick = 0; ///< sk_hgrunt_ally_kick
        int hgruntAllyPellets = 0; ///< sk_hgrunt_ally_pellets
        int hgruntAllyGspeed = 0; ///< sk_hgrunt_ally_gspeed
        int medicAllyHealth = 0; ///< sk_medic_ally_health
        int medicAllyKick = 0; ///< sk_medic_ally_kick
        int medicAllyGspeed = 0; ///< sk_medic_ally_gspeed
        int medicAllyHeal = 0; ///< sk_medic_ally_heal
        int torchAllyHealth = 0; ///< sk_torch_ally_health
        int torchAllyKick = 0; ///< sk_torch_ally_kick
        int torchAllyGspeed = 0; ///< sk_torch_ally_gspeed
        int massassinHealth = 0; ///< sk_massassin_health
        int massassinKick = 0; ///< sk_massassin_kick
        int massassinGspeed = 0; ///< sk_massassin_gspeed
        int shocktrooperHealth = 0; ///< sk_shocktrooper_health
        int shocktrooperKick = 0; ///< sk_shocktrooper_kick
        int shocktrooperGspeed = 0; ///< sk_shocktrooper_gspeed
        int shocktrooperMaxcharge = 0; ///< sk_shocktrooper_maxcharge
        int shocktrooperRchgspeed = 0; ///< sk_shocktrooper_rchgspeed
        int cleansuitScientistHealth = 0; ///< sk_cleansuit_scientist_health
        int cleansuitScientistHeal = 0; ///< sk_cleansuit_scientist_heal
        int voltigoreHealth = 0; ///< sk_voltigore_health
        int voltigoreDmgPunch = 0; ///< sk_voltigore_dmg_punch
        int voltigoreDmgBeam = 0; ///< sk_voltigore_dmg_beam
        int babyvoltigoreHealth = 0; ///< sk_babyvoltigore_health
        int babyvoltigoreDmgPunch = 0; ///< sk_babyvoltigore_dmg_punch
        int pitwormHealth = 0; ///< sk_pitworm_health
        int pitwormDmgSwipe = 0; ///< sk_pitworm_dmg_swipe
        int pitwormDmgBeam = 0; ///< sk_pitworm_dmg_beam
        int genewormHealth = 0; ///< sk_geneworm_health
        int genewormDmgSpit = 0; ///< sk_geneworm_dmg_spit
        int genewormDmgHit = 0; ///< sk_geneworm_dmg_hit
        int zombieBarneyHealth = 0; ///< sk_zombie_barney_health
        int zombieBarneyDmgOneSlash = 0; ///< sk_zombie_barney_dmg_one_slash
        int zombieBarneyDmgBothSlash = 0; ///< sk_zombie_barney_dmg_both_slash
        int zombieSoldierHealth = 0; ///< sk_zombie_soldier_health
        int zombieSoldierDmgOneSlash = 0; ///< sk_zombie_soldier_dmg_one_slash
        int zombieSoldierDmgBothSlash = 0; ///< sk_zombie_soldier_dmg_both_slash
        int gonomeHealth = 0; ///< sk_gonome_health
        int gonomeDmgOneSlash = 0; ///< sk_gonome_dmg_one_slash
        int gonomeDmgGuts = 0; ///< sk_gonome_dmg_guts
        int gonomeDmgOneBite = 0; ///< sk_gonome_dmg_one_bite
        int shockroachHealth = 0; ///< sk_shockroach_health
        int shockroachDmgBite = 0; ///< sk_shockroach_dmg_bite
        int shockroachLifespan = 0; ///< sk_shockroach_lifespan
        int plrPipewrench = 0; ///< sk_plr_pipewrench
        int plrKnife = 0; ///< sk_plr_knife
        int plrGrapple = 0; ///< sk_plr_grapple
        int plrEagle = 0; ///< sk_plr_eagle
        int plr762Bullet = 0; ///< sk_plr_762_bullet
        int plr556Bullet = 0; ///< sk_plr_556_bullet
        int plrDisplacerSelf = 0; ///< sk_plr_displacer_self
        int plrDisplacerOther = 0; ///< sk_plr_displacer_other
        int plrDisplacerRadius = 0; ///< sk_plr_displacer_radius
        int plrShockroachs = 0; ///< sk_plr_shockroachs
        int plrShockroachm = 0; ///< sk_plr_shockroachm
        int plrSpore = 0; ///< sk_plr_spore
    };

    /// skillopfor.cfg's values: [0] easy, [1] medium, [2] hard.
    inline constexpr SkillOpfor kSkillOpfor[3] = {
        {
            .otisHealth = 35,
            .pitdroneHealth = 40,
            .pitdroneDmgBite = 15,
            .pitdroneDmgWhip = 25,
            .pitdroneDmgSpit = 10,
            .hgruntAllyHealth = 50,
            .hgruntAllyKick = 10,
            .hgruntAllyPellets = 5,
            .hgruntAllyGspeed = 600,
            .medicAllyHealth = 50,
            .medicAllyKick = 10,
            .medicAllyGspeed = 600,
            .medicAllyHeal = 200,
            .torchAllyHealth = 50,
            .torchAllyKick = 10,
            .torchAllyGspeed = 600,
            .massassinHealth = 50,
            .massassinKick = 15,
            .massassinGspeed = 400,
            .shocktrooperHealth = 50,
            .shocktrooperKick = 5,
            .shocktrooperGspeed = 400,
            .shocktrooperMaxcharge = 8,
            .shocktrooperRchgspeed = 1,
            .cleansuitScientistHealth = 20,
            .cleansuitScientistHeal = 25,
            .voltigoreHealth = 320,
            .voltigoreDmgPunch = 30,
            .voltigoreDmgBeam = 40,
            .babyvoltigoreHealth = 60,
            .babyvoltigoreDmgPunch = 10,
            .pitwormHealth = 70,
            .pitwormDmgSwipe = 30,
            .pitwormDmgBeam = 10,
            .genewormHealth = 70,
            .genewormDmgSpit = 10,
            .genewormDmgHit = 20,
            .zombieBarneyHealth = 50,
            .zombieBarneyDmgOneSlash = 10,
            .zombieBarneyDmgBothSlash = 25,
            .zombieSoldierHealth = 60,
            .zombieSoldierDmgOneSlash = 10,
            .zombieSoldierDmgBothSlash = 25,
            .gonomeHealth = 85,
            .gonomeDmgOneSlash = 10,
            .gonomeDmgGuts = 10,
            .gonomeDmgOneBite = 7,
            .shockroachHealth = 10,
            .shockroachDmgBite = 5,
            .shockroachLifespan = 10,
            .plrPipewrench = 20,
            .plrKnife = 10,
            .plrGrapple = 25,
            .plrEagle = 34,
            .plr762Bullet = 100,
            .plr556Bullet = 15,
            .plrDisplacerSelf = 5,
            .plrDisplacerOther = 250,
            .plrDisplacerRadius = 300,
            .plrShockroachs = 10,
            .plrShockroachm = 15,
            .plrSpore = 50,
        },
        {
            .otisHealth = 35,
            .pitdroneHealth = 40,
            .pitdroneDmgBite = 25,
            .pitdroneDmgWhip = 35,
            .pitdroneDmgSpit = 10,
            .hgruntAllyHealth = 50,
            .hgruntAllyKick = 10,
            .hgruntAllyPellets = 5,
            .hgruntAllyGspeed = 600,
            .medicAllyHealth = 50,
            .medicAllyKick = 10,
            .medicAllyGspeed = 600,
            .medicAllyHeal = 120,
            .torchAllyHealth = 50,
            .torchAllyKick = 10,
            .torchAllyGspeed = 600,
            .massassinHealth = 50,
            .massassinKick = 25,
            .massassinGspeed = 600,
            .shocktrooperHealth = 50,
            .shocktrooperKick = 10,
            .shocktrooperGspeed = 600,
            .shocktrooperMaxcharge = 8,
            .shocktrooperRchgspeed = 1,
            .cleansuitScientistHealth = 20,
            .cleansuitScientistHeal = 25,
            .voltigoreHealth = 320,
            .voltigoreDmgPunch = 40,
            .voltigoreDmgBeam = 50,
            .babyvoltigoreHealth = 60,
            .babyvoltigoreDmgPunch = 15,
            .pitwormHealth = 90,
            .pitwormDmgSwipe = 40,
            .pitwormDmgBeam = 15,
            .genewormHealth = 90,
            .genewormDmgSpit = 20,
            .genewormDmgHit = 30,
            .zombieBarneyHealth = 50,
            .zombieBarneyDmgOneSlash = 20,
            .zombieBarneyDmgBothSlash = 40,
            .zombieSoldierHealth = 60,
            .zombieSoldierDmgOneSlash = 20,
            .zombieSoldierDmgBothSlash = 40,
            .gonomeHealth = 85,
            .gonomeDmgOneSlash = 20,
            .gonomeDmgGuts = 10,
            .gonomeDmgOneBite = 14,
            .shockroachHealth = 10,
            .shockroachDmgBite = 10,
            .shockroachLifespan = 10,
            .plrPipewrench = 20,
            .plrKnife = 10,
            .plrGrapple = 25,
            .plrEagle = 34,
            .plr762Bullet = 100,
            .plr556Bullet = 15,
            .plrDisplacerSelf = 5,
            .plrDisplacerOther = 250,
            .plrDisplacerRadius = 300,
            .plrShockroachs = 10,
            .plrShockroachm = 15,
            .plrSpore = 50,
        },
        {
            .otisHealth = 35,
            .pitdroneHealth = 110,
            .pitdroneDmgBite = 25,
            .pitdroneDmgWhip = 35,
            .pitdroneDmgSpit = 15,
            .hgruntAllyHealth = 50,
            .hgruntAllyKick = 5,
            .hgruntAllyPellets = 3,
            .hgruntAllyGspeed = 600,
            .medicAllyHealth = 50,
            .medicAllyKick = 5,
            .medicAllyGspeed = 600,
            .medicAllyHeal = 75,
            .torchAllyHealth = 50,
            .torchAllyKick = 5,
            .torchAllyGspeed = 600,
            .massassinHealth = 80,
            .massassinKick = 25,
            .massassinGspeed = 800,
            .shocktrooperHealth = 80,
            .shocktrooperKick = 10,
            .shocktrooperGspeed = 800,
            .shocktrooperMaxcharge = 8,
            .shocktrooperRchgspeed = 1,
            .cleansuitScientistHealth = 20,
            .cleansuitScientistHeal = 25,
            .voltigoreHealth = 450,
            .voltigoreDmgPunch = 50,
            .voltigoreDmgBeam = 60,
            .babyvoltigoreHealth = 120,
            .babyvoltigoreDmgPunch = 20,
            .pitwormHealth = 100,
            .pitwormDmgSwipe = 50,
            .pitwormDmgBeam = 20,
            .genewormHealth = 100,
            .genewormDmgSpit = 30,
            .genewormDmgHit = 40,
            .zombieBarneyHealth = 100,
            .zombieBarneyDmgOneSlash = 20,
            .zombieBarneyDmgBothSlash = 40,
            .zombieSoldierHealth = 120,
            .zombieSoldierDmgOneSlash = 20,
            .zombieSoldierDmgBothSlash = 40,
            .gonomeHealth = 160,
            .gonomeDmgOneSlash = 20,
            .gonomeDmgGuts = 15,
            .gonomeDmgOneBite = 14,
            .shockroachHealth = 20,
            .shockroachDmgBite = 10,
            .shockroachLifespan = 10,
            .plrPipewrench = 20,
            .plrKnife = 10,
            .plrGrapple = 25,
            .plrEagle = 34,
            .plr762Bullet = 100,
            .plr556Bullet = 15,
            .plrDisplacerSelf = 5,
            .plrDisplacerOther = 250,
            .plrDisplacerRadius = 300,
            .plrShockroachs = 10,
            .plrShockroachm = 15,
            .plrSpore = 50,
        },
    };

    /// The values of `level` (kSkill*): MEDIUM for anything else, as
    /// skillData's.
    constexpr const SkillOpfor &skillOpfor(int level)
    {
        return kSkillOpfor[level >= kSkillEasy && level <= kSkillHard ? level - 1 : kSkillMedium - 1];
    }
} // namespace hldata
