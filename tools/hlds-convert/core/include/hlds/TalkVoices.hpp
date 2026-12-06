#pragma once

// The names of Opposing Force's talk groups (the game's sentences.txt), by
// voice and slot (HlLevel.hpp: kVoiceOtis on, and their slots). The
// converter's alone: the console knows only which slots each voice has
// (kOpForVoiceSlots), which a host test holds to these.

#include "HlLevel.hpp"

namespace hlds
{
    /// The group of `voice` (one of Opposing Force's) in `slot`, "!" before a
    /// line said as it is; null for none.
    inline const char *opForTalkGroup(int voice, int slot)
    {
        using namespace hldata;
        // (Otis's are Barney's: OT_ for BA_.)
        static const char *const kOtis[kTalkSlots] = {
            "OT_ANSWER", "OT_QUESTION", "OT_IDLE", "OT_STARE", "OT_OK",     "OT_WAIT",   "OT_STOP",   "OT_SCARED",
            "OT_HELLO",  nullptr,       nullptr,   nullptr,    "!OT_CUREA", "!OT_CUREB", "!OT_CUREC", "OT_SMELL",
            "OT_WOUND",  "OT_MORTAL",   nullptr,   "OT_ATTACK", "OT_MAD",   "OT_SHOT",   "OT_KILL"};
        // (The allies' cure is one group for all three of the player's hurts;
        // their NOSHOOT the game leaves out: its lines are not for that.)
        static const char *const kAlly[kTalkSlots] = {
            "FG_ANSWER", "FG_QUESTION", "FG_IDLE", "FG_STARE", "FG_OK",     "FG_WAIT",  "FG_STOP",  "FG_SCARED",
            "FG_HELLO",  nullptr,       nullptr,   nullptr,    "FG_CURE",   "FG_CURE",  "FG_CURE",  "FG_SMELL",
            "FG_WOUND",  "FG_MORTAL",   "FG_POK",  "FG_ATTACK", "FG_MAD",   "FG_SHOT",  "FG_KILL"};
        // (Fighting: the soldiers' calls, by kSpeak*.)
        static const char *const kAllyCombat[kSpeechGroups] = {"FG_GREN",  "FG_ALERT", "FG_COVER",  "FG_THROW",
                                                               "FG_TAUNT", "FG_CHARGE", "FG_IDLE",  "FG_QUEST",
                                                               "FG_ANSWER", "FG_CLEAR", "FG_CHECK", "FG_MONSTER"};
        static const char *const kAllyCalls[5] = {"MG_HEAL", "MG_NOTHEAL", "TG_OPEN", "TG_NOTOPEN", "TG_CUTIT"};
        // (The drill sergeant's: Barney's slots, DR_ for BA_ -- of which the
        // game's sentences have only DR_POK; the rest say nothing.)
        static const char *const kDrill[kTalkSlots] = {
            "DR_ANSWER", "DR_QUESTION", "DR_IDLE", "DR_STARE",  "DR_OK",     "DR_WAIT",   "DR_STOP",   "DR_SCARED",
            "DR_HELLO",  nullptr,       nullptr,   "DR_PQUEST", "!DR_CUREA", "!DR_CUREB", "!DR_CUREC", "DR_SMELL",
            "DR_WOUND",  "DR_MORTAL",   "DR_POK",  "DR_ATTACK", "DR_MAD",    "DR_SHOT",   "DR_KILL"};
        // (The recruits': likewise RC_, of which the game's sentences have
        // none at all.)
        static const char *const kRecruit[kTalkSlots] = {
            "RC_ANSWER", "RC_QUESTION", "RC_IDLE", "RC_STARE",  "RC_OK",     "RC_WAIT",   "RC_STOP",   "RC_SCARED",
            "RC_HELLO",  nullptr,       nullptr,   "RC_PQUEST", "!RC_CUREA", "!RC_CUREB", "!RC_CUREC", "RC_SMELL",
            "RC_WOUND",  "RC_MORTAL",   "RC_POK",  "RC_ATTACK", "RC_MAD",    "RC_SHOT",   "RC_KILL"};
        static const char *const kTrooper[kSpeechGroups] = {"ST_GREN",  "ST_ALERT", "ST_COVER", "ST_THROW",
                                                            "ST_TAUNT", "ST_CHARGE", "ST_IDLE", "ST_QUEST",
                                                            "ST_ANSWER", "ST_CLEAR", "ST_CHECK", "ST_MONST"};
        if (slot < 0 || slot >= kTalkSlots)
            return nullptr;
        switch (voice)
        {
        case kVoiceOtis: return kOtis[slot];
        case kVoiceAlly: return kAlly[slot];
        case kVoiceAllyCombat: return slot < kSpeechGroups ? kAllyCombat[slot] : nullptr;
        case kVoiceAllyCalls: return slot < 5 ? kAllyCalls[slot] : nullptr;
        case kVoiceTrooper: return slot < kSpeechGroups ? kTrooper[slot] : nullptr;
        case kVoiceDrill: return kDrill[slot];
        case kVoiceRecruit: return kRecruit[slot];
        default: return nullptr;
        }
    }

    /// Each Opposing Force voice's people, by the model they are drawn
    /// with: a map with one of these has that voice's lines.
    inline bool opForVoiceOfModel(int voice, const std::string &model)
    {
        using namespace hldata;
        const bool ally = model.rfind("hgrunt_opfor", 0) == 0 || model.rfind("hgrunt_medic", 0) == 0 ||
                          model.rfind("hgrunt_torch", 0) == 0;
        switch (voice)
        {
        case kVoiceOtis: return model.rfind("otis", 0) == 0;
        case kVoiceAlly:
        case kVoiceAllyCombat: return ally;
        case kVoiceAllyCalls: return model.rfind("hgrunt_medic", 0) == 0 || model.rfind("hgrunt_torch", 0) == 0;
        case kVoiceTrooper: return model.rfind("strooper", 0) == 0;
        case kVoiceDrill: return model == "drill";
        case kVoiceRecruit: return model == "recruit";
        default: return false;
        }
    }
} // namespace hlds
