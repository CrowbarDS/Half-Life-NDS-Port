#include "global_header.hpp"

#include <cstdio>
#include <cstdlib>

#include "ui/Menu.hpp"
#include "ui/UiText.hpp"
#include "ui/AchText.hpp"
#include "HlFullGuest.hpp"
#include "HlNetNext.hpp"

#include "HlCommands.hpp"
#include "HlRemap.hpp"
#include "HlSkill.hpp"
#include "Achievements.hpp"
#include "Global.hpp"
#include "Guard.hpp"
#include "Overlay.hpp"
// (ONLINE SETTINGS' and SERVER SETTINGS' alone: in the front end's overlay,
// as their pages are.)
#ifndef HLDS_CHILD
#define HL_WIFI_SLOTS_CODE HL_OVL_CODE(front)
#define HL_INI_CODE HL_OVL_CODE(front)
#endif
#include "HlWifiSlots.hpp"
#include "HlRelay.hpp"
#include "Settings.hpp"
#include "platform/Slot2.hpp"
#include "audio/Arm7Audio.hpp"
#include "audio/DspAudio.hpp"
#include "game/Input.hpp"
#include "audio/Sound.hpp"
#include "audio/Voice.hpp"
#include "data/LevelFile.hpp"
#include "game/SaveGame.hpp"
#include "game/Version.hpp"
#include "net/DlHost.hpp"
#include "net/DlSend.hpp"
#include "net/NetGame.hpp"
#include "net/NetRelay.hpp"
#include "net/OnlineDll.hpp"
#include "net/Seeker.hpp"
#include "render/BottomScreen.hpp"
#include "render/Camera.hpp"
#include "render/HudDraw.hpp"
#include "render/MapCard.hpp"
#include "render/ProfileView.hpp"
#include "ui/Keyboard.hpp"
#include "ui/TouchCanvas.hpp"

#ifndef HLDS_CHILD
#include <dswifi9.h>
#include <new>

#include "net/NetLink.hpp"
#endif

// (A DS is short of memory, and a console sent the game shorter (HlGuest.hpp);
// and nothing here is drawn but when it changes: made small. After what is
// included, which others share.)
#pragma GCC optimize("Os")

// The front end's own (the title, multiplayer, the lobby): in its overlay,
// HL_OVL_CODE(front), each reached through a gate of the same name that
// reads the overlay in -- a halt naming it if a map holds its memory.
#if HL_OVL_COUNT > 0
#define HL_MENU_FRONT()                                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        ::hlrt::ovl::load(::hlrt::ovl::Id::Front);                                                                     \
        HL_OVL_GATE(Front);                                                                                            \
    } while (0)
#else
#define HL_MENU_FRONT() ((void)0)
#endif

namespace hlrt
{
    Menu menu;

    namespace
    {
        using namespace hldata;

        // (A row's kind and what it is, in a byte and two: the tables of
        // rows are many.)
        enum class Kind : std::uint8_t
        {
            Button,
            Value,  ///< shows a setting; a press changes it
            Slider,
        };
        enum Id : std::uint16_t
        {
            kResume,
            kEndMatch,
            kHandLeft,     ///< a console sent the game: which hand it is played with
            kHandRight,
            kSave,
            kSaveGame,
            kLoadGame,
            kContinue,
            kYes,
            kNo,
            kSlot, ///< a line of the list (which, by its row)
            kNewGame,
            kOptions,
            kCommand,
            kDsp, ///< the room effects
            kOutput,
            kQuality,
            kMusic,
            kEffects,
            kVoices,
            kAmbience,
            kFocus, ///< the dialogue focus
            kReadout,
            kHand,
            kControls,
            kScheme,
            kPadSide,
            kPadUp,
            kMultiplayer,
            kNetHost,
            kNetJoin,
            kNetMap,
            kNetFrags,
            kNetMinutes,
            kNetSkill,
            kNetStart,
            kNetFound, ///< a game found (which, by its row)
            kLeave,
            kBob,
            kBack,
            kGraphics,
            kFog,
            kFogStrength,
            kFogDistance,
            kFogColour,
            kModelDetail,
            kWorldDetail,
            kModelLimit,
            kFavour,
            kDebris,
            kDrawDistance,
            kDsiLight,
            kWater,
            kScreen,
            kDuck,
            kWalk,
            kJumpButton,
            kTapJump,
            kTapUse,
            kCrouchJump,
            kSprayWay, ///< where a match's SPRAY is (kSpray*)
            kUseMarks, ///< brackets round what USE would take
            kLockOn,   ///< ... and Lock-On
            kLockWay,  ///< ... and where its LOCK is (kLock*)
            kButtons,
            kTouchAim,
            kAimSpeed,
            kPitchSpeed,
            kInvert,
            kFirmness,
            kFirmPress,
            kKey,     ///< an action's button (which, by its row: buttonActions)
            kMore,    ///< the buttons' other screen
            kResetKeys,
            kAutoaim,
            kAchievementsOpen,
            kPopups,       ///< the achievements' pop-ups (a setting)
            kAutosave,     ///< the game's own save (a setting)
            kHideMapName,  ///< the map's name left off the loading screen (a setting)
            kVibration,    ///< how hard a Rumble Pak's motor goes (a setting)
            kCheats,       ///< the COMMAND line's cheats let through (a setting)
            kKeyboard,     ///< where the touch keyboard's letters are (a setting)
            kPlayGame,     ///< NEW GAME's: the game itself
            kGameTraining, ///< ... the Hazard Course
            kGameUplink,   ///< ... Half-Life: Uplink
            kNewSkill,     ///< ... and how hard (its value row)
            kQuit,         ///< the title's: back to whatever started the game
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
            kOtherVersion, ///< ... and Half-Life's other version, of a card with both
#endif
            kSendDemo,     ///< MULTIPLAYER's: a demo sent to a console without the game
            kDemoUplink,
            kDemoHazard,
            kDemoSend,
            kDemoContinue,
            kDemoRestart,
            kDemoNew,      ///< ... or, nothing held, its start (Uplink: at the difficulty above)
            kStopDemo,
            kProfile,      ///< ... the player's name, model, colours and spray
            kProfName,     ///< PROFILE's: the name the others see
            kProfModel,
            kProfTop,      ///< ... the model's top colour (a slider of hues)
            kProfBottom,
            kProfSpray,    ///< ... the logo sprayed (into ui/logos.hic)
            kProfSprayColour,
            kNetMode,      ///< HOST's MATCH: deathmatch or teamplay
            kNetMost,      ///< ... how many may play
            kNetStay,      ///< ... weapons stay
            kNetFall,      ///< ... fall damage
            kNetFriendly,  ///< ... friendly fire
            kNetLamp,      ///< ... the flashlight allowed
            kNetAim,       ///< ... autoaim
            kNetVoice,     ///< ... talking (online)
            kSpray,        ///< the match's pause page: SPRAY (TALK in its place on the touch screen)
            kMic,          ///< ... the open microphone, on or off (the player's own)
            kNetGuests,    ///< ... consoles without the game let in
            kNetChat,      ///< NEXT MAP's: how long a match's scores are shown
            kNetTotals,    ///< ... a lobby's matches added up
            kNetNext,      ///< ... how the next map is chosen
            kNetVoteTime,  ///< ... how long a vote stays open
            kRotPick,      ///< ... Rotation's: the map to add
            kRotAdd,       ///< ... that map put at the end
            kRotUp,        ///< ... the one chosen moved up,
            kRotDown,      ///< ... down,
            kRotOut,       ///< ... or taken off
            kRotItem,      ///< ... the list itself: this and the next kRotationMost - 1
            kRotItemLast = kRotItem + kRotationMost - 1,
            kNetTeam,      ///< PLAYERS': the team this console's player would be on
            kSeat,         ///< ... a player's place (which, by its row)
            kDlSeat,       ///< SEND THE GAME's: a console that has come for it (which, by its row)
            kStartSeat,    ///< STARTING's: a player, and how far it has got (which, by its row)
            kNetOnline,    ///< MULTIPLAYER's: a game over the Internet, through the relay
            kNetHostOnline, ///< ONLINE's: host one
            kNetJoinOnline, ///< ... or look for one
            kNetCancelConnect, ///< CONNECTING's: give up going online
            kNetWifi,          ///< ONLINE's: ONLINE SETTINGS
            kNetServer,        ///< ... SERVER SETTINGS
            kWifiSearch,       ///< ONLINE SETTINGS': SEARCH FOR PLAYERS
            kPlayOnline,       ///< the pause page's: PLAY ONLINE
            kServerHost,       ///< SERVER SETTINGS': the relay's name or address
            kServerPort,
            kWifiSlotRow,      ///< ONLINE SETTINGS': a connection (which, by its row)
            kWifiNetwork,      ///< a connection's: its network
            kWifiKind,         ///< ... what it is protected by (open, WEP, WPA)
            kWifiKey,
            kWifiAddress,
            kWifiMask,
            kWifiGateway,
            kWifiDns1,
            kWifiCopy,         ///< ... one of the console's own copied in
            kWifiAp,           ///< the networks heard: one (which, by its row)
            kWifiApDsi,        ///< ... one a DS cannot join (WPA)
            kWifiTypeName,     ///< ... none of them: its name typed
            kWifiConsoleSlot,  ///< the console's own: one (which, by its row)
            kWifiConsoleDsi,   ///< ... one a DS cannot join (WPA)
            kChat,             ///< the match's pause page: CHAT
            kNetIdle,          ///< HOST's MATCH: players doing nothing sent away after
            kNetJoinOn,        ///< ... one who comes while the match is on: asked about, or not let in
            kNetWatch,         ///< PLAYERS' and the lobby's: whether this console's player plays or watches
            kNetContinue,      ///< HOST's MATCH, a mission's: from its last checkpoint
#if HLDS_WITH(DECAY)
            kNetCharacter,     ///< ... and the lobby's: which of the two this console's player is
#endif
            kSpectate,         ///< the match's pause page: SPECTATE
            kPlayAgain,        ///< ... or, watching, PLAY
            // (Last, so that no switch on the others changes for them.)
            kDemoSlot1,        ///< a demo's slots (Page::DemoSlots)
            kDemoSlot2,
            kDemoSlot3,
            kEpisode1,         ///< NEW GAME's, in a game of episodes (gameEpisodes): the first
            kEpisode2,
            kEpisode3,
        };
        struct Row
        {
            Kind kind;
            Id id;
            ui::Label label; ///< (UiText.hpp: a line of the text tables, or one made here)
        };
        const Row kMain[] = {{Kind::Button, kResume, ui::txt::menu::Resume},       {Kind::Button, kSave, ui::txt::menu::QuickSave},
                             {Kind::Button, kSaveGame, ui::txt::menu::SaveGame}, {Kind::Button, kLoadGame, ui::txt::menu::LoadGame},
                             {Kind::Button, kNewGame, ui::txt::menu::NewGame},
#if HLDS_WITH(NET) && !defined(HLDS_CHILD)
                             {Kind::Button, kPlayOnline, ui::txt::menu::PlayOnline},
#endif
                             {Kind::Button, kOptions, ui::txt::menu::Options},
                             {Kind::Button, kAchievementsOpen, ui::txt::menu::Achievements},
                             {Kind::Button, kCommand, ui::txt::menu::Command},
                             {Kind::Button, kLeave, ui::txt::menu::QuitToMainMenu}};
        // The title: CONTINUE where there is something to go on with, then
        // the game's own main menu; the Hazard Course where it is on the
        // card; QUIT where there is somewhere to go back to.
        // (Decay's: a mission is gone on with from its own page, NEW GAME's.)
        const Row kTitleRows[] = {
#if HLDS_WITH(DECAY)
                                  {Kind::Button, kNewGame, ui::txt::front::NewGame},
                                  {Kind::Button, kMultiplayer, ui::txt::mission::TitleCoop},
#else
                                  {Kind::Button, kContinue, ui::txt::front::Continue},
                                  {Kind::Button, kNewGame, ui::txt::front::NewGame},
                                  {Kind::Button, kLoadGame, ui::txt::front::LoadGame},
                                  {Kind::Button, kGameTraining, ui::txt::front::HazardCourse},
                                  {Kind::Button, kMultiplayer, ui::txt::front::Multiplayer},
#endif
                                  {Kind::Button, kOptions, ui::txt::front::Options},
                                  {Kind::Button, kAchievementsOpen, ui::txt::front::Achievements},
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
                                  {Kind::Button, kOtherVersion, ui::txt::front::Ps2Version},
#endif
                                  {Kind::Button, kQuit, ui::txt::front::Quit}};
        // A game between consoles (source/net/NetGame.hpp).
        const Row kMultiRows[] = {{Kind::Button, kNetHost, ui::txt::front::Host},
                                  {Kind::Button, kNetJoin, ui::txt::front::Join},
#ifndef HLDS_CHILD
                                  {Kind::Button, kNetOnline, ui::txt::front::Online},
#endif
#if HLDS_WITH(DECAY)
                                  // (Of the player's own, the name alone: it has no demo either.)
                                  {Kind::Button, kProfile, ui::txt::mission::Name},
#else
                                  {Kind::Button, kSendDemo, ui::txt::front::SendDemo},
                                  {Kind::Button, kProfile, ui::txt::front::Profile},
#endif
                                  {Kind::Button, kOptions, ui::txt::front::Options},
                                  {Kind::Button, kBack, ui::txt::front::Back}};
#ifndef HLDS_CHILD
        // ONLINE: the same lobby, through the relay (source/net/NetRelay.hpp).
        const Row kOnlineRows[] = {{Kind::Button, kNetHostOnline, ui::txt::front::HostOnline},
                                   {Kind::Button, kNetJoinOnline, ui::txt::front::JoinOnline},
                                   {Kind::Button, kNetWifi, ui::txt::wifi::RowSettings},
                                   {Kind::Button, kNetServer, ui::txt::wifi::RowServer},
                                   {Kind::Button, kBack, ui::txt::front::Back}};
        const Row kConnectingRows[] = {{Kind::Button, kNetCancelConnect, ui::txt::front::Cancel}};

        // ONLINE SETTINGS' pages (shared/HlWifiSlots.hpp): what they show and
        // edit, on the heap while one of them is open -- a DS keeps none of
        // it otherwise -- and written to the card as they are left.
        constexpr int kWifiApsListed = 7; ///< (with TYPE A NAME and BACK: what the screen holds)
        constexpr int kWifiConsoleSlots = 6;
        struct WifiPages
        {
            WifiSlot slots[kWifiSlots];
            int slot = 0; ///< the one open
            bool changed = false;
            bool searchWas = settings.seekPlayers; ///< SEARCH FOR PLAYERS, as the pages were opened
            netlink::AccessPoint aps[kWifiApsListed];
            int apCount = 0;
            std::uint32_t scanAt = 0;
            Wifi_WfcSlot console[kWifiConsoleSlots];
            int consoleCount = 0;
            Row rows[16];
            int rowCount = 0;
            char labels[16][48];
            char title[32];
            // SERVER SETTINGS' (server.ini's host and port)
            char host[64] = {};
            int port = 0;
            bool serverChanged = false;
        };
        WifiPages *wifiState = nullptr;
#endif
        /// The demo of the game's training course, on the demo page's row
        /// of it (kDemoHazard): Half-Life's Hazard Course, Opposing Force's
        /// Boot Camp (named as NEW GAME names it: gameLabels).
        constexpr int kTrainingDemo = HLDS_WITH(OPFOR) ? hldata::kDemoBootCamp : hldata::kDemoHazard;
        const Row kDemoRows[] = {{Kind::Button, kDemoUplink, ui::txt::front::Uplink},
                                 {Kind::Button, kDemoHazard, ui::txt::front::HazardCourse},
                                 {Kind::Button, kBack, ui::txt::front::Back}};
        // (Uplink's difficulty is the guest's own: a fresh run's; CONTINUE
        // keeps the save's. The training courses are the same at any.)
        const Row kDemoChoiceRows[] = {{Kind::Value, kNewSkill, ui::txt::menu::Difficulty},
                                       {Kind::Button, kDemoContinue, ui::txt::front::Continue},
                                       {Kind::Button, kLoadGame, ui::txt::front::LoadGame},
                                       {Kind::Button, kDemoRestart, ui::txt::front::Restart},
                                       {Kind::Button, kDemoNew, ui::txt::front::NewGame}};
        const Row kServeRows[] = {{Kind::Button, kDemoSend, ui::txt::front::SendTheGame}, {Kind::Button, kStopDemo, ui::txt::front::Stop}};
        // (CHAT and SPRAY: never on a console sent the game; SPRAY: not in a mission.)
        const Row kNetPauseRows[] = {{Kind::Button, kResume, ui::txt::menu::Resume},
#ifndef HLDS_CHILD
                                     {Kind::Button, kChat, ui::txt::menu::Chat},
#if !HLDS_WITH(DECAY)
                                     {Kind::Button, kSpray, ui::txt::menu::Spray},
#endif
                                     {Kind::Button, kMic, ui::txt::menu::Mic},
#endif
#if HLDS_WATCHES
                                     {Kind::Button, kSpectate, "SPECTATE"}, {Kind::Button, kPlayAgain, "PLAY"},
#endif
#ifdef HLDS_CHILD
                                     // (A demo's: into the slots its host keeps.)
                                     {Kind::Button, kSaveGame, ui::txt::menu::SaveGame}, {Kind::Button, kLoadGame, ui::txt::menu::LoadGame},
#endif
                                     {Kind::Button, kOptions, ui::txt::menu::Options},
#if HLDS_WITH(DECAY)
#ifndef HLDS_CHILD
                                     {Kind::Button, kCommand, ui::txt::menu::Command},
#endif
                                     {Kind::Button, kEndMatch, "END MISSION"},
#else
                                     {Kind::Button, kEndMatch, ui::txt::menu::EndMatch},
#endif
                                     {Kind::Button, kLeave, ui::txt::menu::LeaveGame}};
        // The games found: made when they are shown, then BACK.
        constexpr int kFoundListed = 4;
        Row foundRows[kFoundListed + 1];
        NetGame::Found foundList[kFoundListed];
        int foundCount = 0;
        char joinWhy[48] = "";
#ifdef HLDS_CHILD
        constexpr bool childConsole = true;
#else
        constexpr bool childConsole = false;
#endif
        // The lobby's model of the player chosen: whether it could not be
        // read (not tried again), the colours it has, and whether it is up.
        int lobbyModelColours = -1;
#if HLDS_WITH(NET)
        int lobbyModelTried = 0;
        bool lobbyWas = false;
        int lobbyCharacter = 0;
#endif
        const Row kHandRows[] = {{Kind::Button, kHandLeft, ui::txt::front::LeftHand}, {Kind::Button, kHandRight, ui::txt::front::RightHand}};
        const Row kConfirmRows[] = {{Kind::Button, kYes, ui::txt::menu::Yes}, {Kind::Button, kNo, ui::txt::menu::No}};
        // NEW GAME, as the game's own dialog has it: how hard, then which
        // game -- the game itself, Uplink (only if it is on the card) -- or
        // not. (The Hazard Course is the title's own row.)
        // (They Hunger's: each of its episodes in place of the game itself.)
        const Row kNewGameRows[] = {{Kind::Value, kNewSkill, ui::txt::menu::Difficulty},
                                    {Kind::Button, kPlayGame, ui::txt::menu::PlayHalfLife},
#if HLDS_WITH(HUNGER)
                                    {Kind::Button, kEpisode1, ui::txt::menu::PlayHalfLife},
                                    {Kind::Button, kEpisode2, ui::txt::menu::PlayHalfLife},
                                    {Kind::Button, kEpisode3, ui::txt::menu::PlayHalfLife},
#endif
                                    {Kind::Button, kGameUplink, ui::txt::menu::PlayUplink},
                                    {Kind::Button, kBack, ui::txt::menu::Cancel}};
        char question[40];
        namespace opt = ui::txt::options;
        namespace lob = ui::txt::lobby;
        namespace front = ui::txt::front;
        namespace mtx = ui::txt::menu;
#if HLDS_WITH(OPFOR)
        namespace ctx = ui::txt::ctf;
#endif
#if !defined(HLDS_CHILD) || HLDS_WITH(DECAY)
        namespace host = ui::txt::host;
        namespace wtx = ui::txt::wifi;
#endif
#if HLDS_WITH(DECAY)
        namespace mis = ui::txt::mission;
#endif
        using ui::TextRef;
        using ui::uiText;
        const TextRef kFirmName[kFirmActions] = {opt::Off, opt::FirmFire, opt::FirmUse, opt::FirmJump, opt::FirmAltFire};
        const TextRef kSprayWayName[kSprayWays] = {opt::SprayBar, opt::SprayKey, opt::Off};
#ifndef HLDS_CHILD
        const TextRef kLockWayName[kLockWays] = {opt::LockColumn, opt::SprayBar, opt::LockKey};
#endif

        // Where the rows are: the first page's are big and few, the
        // others' as many as the screen holds.
        struct Layout
        {
            int x, top, width, height, pitch;
        };
        constexpr Layout kMainLayout = {28, 32, 200, 18, 20};
        // (The pause menu's nine: a little closer.)
        constexpr Layout kPauseLayout = {28, 26, 200, 16, 18};
        // (... and with PLAY ONLINE, ten.)
        constexpr Layout kFullLayout = {28, 26, 200, 15, 16};
        constexpr Layout kOptionLayout = {8, 2, 240, 17, 19};
        /// The title's version line (drawVersion): no row may come down to it.
        constexpr int kVersionY = 176;

        /// What a slider slides, and between what (0..10, but the aim's
        /// speeds: 1..20).
        std::uint8_t &slid(Id id)
        {
            switch (id)
            {
            case kAimSpeed:    return settings.aimSpeed;
            case kPitchSpeed:  return settings.pitchSpeed;
            case kFirmness:    return settings.firmness;
            case kFogStrength: return settings.graphics.fogStrength;
            case kFogDistance: return settings.graphics.fogDistance;
            case kProfTop:     return settings.topColour;
            case kProfBottom:  return settings.bottomColour;
            case kMusic:       return settings.volume[kVolumeMusic];
            case kEffects:     return settings.volume[kVolumeEffects];
            case kVoices:      return settings.volume[kVolumeVoices];
            default:           return settings.volume[kVolumeAmbience];
            }
        }
        int slidLeast(Id id) { return id == kAimSpeed || id == kPitchSpeed ? 1 : 0; }
        int slidMost(Id id)
        {
            return id == kAimSpeed || id == kPitchSpeed ? kAimSpeedMost
                                                        : (id == kProfTop || id == kProfBottom ? 255 : kVolumeMost);
        }
        bool isColour(Id id) { return id == kProfTop || id == kProfBottom; }
        bool isVolume(Id id) { return id == kMusic || id == kEffects || id == kVoices || id == kAmbience; }
        // What is on the card, for the rows that are there only if it is
        // (Menu::probeCard): the game, its Hazard Course, Uplink.
        bool onCard[3] = {true, false, false};
#if HLDS_WITH(HUNGER)
        // ... and each episode's first map (Menu::probeCard).
        bool episodeOnCard[3] = {};
#endif
        // ... whether there is a save to go on with, and somewhere to quit to.
        bool saveThere = false;
        bool quitThere = false;

        /// A row that is not shown at all: one that depends on what is not
        /// on the card (rule: nothing is offered that is not there).
#ifdef HLDS_CHILD
        /// A demo's page: how hard only for Uplink; CONTINUE or RESTART if the
        /// host holds progress, else NEW GAME. SAVE in a demo only; LOAD when
        /// a slot holds something.
        HL_FULL_CODE bool demoRowHidden(Id id)
        {
            return (id == kNewSkill && netGame.demo() != hldata::kDemoUplink) ||
                   ((id == kDemoContinue || id == kDemoRestart) && netGame.demoKnown() != 1) ||
                   (id == kDemoNew && netGame.demoKnown() == 1) || (id == kSaveGame && netGame.demo() == 0) ||
                   (id == kLoadGame && !netGame.demoSlotsHeld());
        }
#endif

#ifndef HLDS_CHILD
        /// Others online, as the search for players had them when the pause
        /// page was opened (-1: not known, and no PLAY ONLINE): its rows do
        /// not change under the stylus.
        int othersOnline = -1;
#endif

        bool hiddenRow(Id id)
        {
#ifdef HLDS_CHILD
            // (A demo's rows: a DSi's only -- a DS plays no demo.)
            if (hldata::fullGuest() ? demoRowHidden(id) : id == kSaveGame || id == kLoadGame)
                return true;
#endif
#ifndef HLDS_CHILD
            // (Nor with no map to play them on: nothing to host or to join with.)
            if (id == kPlayOnline)
                return othersOnline < 0 || netGame.maps().empty();
            // (Matches are Half-Life's and Opposing Force's, missions for two
            // Decay's, achievements the games' with a set: the game's own
            // table says.)
            if ((id == kMultiplayer && !activeGameInfo().multiplayer) ||
                (id == kAchievementsOpen && !activeGameInfo().achievements))
                return true;
#endif
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
            if (id == kOtherVersion)
                return !version::both();
#endif
#if HLDS_WITH(HUNGER)
            // (A game of episodes offers them, each only if it is there, in
            // place of the game itself.)
            if (gameEpisodes(activeGame).count != 0)
            {
                if (id == kPlayGame)
                    return true;
                if (id >= kEpisode1 && id <= kEpisode3)
                    return id - kEpisode1 >= gameEpisodes(activeGame).count || !episodeOnCard[id - kEpisode1];
            }
            else if (id >= kEpisode1 && id <= kEpisode3)
                return true;
#endif
            return (id == kGameTraining && !onCard[1]) || (id == kGameUplink && !onCard[2]) ||
                   // (Uplink is Half-Life's.)
                   (id == kDemoUplink && !HLDS_WITH(HALFLIFE)) ||
                   (id == kContinue && !saveThere) || (id == kQuit && !quitThere) || (id == kEndMatch && (!netGame.isHost() || netGame.solo() || netGame.match().over)) ||
                   // (CHAT: online only, not in a demo, and not on a console sent the game.)
                   (id == kChat && (childConsole || !isDSiMode() || !netGame.online() || netGame.demo() != 0)) ||
                   // (SPRAY: here only when it is not on the touch screen -- TALK has
                   // its place, or it is on a button of its own -- and never when off.)
                   (id == kSpray && (childConsole || Input::sprayWay() == kSprayOff ||
                                     (Input::sprayWay() == kSprayBar && !netGame.talkAllowed()))) ||
#if HLDS_WATCHES
                   // (One or the other, while the match is on; the host plays,
                   // and nobody watches a demo.)
                   (id == kSpectate && (HLDS_WITH(DECAY) || netGame.demo() != 0 || netGame.isHost() ||
                                         !netGame.playing() || netGame.watching() || netGame.match().over)) ||
                   (id == kPlayAgain && (!netGame.playing() || !netGame.watching() || netGame.match().over)) ||
#endif
#ifndef HLDS_CHILD
                   // (COMMAND: for who plays alone, Decay's missions too.)
                   (id == kCommand && netGame.playing() && !netGame.solo()) ||
#endif
                   // (MIC: here when the room's microphones are open.)
                   (id == kMic && (childConsole || !netGame.openMic()));
        }

        const Row *tableOf(int page, int &count);

#ifdef HLDS_CHILD
        /// A demo's slots, as its host said what they hold (NetGame::demoSlot);
        /// then BACK. (DSi code: only a console in DSi mode plays a demo.)
        HL_FULL_CODE const Row *demoSlotRows(int &count)
        {
            HL_FULL_BSS static char lines[hldata::kDemoSlots][32];
            HL_FULL_BSS static Row rows[hldata::kDemoSlots + 1];
            for (int n = 0; n < hldata::kDemoSlots; ++n)
            {
                const std::uint16_t word = netGame.demoSlot(n);
                if (word != 0)
                {
                    // (Its map, in the buttons' capitals.)
                    const int place = hldata::demoSlotPlace(word);
                    const char *map = place > 0 ? hldata::netDemoMaps(netGame.demo())[place - 1] : "-";
                    char named[12] = {};
                    for (int c = 0; c + 1 < static_cast<int>(sizeof(named)) && map[c] != 0; ++c)
                        named[c] = static_cast<char>(map[c] >= 'a' && map[c] <= 'z' ? map[c] - 'a' + 'A' : map[c]);
                    const int minutes = hldata::demoSlotMinutes(word);
                    std::snprintf(lines[n], sizeof(lines[n]), uiText(ui::txt::menu::DemoSlot), n + 1, named,
                                  minutes / 60, minutes % 60);
                }
                else
                    std::snprintf(lines[n], sizeof(lines[n]), uiText(ui::txt::menu::DemoSlotEmpty), n + 1);
                rows[n] = Row{Kind::Button, static_cast<Id>(kDemoSlot1 + n), lines[n]};
            }
            rows[hldata::kDemoSlots] = Row{Kind::Button, kBack, ui::txt::menu::Back};
            count = hldata::kDemoSlots + 1;
            return rows;
        }
#endif

#ifdef HLDS_CHILD
        inline const char *gameHeading() { return uiText(front::Heading); }
        inline const char *gameTrain() { return "t0a0"; }
        inline const char *gameUplink() { return "hldemo1"; }
#else
        [[gnu::noinline]] const char *otherHeading() { return activeGameInfo().heading; }
        [[gnu::noinline]] const char *otherTrain() { return activeGameInfo().trainMap; }
        /// The game's heading, training's first map and Uplink's (none:
        /// empty): Half-Life's, or another's.
        const char *gameHeading() { return activeGame == kGameHalfLife ? uiText(front::Heading) : otherHeading(); }
        const char *gameTrain() { return activeGame == kGameHalfLife ? "t0a0" : otherTrain(); }
        const char *gameUplink() { return activeGame == kGameHalfLife ? "hldemo1" : ""; }

        /// An expansion's names for the rows that name the game (any page's:
        /// the pause menu's too, so not the front end's overlay's).
        [[gnu::noinline]] void gameLabels(Row *rows, int count)
        {
            static char play[32];
            std::snprintf(play, sizeof(play), uiText(mtx::PlayGame), activeGameInfo().heading);
            for (int i = 0; i < count; ++i)
            {
                if (rows[i].id == kPlayGame)
                    rows[i].label = play;
                else if (rows[i].id == kGameTraining || rows[i].id == kDemoHazard)
                    rows[i].label = activeGameInfo().trainName;
#if HLDS_WITH(HUNGER)
                else if (rows[i].id >= kEpisode1 && rows[i].id <= kEpisode3)
                    rows[i].label = gameEpisodes(activeGame).label[rows[i].id - kEpisode1];
#endif
            }
        }
#endif

        /// A page's rows as they are shown: its table less what is hidden.
        const Row *rowsOf(int page, int &count)
        {
            static Row shown[16];
            int all = 0;
            const Row *table = tableOf(page, all);
            count = 0;
            for (int i = 0; i < all && count < 16; ++i)
            {
                if (hiddenRow(table[i].id))
                    continue;
                shown[count] = table[i];
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
                if (table[i].id == kOtherVersion && global.ps2Folder)
                    shown[count].label = ui::txt::front::PcVersion;
#endif
                ++count;
            }
#ifndef HLDS_CHILD
            // (An expansion's own names for its rows: PLAY BLUE SHIFT, BOOT CAMP.)
            if (activeGame != kGameHalfLife)
                gameLabels(shown, count);
#endif
            return shown;
        }

        const Row *tableOf(int page, int &count)
        {
            // (A sheet -- the settings, the saves, the achievements -- has
            // no rows of these: Menu::drawSheet.)
            count = 0;
            switch (page)
            {
            case 0: count = static_cast<int>(sizeof(kMain) / sizeof(kMain[0])); return kMain;
            case 3: count = static_cast<int>(sizeof(kTitleRows) / sizeof(kTitleRows[0])); return kTitleRows;
            case 5: count = 2; return kConfirmRows;
#if HLDS_WITH(NET)
            case 20: count = 2; return kHandRows;
            case 21: count = 3; return kDemoRows;
#ifndef HLDS_CHILD
            case 24: count = 5; return kOnlineRows;
            case 25: count = 1; return kConnectingRows;
            case 28:
            case 29:
            case 30:
            case 31:
            case 32:
                count = wifiState != nullptr ? wifiState->rowCount : 0;
                return wifiState != nullptr ? wifiState->rows : kMain;
#endif
            case 23: count = 5; return kDemoChoiceRows;
#ifdef HLDS_CHILD
            case 27: return demoSlotRows(count);
#endif
            case 22: count = 2; return kServeRows;
            case 7: count = static_cast<int>(sizeof(kMultiRows) / sizeof(kMultiRows[0])); return kMultiRows;
            case 9: count = foundCount + 1; return foundRows;
            case 11: count = static_cast<int>(sizeof(kNetPauseRows) / sizeof(kNetPauseRows[0])); return kNetPauseRows;
#endif
            case 16: count = static_cast<int>(sizeof(kNewGameRows) / sizeof(kNewGameRows[0])); return kNewGameRows;
            default: return kMain;
            }
        }
    } // namespace

    int Menu::rowCount() const
    {
        int count = 0;
        rowsOf(static_cast<int>(page_), count);
        return count;
    }

    void Menu::openTitle()
    {
        open();
        probeCard();
        title_ = true;
        page_ = Page::Title;
        draw();
    }

    void Menu::openDemoChoice()
    {
        open(false);
        title_ = true;
        page_ = Page::DemoChoice;
        draw();
    }


#ifdef HLDS_CHILD
    // (DSi code: only a console in DSi mode plays a demo.)
    HL_FULL_CODE void Menu::openDemoSlots(bool saving)
    {
        saving_ = saving;
        asker_ = page_;
        page_ = Page::DemoSlots;
        active_ = -1;
        draw();
    }

    HL_FULL_CODE Menu::Action Menu::demoSlotFire(int n)
    {
        // (Loaded: one that holds something.)
        if (!saving_ && netGame.demoSlot(n) == 0)
        {
            showReason(uiText(ui::txt::menu::DemoSlotNone));
            return Action::None;
        }
        slot_ = hldata::kSlotManual + n;
        if (saving_)
            return Action::SaveTo;
        return asker_ == Page::DemoChoice ? Action::DemoLoad : Action::Load;
    }
#endif

    void Menu::openHand()
    {
        open(false);
        title_ = true;
        page_ = Page::Hand;
        draw();
    }

    HL_OVL_GATED void Menu::openLobby()
    {
        HL_MENU_FRONT();
        openLobbyBody();
    }

#if HLDS_WITH(DECAY)
    namespace
    {
        void missionMapSet();
    }
#endif

    HL_OVL_CODE(front) void Menu::openLobbyBody()
    {
        open(false);
        probeCard();
        title_ = true;
        sheetFrom_ = Page::Main; // (a page left behind by a stream, or a lost link)
        // (The next map on its way: said, in place of a lobby seen for a moment.)
        const char *next = netGame.nextName();
        if (next[0] != 0)
        {
            mapCard.hide();
            page_ = netGame.isHost() ? Page::NetHost : Page::NetLobby;
            nextHeld_ = true;
            nextHeldAt_ = Global::vblanks();
#if HLDS_WITH(DECAY)
            const int mission = decay::missionOf(next);
            bottomScreen.showMessage(uiText(mis::TitleNext), mission >= 0 ? decay::kMissionNames[mission] : next);
#else
            bottomScreen.showMessage(uiText(lob::TitleNextMap), next);
#endif
            return;
        }
#if HLDS_WITH(DECAY)
        if (netGame.isHost())
        {
            netGame.missionOpen();
            missionMapSet();
            netGame.hostChanged();
        }
#endif
        openSheet(netGame.isHost() ? Page::NetHost : Page::NetLobby);
    }

    /// Which game: the game, its Hazard Course, Uplink -- each one there
    /// only if its first map is on the card.
    void Menu::probeCard()
    {
        const char *const kFirst[3] = {nullptr, gameTrain(), gameUplink()};
        for (int i = 1; i < 3; ++i)
        {
            hldata::LevelHeader header{};
            gameThere_[i] = kFirst[i][0] != '\0' && Level::peekHeader(kFirst[i], header);
            onCard[i] = gameThere_[i];
        }
#if HLDS_WITH(HUNGER)
        const hldata::GameEpisodes &episodes = hldata::gameEpisodes(activeGame);
        for (int i = 0; i < episodes.count; ++i)
        {
            hldata::LevelHeader header{};
            episodeOnCard[i] = Level::peekHeader(episodes.startMap[i], header);
        }
#endif
        saveThere = saves_ != nullptr && saveMostRecent(*saves_) >= 0;
#ifndef HLDS_CHILD
        demoThere_[0] = netGame.demoThere(kTrainingDemo, demoThere_[0]);
        demoThere_[1] = netGame.demoThere(hldata::kDemoUplink, demoThere_[1]);
#endif
    }

    void Menu::setQuittable(bool can) { quitThere = can; }

    void Menu::openNewGame()
    {
        probeCard();
        if (skill_ < hldata::kSkillEasy || skill_ > hldata::kSkillHard)
            skill_ = hldata::kSkillMedium;
        page_ = Page::NewGame;
        draw();
    }

    void Menu::ask(Action action, const char *text)
    {
        asked_ = action;
        std::snprintf(question, sizeof(question), "%s", text);
        page_ = Page::Confirm;
        draw();
    }

    int netlinkFailStage();

    /// The pages with the most rows, or with something under them: closer.
    bool Menu::closeRows() const { return onPage(Page::Main) || onPage(Page::Title) || onPage(Page::NetPause); }

#ifndef HLDS_CHILD
    void Menu::openOnline()
    {
        page_ = Page::NetOnline;
        draw();
    }

    seeker::Held Menu::onlinePages() const
    {
        return onPage(Page::NetConnecting) ? seeker::Held::All
               : wifiPage()                ? seeker::Held::Start
                                           : seeker::Held::No;
    }
#endif

    bool Menu::big() const
    {
        return onPage(Page::Main) || onPage(Page::Title) || onPage(Page::Confirm) || onPage(Page::Multiplayer) ||
               onPage(Page::NetPause) || onPage(Page::NewGame) || onPage(Page::Hand) ||
               onPage(Page::NetDemo) || onPage(Page::NetServe) || onPage(Page::DemoChoice) || onPage(Page::NetOnline) ||
               onPage(Page::NetConnecting) || onPage(Page::NetWifi) ||
               onPage(Page::NetServer);
    }

    /// What of the lobby is on the screen: who is there, what they are
    /// called, how they stand -- to draw it again when it is not so.
    unsigned Menu::netSignature() const
    {
        const NetMatch &match = netGame.match();
        unsigned sum = static_cast<unsigned>(netGame.phase()) * 7919u + match.profileStamp * 104729u +
                       static_cast<unsigned>(match.rules.mode) * 31u + match.rules.most + netGame.guestRoom() * 977u;
        sum = sum * 3u + (netGame.atDoor() ? 1u : 0u);
#ifndef HLDS_CHILD
        // (What was said, and whether it is still shown.)
        sum = sum * 131u + netGame.chatStamp() * 2u + (isDSiMode() && chatRecent() ? 1u : 0u);
        // (How the relay is, online: said in the lobby.)
        if (netGame.online())
        {
            int ms = 0, lost = 0;
            sum = sum * 5u + static_cast<unsigned>(netrelay::link(ms, lost)) + (netGame.linked() ? 0u : 131u);
        }
#endif
#if HLDS_WITH(DECAY)
        sum = sum * 131u + netGame.missionStamp() + match.rules.flags * 7u;
        // (The mission's name may come after its number, with its picture.)
        sum = sum * 31u + nameHash(netGame.lobbyMap());
#endif
        // (What is being sent to the consoles given the game, and how far.)
        const char *what = "";
        int consoles = 0, percent = 0;
        if (netGame.sending(what, consoles, percent))
            sum = sum * 131u + static_cast<unsigned>(consoles * 101 + percent) + static_cast<unsigned char>(what[0]);
        // (The host's map, being sent: how far.)
        char line[96];
        if (netGame.mapLine(line, sizeof(line)))
            for (const char *c = line; *c != 0; ++c)
                sum = sum * 31u + static_cast<unsigned char>(*c);
        for (int p = 0; p < kNetPlayers; ++p)
        {
            sum = sum * 7u + static_cast<unsigned>(netGame.bars(p) + 1);
            sum = sum * 31u + (netHere(match, p) ? 1u : 0u) + (netGame.silent(p) ? 2u : 0u) +
                  (netWatching(match, p) ? 4u : 0u);
            for (const char *c = match.names[p]; *c != 0; ++c)
                sum = sum * 31u + static_cast<unsigned char>(*c);
            sum = sum * 31u + static_cast<unsigned>(netShownFrags(match, p) + 1000) +
                  static_cast<unsigned>(match.deaths[p]) * 131u;
        }
        return sum;
    }

    /// Out of a game: where a console goes. (Sent the game: there is only
    /// looking for another. And one told its host is coming back too.)
    void Menu::outOfGame()
    {
#ifndef HLDS_CHILD
        if (netGame.backSoon()[0] == 0)
        {
            page_ = Page::Multiplayer;
            draw();
            const char *why = netGame.ended();
            if (why[0] != 0)
                showReason(why);
            return;
        }
#endif
        openJoin();
    }

    HL_OVL_GATED void Menu::openJoin()
    {
        HL_MENU_FRONT();
        openJoinBody();
    }

    HL_OVL_CODE(front) void Menu::openJoinBody()
    {
        open(false);
        title_ = true;
        mapCard.hide();
        netTick_ = 0;
        // (Said under the list for as long as it is looked at.)
        std::snprintf(joinWhy, sizeof(joinWhy), "%s", netGame.ended());
#if HLDS_COMES_BACK
        // (Its host looked for, to join again: said so.)
        if (joinWhy[0] == 0 && netGame.backSoon()[0] != 0)
            std::snprintf(joinWhy, sizeof(joinWhy), "Looking for %s...", netGame.backSoon());
#endif
        page_ = Page::NetJoin;
        netGame.scan();
        showFound();
    }

    /// The games found, as rows; then BACK.
    HL_OVL_GATED void Menu::showFound()
    {
        HL_MENU_FRONT();
        showFoundBody();
    }

    HL_OVL_CODE(front) void Menu::showFoundBody()
    {
        foundCount = netGame.found(foundList, kFoundListed);
        for (int i = 0; i < foundCount; ++i)
            foundRows[i] = Row{Kind::Button, kNetFound, foundList[i].line};
#ifdef HLDS_CHILD
        foundRows[foundCount] = Row{Kind::Button, kBack, ui::txt::front::LookAgain};
#else
        foundRows[foundCount] = Row{Kind::Button, kBack, ui::txt::front::Back};
#endif
        page_ = Page::NetJoin;
        draw();
    }

    void Menu::open(bool show)
    {
        bottomScreen.release();
        title_ = false;
        // (The next map said on the screen has come and gone, while nothing here ran.)
        nextHeld_ = false;
        page_ = netGame.playing() || netGame.demo() != 0 ? Page::NetPause : Page::Main;
#ifndef HLDS_CHILD
        othersOnline = seeker::online();
#endif
        active_ = -1;
        // (The touch that opened it, if there was one, is not a press.)
        touching_ = (keysHeld() & KEY_TOUCH) != 0;
        if (show)
            draw();
    }

    namespace
    {
        int drawFitted(Canvas &canvas, const FontView &font, int x, int y, const char *text, const Ink &ink, int width,
                       int count = -1);
        void drawBars(Canvas &canvas, int x, int y, int bars);
        void drawVersion(Canvas &canvas);
#ifndef HLDS_CHILD
        bool dataWarning(char *line, std::size_t size);

        /// JOIN while it looks: online, what the relay says -- or does not.
        ui::TextRef lookingText()
        {
            if (!netGame.online() || foundCount > 0)
                return ui::txt::front::Looking;
            int ms = 0, lost = 0;
            switch (netrelay::link(ms, lost))
            {
            case netrelay::Link::Good: return ui::txt::host::NoOpenGames;
            case netrelay::Link::NoAnswer: return ui::txt::host::RelaySilent;
            case netrelay::Link::NoWifi: return ui::txt::host::WifiLost;
            default: return ui::txt::front::Looking;
            }
        }
#endif
    }

    void Menu::draw()
    {
        touchCanvas.pageOff();
        drawWhole();
        touchCanvas.pageOn();
    }

    void Menu::drawWhole()
    {
        touchCanvas.listOff();
        Canvas &canvas = touchCanvas.canvas();
        canvas.clear();
        // (Whatever the last page coloured: a score table's, a lobby's.)
        touchCanvas.tint(1, 0, 2, 24, nullptr);
#ifndef HLDS_CHILD
        if (onPage(Page::NetChat))
        {
            drawChat();
            return;
        }
#endif
        if (sheet())
        {
            drawSheet();
            return;
        }
        // (The title with every button: its rows come down to the version's
        // line, which is then left off. A card whose data another version
        // made still says so, where the heading was.)
        const bool crowded = onPage(Page::Title) && kPauseLayout.top + (rowCount() - 1) * kPauseLayout.pitch +
                                                             kPauseLayout.height >
                                                         kVersionY;
#ifndef HLDS_CHILD
        char warning[80];
        if (crowded && dataWarning(warning, sizeof(warning)))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            drawFitted(canvas, small, 8, 8, warning, inkFor(small, kUiOrange), 240);
        }
        else
#endif
        if (big())
        {
            const FontView &title = touchCanvas.font(onPage(Page::Confirm) || onPage(Page::NetServe) ? kFontMedium : kFontTitle);
            drawTextCentred(canvas, title, 128, onPage(Page::Confirm) ? 14 : 8,
                            onPage(Page::Main) || onPage(Page::NetPause)
                                ? uiText(mtx::Paused)
                                : (onPage(Page::Title)       ? gameHeading()
                                   : onPage(Page::Multiplayer) ? uiText(
#if HLDS_WITH(DECAY)
                                                                       mis::TitleCoop
#else
                                                                       front::TitleMultiplayer
#endif
                                                                       )
                                   : onPage(Page::NewGame)     ? uiText(mtx::NewGameTitle)
                                   : onPage(Page::Hand)        ? uiText(front::TitleHand)
#ifndef HLDS_CHILD
                                   : onPage(Page::NetDemo)     ? uiText(host::TitleSendDemo)
                                   : onPage(Page::NetOnline)   ? uiText(host::TitleOnline)
                                   : onPage(Page::NetConnecting) ? uiText(host::TitleConnecting)
                                   : onPage(Page::NetServe)    ? uiText(host::TitleServing)
                                   : wifiPage()                 ? wifiTitle()
#endif
                                   : onPage(Page::DemoChoice)  ? netDemoTitle(netGame.demo())
                                   : onPage(Page::DemoSlots)   ? uiText(saving_ ? mtx::SaveGame : mtx::LoadGame)
                                                                : question),
                            inkFor(title, kUiOrange));
        }
        for (int row = 0; row < rowCount(); ++row)
            drawRow(row, false);
        if (onPage(Page::Title) && !crowded)
            drawVersion(canvas);
        if (onPage(Page::NetJoin))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            const int top = kOptionLayout.top + rowCount() * kOptionLayout.pitch + 4;
            drawTextCentred(canvas, small, 128, top,
#ifndef HLDS_CHILD
                            netGame.phase() == NetGame::Phase::Joining
                                ? (netGame.online() ? uiText(host::AskingHost) : uiText(front::Joining))
                                : uiText(lookingText()),
#else
                            uiText(netGame.phase() == NetGame::Phase::Joining ? front::Joining : front::Looking),
#endif
                            inkFor(small, kUiOrange));
            if (joinWhy[0] != 0)
                drawTextCentred(canvas, small, 128, 170, joinWhy, inkFor(small, kUiGrey));
            // (A demo it cannot have: why, without having to touch it.)
            else if (foundCount > 0 && foundList[0].room.mode >= kNetModeDemoBase && foundDead(0) != nullptr)
                drawTextCentred(canvas, small, 128, 170, foundDead(0), inkFor(small, kUiGrey));
#ifdef HLDS_CHILD
            drawTextCentred(canvas, small, 128, 150, uiText(global.twlChild ? front::ChildDsi : front::ChildDs), inkFor(small, kUiGrey));
#endif
        }
#ifndef HLDS_CHILD
        if (onPage(Page::NetConnecting))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 8;
            drawTextCentred(canvas, small, 128, top, connectShown_ != nullptr ? connectShown_ : "",
                            inkFor(small, kUiOrange));
        }
        if (onPage(Page::NetOnline))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 8;
            drawTextCentred(canvas, small, 128, top, uiText(host::OnlineRelay), inkFor(small, kUiGrey));
            drawTextCentred(canvas, small, 128, top + 12, uiText(host::OnlineWifi), inkFor(small, kUiGrey));
        }
        if (wifiPage())
            wifiDraw();
        if (onPage(Page::NetDemo))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 8;
            drawTextCentred(canvas, small, 128, top, uiText(host::DemoNoData), inkFor(small, kUiGrey));
            drawTextCentred(canvas, small, 128, top + 12, uiText(host::DemoDsiOnly), inkFor(small, kUiGrey));
            drawTextCentred(canvas, small, 128, top + 24, uiText(host::DemoCopyDsi), inkFor(small, kUiGrey));
        }
        if (onPage(Page::NetServe))
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 6;
            char line[48];
            int bars = 0, row = 0;
            for (; netGame.demoRow(row, line, sizeof(line), bars); ++row)
            {
                const int y = top + row * 16;
                drawFitted(canvas, small, 16, y, line, inkFor(small, kUiOrange), 200);
                drawBars(canvas, 226, y, bars);
            }
            if (row == 0)
                drawTextCentred(canvas, small, 128, top, uiText(host::ServeWaiting), inkFor(small, kUiGrey));
            if (isDSiMode() && dlhost::on() && !dlhost::ready())
            {
                std::snprintf(line, sizeof(line), uiText(ui::txt::demos::Reading), dlhost::percent());
                drawTextCentred(canvas, small, 128, 176, line, inkFor(small, kUiGrey));
            }
        }
#endif
        if (onPage(Page::NetPause) && netGame.demo() == 0)
        {
            bottomScreen.drawScores(kPauseLayout.top + rowCount() * kPauseLayout.pitch + 4);
            netShown_ = netSignature();
        }
    }

    // -------------------------------------------------------------- sheets

    namespace
    {
        /// How much of `text` the next line of a column `width` wide takes:
        /// as many whole words as fit.
        int wrapped(const FontView &font, const char *text, int width)
        {
            int fits = textFit(font, text, width);
            if (text[fits] != '\0')
            {
                int space = fits;
                while (space > 0 && text[space] != ' ')
                    --space;
                fits = space > 0 ? space : fits;
            }
            return fits;
        }
        const char *skipSpaces(const char *text)
        {
            while (*text == ' ')
                ++text;
            return text;
        }
#ifndef HLDS_CHILD
        /// What is in the GBA slot that the game uses, for the version line.
        const char *slotNote()
        {
            return slot2::pakBytes() != 0 ? uiText(front::SlotExpansion)
                   : slot2::hasRumble()   ? uiText(front::SlotRumble)
                                          : "";
        }
        /// If the card's data was made by another version: the line that says
        /// so, into `line`.
        bool dataWarning(char *line, std::size_t size)
        {
            if (global.dataVersion.empty() || global.dataVersion == hlVersion)
                return false;
            std::snprintf(line, size, uiText(front::VersionData), hlVersion, slotNote(), global.dataVersion.c_str());
            return true;
        }
#endif

        /// `count` characters of `text` (all of it if negative) at (x, y), in
        /// no more than `width`: what does not fit is left off, and "..."
        /// says so. Where it ends.
        /// The version, small, at the very bottom of the title: and if the
        /// card's data was made by another, that it was.
        void drawVersion(Canvas &canvas)
        {
            const FontView &small = touchCanvas.font(kFontSmall);
#ifndef HLDS_CHILD
            char line[80];
            if (dataWarning(line, sizeof(line)))
            {
                drawFitted(canvas, small, 8, kVersionY, line, inkFor(small, kUiOrange), 240);
                return;
            }
            if (slotNote()[0] != '\0')
            {
                std::snprintf(line, sizeof(line), "%s%s", hlVersion, slotNote());
                drawTextCentred(canvas, small, 128, kVersionY, line, inkFor(small, kUiGrey));
                return;
            }
#endif
            drawTextCentred(canvas, small, 128, kVersionY, hlVersion, inkFor(small, kUiGrey));
        }

        int drawFitted(Canvas &canvas, const FontView &font, int x, int y, const char *text, const Ink &ink, int width,
                       int count)
        {
            if (textWidth(font, text, count) <= width)
                return drawText(canvas, font, x, y, text, ink, count);
            int fits = textFit(font, text, width - textWidth(font, "..."));
            while (fits > 0 && text[fits - 1] == ' ')
                --fits;
            const int end = drawText(canvas, font, x, y, text, ink, fits);
            return drawText(canvas, font, end, y, "...", ink);
        }
        /// `text` in the lines of a box from `line` to `last` (of `pitch`),
        /// a word at a time; on the last, what does not fit is left off and
        /// said to be.
        void drawWrapped(Canvas &canvas, const FontView &font, int x, int y, int pitch, int line, int last,
                         const char *text, const Ink &ink, int width)
        {
            for (; line <= last && *text != '\0'; ++line)
            {
                if (line == last)
                {
                    drawFitted(canvas, font, x, y + line * pitch, text, ink, width);
                    return;
                }
                const int fits = wrapped(font, text, width);
                drawText(canvas, font, x, y + line * pitch, text, ink, fits);
                text = skipSpaces(text + fits);
            }
        }

        // Where things are: the chapter between its arrows along the top;
        // the list, a band of whole rows of tiles (so that what is drawn
        // in it, scrolled or slid, is cut at its edges for nothing); the
        // box that reads out the row touched; the buttons at the bottom.
        // Every one of them at least 20 high, for a finger.
        constexpr int kSheetHeadHeight = 22;
        constexpr int kSheetListTop = 24;
        constexpr int kSheetBarTop = 171;
        constexpr int kSheetBarHeight = 20;
        constexpr int kSheetListWidth = 246;
        constexpr int kSheetSlop = 6;   ///< how far a touch may wander and still be a touch
        constexpr int kSheetSwipe = 48; ///< how far the list has to be slid to turn to another chapter
        // A slider's track in its row, from the row's left.
        constexpr int kSheetTrackLeft = 112, kSheetTrackWidth = 124;
        // What a touch can be on, besides a row (its number).
        constexpr int kSheetNothing = -1, kSheetLeft = -2, kSheetRight = -3, kSheetList = -6, kSheetYes = -20,
                      kSheetNo = -21;
        constexpr int kSheetBar = -10; ///< ... and the buttons along the bottom: kSheetBar - n
        struct SheetBox
        {
            int x, y, w, h;
            bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
        };
        constexpr SheetBox kSheetLeftBox = {2, 1, 30, 20}, kSheetRightBox = {224, 1, 30, 20};
        constexpr SheetBox kSheetYesBox = {148, kSheetBarTop, 50, kSheetBarHeight};
        constexpr SheetBox kSheetNoBox = {202, kSheetBarTop, 50, kSheetBarHeight};
        /// The `n`th of `count` buttons along the bottom.
        SheetBox sheetBarBox(int n, int count)
        {
            if (count == 1)
                return SheetBox{4, kSheetBarTop, 248, kSheetBarHeight};
            if (count == 2)
                return n == 0 ? SheetBox{4, kSheetBarTop, 148, kSheetBarHeight} : SheetBox{156, kSheetBarTop, 96, kSheetBarHeight};
            if (count == 4)
                return SheetBox{4 + n * 62, kSheetBarTop, 58, kSheetBarHeight};
            if (count == 5)
                return SheetBox{4 + n * 50, kSheetBarTop, 46, kSheetBarHeight};
            return SheetBox{4 + n * 84, kSheetBarTop, 80, kSheetBarHeight};
        }
        // What YES does, once asked.
        constexpr int kAskReset = 1, kAskOverwrite = 2, kAskLoad = 3, kAskDelete = 4, kAskLeave = 5, kAskKick = 6,
                      kAskSend = 7, kAskAdmit = 8, kAskAlone = 9;
        int kickWho = -1;

        /// What depends on the letters' height.
        struct SheetGeometry
        {
            int line, row, listHeight, detailTop, detailHeight;
        };
        SheetGeometry sheetGeometry()
        {
            SheetGeometry g;
            g.line = touchCanvas.font(kFontSmall).height();
            g.row = g.line + 5 > 20 ? g.line + 5 : 20;
            g.detailHeight = 4 * g.line + 4;
            g.detailTop = kSheetBarTop - 2 - g.detailHeight;
            g.listHeight = (g.detailTop - 2 - kSheetListTop) / 8 * 8;
            return g;
        }
        /// The list's band of the touch screen, as a canvas of its own.
        Canvas sheetBand(const SheetGeometry &g)
        {
            Canvas &screen = touchCanvas.canvas();
            Canvas band = screen;
            band.tiles = screen.tiles + (kSheetListTop / 8) * (screen.width / 8) * 8;
            band.height = g.listHeight;
            return band;
        }

        /// A button of a sheet, with its word in the middle of it (grey if
        /// it does nothing now).
        void drawSheetButton(const SheetBox &box, const char *label, bool down, bool dead = false)
        {
            Canvas &canvas = touchCanvas.canvas();
            const FontView &medium = touchCanvas.font(kFontMedium), &small = touchCanvas.font(kFontSmall);
            const FontView &font = textWidth(medium, label) <= box.w - 8 ? medium : small;
            canvas.button(box.x, box.y, box.w, box.h, down && !dead);
            drawTextCentred(canvas, font, box.x + box.w / 2, box.y + (box.h - font.height()) / 2, label,
                            inkFor(font, dead ? kUiGrey : (down ? kUiWhite : kUiOrange)));
        }

        // --- The achievements.

        int achCount(int chapter)
        {
            const hldata::AchSet &set = hldata::achSet();
            return set.chapterStart[chapter + 1] - set.chapterStart[chapter];
        }
        int achOf(int chapter, int n)
        {
            const hldata::AchSet &set = hldata::achSet();
            const int id = set.byChapter[set.chapterStart[chapter] + n];
            return id < set.count ? id : 0;
        }
        /// A hidden one says nothing of itself until it is earned.
        const char *achTitle(const hldata::AchievementTracker &tracker, int id)
        {
            return uiText(tracker.set().infos[id].hidden && !tracker.has(id)
                              ? ui::txt::ach_ui::HiddenTitle
                              : ui::ach::name(id));
        }
        /// What a row says at its end: earned, how far along, or nothing.
        void achStatus(const hldata::AchievementTracker &tracker, int id, char *out, std::size_t size)
        {
            if (tracker.has(id))
                ui::putText(out, size, ui::txt::ach_ui::Earned);
            else if (tracker.set().infos[id].goal != 0)
                std::snprintf(out, size, "%d/%d", tracker.progress(id), tracker.set().infos[id].goal);
            else
                out[0] = '\0';
        }
        /// How wide a row's title may be, beside that.
        int achTitleRoom(const FontView &font, const char *status)
        {
            return kSheetListWidth - 28 - textWidth(font, status);
        }
        const char *achText(const hldata::AchievementTracker &tracker, int id)
        {
            return uiText(tracker.set().infos[id].hidden && !tracker.has(id)
                              ? ui::txt::ach_ui::HiddenText
                              : ui::ach::text(id));
        }

        /// The trophy of the top screen's pop-up, small: lit, or not yet.
        void drawTrophy(Canvas &canvas, int x, int y, bool lit)
        {
            static constexpr const char *kCup[12] = {
                "############", "#.########.#", "#.##o#####.#", ".#.#o####.#.", "...#o####...", "....####....",
                ".....##.....", ".....##.....", "....####....", "...######...", "...######...", "............",
            };
            for (int row = 0; row < 12; ++row)
            {
                for (int col = 0; col < 12; ++col)
                {
                    const char c = kCup[row][col];
                    if (c != '.')
                        canvas.pixel(x + col, y + row,
                                     lit ? (c == 'o' ? kUiWhite + 2 : kUiOrange + 2) : (c == 'o' ? kUiGrey : kUiGrey + 1));
                }
            }
        }

        // --- MULTIPLAYER's tiles: six, three by two, each with a picture of
        // our own (none of the console maker's), then BACK under them.

        /// The pictures, twelve by twelve ('#' lit, 'o' bright, '.' nothing),
        /// drawn twice the size: sending (an antenna, waves out), receiving
        /// (an antenna, an arrow in), online (a globe), a demo (a console, an
        /// arrow out), a profile (a head and shoulders), the options (a cog).
#ifndef HLDS_CHILD
        constexpr int kTiles = HLDS_WITH(DECAY) ? 5 : 6; // (Decay has no demo)
#else
        constexpr int kTiles = HLDS_WITH(DECAY) ? 4 : 5; // (no ONLINE: a console sent the game is never online)
#endif
        constexpr const char *kTileIcons[kTiles][12] = {
            {"............", ".#........#.", "#..#....#..#", "#.#..##..#.#", "#.#.#oo#.#.#", "#..#.oo.#..#",
             ".#...##...#.", ".....##.....", ".....##.....", "....####....", "...######...", "............"},
            {".....##.....", ".....##.....", "...#.##.#...", "....####....", ".....##.....", "............",
             "....#..#....", "...#.oo.#...", ".....oo.....", ".....##.....", "....####....", "...######..."},
#ifndef HLDS_CHILD
            {"....####....", "..##.##.##..", ".#..#..#..#.", ".#..#..#..#.", "############", "#...#..#...#",
             "#...#..#...#", "############", ".#..#..#..#.", ".#..#..#..#.", "..##.##.##..", "....####...."},
#endif
#if !HLDS_WITH(DECAY)
            {"..########..", "..#oooooo#..", "..#oooooo#..", "..########..", "..#......#..", "..#.#..#.#..",
             "..########..", "............", ".....##.....", "...######...", "....####....", ".....##....."},
#endif
            {"....####....", "...######...", "...##oo##...", "...######...", "....####....", "............",
             "..########..", ".##########.", ".####oo####.", ".##########.", ".##########.", "............"},
            {".....##.....", "..#.####.#..", ".##########.", "..###..###..", ".###....###.", "####.oo.####",
             "####.oo.####", ".###....###.", "..###..###..", ".##########.", "..#.####.#..", ".....##....."}};
        void drawTileIcon(Canvas &canvas, int x, int y, int which, bool lit)
        {
            for (int row = 0; row < 12; ++row)
            {
                for (int col = 0; col < 12; ++col)
                {
                    const char c = kTileIcons[which][row][col];
                    if (c == '.')
                        continue;
                    const int colour = lit ? (c == 'o' ? kUiWhite + 2 : kUiOrange + 2) : (c == 'o' ? kUiGrey + 1 : kUiGrey);
                    canvas.fill(x + col * 2, y + row * 2, 2, 2, colour);
                }
            }
        }
        struct TileBox
        {
            int x, y, w, h;
        };
        /// Where MULTIPLAYER's row `row` is: a tile (three, then the others
        /// under them), or BACK.
        /// WHICH HAND?: a big button each, on its own side.
        TileBox handTile(int row) { return TileBox{8 + row * 124, 44, 116, 132}; }
        TileBox multiTile(int row)
        {
            if (row >= kTiles)
                return TileBox{28, 142, 200, 20};
            if (row < 3)
                return TileBox{8 + row * 82, 28, 76, 52};
            // (Those under them in the middle: three, or two.)
            return TileBox{8 + (6 - kTiles) * 41 + (row - 3) * 82, 84, 76, 52};
        }

        // --- The settings: a category a page, each a list of rows.

        constexpr int kSettingsChapters = 6;
        const TextRef kSettingsChapterNames[kSettingsChapters] = {opt::ChapterSound, opt::ChapterGraphics,
                                                                  opt::ChapterControls, opt::ChapterTouch,
                                                                  opt::ChapterButtons, opt::ChapterOther};
        const Row kSoundRows[] = {{Kind::Value, kDsp, opt::RowRoomEffects},  {Kind::Value, kOutput, opt::RowOutput},
                                  {Kind::Value, kQuality, opt::RowQuality},    {Kind::Slider, kMusic, opt::RowMusic},
                                  {Kind::Slider, kEffects, opt::RowEffects},   {Kind::Slider, kVoices, opt::RowVoices},
                                  {Kind::Slider, kAmbience, opt::RowAmbience}, {Kind::Value, kFocus, opt::RowFocus}};
        const TextRef kQualityName[hldata::kQualityChoices] = {opt::QualityStandard, opt::QualityHigh};
        const TextRef kRoomName[hldata::kRoomChoices] = {opt::Off, opt::RoomClassic, opt::RoomEnhanced};
        const TextRef kOutputName[hldata::kOutputChoices] = {opt::OutputSpeakers, opt::OutputHeadphones, opt::OutputMono};
        const TextRef kFocusName[hldata::kFocusChoices] = {opt::Off, opt::FocusLight, opt::FocusStrong};
        const TextRef kFogTypeName[hldata::kFogTypes] = {opt::Off, opt::FogWhenNeeded, opt::FogAlways};
        const TextRef kFogColourName[hldata::kFogColours] = {opt::FogBlack, opt::FogGrey, opt::FogBlue, opt::FogBrown,
                                                             opt::FogGreen};
        const TextRef kDetailName[hldata::kDetailLevels] = {opt::DetailLow, opt::DetailNormal, opt::DetailHigh,
                                                            opt::DetailFull};
        const TextRef kFavourName[hldata::kFavourChoices] = {opt::FavourBalanced, opt::FavourPeople, opt::FavourWeapon};
        const TextRef kDebrisName[hldata::kDebrisChoices] = {opt::DebrisReduced, opt::DebrisHigh, opt::DebrisFull};
        const TextRef kDrawDistanceName[hldata::kDrawDistances] = {opt::DistanceFar, opt::DistanceMedium,
                                                                   opt::DistanceNear, opt::Auto};
        const Row kGraphicsRows[] = {{Kind::Value, kFog, opt::RowFog},
                                     {Kind::Slider, kFogStrength, opt::RowFogStrength},
                                     {Kind::Slider, kFogDistance, opt::RowFogDistance},
                                     {Kind::Value, kFogColour, opt::RowFogColour},
                                     {Kind::Value, kModelDetail, opt::RowModelDetail},
                                     {Kind::Value, kWorldDetail, opt::RowWorldDetail},
                                     {Kind::Value, kModelLimit, opt::RowModelLimit},
                                     {Kind::Value, kFavour, opt::RowFavour},
                                     {Kind::Value, kDebris, opt::RowDebris},
                                     {Kind::Value, kDrawDistance, opt::RowDrawDistance},
                                     {Kind::Value, kDsiLight, opt::RowDsiLight},
                                     {Kind::Value, kWater, opt::RowWater},
                                     {Kind::Value, kScreen, opt::RowScreen}};
        const Row kControlRows[] = {{Kind::Value, kScheme, opt::RowLayout},          {Kind::Value, kHand, opt::RowHand},
                                    {Kind::Value, kDuck, opt::RowCrouch},            {Kind::Value, kWalk, opt::RowWalk},
                                    {Kind::Value, kJumpButton, opt::RowJumpButton}, {Kind::Value, kTapJump, opt::RowTapJump},
                                    {Kind::Value, kTapUse, opt::RowTapUse},          {Kind::Value, kCrouchJump, opt::RowCrouchJump},
                                    {Kind::Value, kPadSide, opt::RowPadSide},        {Kind::Value, kPadUp, opt::RowPadUp},
                                    {Kind::Value, kAutoaim, opt::RowAutoaim},
                                    {Kind::Value, kUseMarks, opt::RowUseMarks},
#ifndef HLDS_CHILD
                                    {Kind::Value, kLockOn, opt::RowLockOn},
                                    {Kind::Value, kLockWay, opt::RowLockWay},
#endif
#if !HLDS_WITH(DECAY) // (no spray in a mission; the last: noSpray)
                                    {Kind::Value, kSprayWay, opt::RowSprayWay},
#endif
        };
        const Row kTouchRows[] = {{Kind::Slider, kAimSpeed, opt::RowAimSpeed},
                                  {Kind::Slider, kPitchSpeed, opt::RowPitchSpeed},
                                  {Kind::Value, kInvert, opt::RowInvert},
                                  {Kind::Slider, kFirmness, opt::RowFirmness},
                                  {Kind::Value, kFirmPress, opt::RowFirmPress}};
        const Row kOtherRows[] = {{Kind::Value, kBob, opt::RowBob},
                                  {Kind::Value, kReadout, opt::RowReadout},
                                  {Kind::Value, kPopups, opt::RowPopups},
                                  {Kind::Value, kAutosave, opt::RowAutosave},
                                  {Kind::Value, kHideMapName, opt::RowHideMapName},
#ifndef HLDS_CHILD
                                  {Kind::Value, kVibration, opt::RowVibration},
#endif
                                  {Kind::Value, kCheats, opt::RowCheats},
                                  {Kind::Value, kKeyboard, opt::RowKeyboard},
        };
        /// BUTTONS' rows: an action's name (HlControls.hpp's Action order).
        const TextRef kActionName[kActionCount] = {
            opt::ActionForward, opt::ActionBack,       opt::ActionLeft,       opt::ActionRight,      opt::ActionFire,
            opt::ActionAltFire, opt::ActionJump,       opt::ActionDuck,       opt::ActionReload,     opt::ActionUse,
            opt::ActionNextWeapon, opt::ActionPrevWeapon, opt::ActionLamp,   opt::ActionWalk,       opt::ActionLookUp,
            opt::ActionLookDown, opt::ActionTurnLeft,  opt::ActionTurnRight,  opt::ActionTalk,
            HLDS_WITH(DECAY) ? opt::ActionSwitch : opt::ActionSpray,
#ifndef HLDS_CHILD
            opt::ActionLock,
#endif
        };
        /// No rows about sprays: the PlayStation 2 version of the game has none.
        bool noSpray() { return !HLDS_WITH(DECAY) && activeEdition == kEditionPs2; }
        /// The action a row of BUTTONS is for: all of them in their order, but
        /// SPRAY's where there is none.
        int rowAction(int row) { return noSpray() && row >= kActionSpray ? row + 1 : row; }
        /// Category `chapter`'s rows (BUTTONS: one an action, made here).
        const Row *settingsRows(int chapter, int &count)
        {
            static Row keyRows[kActionCount];
            switch (chapter)
            {
            case 0: count = static_cast<int>(sizeof(kSoundRows) / sizeof(kSoundRows[0])); return kSoundRows;
            case 1: count = static_cast<int>(sizeof(kGraphicsRows) / sizeof(kGraphicsRows[0])); return kGraphicsRows;
            case 2: count = static_cast<int>(sizeof(kControlRows) / sizeof(kControlRows[0])) - (noSpray() ? 1 : 0); return kControlRows;
            case 3: count = static_cast<int>(sizeof(kTouchRows) / sizeof(kTouchRows[0])); return kTouchRows;
            case 4:
                // (SPRAY's, the last: SWITCH in Decay, which a console sent the
                // game never has.)
#ifdef HLDS_CHILD
                static_assert(kActionSpray == kActionCount - 1);
                count = HLDS_WITH(DECAY) ? kActionSpray : kActionCount;
#else
                count = kActionCount - (noSpray() ? 1 : 0);
#endif
                for (int a = 0; a < count; ++a)
                    keyRows[a] = Row{Kind::Value, kKey, kActionName[rowAction(a)]};
                return keyRows;
            default: count = static_cast<int>(sizeof(kOtherRows) / sizeof(kOtherRows[0])); return kOtherRows;
            }
        }
        // --- PROFILE: the player as the others see them in a match, a sheet
        // of one page whose rows are settings' rows.
#if HLDS_WITH(DECAY) // (Gina and Colette look as they do: the name, typed from the page before)
        const Row kProfileRows[] = {{Kind::Value, kProfName, lob::RowName}};
#else
        const Row kProfileRows[] = {{Kind::Value, kProfName, lob::RowName},
                                    {Kind::Value, kProfModel, lob::RowModel},
                                    {Kind::Slider, kProfTop, lob::RowTop},
                                    {Kind::Slider, kProfBottom, lob::RowBottom},
                                    {Kind::Value, kProfSpray, lob::RowSpray},
                                    {Kind::Value, kProfSprayColour, lob::RowSprayColour}};
        const TextRef kSprayColourName[kSprayColours] = {lob::SprayOrange, lob::SprayYellow,    lob::SprayBlue,
                                                         lob::SprayLightBlue, lob::SprayGreen,  lob::SprayRed,
                                                         lob::SprayBrown,  lob::SprayLightGrey, lob::SprayDarkGrey};
        /// The spray logos (ui/logos.hic), read while PROFILE is open.
        std::uint32_t *logoWords = nullptr;
        LogosView logos;
        void readLogos()
        {
            std::free(logoWords);
            logoWords = nullptr;
            logos = LogosView();
            std::FILE *file = std::fopen(global.commonPath(kLogosFile).c_str(), "rb");
            if (file == nullptr)
                return;
            std::fseek(file, 0, SEEK_END);
            const long size = std::ftell(file);
            std::fseek(file, 0, SEEK_SET);
            // (The size is the card's word: bounded before it is believed.)
            const long most = static_cast<long>(sizeof(IconsHeader) + kLogosMost * (kLogoSize * iconRowWords(kLogoSize) * 4 +
                                                                                    kLogoNameBytes));
            logoWords = size > 0 && size <= most ? static_cast<std::uint32_t *>(std::malloc(static_cast<std::size_t>(size)))
                                                 : nullptr;
            const bool got = logoWords != nullptr &&
                             std::fread(logoWords, 1, static_cast<std::size_t>(size), file) == static_cast<std::size_t>(size);
            std::fclose(file);
            if (!got || !logos.open(reinterpret_cast<const std::uint8_t *>(logoWords), static_cast<std::size_t>(size)))
            {
                std::free(logoWords);
                logoWords = nullptr;
                logos = LogosView();
            }
        }
        void dropLogos()
        {
            std::free(logoWords);
            logoWords = nullptr;
            logos = LogosView();
        }
        bool sprayMissing(Id id) { return id == kProfSpray && logos.count() == 0; }
#endif
#if HLDS_WITH(DECAY)
        constexpr bool sprayMissing(Id) { return false; }
#endif
        /// Where the spray is shown, in the box under PROFILE's list: a block
        /// of cells of the touch screen in colours of their own (its colour).
        constexpr int kSprayCellX = 27, kSprayCellY = 17;
        // (The pages that are sheets of settings' rows, by their numbers:
        // Menu::Page's.)
        constexpr int kPageSettings = 1, kPageHost = 8, kPageLobby = 10, kPageProfile = 17, kPageSend = 18,
                      kPageStarting = 19;
        /// HOST's MATCH: the settings of the match it is to start.
        const Row kHostRows[] = {
#if HLDS_WITH(DECAY)
                                 // (A mission: its two, and it is played one way. Talking,
                                 // the last: online alone.)
                                 {Kind::Value, kSeat, ""},
                                 {Kind::Value, kSeat, ""},
                                 {Kind::Value, kNetCharacter, mis::RowCharacter},
                                 {Kind::Value, kNetMap, mis::RowMission},
                                 {Kind::Value, kNetContinue, host::RowContinue},
                                 {Kind::Value, kNetSkill, lob::RowSkill},
                                 {Kind::Value, kNetAim, lob::RowAim},
                                 {Kind::Value, kNetVoice, host::RowVoice}};
#ifndef HLDS_CHILD
        /// ... played by one.
        const Row kSoloRows[] = {{Kind::Value, kNetContinue, host::RowContinue},
                                 {Kind::Value, kNetMap, mis::RowMission},
                                 {Kind::Value, kNetCharacter, mis::RowStartAs},
                                 {Kind::Value, kNetSkill, lob::RowSkill},
                                 {Kind::Value, kNetAim, lob::RowAim}};
#endif
#else
                                 {Kind::Value, kNetMode, lob::RowMode},
                                 {Kind::Value, kNetMap, lob::RowMap},
                                 {Kind::Value, kNetFrags, lob::RowFrags},
                                 {Kind::Value, kNetMinutes, lob::RowMinutes},
                                 {Kind::Value, kNetMost, lob::RowMost},
                                 {Kind::Value, kNetStay, lob::RowStay},
                                 {Kind::Value, kNetFall, lob::RowFall},
                                 {Kind::Value, kNetFriendly, lob::RowFriendly},
                                 {Kind::Value, kNetLamp, lob::RowLamp},
                                 {Kind::Value, kNetAim, lob::RowAim},
#ifndef HLDS_CHILD
                                 {Kind::Value, kNetVoice, host::RowVoice},
                                 {Kind::Value, kNetIdle, host::RowIdle},
                                 {Kind::Value, kNetJoinOn, host::RowJoin},
#endif
                                 {Kind::Value, kNetSkill, lob::RowSkill},
                                 {Kind::Value, kNetGuests, lob::RowGuests}};
#endif
#ifndef HLDS_CHILD
        /// The chapters of HOST.
#if HLDS_WITH(DECAY)
        // (One page, its players among its rows. Its missions follow each
        // other: nothing to say of what is next.)
        constexpr int kHostMatch = 0, kHostNext = -1, kHostPlayers = 0;
#else
        constexpr int kHostMatch = 0, kHostNext = 1, kHostPlayers = 2;
#endif
        /// NEXT MAP's: what follows a match; with Rotation, its list.
        int rotChosen = 0;
#if HLDS_WITH(NET)
        int rotPick = 0;
        const Row *nextRows(int &count)
        {
            static Row rows[8 + kRotationMost];
            static char names[kRotationMost][8];
            count = 0;
            rows[count++] = Row{Kind::Value, kNetNext, host::RowNext};
            if (settings.nextMode == kNextVote)
                rows[count++] = Row{Kind::Value, kNetVoteTime, host::RowVoteTime};
            else if (settings.nextMode == kNextWinner || settings.nextMode == kNextTurns)
                rows[count++] = Row{Kind::Value, kNetVoteTime, host::RowChoiceTime};
            rows[count++] = Row{Kind::Value, kNetChat, host::RowScores};
            rows[count++] = Row{Kind::Value, kNetTotals, host::RowTotals};
            if (settings.nextMode != kNextRotation)
                return rows;
            rows[count++] = Row{Kind::Value, kRotPick, host::RowPick};
            rows[count++] = Row{Kind::Value, kRotAdd, host::RowAdd};
            rows[count++] = Row{Kind::Value, kRotUp, host::RowUp};
            rows[count++] = Row{Kind::Value, kRotDown, host::RowDown};
            rows[count++] = Row{Kind::Value, kRotOut, host::RowOut};
            for (int n = 0; n < settings.rotationCount; ++n)
            {
                std::snprintf(names[n], sizeof(names[n]), "%s%d", n == rotChosen ? "> " : "", n + 1);
                rows[count++] = Row{Kind::Value, static_cast<Id>(kRotItem + n), names[n]};
            }
            return rows;
        }
#endif
        /// The name of the map with this hash, as the card has it.
        const char *rotName(std::uint32_t hash)
        {
            for (const NetMapInfo &map : netGame.mapInfo())
            {
                if (nameHash(map.name.c_str()) == hash)
                    return map.name.c_str();
            }
            return uiText(host::NotOnCard);
        }
#else
        constexpr int kHostMatch = 0, kHostPlayers = 1;
#endif
#if HLDS_WITH(NET)
        /// PLAYERS (the host's second chapter, a client's lobby): the team
        /// asked for, in teamplay; then a row for each place the match has.
        const Row *seatRows(int &count)
        {
            static Row rows[kNetPlayers + 2];
            count = 0;
            const NetMatch &match = netGame.match();
            // (At the door of a match: who plays is not known yet.)
            if (netGame.atDoor())
                return rows;
            if (match.rules.teams())
                rows[count++] = Row{Kind::Value, kNetTeam, lob::RowTeam};
            int most = match.rules.most;
#if HLDS_WATCHES
#if !HLDS_WITH(DECAY) // (nobody watches a mission, and a match's host plays)
            if (!netGame.isHost())
                rows[count++] = Row{Kind::Value, kNetWatch, lob::RowWatch};
#endif
            // (Who watches has a row too, beside the places to play.)
            for (int p = 0; p < kNetPlayers; ++p)
                most += netHere(match, p) && netWatching(match, p) ? 1 : 0;
#endif
            for (int n = 0; n < most && n < kNetPlayers; ++n)
                rows[count++] = Row{Kind::Value, kSeat, ""};
#if HLDS_WITH(DECAY)
            rows[count++] = Row{Kind::Value, kNetCharacter, mis::RowCharacter};
#endif
            return rows;
        }
        /// SEND THE GAME: a row for each console that has come for it.
        const Row *sendRows(int &count)
        {
            static Row rows[15];
            count = 0;
#ifndef HLDS_CHILD
            const unsigned here = dlsend::consoles();
            for (int n = 1; n < 16; ++n)
            {
                if ((here >> n) & 1)
                    rows[count++] = Row{Kind::Value, kDlSeat, ""};
            }
#endif
            return rows;
        }
        /// Console `row` of those come: its number with the radio (-1: none).
        int sendConsole(int row)
        {
#ifndef HLDS_CHILD
            const unsigned here = dlsend::consoles();
            for (int n = 1; n < 16; ++n)
            {
                if (((here >> n) & 1) && row-- == 0)
                    return n;
            }
#else
            (void)row;
#endif
            return -1;
        }
        /// STARTING: a row for each player there.
        int startPlayer(int row)
        {
            if (!HLDS_WITH(NET))
                return -1;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (netHere(netGame.match(), p) && row-- == 0)
                    return p;
            }
            return -1;
        }
        const Row *startRows(int &count)
        {
            static Row rows[kNetPlayers];
            count = 0;
            while (count < kNetPlayers && startPlayer(count) >= 0)
                rows[count++] = Row{Kind::Value, kStartSeat, ""};
            return rows;
        }
#endif
        /// A sheet's rows: OPTIONS' category `chapter`'s, PROFILE's, HOST's
        /// (MATCH, PLAYERS), the lobby's, SEND THE GAME's, STARTING's.
        const Row *sheetRows(int page, int chapter, int &count)
        {
#if HLDS_WITH(NET)
            if (page == kPageSend)
                return sendRows(count);
            if (page == kPageStarting)
                return startRows(count);
            if (page == kPageProfile)
            {
                // (The last two are the spray's.)
                count = static_cast<int>(sizeof(kProfileRows) / sizeof(kProfileRows[0])) - (noSpray() ? 2 : 0);
                return kProfileRows;
            }
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
            if (page == kPageHost && netGame.solo())
            {
                count = static_cast<int>(sizeof(kSoloRows) / sizeof(kSoloRows[0]));
                return kSoloRows;
            }
#endif
            if (page == kPageHost && chapter == kHostMatch)
            {
                count = static_cast<int>(sizeof(kHostRows) / sizeof(kHostRows[0]));
                // (Online: no Download Play there -- its row, the last, not shown;
                // a mission's last is what is online's alone.)
                if (netGame.online() != HLDS_WITH(DECAY))
                    --count;
                return kHostRows;
            }
#ifndef HLDS_CHILD
            if (page == kPageHost && chapter == kHostNext)
                return nextRows(count);
#endif
            if (page == kPageHost || page == kPageLobby)
                return seatRows(count);
#else
            (void)page;
#endif
            return settingsRows(chapter, count);
        }

        // --- HOST and the lobby: the match's settings (settings v14's), and
        // who is there.

        /// Which of the card's multiplayer maps is hosted: the settings', if
        /// the card has it; else the first (-1: none).
        int hostIndex()
        {
            const std::vector<NetMapInfo> &maps = netGame.mapInfo();
            for (std::size_t i = 0; i < maps.size(); ++i)
            {
                if (maps[i].name == settings.hostMap)
                    return static_cast<int>(i);
            }
            return maps.empty() ? -1 : 0;
        }
#if HLDS_WITH(OPFOR)
        /// HOST's map is one for Capture the Flag, which decides the mode.
        bool hostCtf()
        {
            const int at = hostIndex();
            return at >= 0 && netMapCtf(netGame.mapInfo()[static_cast<std::size_t>(at)].name.c_str());
        }
        /// A team's name, in Capture the Flag.
        const char *ctfTeam(int team) { return uiText(team == kCtfBlackMesa ? ctx::BlackMesa : ctx::OpposingForce); }
#endif
        /// HOST's map fits every console sent the game that is here (as they
        /// have said what a map may take of them), or none is.
        bool hostMapFits()
        {
            const int at = hostIndex();
            return !netGame.guestMaps() || at < 0 ||
                   netMapOffered(netGame.mapInfo()[static_cast<std::size_t>(at)], true, netGame.guestRoom());
        }
        HL_OVL_CODE(front) void setHostMapBody(int index)
        {
            const std::vector<NetMapInfo> &maps = netGame.mapInfo();
            if (index < 0 || index >= static_cast<int>(maps.size()))
                return;
            const std::string &name = maps[static_cast<std::size_t>(index)].name;
            std::memset(settings.hostMap, 0, sizeof(settings.hostMap));
            std::memcpy(settings.hostMap, name.data(),
                        name.size() < sizeof(settings.hostMap) ? name.size() : sizeof(settings.hostMap) - 1);
        }

        HL_OVL_GATED void setHostMap(int index)
        {
            HL_MENU_FRONT();
            setHostMapBody(index);
        }
#if HLDS_WITH(DECAY)
        /// The map of the checkpoint chosen, if one is.
        void missionMapSet()
        {
            const std::uint32_t map = netGame.missionMap();
            for (std::size_t n = 0; map != 0 && n < netGame.mapInfo().size(); ++n)
            {
                if (nameHash(netGame.mapInfo()[n].name.c_str()) == map)
                    setHostMap(static_cast<int>(n));
            }
        }
#endif
#if HLDS_WITH(DECAY)
        /// Which mission is hosted (decay::kMissions), or -1.
        int hostMission()
        {
            const int at = hostIndex();
            return at < 0 ? -1 : decay::missionOf(netGame.mapInfo()[static_cast<std::size_t>(at)].name.c_str());
        }
        /// The next of the missions the card has, in their own order.
        int missionStep(int step)
        {
            const std::vector<NetMapInfo> &maps = netGame.mapInfo();
            int mission = hostMission();
            for (int n = 0; n < decay::kMissionCount; ++n)
            {
                mission = (mission + step + decay::kMissionCount) % decay::kMissionCount;
                for (std::size_t i = 0; i < maps.size(); ++i)
                    if (maps[i].name == decay::kMissions[mission])
                        return static_cast<int>(i);
            }
            return -1;
        }
        /// It may not be begun yet. (Gone on with, it was begun before: on
        /// the partner's console, if not on this one.)
        bool missionShut()
        {
            return netGame.missionChoice() == NetGame::kMissionNew && !netGame.missionBook().open(hostMission());
        }
        /// What the mission is about; or why it cannot be played.
        void missionAbout(char *out, std::size_t size)
        {
            static constexpr TextRef kAbout[decay::kMissionCount] = {mis::About1, mis::About2,  mis::About3,  mis::About4,
                                                                     mis::About5, mis::About6,  mis::About7,  mis::About8,
                                                                     mis::About9, mis::About10, mis::About11, mis::About12};
            const int mission = hostMission();
            out[0] = 0;
            if (mission < 0)
                ui::putText(out, size, lob::DeadNoMap);
            else if (!missionShut())
                ui::putText(out, size, kAbout[mission]);
            else if (mission == decay::kMissionBonus)
                ui::putText(out, size, mis::LockedBonus);
            else
                std::snprintf(out, size, uiText(mis::LockedAfter), decay::kMissionNames[mission - 1]);
        }
#endif
        /// How many are in the game (the host among them).
        int playersHere()
        {
            if (!HLDS_WITH(NET))
                return 0;
            int here = 0;
            for (int p = 0; p < kNetPlayers; ++p)
                here += netHere(netGame.match(), p) ? 1 : 0;
            return here;
        }
        /// How many of a page's rows are before its places (one that has them).
        int seatsFrom(const Row *rows)
        {
            int n = 0;
            while (rows[n].id != kSeat)
                ++n;
            return n;
        }
        /// The player in place `n` of PLAYERS: those there, in turn; then
        /// -1, an open place.
        int seatPlayer(int n)
        {
            if (!HLDS_WITH(NET))
                return -1;
            for (int p = 0; p < kNetPlayers; ++p)
            {
                if (netHere(netGame.match(), p) && n-- == 0)
                    return p;
            }
            return -1;
        }
        /// The players' swatches back to the touch screen's own colours
        /// (Menu::drawSeat).
        void untintSeats();
#if HLDS_WITH(DECAY)
        /// What CONTINUE MISSION's row says of itself.
        TextRef missionHelpText()
        {
            return netGame.missionChoice() == NetGame::kMissionTheirs ? host::MissionComing
                   : netGame.missionTheirsNewer()                     ? host::MissionNewer
                                                                      : host::HelpContinue;
        }
#endif
        /// Why a row of HOST or of the lobby can do nothing now (null: it
        /// can).
        HL_OVL_CODE(front) const char *hostDeadBody(Id id)
        {
            switch (id)
            {
            case kNetFriendly:
#if HLDS_WITH(OPFOR)
                if (hostCtf())
                    return nullptr;
#endif
                return settings.hostMode == kModeTeamplay ? nullptr : uiText(lob::DeadFriendly);
#if HLDS_WITH(OPFOR)
            case kNetMode:
                return hostCtf() ? uiText(ctx::DeadMode) : nullptr;
#endif
#ifndef HLDS_CHILD
            case kNetVoice:
                return netGame.online() ? nullptr : uiText(host::DeadVoice);
#if HLDS_WITH(DECAY)
            case kNetContinue:
                return netGame.missionAny() ? nullptr : uiText(host::DeadContinue);
#endif
#endif
#if HLDS_WITH(DECAY)
            case kNetCharacter:
                return netGame.match().rules.has(kRuleSeatsSet) ? uiText(netGame.solo() ? mis::DeadStartAs : mis::DeadCharacter) : nullptr;
#endif
#if HLDS_WATCHES
            case kNetWatch:
                return netGame.watching() && !netGame.placeLeft() ? uiText(lob::DeadPlay) : nullptr;
#endif
            case kNetGuests:
                return netAnyGuestMap(netGame.mapInfo(), netGame.guestRoom())
                           ? nullptr
                           : uiText(lob::DeadGuests);
            case kNetMap:
#ifndef HLDS_CHILD
                if (!HLDS_WITH(DECAY) && settings.nextMode == kNextVote && playersHere() > 1)
                    return uiText(host::DeadVote);
#endif
                return netGame.mapInfo().empty() ? uiText(lob::DeadNoMap) : nullptr;
            default:
                return nullptr;
            }
        }

        HL_OVL_GATED const char *hostDead(Id id)
        {
            // (Every sheet's rows are asked, OPTIONS's in play too, a map
            // holding the overlay's memory: only HOST's and the lobby's
            // can be dead, and those show with no map up.)
            if (id != kNetFriendly && id != kNetVoice && id != kNetGuests && id != kNetMap && id != kNetWatch
#ifndef HLDS_CHILD
                && id != kNetContinue
#endif
#if HLDS_WITH(OPFOR)
                && id != kNetMode
#endif
#if HLDS_WITH(DECAY)
                && id != kNetCharacter
#endif
            )
                return nullptr;
            HL_MENU_FRONT();
            return hostDeadBody(id);
        }
        /// Signal bars: four of them, rising, lit up to `bars` (-1: not known,
        /// none drawn).
        void drawBars(Canvas &canvas, int x, int y, int bars)
        {
            if (bars < 0)
                return;
            for (int b = 0; b < 4; ++b)
            {
                const int high = 3 + b * 2;
                canvas.fill(x + b * 3, y + 9 - high, 2, high, b < bars ? kUiOrange + 2 : kUiGrey + 1);
            }
        }

        /// What a setting is now, as its row says it.
        void settingValue(Id id, int action, char *out, std::size_t size)
        {
#ifndef HLDS_CHILD
            if (id >= kRotItem && id <= kRotItemLast)
            {
                std::snprintf(out, size, "%s", rotName(settings.rotation[id - kRotItem]));
                return;
            }
#endif
            switch (id)
            {
#if HLDS_WITH(NET)
            // (HOST's, the lobby's, PROFILE's: none in a program without
            // games between consoles.)
            case kNetMode:
#if HLDS_WITH(OPFOR)
                if (hostCtf())
                {
                    ui::putText(out, size, ctx::Mode);
                    break;
                }
#endif
                ui::putText(out, size, settings.hostMode == kModeTeamplay ? lob::Teamplay : lob::Deathmatch);
                break;
            case kNetMap:
            {
#if HLDS_WITH(DECAY)
                if (const int mission = hostMission(); mission >= 0)
                {
                    std::snprintf(out, size, uiText(missionShut() ? mis::WhichLocked : mis::Which), mission + 1, decay::kMissionNames[mission]);
                    break;
                }
#endif
                const int at = hostIndex();
                std::snprintf(out, size, "%s", at < 0 ? uiText(lob::None) : netGame.mapInfo()[static_cast<std::size_t>(at)].name.c_str());
                break;
            }
            case kNetFrags:
                if (settings.fragLimit == 0)
                    ui::putText(out, size, lob::None);
                else
                    std::snprintf(out, size, "%d", settings.fragLimit);
                break;
            case kNetMinutes:
                if (settings.minuteLimit == 0)
                    ui::putText(out, size, lob::None);
                else
                    std::snprintf(out, size, uiText(lob::Minutes), settings.minuteLimit);
                break;
            case kNetMost: std::snprintf(out, size, uiText(lob::UpTo), settings.maxPlayers); break;
#ifndef HLDS_CHILD
            case kNetChat: std::snprintf(out, size, uiText(host::Seconds), settings.chatSeconds); break;
            case kNetVoteTime:
                if (settings.voteSeconds < 60)
                    std::snprintf(out, size, uiText(host::Seconds), settings.voteSeconds);
                else if (settings.voteSeconds % 60 == 0)
                    std::snprintf(out, size, uiText(host::Minute), settings.voteSeconds / 60, settings.voteSeconds == 60 ? "" : "s");
                else
                    std::snprintf(out, size, uiText(host::MinSeconds), settings.voteSeconds / 60, settings.voteSeconds % 60);
                break;
            case kNetTotals: ui::putText(out, size, settings.sessionTotals ? host::On : host::Off); break;
            case kNetNext:
            {
                static const TextRef kNames[kNextChoices] = {host::NextHost, host::NextRotation, host::NextVote,
                                                             host::NextWinner, host::NextTurns};
                ui::putText(out, size, kNames[settings.nextMode]);
                break;
            }
            case kRotPick:
                std::snprintf(out, size, "%s", netGame.mapInfo().empty() ? uiText(host::None)
                              : netGame.mapInfo()[static_cast<std::size_t>(rotPick) % netGame.mapInfo().size()].name.c_str());
                break;
            case kRotAdd:
            case kRotUp:
            case kRotDown:
            case kRotOut: out[0] = 0; break;
#endif
            case kNetStay: ui::putText(out, size, settings.weaponsStay ? lob::On : lob::Off); break;
            case kNetFall: ui::putText(out, size, settings.fallDamage != 0 ? lob::Realistic : lob::Normal); break;
            case kNetFriendly: ui::putText(out, size, settings.friendlyFire ? lob::On : lob::Off); break;
            case kNetLamp: ui::putText(out, size, settings.flashlight ? lob::Allowed : lob::NotAllowed); break;
            case kNetAim: ui::putText(out, size, settings.hostAutoaim ? lob::On : lob::Off); break;
#if HLDS_WATCHES
            case kNetWatch: ui::putText(out, size, netGame.watching() ? lob::Watching : lob::Playing); break;
#endif
#ifndef HLDS_CHILD
            case kNetVoice:
                ui::putText(out, size, settings.hostVoice == hldata::kHostVoiceOpenMic ? host::VoiceOpen
                                     : settings.hostVoice != hldata::kHostVoiceOff  ? host::VoiceHold
                                                                                     : host::Off);
                break;
            case kNetIdle:
                if (settings.hostIdleMinutes == 0)
                    ui::putText(out, size, host::IdleKept);
                else
                    std::snprintf(out, size, uiText(host::IdleOut), settings.hostIdleMinutes);
                break;
            case kNetJoinOn:
                ui::putText(out, size, settings.hostJoin == hldata::kHostJoinAsk ? host::JoinAsk : host::JoinNo);
                break;
#if HLDS_WITH(DECAY)
            case kNetContinue: netGame.missionSays(out, size); break;
#endif
#endif
#if HLDS_WITH(DECAY)
            case kNetCharacter: ui::putText(out, size, netGame.match().seat(netGame.match().me) == 0 ? mis::Gina : mis::Colette); break;
#endif
            case kNetGuests: ui::putText(out, size, settings.allowGuests ? lob::LetIn : lob::NotLetIn); break;
            case kNetTeam:
            {
                const NetMatch &match = netGame.match();
                const int team = match.profiles[match.me].team, asked = match.myProfile.asked;
                if (team == 0)
                    ui::putText(out, size, lob::TeamUnknown);
#if HLDS_WITH(OPFOR)
                else if (match.rules.ctf() && asked != 0 && asked != team)
                    std::snprintf(out, size, uiText(ctx::TeamFull), ctfTeam(team), ctfTeam(asked));
                else if (match.rules.ctf())
                    std::snprintf(out, size, "%s", ctfTeam(team));
#endif
                else if (asked != 0 && asked != team)
                    std::snprintf(out, size, uiText(lob::TeamFull), team, asked);
                else
                    std::snprintf(out, size, "%d", team);
                break;
            }
            case kProfName: std::snprintf(out, size, "%s", settings.playerName()); break;
            case kProfModel: std::snprintf(out, size, "%s", characterName(settings.playerModel % kCharacterCount)); break;
#if !HLDS_WITH(DECAY)
            case kProfSpray:
                std::snprintf(out, size, "%s", logos.count() == 0 ? uiText(lob::SprayNone) : logos.name(settings.spray % logos.count()));
                break;
            case kProfSprayColour: ui::putText(out, size, kSprayColourName[settings.sprayColour % kSprayColours]); break;
#endif
#endif
            case kDsp: ui::putText(out, size, kRoomName[settings.roomEffects]); break;
            case kOutput: ui::putText(out, size, kOutputName[settings.outputMode]); break;
            case kFocus: ui::putText(out, size, kFocusName[settings.dialogueFocus]); break;
            case kQuality:
                ui::putText(out, size, isDSiMode() ? kQualityName[settings.soundQuality] : opt::QualityDs);
                break;
            case kReadout: ui::putText(out, size, settings.debugReadout ? opt::On : opt::Off); break;
            case kBob: ui::putText(out, size, settings.viewBob ? opt::On : opt::Off); break;
            case kAutoaim: ui::putText(out, size, settings.autoaim ? opt::On : opt::Off); break;
            case kPopups: ui::putText(out, size, settings.achievementPopups ? opt::On : opt::Off); break;
            case kAutosave: ui::putText(out, size, settings.autosave ? opt::On : opt::Off); break;
            case kHideMapName: ui::putText(out, size, settings.hideMapName ? opt::On : opt::Off); break;
#ifndef HLDS_CHILD
            case kVibration:
                ui::putText(out, size, !slot2::hasRumble()      ? opt::NoRumblePak
                                     : settings.vibration == 0 ? opt::Off
                                     : settings.vibration == 1 ? opt::VibrationLight
                                                               : opt::VibrationStrong);
                break;
#endif
            case kCheats: ui::putText(out, size, settings.cheats ? opt::On : opt::Off); break;
            case kKeyboard:
                ui::putText(out, size, settings.keyboardLayout == hldata::kKeyboardAzerty ? opt::KeyboardAzerty : opt::KeyboardQwerty);
                break;
            case kFog: ui::putText(out, size, kFogTypeName[settings.graphics.fog]); break;
            case kFogColour: ui::putText(out, size, kFogColourName[settings.graphics.fogColour]); break;
            case kModelDetail: ui::putText(out, size, kDetailName[settings.graphics.modelDetail]); break;
            case kWorldDetail: ui::putText(out, size, kDetailName[settings.graphics.worldDetail]); break;
            case kModelLimit:
                if (settings.graphics.modelLimit == 0)
                    ui::putText(out, size, opt::Auto);
                else
                    std::snprintf(out, size, "%d", settings.graphics.modelLimit);
                break;
            case kFavour: ui::putText(out, size, kFavourName[settings.graphics.favour]); break;
            case kDebris: ui::putText(out, size, kDebrisName[settings.graphics.debris]); break;
            case kDrawDistance: ui::putText(out, size, kDrawDistanceName[settings.graphics.drawDistance]); break;
            case kDsiLight:
                ui::putText(out, size, !isDSiMode() ? opt::DsiOnly : settings.graphics.dsiLight ? opt::On : opt::Off);
                break;
            case kWater:
                // (A DS sent the game is never sent the water's runs.)
                ui::putText(out, size, !hldata::fullGuest() ? opt::DsiOnly
                                       : settings.waterRipples() ? opt::WaterRipple : opt::WaterStill);
                break;
            case kScreen:
                if (settings.screenShape == hldata::kScreenAuto)
                    std::snprintf(out, size, uiText(opt::ScreenAuto), uiText(camera.wide ? opt::ScreenWide : opt::ScreenNarrow));
                else
                    ui::putText(out, size, settings.screenShape == hldata::kScreenWide ? opt::ScreenWide : opt::ScreenNarrow);
                break;
            // (Which side of the touch screen its column of buttons is, and
            // which hand has the pad and the trigger.)
            case kHand: ui::putText(out, size, settings.leftHanded ? opt::HandLeft : opt::HandRight); break;
            case kScheme:
                ui::putText(out, size, settings.controlScheme == hldata::kControlsModern    ? opt::LayoutModern
                                     : settings.controlScheme == hldata::kControlsCustom  ? opt::LayoutCustom
                                     : settings.controlScheme == hldata::kControlsButtons ? opt::LayoutButtons
                                                                                          : opt::LayoutClassic);
                break;
            case kDuck: ui::putText(out, size, settings.duckToggle ? opt::Toggle : opt::Hold); break;
            case kWalk: ui::putText(out, size, settings.walkToggle ? opt::Toggle : opt::Hold); break;
            case kJumpButton: ui::putText(out, size, settings.jumpWalks ? opt::JumpWalks : opt::JumpJumps); break;
            case kTapUse: ui::putText(out, size, settings.tapUse ? opt::On : opt::Off); break;
            case kCrouchJump:
                ui::putText(out, size, settings.crouchJump == hldata::kCrouchJumpBoth     ? opt::CrouchJumpBoth
                                     : settings.crouchJump == hldata::kCrouchJumpButton ? opt::CrouchJumpButton
                                     : settings.crouchJump == hldata::kCrouchJumpTap    ? opt::CrouchJumpTap
                                                                                        : opt::Off);
                break;
            case kTapJump:
                // (Where nothing else jumps, it stays on: HlControls.hpp's tapJumps.)
                ui::putText(out, size,
                            !hldata::jumpsOtherwise(settings.controls()) ? opt::OnNoOtherJump
                            : settings.tapJump                           ? opt::On
                                                                         : opt::Off);
                break;
            case kInvert: ui::putText(out, size, settings.invertPitch ? opt::On : opt::Off); break;
            case kFirmPress:
                ui::putText(out, size, Input::pressureSeen() ? kFirmName[settings.firmPress % kFirmActions] : opt::FirmNotHere);
                break;
            case kSprayWay: ui::putText(out, size, kSprayWayName[settings.sprayWay % kSprayWays]); break;
            case kUseMarks: ui::putText(out, size, Input::marksUse() ? opt::On : opt::Off); break;
#ifndef HLDS_CHILD
            case kLockOn: ui::putText(out, size, aidOn(settings.lockOn) ? opt::On : opt::Off); break;
            case kLockWay: ui::putText(out, size, kLockWayName[settings.lockWay % kLockWays]); break;
#endif
            case kPadSide: ui::putText(out, size, settings.padTurns ? opt::PadTurn : opt::PadSidestep); break;
            case kPadUp: ui::putText(out, size, settings.padLooks ? opt::PadLook : opt::PadMove); break;
            case kKey:
            {
                // Its buttons (or the question, while asked).
                std::uint16_t keys[kActionCount];
                keysOf(settings.controls(), keys);
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
                if (action == kActionSwitch)
                    soloKeys(keys);
#endif
                int n = 0;
                out[0] = '\0';
                for (int bit = 0; bit < 12 && n < static_cast<int>(size) - 1; ++bit)
                {
                    if (keys[action] & (1u << bit))
                        n += std::snprintf(out + n, size - static_cast<std::size_t>(n), "%s%s", n > 0 ? "/" : "",
                                           buttonName(1u << bit));
                }
                if (n == 0)
                    std::snprintf(out, size, "-");
                break;
            }
            default: out[0] = '\0'; break;
            }
        }
        /// What an OPTIONS row does: where its line of text/ui/options.txt
        /// begins, or kNoLine (one lookup of u16s, not a call a row).
        constexpr std::uint16_t kNoLine = 0xFFFF;
        std::uint16_t optionsHelpLine(Id id)
        {
            switch (id)
            {
            case kDsp: return opt::HelpRoomEffects.at;
            case kQuality: return opt::HelpQualityDs.at;
            case kOutput: return opt::HelpOutput.at;
            case kMusic: return opt::HelpMusic.at;
            case kEffects: return opt::HelpEffects.at;
            case kVoices: return opt::HelpVoices.at;
            case kAmbience: return opt::HelpAmbience.at;
            case kFocus: return opt::HelpFocus.at;
            case kFog: return opt::HelpFog.at;
            case kFogStrength: return opt::HelpFogStrength.at;
            case kFogDistance: return opt::HelpFogDistance.at;
            case kFogColour: return opt::HelpFogColour.at;
            case kModelDetail: return opt::HelpModelDetail.at;
            case kWorldDetail: return opt::HelpWorldDetail.at;
            case kModelLimit: return opt::HelpModelLimit.at;
            case kFavour: return opt::HelpFavour.at;
            case kDebris: return opt::HelpDebris.at;
            case kDrawDistance: return opt::HelpDrawDistance.at;
            case kDsiLight: return opt::HelpDsiLight.at;
#ifndef HLDS_CHILD
            case kWater: return opt::HelpWater.at;
#endif
            case kScreen: return opt::HelpScreen.at;
            case kScheme: return opt::HelpLayout.at;
            case kHand: return opt::HelpHand.at;
            case kDuck: return opt::HelpCrouch.at;
            case kWalk: return opt::HelpWalk.at;
            case kJumpButton: return opt::HelpJumpButton.at;
            case kTapJump: return opt::HelpTapJump.at;
            case kTapUse: return opt::HelpTapUse.at;
            case kCrouchJump: return opt::HelpCrouchJump.at;
            case kSprayWay: return opt::HelpSprayWay.at;
            case kUseMarks: return opt::HelpUseMarks.at;
#ifndef HLDS_CHILD
            case kLockOn: return opt::HelpLockOn.at;
            case kLockWay: return opt::HelpLockWay.at;
#endif
            case kPadSide: return opt::HelpPadSide.at;
            case kPadUp: return opt::HelpPadUp.at;
            case kAutoaim: return opt::HelpAutoaim.at;
            case kAimSpeed: return opt::HelpAimSpeed.at;
            case kPitchSpeed: return opt::HelpPitchSpeed.at;
            case kInvert: return opt::HelpInvert.at;
            case kFirmness: return opt::HelpFirmness.at;
            case kFirmPress: return opt::HelpFirmPress.at;
            case kBob: return opt::HelpBob.at;
            case kReadout: return opt::HelpReadout.at;
            case kPopups: return opt::HelpPopups.at;
            case kAutosave: return opt::HelpAutosave.at;
            case kHideMapName: return opt::HelpHideMapName.at;
#ifndef HLDS_CHILD
            case kVibration: return opt::HelpVibration.at;
#endif
            case kCheats: return opt::HelpCheats.at;
            case kKeyboard: return opt::HelpKeyboard.at;
            case kKey: return opt::HelpKey.at;
            default: return kNoLine;
            }
        }
#if HLDS_WITH(NET)
        /// What a row of MATCH, PLAYERS or PROFILE does: where its line of
        /// text/ui/lobby.txt begins, or kNoLine.
        std::uint16_t lobbyHelpLine(Id id)
        {
            switch (id)
            {
#ifdef HLDS_CHILD
            case kProfName: return lob::HelpNameChild.at;
#else
            case kProfName: return lob::HelpName.at;
#endif
            case kNetMode: return lob::HelpMode.at;
            case kNetMap: return lob::HelpMap.at;
            case kNetFrags: return lob::HelpFrags.at;
            case kNetMinutes: return lob::HelpMinutes.at;
            case kNetMost: return lob::HelpMost.at;
            case kNetStay: return lob::HelpStay.at;
            case kNetFall: return lob::HelpFall.at;
            case kNetFriendly: return lob::HelpFriendly.at;
            case kNetLamp: return lob::HelpLamp.at;
            case kNetAim: return lob::HelpAim.at;
            case kNetSkill: return lob::HelpSkill.at;
            case kNetGuests: return lob::HelpGuests.at;
            case kNetTeam: return lob::HelpTeam.at;
            case kProfModel: return lob::HelpModel.at;
            case kProfTop: return lob::HelpTop.at;
            case kProfBottom: return lob::HelpBottom.at;
            case kProfSpray: return lob::HelpSpray.at;
            case kProfSprayColour: return lob::HelpSprayColour.at;
            default: return kNoLine;
            }
        }
#endif
        /// What a setting does, for the box under the list.
        const char *settingHelp(Id id)
        {
            // (Two say what this console has.)
            if (id == kDsp && DspAudio::available())
                return uiText(opt::HelpRoomEffectsDsp);
            if (id == kQuality && isDSiMode())
                return uiText(opt::HelpQualityDsi);
            if (const std::uint16_t line = optionsHelpLine(id); line != kNoLine)
                return uiText(TextRef{&ui::kTextOptions, line});
#if HLDS_WATCHES
            if (id == kNetWatch)
                return uiText(lob::HelpWatch);
#endif
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
            switch (id)
            {
            case kNetChat: return uiText(host::HelpScores);
            case kNetVoteTime: return uiText(settings.nextMode == kNextVote ? host::HelpVoteTime : host::HelpChoiceTime);
            case kNetTotals: return uiText(host::HelpTotals);
            case kNetNext:
                switch (settings.nextMode)
                {
                case kNextRotation: return uiText(host::HelpNextRotation);
                case kNextVote: return uiText(host::HelpNextVote);
                case kNextWinner: return uiText(host::HelpNextWinner);
                case kNextTurns: return uiText(host::HelpNextTurns);
                default: return uiText(host::HelpNextHost);
                }
            case kRotPick: return uiText(host::HelpPick);
            case kRotAdd: return uiText(host::HelpAdd);
            case kRotUp:
            case kRotDown: return uiText(host::HelpMove);
            case kRotOut: return uiText(host::HelpOut);
            case kNetVoice: return uiText(host::HelpVoice);
            case kNetIdle: return uiText(host::HelpIdle);
            case kNetJoinOn: return uiText(host::HelpJoin);
#if HLDS_WITH(DECAY)
            case kNetContinue: return uiText(missionHelpText());
            case kNetSkill: return uiText(mis::HelpDifficulty);
            case kNetAim: return uiText(mis::HelpAim);
#endif
            default: break;
            }
#endif
#if HLDS_WITH(DECAY)
            if (id == kNetCharacter)
                return uiText(netGame.solo() ? mis::HelpStartAs : mis::HelpCharacter);
#endif
#if HLDS_WITH(NET)
            if (const std::uint16_t line = lobbyHelpLine(id); line != kNoLine)
                return uiText(TextRef{&ui::kTextLobby, line});
#endif
            return "";
        }
        /// A setting changed by a step (a value to its next or last, a
        /// slider a notch). True if it changed.
        bool settingStep(Id id, int step)
        {
#ifndef HLDS_CHILD
            // (A map of the list: the one MOVE and TAKE OFF are about.)
            if (id >= kRotItem && id <= kRotItemLast)
            {
                rotChosen = id - kRotItem;
                return true;
            }
#endif
            auto cycle = [&](std::uint8_t &value, int count)
            {
                value = static_cast<std::uint8_t>((value + count + step) % count);
            };
            switch (id)
            {
            case kDsp:
            {
                // (Enhanced only where there is a DSP to give it.) At once:
                // the music goes on from where it was.
                const int choices = DspAudio::available() ? hldata::kRoomChoices : hldata::kRoomEnhanced;
                const int at = settings.roomEffects < choices ? settings.roomEffects : hldata::kRoomClassic;
                settings.roomEffects = static_cast<std::uint8_t>((at + choices + step) % choices);
                sound.applySoundMode();
                return true;
            }
            case kOutput:
                cycle(settings.outputMode, hldata::kOutputChoices);
                sound.applySoundMode();
                return true;
            case kQuality:
                if (!isDSiMode())
                    return false;
                cycle(settings.soundQuality, hldata::kQualityChoices);
                sound.applySoundMode();
                return true;
            case kFocus: cycle(settings.dialogueFocus, hldata::kFocusChoices); return true;
            case kReadout: settings.debugReadout = !settings.debugReadout; return true;
            case kBob: settings.viewBob = !settings.viewBob; return true;
            case kAutoaim: settings.autoaim = !settings.autoaim; return true;
            case kPopups: settings.achievementPopups = !settings.achievementPopups; return true;
            case kAutosave: settings.autosave = !settings.autosave; return true;
            case kHideMapName: settings.hideMapName = !settings.hideMapName; return true;
#ifndef HLDS_CHILD
            case kVibration:
                if (!slot2::hasRumble())
                    return false;
                cycle(settings.vibration, hldata::kRumbleSettings);
                return true;
#endif
            case kCheats:
                settings.cheats = !settings.cheats;
                achievements.cheatsSwitched(settings.cheats);
                return true;
            case kKeyboard: cycle(settings.keyboardLayout, hldata::kKeyboardLayouts); return true;
            case kFog: cycle(settings.graphics.fog, kFogTypes); return true;
            case kFogColour: cycle(settings.graphics.fogColour, kFogColours); return true;
            case kModelDetail: cycle(settings.graphics.modelDetail, kDetailLevels); return true;
            case kWorldDetail: cycle(settings.graphics.worldDetail, kDetailLevels); return true;
            case kDrawDistance: cycle(settings.graphics.drawDistance, kDrawDistances); return true;
            case kFavour: cycle(settings.graphics.favour, kFavourChoices); return true;
            case kDebris: cycle(settings.graphics.debris, kDebrisChoices); return true;
            case kDsiLight:
                // (A DSi's alone; on or off at once, in the map in play too.)
                if (!isDSiMode())
                    return false;
                settings.graphics.dsiLight = settings.graphics.dsiLight != 0 ? 0 : 1;
                level.setDsiLight(settings.graphics.dsiLight != 0);
                return true;
            case kWater:
                // (Still or rippling at once, in the map in play too; sent
                // the game, rippling from the next map on, the runs read as
                // they come.)
                if (!hldata::fullGuest())
                    return false;
                settings.graphics.water = settings.waterRipples() ? hldata::kWaterStill : hldata::kWaterRipple;
                level.setWater(settings.waterRipples());
                return true;
            case kScreen:
                cycle(settings.screenShape, hldata::kScreenChoices);
                camera.applyScreenShape();
                return true;
            case kModelLimit:
            {
                // auto, 4, 6, 8, 10, 12, and round again.
                static const std::uint8_t kLimits[] = {0, 4, 6, 8, 10, 12};
                int at = 0;
                for (int i = 0; i < 6; ++i)
                    at = kLimits[i] == settings.graphics.modelLimit ? i : at;
                settings.graphics.modelLimit = kLimits[(at + 6 + step) % 6];
                return true;
            }
            case kHand: settings.leftHanded = !settings.leftHanded; return true;
            case kScheme:
            {
                // (Into CUSTOM with nothing made yet: it starts as the layout
                // it came from.)
                // (In the order kControlsOrder has them.)
                int at = 0;
                for (int i = 0; i < kControlsSchemes; ++i)
                    at = kControlsOrder[i] == settings.controlScheme ? i : at;
                const std::uint8_t next = kControlsOrder[(at + kControlsSchemes + step) % kControlsSchemes];
                bool none = true;
                for (std::uint16_t key : settings.keys)
                    none = none && key == 0;
                if (next == kControlsCustom && none)
                    settings.makeCustom();
                settings.controlScheme = next;
                return true;
            }
            case kPadSide: settings.padTurns = !settings.padTurns; return true;
            case kPadUp: settings.padLooks = !settings.padLooks; return true;
            case kDuck: settings.duckToggle = !settings.duckToggle; return true;
            case kWalk: settings.walkToggle = !settings.walkToggle; return true;
            case kJumpButton: settings.jumpWalks = !settings.jumpWalks; return true;
            case kTapUse: settings.tapUse = !settings.tapUse; return true;
            case kCrouchJump:
                // (Off, two taps, the jump button, both: in that order.)
                settings.crouchJump = settings.crouchJump == hldata::kCrouchJumpOff      ? hldata::kCrouchJumpTap
                                      : settings.crouchJump == hldata::kCrouchJumpTap    ? hldata::kCrouchJumpButton
                                      : settings.crouchJump == hldata::kCrouchJumpButton ? hldata::kCrouchJumpBoth
                                                                                         : hldata::kCrouchJumpOff;
                return true;
            case kTapJump:
                if (!hldata::jumpsOtherwise(settings.controls()))
                    return false; // (the only way to jump: not turned off)
                settings.tapJump = !settings.tapJump;
                return true;
            case kInvert: settings.invertPitch = !settings.invertPitch; return true;
            case kSprayWay: cycle(settings.sprayWay, kSprayWays); return true;
            case kUseMarks: settings.useMarks = Input::marksUse() ? kAidOff : kAidOn; return true;
#ifndef HLDS_CHILD
            case kLockOn: settings.lockOn = aidOn(settings.lockOn) ? kAidOff : kAidOn; return true;
            case kLockWay: cycle(settings.lockWay, kLockWays); return true;
#endif
            case kFirmPress:
                if (!Input::pressureSeen())
                    return false;
                cycle(settings.firmPress, kFirmActions);
                return true;
#if HLDS_WITH(NET)
#if !HLDS_WITH(DECAY)
            case kProfSpray:
                if (logos.count() == 0)
                    return false;
                settings.spray = static_cast<std::uint8_t>((settings.spray % logos.count() + logos.count() + step) %
                                                           logos.count());
                return true;
            case kProfSprayColour: cycle(settings.sprayColour, kSprayColours); return true;
#endif
            case kProfModel:
                cycle(settings.playerModel, kCharacterCount);
#ifndef HLDS_CHILD
                profileView.open(settings.topColour, settings.bottomColour, settings.playerModel);
#endif
                netGame.sayProfile();
                return true;
            case kNetMode:
#if HLDS_WITH(OPFOR)
                if (hostDead(id) != nullptr)
                    return false;
#endif
                // (Deathmatch and teamplay: co-op is not played yet.)
                settings.hostMode = settings.hostMode == kModeTeamplay ? kModeDeathmatch : kModeTeamplay;
                netGame.hostChanged();
                return true;
            case kNetMap:
            {
#if HLDS_WITH(DECAY)
                const int next = missionStep(step);
#else
                const int next = netMapStep(netGame.mapInfo(), hostIndex(), step, netGame.guestMaps(), netGame.guestRoom());
#endif
                if (next < 0)
                    return false;
                setHostMap(next);
#if HLDS_WITH(DECAY)
                netGame.missionNew(); // (another mission: from its start)
#endif
                netGame.hostChanged();
                return true;
            }
#if HLDS_WITH(DECAY)
            case kNetContinue:
                if (!netGame.missionTurn(step))
                    return false;
                missionMapSet();
                netGame.hostChanged();
                return true;
#endif
            case kNetFrags:
            case kNetMinutes:
            {
                static const std::uint8_t kFrags[] = {0, 5, 10, 20, 30, 50};
                static const std::uint8_t kMinutes[] = {0, 5, 10, 15, 20, 30};
                const std::uint8_t *limits = id == kNetFrags ? kFrags : kMinutes;
                std::uint8_t &value = id == kNetFrags ? settings.fragLimit : settings.minuteLimit;
                int at = 0;
                for (int i = 0; i < 6; ++i)
                    at = limits[i] == value ? i : at;
                value = limits[(at + 6 + step) % 6];
                netGame.hostChanged();
                return true;
            }
            case kNetMost:
            {
                // (Not fewer than are in already.)
                const int here = playersHere();
                int most = settings.maxPlayers + step;
                most = most > kPlayersMost ? kPlayersLeast : (most < kPlayersLeast ? kPlayersMost : most);
                if (most < here)
                    most = step > 0 ? here : kPlayersMost;
                settings.maxPlayers = static_cast<std::uint8_t>(most);
                netGame.hostChanged();
                return true;
            }
#ifndef HLDS_CHILD
            case kNetVoteTime:
            {
                constexpr int kSteps = static_cast<int>(sizeof(kVoteSteps));
                int at = 0;
                for (int i = 0; i < kSteps; ++i)
                    at = kVoteSteps[i] <= settings.voteSeconds ? i : at;
                settings.voteSeconds = kVoteSteps[(at + kSteps + step) % kSteps];
                netGame.hostChanged();
                return true;
            }
            case kNetChat:
            {
                std::uint8_t &value = settings.chatSeconds;
                const int next = value + step * 5;
                value = static_cast<std::uint8_t>(next > kChatMost ? kChatLeast : (next < kChatLeast ? kChatMost : next));
                netGame.hostChanged();
                return true;
            }
            case kNetTotals: settings.sessionTotals = !settings.sessionTotals; netGame.hostChanged(); return true;
            case kNetNext:
                settings.nextMode = static_cast<std::uint8_t>((settings.nextMode + kNextChoices + (step < 0 ? -1 : 1)) % kNextChoices);
                netGame.hostChanged();
                return true;
            case kRotPick:
            {
                const int count = static_cast<int>(netGame.mapInfo().size());
                if (count == 0)
                    return false;
                rotPick = (rotPick + step + count) % count;
                return true;
            }
            case kRotAdd:
                if (netGame.mapInfo().empty())
                    return false;
                return netRotationAdd(settings.rotation, settings.rotationCount, kRotationMost,
                                      nameHash(netGame.mapInfo()[static_cast<std::size_t>(rotPick) % netGame.mapInfo().size()].name.c_str()));
            case kRotUp:
            case kRotDown:
            {
                const int by = id == kRotUp ? -1 : 1;
                if (!netRotationMove(settings.rotation, settings.rotationCount, rotChosen, by))
                    return false;
                rotChosen += by;
                return true;
            }
            case kRotOut:
                if (!netRotationRemove(settings.rotation, settings.rotationCount, rotChosen))
                    return false;
                if (rotChosen >= settings.rotationCount && rotChosen > 0)
                    --rotChosen;
                return true;
#endif
            case kNetStay: settings.weaponsStay = !settings.weaponsStay; netGame.hostChanged(); return true;
            case kNetFall: settings.fallDamage = settings.fallDamage != 0 ? 0 : 1; netGame.hostChanged(); return true;
            case kNetFriendly:
                if (hostDead(id) != nullptr)
                    return false;
                settings.friendlyFire = !settings.friendlyFire;
                netGame.hostChanged();
                return true;
            case kNetLamp: settings.flashlight = !settings.flashlight; netGame.hostChanged(); return true;
            case kNetAim: settings.hostAutoaim = !settings.hostAutoaim; netGame.hostChanged(); return true;
#ifndef HLDS_CHILD
            case kNetVoice:
                settings.hostVoice = static_cast<std::uint8_t>((settings.hostVoice + 1) % (hldata::kHostVoiceOpenMic + 1));
                netGame.hostChanged();
                return true;
            case kNetIdle:
            {
                constexpr int kSteps = static_cast<int>(sizeof(kIdleSteps));
                int at = 0;
                for (int i = 0; i < kSteps; ++i)
                    at = kIdleSteps[i] == settings.hostIdleMinutes ? i : at;
                settings.hostIdleMinutes = kIdleSteps[(at + kSteps + (step < 0 ? -1 : 1)) % kSteps];
                return true;
            }
            case kNetJoinOn: cycle(settings.hostJoin, hldata::kHostJoinChoices); return true;
#endif
#if HLDS_WATCHES
            case kNetWatch:
                if (hostDead(id) != nullptr)
                    return false;
                // (Once the host has said so. The host has no such row.)
                netGame.watch(!netGame.watching());
                return true;
#endif
            case kNetGuests:
                if (hostDead(id) != nullptr)
                    return false;
                settings.allowGuests = !settings.allowGuests;
                // (Let in: a map that does not fit them gives way to one that does.)
                if (settings.allowGuests)
                    setHostMap(netMapKept(netGame.mapInfo(), hostIndex(), true, netGame.guestRoom()));
                netGame.hostChanged();
                return true;
#if HLDS_WITH(DECAY)
            case kNetCharacter: return netGame.missionSeatTurn();
#endif
            case kNetTeam:
            {
                const int asked = netGame.match().myProfile.asked;
                netGame.askTeam((asked + 3 + step) % 3);
                return true;
            }
            case kProfTop:
            case kProfBottom:
            {
                // (A notch of the pad: a sixteenth of the way round.)
                std::uint8_t &value = slid(id);
                value = static_cast<std::uint8_t>(value + step * 16);
                profileView.setColours(settings.topColour, settings.bottomColour);
                return true;
            }
#endif
            case kMusic:
            case kEffects:
            case kVoices:
            case kAmbience:
            case kFogStrength:
            case kFogDistance:
            case kAimSpeed:
            case kPitchSpeed:
            case kFirmness:
            {
                std::uint8_t &value = slid(id);
                const int level = value + step;
                if (level < slidLeast(id) || level > slidMost(id))
                    return false;
                value = static_cast<std::uint8_t>(level);
                if (isVolume(id))
                    sound.applyVolumes();
                return true;
            }
            default:
                return false;
            }
        }

        // --- The saves.

        /// What a save is called in the list.
        void saveName(int slot, char *out, std::size_t size)
        {
            if (slot == kSlotAuto)
                std::snprintf(out, size, "AUTO");
            else if (slot == kSlotQuick)
                std::snprintf(out, size, "QUICK");
            else
                std::snprintf(out, size, "SAVE %u", static_cast<unsigned>(slot - kSlotManual + 1) % 100u);
        }
        /// When it was made: the day and the time if the console's clock
        /// said, else how long had been played.
        void saveWhen(const SaveHeading &h, char *out, std::size_t size)
        {
            if (h.year != 0)
                std::snprintf(out, size, "%02u/%02u %02u:%02u", h.day, h.month, h.hour, h.minute);
            else
                std::snprintf(out, size, "%u:%02u", static_cast<unsigned>(h.playSeconds / 3600),
                              static_cast<unsigned>(h.playSeconds / 60 % 60));
        }
    } // namespace

    void Menu::openSheet(Page page)
    {
        page_ = page;
        sheetScroll_ = 0;
        sheetSelected_ = -1;
        sheetSlide_ = sheetSlideTo_ = 0;
        sheetPressed_ = kSheetNothing;
        sheetDrag_ = 0;
        sheetUnask();
        capturing_ = -1;
        if (page == Page::Saves)
            listSaves();
        if (page == Page::Profile)
        {
#if !HLDS_WITH(DECAY)
            readLogos();
#endif
            // (From the lobby, it may well be up already: not read again.)
            if (!profileView.shown() || profileView.character() != settings.playerModel)
            {
#ifdef HLDS_CHILD
                // (Who they chose may have yet to come: frame() sees to it.)
                if (!netGame.on())
#endif
                    profileView.open(settings.topColour, settings.bottomColour, settings.playerModel);
            }
            else
                profileView.setColours(settings.topColour, settings.bottomColour);
        }
        // (The touch that opened it is not one here, nor a button still held.)
        sheetHeld_ = keysHeld();
        sheetTouching_ = (sheetHeld_ & KEY_TOUCH) != 0;
        draw();
    }

    /// The saves the sheet lists: to load from, all but the arrival; to
    /// save into, the player's own (after NEW SAVE). The most recent first.
    void Menu::listSaves()
    {
        savesListed_.clear();
        if (saves_ != nullptr)
            saveListed(*saves_, !saving_, savesListed_);
    }

    int &Menu::sheetChapter()
    {
        static int none = 0;
        none = 0;
        return onPage(Page::Achievements) ? achChapter_
               : onPage(Page::Settings)   ? settingsChapter_
               : onPage(Page::NetHost)    ? hostChapter_
                                           : none;
    }

    int Menu::sheetChapters() const
    {
        return onPage(Page::Achievements) ? hldata::achSet().chapterCount
               : onPage(Page::Settings)   ? kSettingsChapters
               : onPage(Page::NetHost)    ? kHostPlayers + 1
                                           : 1;
    }

    int Menu::sheetCount(int chapter) const
    {
        if (onPage(Page::Achievements))
            return achCount(chapter);
        if (optionSheet())
        {
            int count = 0;
            sheetRows(static_cast<int>(page_), chapter, count);
            return count;
        }
        return static_cast<int>(savesListed_.size()) + (saving_ ? 1 : 0);
    }

    void Menu::drawSheet()
    {
        drawSheetHeader();
        drawSheetList();
        drawSheetDetail();
        drawSheetBar();
    }

    /// The chapter between its arrows (a sheet of one: its name alone).
    void Menu::drawSheetHeader()
    {
        Canvas &canvas = touchCanvas.canvas();
        const FontView &small = touchCanvas.font(kFontSmall);
        canvas.fill(0, 0, 256, kSheetListTop, kUiBack);
        const bool arrows = sheetChapters() > 1;
        if (arrows)
        {
            drawSheetButton(kSheetLeftBox, "<", sheetPressed_ == kSheetLeft);
            drawSheetButton(kSheetRightBox, ">", sheetPressed_ == kSheetRight);
        }
        const int chapter = sheetChapter();
        const char *name = onPage(Page::Achievements) ? uiText(ui::ach::chapter(chapter))
                           : onPage(Page::Settings)   ? uiText(kSettingsChapterNames[chapter])
                           : onPage(Page::Profile)    ? uiText(lob::TitleProfile)
                           : onPage(Page::NetHost)    ? uiText(chapter == kHostMatch     ?
#if HLDS_WITH(DECAY)
                                                                                            mis::TitleMission
#else
                                                                                            lob::TitleMatch
#endif
                                                                : chapter == kHostPlayers ? lob::TitlePlayers
                                                                                          : lob::TitleNextMap)
                           : onPage(Page::NetLobby)   ? uiText(lob::TitleLobby)
                           : onPage(Page::NetSend)    ? uiText(lob::TitleSendGame)
                           : onPage(Page::NetStarting) ? uiText(lob::TitleStarting)
                           : saving_                   ? "SAVE GAME"
                                                       : "LOAD GAME";
        const int left = arrows ? kSheetLeftBox.x + kSheetLeftBox.w + 4 : 4;
        const int room = (arrows ? kSheetRightBox.x - 4 : 252) - left;
        const int wide = textWidth(small, name);
        const int x = wide <= room ? left + (room - wide) / 2 : left;
        drawFitted(canvas, small, x, (kSheetHeadHeight - small.height()) / 2 + 1, name, inkFor(small, kUiOrange), room);
    }

    /// The list: the chapter's rows where the stylus has put them, and,
    /// while it is slid aside, the next or the last chapter's coming in.
    void Menu::drawSheetList()
    {
        // (The players' colours are drawn again where they are now.)
        if (onPage(Page::NetHost) || onPage(Page::NetLobby))
            untintSeats();
        const SheetGeometry g = sheetGeometry();
        Canvas band = sheetBand(g);
        band.fill(0, 0, 256, g.listHeight, kUiBack);
        const int chapter = sheetChapter(), chapters = sheetChapters();
        drawSheetRows(chapter, sheetSlide_, sheetScroll_);
        if (sheetSlide_ < 0)
            drawSheetRows((chapter + 1) % chapters, sheetSlide_ + 256, 0);
        else if (sheetSlide_ > 0)
            drawSheetRows((chapter + chapters - 1) % chapters, sheetSlide_ - 256, 0);
        // How far down, when there is more than shows.
        const int whole = sheetCount(chapter) * g.row;
        if (whole > g.listHeight && sheetSlide_ == 0)
        {
            const int most = whole - g.listHeight;
            const int tall = g.listHeight * g.listHeight / whole;
            band.fill(251, sheetScroll_ * (g.listHeight - tall) / most, 3, tall, kUiGrey + 1);
        }
    }

    /// `chapter`'s rows, `x` across and scrolled `scroll` down.
    void Menu::drawSheetRows(int chapter, int x, int scroll)
    {
        const SheetGeometry g = sheetGeometry();
        Canvas band = sheetBand(g);
        const FontView &small = touchCanvas.font(kFontSmall);
        const bool current = chapter == sheetChapter() && x == sheetSlide_;
        int settingCount = 0;
        const Row *rows = optionSheet() ? sheetRows(static_cast<int>(page_), chapter, settingCount) : nullptr;
        for (int n = 0; n < sheetCount(chapter); ++n)
        {
            const int y = n * g.row - scroll;
            if (y + g.row <= 0 || y >= g.listHeight)
                continue;
            const bool chosen = current && n == sheetSelected_;
            const bool pressed = current && n == sheetPressed_ && sheetDrag_ == 0;
            band.button(x + 2, y + 1, kSheetListWidth, g.row - 2, chosen || pressed);
            if (chosen)
                band.frame(x + 2, y + 1, kSheetListWidth, g.row - 2, kUiOrange + 2);
            const int textY = y + (g.row - g.line) / 2;
            if (onPage(Page::Achievements))
            {
                const hldata::AchievementTracker &tracker = achievements.tracker;
                const int id = achOf(chapter, n);
                const bool got = tracker.has(id);
                drawTrophy(band, x + 6, y + (g.row - 12) / 2, got);
                char status[16];
                achStatus(tracker, id, status, sizeof(status));
                drawFitted(band, small, x + 22, textY, achTitle(tracker, id), inkFor(small, got ? kUiWhite : kUiGrey),
                           achTitleRoom(small, status));
                drawText(band, small, x + kSheetListWidth - 2 - textWidth(small, status), textY, status,
                         inkFor(small, got ? kUiOrange : kUiWhite));
            }
            else if (optionSheet())
            {
                const Row &item = rows[n];
#if HLDS_WITH(NET)
                if (item.id == kSeat)
                {
                    drawSeat(band, x, y, textY, n - seatsFrom(rows), x == 0 && current);
                    continue;
                }
                if (item.id == kStartSeat)
                {
                    // Its name, and how far it has got.
                    const int p = startPlayer(n);
                    char status[24] = "";
                    const int how = p >= 0 ? netGame.startStatus(p, status, sizeof(status)) : 0;
                    drawFitted(band, small, x + 8, textY, p >= 0 ? netGame.match().names[p] : "",
                               inkFor(small, kUiWhite), kSheetListWidth - 90);
                    drawText(band, small, x + kSheetListWidth - 4 - textWidth(small, status), textY, status,
                             inkFor(small, how == 2 ? kUiOrange : kUiGrey));
                    continue;
                }
#ifndef HLDS_CHILD
                if (item.id == kDlSeat)
                {
                    // Its owner's name, and how it stands.
                    const int console = sendConsole(n);
                    char status[16] = "";
                    const char *name = "";
                    if (console > 0)
                        dlsend::describe(console, status, sizeof(status), name);
                    drawFitted(band, small, x + 8, textY, name[0] != 0 ? name : "A console", inkFor(small, kUiWhite),
                               kSheetListWidth - 70);
                    drawText(band, small, x + kSheetListWidth - 4 - textWidth(small, status), textY, status,
                             inkFor(small, std::strcmp(status, "failed") == 0 ? kUiGrey : kUiOrange));
                    continue;
                }
#endif
#endif
#ifdef HLDS_CHILD
                const bool nameLocked = item.id == kProfName;
#else
                constexpr bool nameLocked = false;
#endif
                const bool dead = nameLocked || (item.id == kFirmPress && !Input::pressureSeen()) ||
                                  ((item.id == kQuality || item.id == kDsiLight) && !isDSiMode()) ||
                                  (item.id == kVibration && !slot2::hasRumble()) ||
                                  sprayMissing(item.id) || hostDead(item.id) != nullptr;
                drawText(band, small, x + 8, textY, item.label.text(), inkFor(small, dead ? kUiGrey : kUiWhite));
                if (item.kind == Kind::Slider)
                {
                    // The track, how far along, and the knob.
                    const int least = slidLeast(item.id), most = slidMost(item.id);
                    const int left = x + kSheetTrackLeft, middle = y + g.row / 2;
                    const int knob = left + kSheetTrackWidth * (slid(item.id) - least) / (most - least);
                    band.fill(left, middle - 3, kSheetTrackWidth, 6, kUiTrack);
                    band.frame(left - 1, middle - 4, kSheetTrackWidth + 2, 8, kUiEdge);
                    if (!isColour(item.id))
                        band.fill(left, middle - 3, knob - left, 6, kUiOrange + (chosen ? 2 : 1));
                    band.fill(knob - 3, y + 3, 7, g.row - 6, chosen ? kUiWhite + 2 : kUiWhite + 1);
                    band.frame(knob - 3, y + 3, 7, g.row - 6, kUiShadow);
                }
                else
                {
                    char value[40];
                    static const char *const kSkillNames[] = {"easy", "medium", "difficult"};
                    if (item.id == kKey && capturing_ == n)
                        std::snprintf(value, sizeof(value), "press a button");
                    else if (item.id == kNetSkill)
                        std::snprintf(value, sizeof(value), "%s", kSkillNames[(skill_ - 1) % 3]);
                    else
                        settingValue(item.id, rowAction(n), value, sizeof(value));
                    const int room = kSheetListWidth - 16 - textWidth(small, item.label.text());
                    const int wide = textWidth(small, value) < room ? textWidth(small, value) : room;
                    drawFitted(band, small, x + kSheetListWidth - 4 - wide, textY, value,
                               inkFor(small, dead ? kUiGrey : kUiOrange), room);
                }
            }
            else
            {
                // NEW SAVE; or a save, its name, its chapter and when.
                const int k = n - (saving_ ? 1 : 0);
                if (k < 0)
                {
                    const bool full = saves_ == nullptr || saveFreeManual(*saves_) < 0;
                    drawText(band, small, x + 8, textY, "NEW SAVE", inkFor(small, full ? kUiGrey : kUiOrange));
                    continue;
                }
                const int slot = savesListed_[k];
                const SaveSlot &save = saves_->slots[slot];
                const bool good = save.status == kSaveGood;
                char name[16], when[24];
                saveName(slot, name, sizeof(name));
                if (good)
                    saveWhen(save.heading, when, sizeof(when));
                else
                    std::snprintf(when, sizeof(when), "%s", save.status == kSaveBad ? "damaged" : "other version");
                const int end = drawText(band, small, x + 8, textY, name, inkFor(small, good ? kUiOrange : kUiGrey));
                const int whenWide = textWidth(small, when);
                const char *chapter = save.heading.chapter[0] != 0 ? save.heading.chapter : save.heading.map;
                if (good)
                    drawFitted(band, small, end + 8, textY, chapter, inkFor(small, kUiWhite),
                               x + kSheetListWidth - 10 - whenWide - (end + 8));
                drawText(band, small, x + kSheetListWidth - 4 - whenWide, textY, when, inkFor(small, kUiGrey));
            }
        }
    }

    namespace
    {
        // Where the players' swatches are: cells of the touch screen in
        // colours of their own, a palette bank a place (2.., after the
        // spray's).
        constexpr int kSwatchCellX = 1, kSwatchFirstBank = 2;
        void untintSeats()
        {
            for (int bank = 0; bank < kNetPlayers; ++bank)
                touchCanvas.tint(kSwatchCellX, 0, 2, 24, nullptr, kSwatchFirstBank + bank);
        }
    } // namespace

    /// Place `seat` of PLAYERS, its row `y` down the list's band: a player's
    /// colours, their name, their team and how their link is; or an open
    /// place. `tinted`: the list stands still, and the swatch is drawn in
    /// the player's own colours (cells of their own).
    HL_OVL_GATED void Menu::drawSeat(Canvas &band, int x, int y, int textY, int seat, bool tinted)
    {
        HL_MENU_FRONT();
        drawSeatBody(band, x, y, textY, seat, tinted);
    }

    HL_OVL_SMALL(front) void Menu::drawSeatBody(Canvas &band, int x, int y, int textY, int seat, bool tinted)
    {
        const SheetGeometry g = sheetGeometry();
        const FontView &small = touchCanvas.font(kFontSmall);
        const NetMatch &match = netGame.match();
        const int p = seatPlayer(seat);
        if (p < 0)
        {
            drawText(band, small, x + 28, textY, uiText(lob::SeatOpen), inkFor(small, kUiGrey));
            return;
        }
        // The swatch: the first whole row of cells inside the row.
        const int screenY = kSheetListTop + y;
        const int cellY = (screenY + 2 + 7) / 8;
        // (Not one scrolled up past the list's top: those cells are the header's.)
        if (tinted && cellY >= kSheetListTop / 8 && cellY * 8 + 8 <= screenY + g.row - 1 && cellY < 24)
        {
            const int bandY = cellY * 8 - kSheetListTop;
            band.fill(kSwatchCellX * 8, bandY, 8, 8, 1);
            band.fill(kSwatchCellX * 8 + 8, bandY, 8, 8, 2);
#if HLDS_WITH(DECAY)
            const std::uint16_t own = decay::kSeatColour[match.seat(p)];
            const std::uint16_t three[3] = {own, own, uiColour(kUiEdge)};
#else
            const NetProfile &profile = match.profiles[p];
            const std::uint16_t three[3] = {hueColour(profile.known ? profile.top : 30),
                                            hueColour(profile.known ? profile.bottom : 6), uiColour(kUiEdge)};
#endif
            touchCanvas.tint(kSwatchCellX, cellY, 2, 1, three, kSwatchFirstBank + seat);
        }
        char name[40];
        std::snprintf(name, sizeof(name), "%s%s%s%s", match.names[p][0] != 0 ? match.names[p] : "...",
#if HLDS_WATCHES
                      netWatching(match, p) ? uiText(lob::SeatWatches) :
#endif
                      "",
                      p == 0 ? uiText(lob::SeatHost) : (netGame.silent(p) ? uiText(lob::SeatSilent) : ""),
                      p == match.me ? uiText(lob::SeatYou) : "");
        drawFitted(band, small, x + 28, textY, name, inkFor(small, p == match.me ? kUiWhite : kUiOrange), 150);
        if (match.rules.teams() && match.profiles[p].team != 0)
        {
            char team[4];
            std::snprintf(team, sizeof(team), "T%d", match.profiles[p].team);
#if HLDS_WITH(OPFOR)
            if (match.rules.ctf())
                std::snprintf(team, sizeof(team), "%s", match.profiles[p].team == kCtfBlackMesa ? "BM" : "OF");
#endif
            drawText(band, small, x + 192, textY, team, inkFor(small, kUiWhite));
        }
#if HLDS_WITH(DECAY)
        drawText(band, small, x + 180, textY, uiText(match.seat(p) == 0 ? mis::Gina : mis::Colette), inkFor(small, kUiWhite));
#endif
        drawBars(band, x + kSheetListWidth - 20, y + (g.row - 10) / 2, p == match.me ? -1 : netGame.bars(p));
    }

    /// The box under the list: the row touched, read out in full; or, with
    /// none, what the page is.
    void Menu::drawSheetDetail()
    {
        const SheetGeometry g = sheetGeometry();
        Canvas &canvas = touchCanvas.canvas();
        const FontView &small = touchCanvas.font(kFontSmall);
        canvas.fill(0, g.detailTop - 1, 256, g.detailHeight + 2, kUiBack);
        canvas.frame(2, g.detailTop, 252, g.detailHeight, kUiEdge);
        // (The spray's cells as every cell is, until it is shown in them.)
        touchCanvas.tint(kSprayCellX, kSprayCellY, 4, 4, nullptr);
        constexpr int kLast = 3, kWidth = 244;
        const int x = 7, y = g.detailTop + 2;
        const int chapter = sheetChapter();
        const bool chosen = sheetSelected_ >= 0 && sheetSelected_ < sheetCount(chapter);
        if (onPage(Page::Achievements))
        {
            const hldata::AchievementTracker &tracker = achievements.tracker;
            if (chosen)
            {
                // Its whole title -- if its row had to cut it short; else what
                // it asks has all four lines.
                const int id = achOf(chapter, sheetSelected_);
                const bool got = tracker.has(id);
                const char *title = achTitle(tracker, id);
                char status[16];
                achStatus(tracker, id, status, sizeof(status));
                int first = 0;
                if (textWidth(small, title) > achTitleRoom(small, status))
                {
                    drawFitted(canvas, small, x, y, title, inkFor(small, got ? kUiOrange : kUiWhite), kWidth);
                    first = 1;
                }
                drawWrapped(canvas, small, x, y, g.line, first, kLast, achText(tracker, id),
                            inkFor(small, got ? kUiWhite : kUiGrey), kWidth);
                return;
            }
            int here = 0;
            for (int n = 0; n < achCount(chapter); ++n)
                here += tracker.has(achOf(chapter, n)) ? 1 : 0;
            char earned[48];
            std::snprintf(earned, sizeof(earned), uiText(ui::txt::ach_ui::Tally), here, achCount(chapter),
                          tracker.earned(), tracker.set().count);
            drawFitted(canvas, small, x, y, earned, inkFor(small, kUiOrange), kWidth);
            drawWrapped(canvas, small, x, y, g.line, 1, kLast, uiText(ui::txt::ach_ui::Hint), inkFor(small, kUiGrey),
                        kWidth);
            return;
        }
#ifndef HLDS_CHILD
        if (onPage(Page::NetSend))
        {
            char said[160];
            int here = 0;
            for (unsigned bits = dlsend::consoles(); bits != 0; bits &= bits - 1)
                ++here;
            switch (dlsend::state())
            {
            case dlsend::State::Gathering:
                std::snprintf(said, sizeof(said), uiText(host::SendGathering), here, here == 1 ? "" : "s",
                              uiText(dlsend::full() ? host::SendFull : host::SendMore));
                break;
            case dlsend::State::Sending:
                // (And what the radio is doing: the rate, and the counts that
                // say why it is not more.)
                std::snprintf(said, sizeof(said), uiText(host::SendSending), dlsend::percent(), dlsend::rate());
                break;
            case dlsend::State::Starting:
            case dlsend::State::Done:
                ui::putText(said, sizeof(said), host::SendStarting);
                break;
            case dlsend::State::Failed:
                ui::putText(said, sizeof(said), host::SendFailed);
                break;
            default:
#if HLDS_WITH(OPFOR)
                ui::putText(said, sizeof(said), ctx::SendHowTo);
#elif HLDS_WITH(DECAY)
                ui::putText(said, sizeof(said), mis::SendHowTo);
#else
                ui::putText(said, sizeof(said), host::SendHowTo);
#endif
                break;
            }
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiGrey), kWidth);
            return;
        }
#endif
        if (onPage(Page::NetStarting))
        {
            char said[160];
            const char *what = "";
            int consoles = 0, percent = 0;
            if (netGame.sending(what, consoles, percent))
            {
                // (And what the radio is doing: how fast, and why not faster.)
                char radio[64];
                netGame.radioLine(radio, sizeof(radio));
                std::snprintf(said, sizeof(said), uiText(lob::StartingSending), what, consoles,
                              consoles == 1 ? "" : "s", percent, radio);
            }
            else
#if HLDS_WITH(DECAY)
                ui::putText(said, sizeof(said), mis::StartingLoads);
#else
                ui::putText(said, sizeof(said), lob::StartingLoads);
#endif
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiGrey), kWidth);
            return;
        }
        if (onPage(Page::NetHost) || onPage(Page::NetLobby))
        {
            const NetMatch &match = netGame.match();
            char said[160];
            const char *what = "";
            int consoles = 0, percent = 0;
            if (!chosen && onPage(Page::NetHost) && (sendWhy_[0] != 0 || netGame.sending(what, consoles, percent)))
            {
                // What is being sent to the consoles given the game (or why
                // it could not be given).
                if (sendWhy_[0] != 0)
                    std::snprintf(said, sizeof(said), "%s", sendWhy_);
                else
                    std::snprintf(said, sizeof(said), uiText(lob::Sending), what, consoles,
                                  consoles == 1 ? "" : "s", percent,
                                  netGame.phase() == NetGame::Phase::Serving ? uiText(lob::SendingServing) : "");
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiWhite), kWidth);
                return;
            }
#ifndef HLDS_CHILD
            // What was said lately (CHAT), for a while after the last of it.
            if (!chosen && isDSiMode() && chatRecent())
            {
                drawLobbyChat(canvas, small, x, y, g.line, kLast, kWidth);
                return;
            }
#endif
#ifndef HLDS_CHILD
            // (Online: whether there is a relay to be seen through.)
            if (!chosen && netGame.online())
            {
                int ms = 0, lost = 0;
                const netrelay::Link link = netrelay::link(ms, lost);
                const bool silent = link == netrelay::Link::NoAnswer, noWifi = link == netrelay::Link::NoWifi;
                const bool alone = link == netrelay::Link::Good && onPage(Page::NetHost) && chapter == kHostPlayers &&
                                   !netGame.linked() && sheetAsking_ == 0;
                if (silent || noWifi || alone)
                {
                    drawWrapped(canvas, small, x, y, g.line, 0, kLast,
                                uiText(noWifi   ? ui::txt::host::HostWifiLost
                                       : silent ? ui::txt::host::HostSilent
                                                : ui::txt::host::ListedAlone),
                                inkFor(small, alone ? kUiGrey : kUiWhite), kWidth);
                    return;
                }
            }
#endif
            if (sheetAsking_ == kAskAlone)
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast,
                            uiText(settings.hostJoin == hldata::kHostJoinAsk ? lob::StartAloneAsk : lob::StartAlone),
                            inkFor(small, kUiWhite), kWidth);
                return;
            }
            // The host's map, not on this card as the host has it: when it is
            // sent, and how far it has come.
            if (!chosen && netGame.mapLine(said, sizeof(said)))
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiWhite), kWidth);
                return;
            }
            // (Come during a match: the host is being asked.)
            if (!chosen && netGame.atDoor())
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, uiText(lob::AtDoor), inkFor(small, kUiWhite), kWidth);
                return;
            }
            if (!chosen)
            {
#if HLDS_WITH(DECAY)
                if (onPage(Page::NetHost) && netGame.missionTheirsNewer())
                    ui::putText(said, sizeof(said), missionHelpText());
                else if (onPage(Page::NetHost) && chapter == kHostMatch)
                    missionAbout(said, sizeof(said));
                else if (onPage(Page::NetLobby))
                {
                    const int mission = decay::missionOf(netGame.lobbyMap());
                    const char *mine = uiText(match.seat(match.me) == 0 ? mis::Gina : mis::Colette);
                    if (mission >= 0)
                        std::snprintf(said, sizeof(said), uiText(mis::Lobby), mission + 1, decay::kMissionNames[mission], mine);
                    else
                        std::snprintf(said, sizeof(said), uiText(mis::LobbyNone), mine);
                }
#else
                if (onPage(Page::NetHost))
                    ui::putText(said, sizeof(said), chapter != kHostPlayers ? lob::HostHelpMatch
                                         : canSend()             ? lob::HostHelpPlayersSend
                                                                 : lob::HostHelpPlayers);
                else
                {
                    // What the host has set up, as its rules say.
                    const NetRules &rules = match.rules;
                    std::snprintf(said, sizeof(said), uiText(lob::LobbyRules),
#if HLDS_WITH(OPFOR)
                                  rules.ctf() ? uiText(ctx::Rules) :
#endif
                                  uiText(rules.teams() ? lob::RulesTeamplay : lob::RulesDeathmatch),
                                  netGame.lobbyMap()[0] != 0 ? netGame.lobbyMap() : uiText(lob::RulesHostMap), rules.most,
                                  uiText(rules.has(kRuleWeaponsStay) ? lob::RulesStay : lob::RulesGo),
                                  uiText(rules.has(kRuleRealisticFall) ? lob::Realistic : lob::Normal),
                                  rules.teams() ? uiText(rules.has(kRuleFriendlyFire) ? lob::RulesFriendly : lob::RulesNoFriendly)
                                                : "",
                                  uiText(rules.has(kRuleFlashlight) ? lob::Allowed : lob::NotAllowed));
                }
#endif
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiGrey), kWidth);
                return;
            }
            int count = 0;
            const Row &item = sheetRows(static_cast<int>(page_), chapter, count)[sheetSelected_];
            if (item.id == kSeat)
            {
                const int p = seatPlayer(sheetSelected_ - seatsFrom(sheetRows(static_cast<int>(page_), chapter, count)));
                if (p < 0)
                {
                    drawWrapped(canvas, small, x, y, g.line, 0, kLast,
                                uiText(
#if HLDS_WITH(DECAY)
                                    mis::HelpPlayers
#else
                                    lob::SeatOpenHelp
#endif
                                    ),
                                inkFor(small, kUiGrey), kWidth);
                    return;
                }
                static const TextRef kLinks[] = {lob::LinkLost, lob::LinkWeak, lob::LinkFair, lob::LinkGood, lob::LinkStrong};
                const int bars = netGame.bars(p);
                // (A console sent the game: its memory, and what of it is free.)
                char room[56] = "";
                if (const std::uint32_t kb = netGame.roomOf(p))
                {
                    const std::uint32_t free = netGame.freeOf(p);
                    std::snprintf(room, sizeof(room), uiText(lob::SeatRoom),
                                  uiText(netGame.dsiTier(p) ? lob::SeatDsiMode : lob::SeatSentGame),
                                  static_cast<unsigned long>(kb / 1024), static_cast<unsigned long>(kb % 1024 * 10 / 1024),
                                  static_cast<unsigned long>(free / 1024),
                                  static_cast<unsigned long>(free % 1024 * 10 / 1024));
                }
                if (onPage(Page::NetHost) && p > 0)
                    std::strncat(room, uiText(lob::SeatKick), sizeof(room) - std::strlen(room) - 1);
#if HLDS_WITH(DECAY)
                std::snprintf(said, sizeof(said), uiText(mis::SeatLine), match.names[p][0] ? match.names[p] : "...",
                              uiText(match.seat(p) == 0 ? mis::Gina : mis::Colette), bars
#else
                std::snprintf(said, sizeof(said), uiText(lob::SeatLine), match.names[p][0] ? match.names[p] : "...",
                              netShownFrags(match, p), match.deaths[p], bars
#endif
                               >= 0 && p != match.me ? uiText(lob::SeatLink) : "",
                              bars >= 0 && p != match.me ? uiText(kLinks[bars > 4 ? 4 : bars]) : "", room);
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, kUiWhite), kWidth);
                return;
            }
#if HLDS_WITH(DECAY)
            if (item.id == kNetMap)
            {
                missionAbout(said, sizeof(said));
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, said, inkFor(small, missionShut() ? kUiGrey : kUiWhite), kWidth);
                return;
            }
#endif
            const char *why = hostDead(item.id);
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, why != nullptr ? why : settingHelp(item.id),
                        inkFor(small, why != nullptr ? kUiGrey : kUiWhite), kWidth);
            return;
        }
        if (onPage(Page::Profile))
        {
            if (!chosen)
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, uiText(lob::ProfileHelp), inkFor(small, kUiGrey), kWidth);
                return;
            }
            int count = 0;
            const Row &item = sheetRows(kPageProfile, 0, count)[sheetSelected_];
#if HLDS_WITH(DECAY)
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, settingHelp(item.id), inkFor(small, kUiWhite), kWidth);
#else
            const bool spray = (item.id == kProfSpray || item.id == kProfSprayColour) && logos.count() > 0;
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, settingHelp(item.id), inkFor(small, kUiWhite),
                        spray ? kSprayCellX * 8 - x - 6 : kWidth);
            if (spray)
            {
                // The logo, in its colour: its three levels of paint the
                // block's own three colours, over the screen's.
                const std::uint8_t *paint = kSprayColour[settings.sprayColour % kSprayColours];
                const std::uint16_t back = uiColour(kUiBack);
                std::uint16_t three[3];
                for (int level = 1; level <= 3; ++level)
                {
                    int rgb[3];
                    for (int c = 0; c < 3; ++c)
                    {
                        const int under = (back >> (c * 5)) & 31;
                        rgb[c] = under + ((paint[c] >> 3) - under) * level / 3;
                    }
                    three[level - 1] = static_cast<std::uint16_t>(rgb[0] | rgb[1] << 5 | rgb[2] << 10);
                }
                const int logo = settings.spray % logos.count();
                for (int py = 0; py < kLogoSize; ++py)
                {
                    for (int px = 0; px < kLogoSize; ++px)
                        canvas.pixel(kSprayCellX * 8 + px, kSprayCellY * 8 + py, logos.level(logo, px, py));
                }
                touchCanvas.tint(kSprayCellX, kSprayCellY, 4, 4, three);
            }
#endif
            return;
        }
        if (onPage(Page::Settings))
        {
            if (capturing_ >= 0)
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, uiText(opt::PressItsButton),
                            inkFor(small, kUiOrange), kWidth);
                return;
            }
            if (!chosen)
            {
                drawWrapped(canvas, small, x, y, g.line, 0, kLast, uiText(opt::HelpSheet), inkFor(small, kUiGrey), kWidth);
                return;
            }
            int count = 0;
            const Row &item = settingsRows(chapter, count)[sheetSelected_];
            const char *help = item.id == kFirmPress && !Input::pressureSeen()
                                   ? uiText(opt::HelpFirmPressNoSense)
                                   : settingHelp(item.id);
            drawWrapped(canvas, small, x, y, g.line, 0, item.id == kScheme ? 1 : kLast, help, inkFor(small, kUiWhite), kWidth);
            // (The layout: what the buttons then do, as much as there is room for.)
            if (item.id == kScheme)
            {
                for (int line = 0; line + 2 <= kLast && controlsLegend(settings.controls(), line) != nullptr; ++line)
                    drawFitted(canvas, small, x, y + (line + 2) * g.line, controlsLegend(settings.controls(), line),
                               inkFor(small, kUiGrey), kWidth);
            }
            return;
        }
        // The saves.
        if (!chosen)
        {
            drawWrapped(canvas, small, x, y, g.line, 0, kLast,
                        saving_ ? "Touch NEW SAVE, or a save to put this game in its place."
                                : (savesListed_.empty() ? "There are no saves yet." : "Touch a save, then LOAD."),
                        inkFor(small, kUiGrey), kWidth);
            return;
        }
        const int k = sheetSelected_ - (saving_ ? 1 : 0);
        if (k < 0)
        {
            const bool full = saves_ == nullptr || saveFreeManual(*saves_) < 0;
            drawWrapped(canvas, small, x, y, g.line, 0, kLast,
                        full ? "99 saves: there is no room for another. Put it in the place of one, or delete one."
                             : "A new save of the game as it is now, kept beside the others.",
                        inkFor(small, full ? kUiOrange : kUiWhite), kWidth);
            return;
        }
        const int slot = savesListed_[k];
        const SaveSlot &save = saves_->slots[slot];
        if (save.status != kSaveGood)
        {
            drawWrapped(canvas, small, x, y, g.line, 0, kLast, saveLine(save).c_str(), inkFor(small, kUiGrey), kWidth);
            return;
        }
        const SaveHeading &h = save.heading;
        char line[64], when[24];
        drawFitted(canvas, small, x, y, h.chapter[0] != 0 ? h.chapter : h.map, inkFor(small, kUiOrange), kWidth);
        std::snprintf(line, sizeof(line), "%s - health %d", h.map, static_cast<int>(h.health));
        drawFitted(canvas, small, x, y + g.line, line, inkFor(small, kUiWhite), kWidth);
        if (h.year != 0)
        {
            std::snprintf(when, sizeof(when), "%02u/%02u/%04u %02u:%02u", h.day, h.month, h.year, h.hour, h.minute);
            drawFitted(canvas, small, x, y + 2 * g.line, when, inkFor(small, kUiGrey), kWidth);
        }
        std::snprintf(line, sizeof(line), "played %u:%02u", static_cast<unsigned>(h.playSeconds / 3600),
                      static_cast<unsigned>(h.playSeconds / 60 % 60));
        drawFitted(canvas, small, x, y + (h.year != 0 ? 3 : 2) * g.line, line, inkFor(small, kUiGrey), kWidth);
    }

    /// The buttons along the bottom; or, while something is asked, the
    /// question and YES, NO.
    void Menu::drawSheetBar()
    {
        Canvas &canvas = touchCanvas.canvas();
        canvas.fill(0, kSheetBarTop, 256, 192 - kSheetBarTop, kUiBack);
        if (sheetAsking_ != 0)
        {
            const FontView &small = touchCanvas.font(kFontSmall);
            drawFitted(canvas, small, 6, kSheetBarTop + (kSheetBarHeight - small.height()) / 2, sheetQuestion_,
                       inkFor(small, kUiOrange), kSheetYesBox.x - 10);
            drawSheetButton(kSheetYesBox, "YES", sheetPressed_ == kSheetYes);
            drawSheetButton(kSheetNoBox, "NO", sheetPressed_ == kSheetNo);
            return;
        }
        if (onPage(Page::Achievements))
        {
            drawSheetButton(sheetBarBox(0, 2),
                            uiText(settings.achievementPopups ? ui::txt::ach_ui::PopUpsOn : ui::txt::ach_ui::PopUpsOff),
                            sheetPressed_ == kSheetBar);
            drawSheetButton(sheetBarBox(1, 2), "BACK", sheetPressed_ == kSheetBar - 1);
            return;
        }
        if (onPage(Page::NetHost))
        {
            // (START waits while a match's map is being sent; SEND GAME is
            // before anyone has come: the host's game is closed meanwhile.)
            const int buttons = sheetButtons();
            drawSheetButton(sheetBarBox(0, buttons), uiText(lob::Start), sheetPressed_ == kSheetBar,
                            !(settings.nextMode == kNextVote && playersHere() > 1) &&
                                (hostIndex() < 0 || netGame.phase() == NetGame::Phase::Serving || !hostMapFits()));
            if (canSend())
                drawSheetButton(sheetBarBox(1, buttons), uiText(lob::SendGame), sheetPressed_ == kSheetBar - 1, playersHere() > 1);
#ifndef HLDS_CHILD
            // CHAT (online, a DSi's): what is said shows here, in the box above, and in a match.
            if (chatShown())
                drawSheetButton(sheetBarBox(chatButton(), buttons), uiText(host::Chat), sheetPressed_ == kSheetBar - chatButton());
            if (micShown())
                drawSheetButton(sheetBarBox(buttons - 2, buttons), uiText(voice::muted() ? host::MicOff : host::MicOn),
                                sheetPressed_ == kSheetBar - (buttons - 2));
#endif
            drawSheetButton(sheetBarBox(buttons - 1, buttons), "BACK", sheetPressed_ == kSheetBar - (buttons - 1));
            return;
        }
        if (onPage(Page::NetStarting))
        {
            drawSheetButton(sheetBarBox(0, 1), uiText(lob::Cancel), sheetPressed_ == kSheetBar);
            return;
        }
#ifndef HLDS_CHILD
        if (onPage(Page::NetSend))
        {
            // (START once a console has come, and before it is being sent.)
            drawSheetButton(sheetBarBox(0, 2), uiText(lob::Start), sheetPressed_ == kSheetBar,
                            dlsend::state() != dlsend::State::Gathering);
            drawSheetButton(sheetBarBox(1, 2), uiText(lob::Cancel), sheetPressed_ == kSheetBar - 1);
            return;
        }
#endif
        if (onPage(Page::NetLobby))
        {
            // (PROFILE and OPTIONS without leaving: a console that was sent
            // the game has nowhere else to set them.)
            const int buttons = sheetButtons();
#if HLDS_WITH(DECAY)
            // (Of PROFILE, the name; one sent the game has its console's.)
            if (!childConsole)
                drawSheetButton(sheetBarBox(0, buttons), uiText(mis::Name), sheetPressed_ == kSheetBar);
            const int options = childConsole ? 0 : 1;
#else
            drawSheetButton(sheetBarBox(0, buttons), uiText(lob::Profile), sheetPressed_ == kSheetBar);
            constexpr int options = 1;
#endif
            drawSheetButton(sheetBarBox(options, buttons), uiText(lob::Options), sheetPressed_ == kSheetBar - options);
#ifndef HLDS_CHILD
            if (chatShown())
                drawSheetButton(sheetBarBox(chatButton(), buttons), uiText(host::Chat), sheetPressed_ == kSheetBar - chatButton());
            if (micShown())
                drawSheetButton(sheetBarBox(buttons - 2, buttons), uiText(voice::muted() ? host::MicOff : host::MicOn),
                                sheetPressed_ == kSheetBar - (buttons - 2));
#endif
            drawSheetButton(sheetBarBox(buttons - 1, buttons), uiText(lob::Leave), sheetPressed_ == kSheetBar - (buttons - 1));
            return;
        }
        if (optionSheet())
        {
            drawSheetButton(sheetBarBox(0, 2), "RESET", sheetPressed_ == kSheetBar);
            drawSheetButton(sheetBarBox(1, 2), "BACK", sheetPressed_ == kSheetBar - 1);
            return;
        }
        // The saves: SAVE or LOAD the one touched; DELETE it, if it is the
        // player's; BACK.
        const int k = sheetSelected_ - (saving_ ? 1 : 0);
        const int slot = sheetSelected_ >= 0 && k >= 0 && k < static_cast<int>(savesListed_.size()) ? savesListed_[k] : -1;
        const bool newSave = saving_ && sheetSelected_ == 0;
        const bool can = newSave ? saves_ != nullptr && saveFreeManual(*saves_) >= 0
                                 : slot >= 0 && (saving_ || saves_->slots[slot].status == kSaveGood);
        drawSheetButton(sheetBarBox(0, 3), saving_ ? "SAVE" : "LOAD", sheetPressed_ == kSheetBar, !can);
        drawSheetButton(sheetBarBox(1, 3), "DELETE", sheetPressed_ == kSheetBar - 1, slot < kSlotManual);
        drawSheetButton(sheetBarBox(2, 3), "BACK", sheetPressed_ == kSheetBar - 2);
    }

    int Menu::sheetHit(int x, int y) const
    {
        if (sheetAsking_ != 0)
            return kSheetYesBox.has(x, y) ? kSheetYes : (kSheetNoBox.has(x, y) ? kSheetNo : kSheetNothing);
        if (sheetChapters() > 1)
        {
            if (kSheetLeftBox.has(x, y))
                return kSheetLeft;
            if (kSheetRightBox.has(x, y))
                return kSheetRight;
        }
        const int buttons = sheetButtons();
        for (int b = 0; b < buttons; ++b)
        {
            if (sheetBarBox(b, buttons).has(x, y))
                return kSheetBar - b;
        }
        const SheetGeometry g = sheetGeometry();
        if (y < kSheetListTop || y >= kSheetListTop + g.listHeight)
            return kSheetNothing;
        const int n = (y - kSheetListTop + sheetScroll_) / g.row;
        int chapter = const_cast<Menu *>(this)->sheetChapter();
        return n < sheetCount(chapter) && x >= 2 && x < 2 + kSheetListWidth ? n : kSheetList;
    }

    /// The next chapter (1) or the last (-1), slid in.
    void Menu::sheetTurn(int step)
    {
        if (sheetChapters() < 2)
            return;
        sound.ui(kUiSoundPress);
        sheetSlideTo_ = step > 0 ? -256 : 256;
    }

    /// Row `row` read out (-1: none), and kept in sight.
    void Menu::sheetSelect(int row)
    {
        const SheetGeometry g = sheetGeometry();
        sheetSelected_ = row;
        if (row >= 0)
        {
            if (row * g.row < sheetScroll_)
                sheetScroll_ = row * g.row;
            if ((row + 1) * g.row > sheetScroll_ + g.listHeight)
                sheetScroll_ = (row + 1) * g.row - g.listHeight;
        }
        const int over = sheetCount(sheetChapter()) * g.row - g.listHeight;
        const int most = over > 0 ? over : 0;
        sheetScroll_ = sheetScroll_ < 0 ? 0 : (sheetScroll_ > most ? most : sheetScroll_);
        drawSheetList();
        drawSheetDetail();
        drawSheetBar();
    }

    /// A setting's row stepped: its value to the next (or the last), its
    /// slider a notch. True if it changed.
    bool Menu::sheetAdjust(int row, int step)
    {
        if (!optionSheet() || row < 0)
            return false;
        int count = 0;
        const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), count);
        if (row >= count)
            return false;
        // (The name: typed, by sheetAct, not stepped.)
        if (rows[row].id == kProfName)
            return false;
        if (rows[row].id == kKey)
        {
            // Asked for: the next button pressed is this action's.
            capturing_ = row;
            captureHeld_ = keysHeld() & 0xFFFu;
            drawSheetList();
            drawSheetDetail();
            return true;
        }
        // (HOST's difficulty: the menu's own, as NEW GAME's is.)
        if (rows[row].id == kNetSkill)
        {
            skill_ = (skill_ - 1 + 3 + step) % 3 + 1;
            sound.ui(kUiSoundPress);
            drawSheetList();
            drawSheetDetail();
            return true;
        }
        if (!settingStep(rows[row].id, step))
            return false;
        sound.ui(rows[row].kind == Kind::Slider ? kUiSoundTick : kUiSoundPress);
        drawSheetList();
        drawSheetDetail();
        return true;
    }

    /// A slider of a setting's row put where the stylus is (`x` on the
    /// screen). True if it moved.
    bool Menu::sheetSlider(int row, int x)
    {
        int count = 0;
        const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), count);
        if (row < 0 || row >= count || rows[row].kind != Kind::Slider)
            return false;
        const Id id = rows[row].id;
        const int least = slidLeast(id), most = slidMost(id);
        const int left = 2 + kSheetTrackLeft;
        int level = ((x - left) * (most - least) + kSheetTrackWidth / 2) / kSheetTrackWidth + least;
        level = x < left ? least : (level > most ? most : level);
        std::uint8_t &value = slid(id);
        if (value == level)
            return false;
        value = static_cast<std::uint8_t>(level);
        if (isVolume(id))
            sound.applyVolumes();
        if (isColour(id))
            profileView.setColours(settings.topColour, settings.bottomColour);
        drawSheetList();
        return true;
    }

    int Menu::sheetSliderLevel(int row)
    {
        int count = 0;
        const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), count);
        if (row < 0 || row >= count || rows[row].kind != Kind::Slider)
            return -1;
        return slid(rows[row].id);
    }

    void Menu::sheetAsk(int what, const char *question)
    {
        sheetAsking_ = what;
        std::snprintf(sheetQuestion_, sizeof(sheetQuestion_), "%s", question);
        drawSheetBar();
    }

#ifndef HLDS_CHILD
    // (A DS plays online too: nothing of this may be in a DSi's own memory.)
    void Menu::admitFrame()
    {
        char name[kNetTextBytes];
        if (!netGame.knock(admitTicket_, name))
            return;
        char question[40];
        std::snprintf(question, sizeof(question), "LET %s IN?", name);
        sound.ui(kUiSoundPress);
        sheetAsk(kAskAdmit, question);
    }
#endif

    bool Menu::micShown() const
    {
        return isDSiMode() && netGame.openMic();
    }

    bool Menu::chatShown() const
    {
        return isDSiMode() && netGame.online();
    }

#ifndef HLDS_CHILD
    TWL_CODE void Menu::arm7Watch()
    {
        const std::uint32_t blocks = arm7Audio.blocksDone();
        char first[48], second[64];
        if (blocks != arm7Blocks_)
        {
            arm7Blocks_ = blocks;
            const int was = arm7Still_;
            arm7Still_ = 0;
            arm7Longest_ = was > arm7Longest_ ? was : arm7Longest_;
            // A stop that was shown is over: said so, with the longest yet --
            // one pause tells apart from a program that keeps stopping.
            if (!arm7Shown_)
                return;
            arm7Shown_ = false;
            static TWL_DATA const char kBack[] = "ARM7 back after %ds, longest %ds";
            std::snprintf(first, sizeof(first), kBack, (was + 30) / 60, (arm7Longest_ + 30) / 60);
        }
        else
        {
            // (Shown once, a second after it stopped; and again every 5 s.)
            if (++arm7Still_ % 300 != 60)
                return;
            arm7Shown_ = true;
            static TWL_DATA const char *const kWhere[] = {"waiting", "wifi update", "input", "sound", "wifi card irq", "fifo irq"};
            static TWL_DATA const char kFormat[] = "ARM7 STOPPED %ds, in: %s";
            const std::uint32_t where = arm7Audio.where();
            std::snprintf(first, sizeof(first), kFormat, arm7Still_ / 60, where < 6 ? kWhere[where] : "?");
        }
        hlrt::netrelay::radioCounts(second, static_cast<int>(sizeof(second)));
        Canvas &canvas = touchCanvas.canvas();
        const FontView &small = touchCanvas.font(kFontSmall);
        canvas.fill(0, 146, 256, 2 * (small.height() + 3) + 2, kUiBack);
        drawTextCentred(canvas, small, 128, 147, first, inkFor(small, kUiOrange));
        drawTextCentred(canvas, small, 128, 147 + small.height() + 3, second, inkFor(small, kUiOrange));
    }
#endif

    void Menu::sheetUnask()
    {
#ifndef HLDS_CHILD
        // (Not let in: anything but YES -- NO, B, another touch, the page
        // left. The one asking is told so, and does not wait on.)
        if (sheetAsking_ == kAskAdmit)
            netGame.answerKnock(admitTicket_, false);
#endif
        const bool alone = sheetAsking_ == kAskAlone;
        sheetAsking_ = 0;
        if (alone)
            drawSheetDetail(); // (it said why that was asked)
    }

    /// YES to what was asked.
    Menu::Action Menu::sheetYes()
    {
        const int what = sheetAsking_;
        sheetAsking_ = 0;
        switch (what)
        {
#ifndef HLDS_CHILD
        case kAskAlone:
            startMatch();
            return Action::None;
        case kAskAdmit:
            netGame.answerKnock(admitTicket_, true);
            drawSheetBar();
            return Action::None;
#endif
        case kAskReset:
        {
            // This page's settings as they were at first.
            settings.reset(onPage(Page::Profile) ? Settings::kProfileCategory : settingsChapter_);
            profileView.setColours(settings.topColour, settings.bottomColour);
            if (settingsChapter_ == 0)
            {
                sound.applySoundMode();
                sound.applyVolumes();
            }
            if (settingsChapter_ == 1 && !onPage(Page::Profile))
                camera.applyScreenShape();
            capturing_ = -1;
            settings.save();
            drawSheet();
            return Action::None;
        }
        case kAskOverwrite:
            return Action::SaveTo;
        case kAskLoad:
            return Action::Load;
        case kAskLeave:
            return sheetLeave();
        case kAskKick:
            netGame.kick(kickWho);
            drawSheet();
            return Action::None;
        case kAskSend:
            netGame.sayBackSoon();
            sendBegin();
            return Action::None;
        case kAskDelete:
            SaveGame::remove(slot_);
            listSaves();
            sheetSelected_ = -1;
            drawSheet();
            return Action::None;
        default:
            drawSheetBar();
            return Action::None;
        }
    }

    /// A seat of HOST's PLAYERS, chosen again: its player let go, if asked.
    HL_OVL_GATED void Menu::askKick(int row)
    {
        HL_MENU_FRONT();
        askKickBody(row);
    }

    HL_OVL_CODE(front) void Menu::askKickBody(int row)
    {
        int count = 0;
        const int chapter = sheetChapter();
        const Row *rows = sheetRows(static_cast<int>(page_), chapter, count);
        const int p = seatPlayer(row - seatsFrom(rows));
        if (!onPage(Page::NetHost) || p <= 0)
            return;
        kickWho = p;
        static char question[32];
        std::snprintf(question, sizeof(question), "KICK %s?", netGame.match().names[p]);
        sheetAsk(kAskKick, question);
    }

    /// PROFILE's name typed on the keyboard; empty, the console's owner's
    /// again.
    HL_OVL_GATED void Menu::typeName()
    {
        HL_MENU_FRONT();
        typeNameBody();
    }

    HL_OVL_CODE(front) void Menu::typeNameBody()
    {
        touchCanvas.tint(kSprayCellX, kSprayCellY, 4, 4, nullptr);
        std::string name = settings.name;
        if (typeLine(name, kProfileNameBytes - 1, "YOUR NAME"))
        {
            std::memset(settings.name, 0, sizeof(settings.name));
            std::memcpy(settings.name, name.data(), name.size() < kProfileNameBytes ? name.size() : kProfileNameBytes - 1);
            settings.save();
        }
        // (The touch or the button that ended it is not one here.)
        sheetHeld_ = keysHeld();
        sheetTouching_ = (sheetHeld_ & KEY_TOUCH) != 0;
        sheetPressed_ = kSheetNothing;
    }

    /// A row touched a second time (or SAVE, LOAD): done.
    Menu::Action Menu::sheetAct(int row)
    {
        if (optionSheet())
        {
            int count = 0;
            const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), count);
            if (row >= 0 && row < count && rows[row].id == kSeat)
                askKick(row);
            else if (row >= 0 && row < count && rows[row].id == kProfName)
            {
#ifndef HLDS_CHILD
                typeName();
#endif
            }
            else
                sheetAdjust(row, 1);
            return Action::None;
        }
        if (!onPage(Page::Saves) || row < 0)
            return Action::None;
        const int k = row - (saving_ ? 1 : 0);
        if (k < 0)
        {
            // NEW SAVE: in the first place there is room in.
            const int free = saves_ != nullptr ? saveFreeManual(*saves_) : -1;
            if (free < 0)
                return Action::None;
            slot_ = free;
            return Action::SaveTo;
        }
        if (k >= static_cast<int>(savesListed_.size()))
            return Action::None;
        slot_ = savesListed_[k];
        char name[16], question[40];
        saveName(slot_, name, sizeof(name));
        if (saving_)
        {
            std::snprintf(question, sizeof(question), "OVERWRITE %s?", name);
            sheetAsk(kAskOverwrite, question);
            return Action::None;
        }
        if (saves_->slots[slot_].status != kSaveGood)
            return Action::None;
        if (title_)
            return Action::Load;
        sheetAsk(kAskLoad, "LOAD? UNSAVED IS LOST");
        return Action::None;
    }

    /// Whether HOST's START can begin a match now.
    bool Menu::hostCanStart() const
    {
        return hostIndex() >= 0 && netGame.phase() != NetGame::Phase::Serving && hostMapFits();
    }

    /// HOST's START: the match, on every console. (Whoever runs the screens
    /// loads the map when the match says it has begun: main.cpp.)
    void Menu::startMatch()
    {
#ifndef HLDS_CHILD
        // (With a vote, what is voted for: it begins when that is decided.)
        if (!HLDS_WITH(DECAY) && settings.nextMode == kNextVote && playersHere() > 1)
        {
            if (netGame.phase() == NetGame::Phase::Hosting)
            {
                settings.save();
                untintSeats();
                netGame.startFirstVote(skill_);
            }
            return;
        }
#endif
        if (!hostCanStart())
        {
            drawSheetBar();
            return;
        }
        settings.save();
        untintSeats();
#if HLDS_WITH(DECAY)
        netGame.missionPick();
#endif
        netGame.start(netGame.maps()[static_cast<std::size_t>(hostIndex())], settings.fragLimit, settings.minuteLimit, skill_);
        netShown_ = 0;
        if (!netGame.solo()) // (its map is loaded at once)
            openSheet(Page::NetStarting);
    }

    Menu::Action Menu::sheetBarPress(int button)
    {
        if (onPage(Page::Achievements))
        {
            if (button == 0)
            {
                settings.achievementPopups = !settings.achievementPopups;
                drawSheetBar();
                return Action::None;
            }
            return sheetLeave();
        }
        if (onPage(Page::NetHost) && button == 0)
        {
            // (A host alone may look round a map, too -- though nobody can
            // come once it has begun: asked first.)
#ifndef HLDS_CHILD
            // (With nobody to play there is no match.)
            if (netPlayerCount(netGame.match()) == 0)
            {
                sound.ui(kUiSoundTick);
                showReason(uiText(host::NobodyPlays));
                return Action::None;
            }
#if HLDS_WITH(DECAY)
            if (missionShut())
            {
                char why[128];
                missionAbout(why, sizeof(why));
                sound.ui(kUiSoundTick);
                showReason(why);
                return Action::None;
            }
            if (netGame.solo())
            {
                startMatch();
                return Action::None;
            }
            // (A mission is for two.)
            if (!netGame.linked())
            {
                sound.ui(kUiSoundTick);
                showReason(uiText(host::MissionForTwo));
                return Action::None;
            }
#endif
            // (One sent the game is yet to say whether its files may go to its
            // SD card: how it is to have the map hangs on it.)
            if (const int p = netGame.cardAsking())
            {
                const char *const name = netGame.match().names[p];
                char why[128];
                std::snprintf(why, sizeof(why), uiText(host::CardAsking), name[0] != 0 ? name : "...");
                sound.ui(kUiSoundTick);
                showReason(why);
                return Action::None;
            }
#if HLDS_WITH(DECAY)
            if (netGame.partnerLacks())
            {
                sound.ui(kUiSoundTick);
                showReason(uiText(mis::NotCopied));
                return Action::None;
            }
            if (netGame.missionChoice() == NetGame::kMissionTheirs)
            {
                sound.ui(kUiSoundTick);
                showReason(uiText(host::MissionComing));
                return Action::None;
            }
#endif
            if (!netGame.linked() && hostCanStart())
            {
                sheetAsk(kAskAlone, "START ALONE?");
                drawSheetDetail(); // (which says why it is asked)
                return Action::None;
            }
#endif
            startMatch();
            return Action::None;
        }
#ifndef HLDS_CHILD
        // MIC: the player's own microphone, on or off (this game's alone).
        if ((onPage(Page::NetHost) || onPage(Page::NetLobby)) && micShown() && button == sheetButtons() - 2)
        {
            sound.ui(kUiSoundPress);
            voice::setMuted(!voice::muted());
            drawSheetBar();
            return Action::None;
        }
        if ((onPage(Page::NetHost) || onPage(Page::NetLobby)) && chatShown() && button == chatButton() &&
            !(onPage(Page::NetHost) && canSend() && button == 1))
        {
            sound.ui(kUiSoundPress);
            chatWanted_ = true; // (opened next frame: this touch's page is still drawn after it)
            return Action::None;
        }
#endif
        if (onPage(Page::NetHost) && button == 1 && canSend())
        {
            if (playersHere() <= 1)
                sendBegin();
            else
                sheetAsk(kAskSend, "ALL OUT FOR A MOMENT: SEND?");
            return Action::None;
        }
#ifndef HLDS_CHILD
        if (onPage(Page::NetSend) && button == 0)
        {
            sound.ui(kUiSoundPress);
#ifdef HLDS_DEV
            // (A test's console has the program already.)
            if (dlsend::state() == dlsend::State::Waiting && sendDemo_ != 0)
            {
                sendAgain_ = true;
                sendEnd();
                return Action::None;
            }
#endif
            dlsend::go();
            drawSheetBar();
            drawSheetDetail();
            return Action::None;
        }
#endif
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
        if (onPage(Page::NetLobby) && button == 0)
        {
            sound.ui(kUiSoundPress);
            untintSeats();
            typeName();
            netGame.sayProfile();
            draw();
            return Action::None;
        }
#endif
        if (onPage(Page::NetLobby) && button < sheetButtons() - 1)
        {
            sound.ui(kUiSoundPress);
            untintSeats();
            mapCard.hide();
            sheetFrom_ = Page::NetLobby;
            openSheet(button == 0 && !HLDS_WITH(DECAY) ? Page::Profile : Page::Settings);
            return Action::None;
        }
        if (onPage(Page::NetHost) || onPage(Page::NetLobby) || onPage(Page::NetSend))
            return sheetBack();
        if (optionSheet())
        {
            if (button == 0)
            {
                char question[40];
                std::snprintf(question, sizeof(question), "RESET %s?",
                              onPage(Page::Profile) ? uiText(lob::TitleProfile) : uiText(kSettingsChapterNames[settingsChapter_]));
                sheetAsk(kAskReset, question);
                return Action::None;
            }
            return sheetLeave();
        }
        if (button == 0)
            return sheetAct(sheetSelected_);
        if (button == 1)
        {
            const int k = sheetSelected_ - (saving_ ? 1 : 0);
            if (sheetSelected_ < 0 || k < 0 || k >= static_cast<int>(savesListed_.size()) ||
                savesListed_[k] < kSlotManual)
                return Action::None;
            slot_ = savesListed_[k];
            char name[16], question[40];
            saveName(slot_, name, sizeof(name));
            std::snprintf(question, sizeof(question), "DELETE %s?", name);
            sheetAsk(kAskDelete, question);
            return Action::None;
        }
        return sheetLeave();
    }

    Menu::Action Menu::sheetLeave()
    {
        sound.ui(kUiSoundPress);
        // (What was changed on HOST is kept as it is left.)
        if (onPage(Page::NetHost))
            settings.save();
        capturing_ = -1;
        sheetUnask();
        if (onPage(Page::Profile))
        {
            // (Back to the lobby, which shows it too.)
            if (sheetFrom_ != Page::NetLobby)
                profileView.close();
            else
                lobbyModelColours = settings.topColour | settings.bottomColour << 8;
#if !HLDS_WITH(DECAY)
            dropLogos();
#endif
            touchCanvas.tint(kSprayCellX, kSprayCellY, 4, 4, nullptr);
        }
        // OPTIONS and PROFILE opened from the lobby: back to it, the link
        // kept all the while -- and the others told of the profile as it is.
        const Page from = sheetFrom_;
        sheetFrom_ = Page::Main;
        if ((onPage(Page::Settings) || onPage(Page::Profile)) && from == Page::NetLobby)
        {
            if (onPage(Page::Profile))
                netGame.sayProfile();
            settings.save();
            openSheet(Page::NetLobby);
            return Action::None;
        }
        // (Out of the game: the others are told, the radio is silent.)
        const bool lobby = onPage(Page::NetHost) || onPage(Page::NetLobby), solo = netGame.solo();
        if (lobby)
        {
            netGame.leave();
            untintSeats();
            mapCard.hide();
#ifdef HLDS_CHILD
            // (No page of its own to go back to: looking for a game at once.)
            settings.save();
            openJoin();
            return Action::None;
#endif
        }
        page_ = onPage(Page::Saves)                  ? asker_
                : solo && lobby                      ? Page::Title
                : onPage(Page::Profile) || lobby ? Page::Multiplayer
                : onPage(Page::Settings) && from == Page::Multiplayer ? Page::Multiplayer
                : title_                 ? Page::Title
                : netGame.playing() || netGame.demo() != 0 ? Page::NetPause
                                         : Page::Main;
        settings.save();
        active_ = -1;
        touching_ = (keysHeld() & KEY_TOUCH) != 0;
        draw();
        return Action::None;
    }

#ifndef HLDS_CHILD
    // (CONNECTING is a DSi's alone: in its memory, as the rest of online.)
#ifndef HLDS_CHILD
    /// The lobby's box: the last three things said, a line each.
    HL_TWL_CODE void Menu::drawLobbyChat(Canvas &canvas, const FontView &small, int x, int y, int pitch, int last, int width)
    {
        char lines[3 * 80];
        std::uint32_t stamp = 0;
        netGame.chatLines(lines, static_cast<int>(sizeof(lines)), 3, stamp);
        int row = 0;
        for (char *line = lines; *line != 0 && row <= last; ++row)
        {
            char *end = std::strchr(line, '\n');
            if (end != nullptr)
                *end = 0;
            drawFitted(canvas, small, x, y + row * pitch, line, inkFor(small, kUiWhite), width);
            if (end == nullptr)
                break;
            line = end + 1;
        }
    }

    /// Something new said: heard (a sound, if it is another's, in a lobby),
    /// and shown for a while in the lobby's box (chatRecent).
    HL_TWL_CODE void Menu::chatHeard()
    {
        const NetChatLog *log = netGame.match().chatLog;
        chatSeenStamp_ = netGame.chatStamp();
        chatHeardAt_ = Global::vblanks() | 1;
        if (log == nullptr || log->stamp == 0)
            return;
        const NetChatLine &newest = log->lines[(log->next + NetChatLog::kLines - 1) % NetChatLog::kLines];
        if ((onPage(Page::NetHost) || onPage(Page::NetLobby)) && newest.who != netGame.match().me)
            sound.ui(kUiSoundHudOn);
    }

    HL_TWL_CODE bool Menu::chatRecent() const
    {
        return chatHeardAt_ != 0 && Global::vblanks() - chatHeardAt_ < 15u * 60u;
    }

    HL_TWL_CODE void Menu::openChat()
    {
        chatFrom_ = onPage(Page::NetPause) ? Page::NetPause : page_;
        untintSeats();
        mapCard.hide();
        chatWhy_ = "";
        page_ = Page::NetChat;
        chatKeys_ = std::make_unique<Keyboard>(chatText_, static_cast<std::size_t>(kNetChatBytes - 1));
        draw();
    }

    HL_TWL_CODE void Menu::closeChat()
    {
        chatKeys_.reset();
        chatWhy_ = "";
        if (chatFrom_ == Page::NetPause && netGame.playing())
        {
            page_ = Page::NetPause;
            draw();
        }
        else
            openLobby();
    }

    HL_TWL_CODE Menu::Action Menu::chatFrame()
    {
        // (Out of the game meanwhile: wherever that goes.)
        if (!netGame.on())
        {
            chatKeys_.reset();
            outOfGame();
            return Action::None;
        }
        // Something said meanwhile: shown above the line.
        if (netGame.chatStamp() != chatShown_)
            draw();
        switch (chatKeys_->poll())
        {
        case Keyboard::Event::Enter:
        {
            const int said = chatText_.empty() ? 2 : netGame.chat(chatText_.c_str());
            if (said == 0)
            {
                chatText_.clear();
                sound.ui(kUiSoundPress);
                closeChat();
                break;
            }
            static TWL_DATA const char kSoon[] = "Wait a moment before saying more.",
                                       kNotNow[] = "Not now: nothing to say, or too much going on.";
            chatWhy_ = said == 1 ? kSoon : kNotNow;
            sound.ui(kUiSoundDeny);
            draw();
            break;
        }
        case Keyboard::Event::Cancel:
            closeChat();
            break;
        default:
            break;
        }
        return Action::None;
    }

    HL_TWL_CODE void Menu::drawChat()
    {
        Canvas &canvas = touchCanvas.canvas();
        const FontView &medium = touchCanvas.font(kFontMedium);
        const FontView &small = touchCanvas.font(kFontSmall);
        static TWL_DATA const char kTitle[] = "CHAT";
        drawTextCentred(canvas, medium, 128, 2, kTitle, inkFor(medium, kUiOrange));
        // The last things said, one a line (what does not fit cut short).
        char lines[3 * 80];
        std::uint32_t stamp = 0;
        netGame.chatLines(lines, static_cast<int>(sizeof(lines)), 3, stamp);
        chatShown_ = stamp;
        int y = 18;
        for (char *line = lines; *line != 0 && y < 52;)
        {
            char *end = std::strchr(line, '\n');
            if (end != nullptr)
                *end = 0;
            drawFitted(canvas, small, 4, y, line, inkFor(small, kUiGrey), 248);
            y += small.height() + 1;
            if (end == nullptr)
                break;
            line = end + 1;
        }
        if (chatWhy_[0] != 0)
            drawTextCentred(canvas, small, 128, 52, chatWhy_, inkFor(small, kUiOrange));
        chatKeys_->draw();
    }

#endif

    void Menu::openConnecting(int then)
    {
        connectThen_ = then;
        netGame.connectBegin();
        connectShown_ = hlrt::netrelay::connectText();
        page_ = Page::NetConnecting;
        draw();
    }

    bool Menu::connectFrame()
    {
        const char *step = nullptr;
        const int state = netGame.connectStep(step);
        if (state > 0)
        {
            if (connectThen_ == 1)
                openHost();
            else
            {
                joinWhy[0] = 0;
                if (netGame.scan())
                    showFound();
            }
            return true;
        }
        if (state < 0)
        {
            page_ = Page::NetOnline;
            draw();
            showReason(netGame.onlineWhy());
            return true;
        }
        if (step != connectShown_)
        {
            connectShown_ = step;
            draw();
        }
        return false;
    }
#endif

    /// Whether maps were never photographed, or cooked again since: their
    /// pictures are taken first, once.
    bool Menu::previewsWanted(bool solo)
    {
        if (previewsTaken_ || !global.hasFat)
            return false;
        for (const std::string &map : netGame.maps())
        {
            if (!mapPictureCurrent(map))
            {
                previewsSolo_ = solo;
                return previewsTaken_ = true;
            }
        }
        return false;
    }

    HL_OVL_GATED void Menu::openHost(bool solo)
    {
        HL_MENU_FRONT();
        openHostBody(solo);
    }

    HL_OVL_CODE(front) void Menu::openHostBody(bool solo)
    {
#ifndef HLDS_CHILD
#if HLDS_WITH(DECAY)
        if (solo)
            netGame.setOnline(false);
#endif
        // (Online, not there yet: CONNECTING first, which comes back here.)
        if (netGame.online() && !netGame.onlineReady())
        {
            openConnecting(1);
            return;
        }
#endif
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
        if (solo ? netGame.hostSolo() : netGame.host())
#else
        (void)solo;
        if (netGame.host())
#endif
        {
            hostChapter_ = 0;
#if HLDS_WITH(DECAY)
            netGame.missionOpen();
            missionMapSet();
            netGame.hostChanged();
#endif
            openSheet(Page::NetHost);
            return;
        }
        char why[64];
#ifndef HLDS_CHILD
        if (netGame.online())
        {
            std::snprintf(why, sizeof(why), "%s", netGame.onlineWhy());
            page_ = Page::NetOnline;
            draw();
            showReason(why);
            return;
        }
#endif
        std::snprintf(why, sizeof(why), uiText(front::NoWireless), netlinkFailStage());
        page_ = Page::Multiplayer;
        draw();
        showReason(why);
    }

    bool Menu::canSend() const
    {
#ifndef HLDS_CHILD
        return netGame.guestsOffered() && dlsend::available();
#else
        return false;
#endif
    }

    HL_OVL_GATED void Menu::sendBegin(bool set)
    {
        HL_MENU_FRONT();
        sendBeginBody(set);
    }

    HL_OVL_SMALL(front) void Menu::sendBeginBody(bool set)
    {
#ifndef HLDS_CHILD
        sound.ui(kUiSoundPress);
        sendWhy_[0] = 0;
        // (The host's game closed while the radio offers the program: there
        // is nobody in it yet. And the title's moving picture put away, as
        // for a map: a DS has not the memory for it and the program both --
        // its pictures are read out of a megabyte.)
        // (A demo: which goes with the game, and is served again after.)
        sendDemo_ = netGame.demo();
        sendAgain_ = sendDemo_ != 0;
        // (The one a console that cannot keep them is sent as it plays.)
        if (set && !sendAgain_)
            sendDemo_ = demoThere_[1] ? hldata::kDemoUplink : kTrainingDemo;
        netGame.leave();
        set = set && netGame.setBegin();
        hudDraw.hideMenu();
        // (What their menu shows: the game, and a line for the players; a
        // demo by its own name.)
        char title[48], description[64];
        if (sendDemo_ != 0)
        {
#if HLDS_WITH(OPFOR)
            std::snprintf(title, sizeof(title), uiText(ctx::SendDemoTitle), hldata::netDemoTitle(sendDemo_));
#else
            std::snprintf(title, sizeof(title), uiText(host::SendDemoTitle),
                          uiText(set ? ui::txt::demos::Both : sendDemo_ == hldata::kDemoUplink ? host::SendUplink : host::SendHazard));
#endif
            std::snprintf(description, sizeof(description), "%s", uiText(host::SendDemoAbout));
        }
        else
        {
#if HLDS_WITH(OPFOR)
            std::snprintf(title, sizeof(title), "%s", uiText(ctx::SendTitle));
#elif HLDS_WITH(DECAY)
            std::snprintf(title, sizeof(title), "%s", uiText(mis::SendTitle));
#else
            std::snprintf(title, sizeof(title), "%s", uiText(host::SendTitle));
#endif
#if HLDS_WITH(DECAY)
            std::snprintf(description, sizeof(description), "%s", uiText(mis::SendAbout));
#else
            std::snprintf(description, sizeof(description), "%s",
                          uiText(settings.hostMode == kModeTeamplay ? host::SendTeamplay : host::SendDeathmatch));
#endif
#if HLDS_WITH(OPFOR)
            if (hostCtf())
                std::snprintf(description, sizeof(description), "%s", uiText(ctx::Send));
#endif
        }
        std::string why;
#if HLDS_WITH(DECAY)
        const int most = hldata::kCoopPlayers;
#else
        const int most = sendDemo_ != 0 ? kNetPlayers : settings.maxPlayers;
#endif
        if (!dlsend::begin(title, description, most, why))
        {
            std::snprintf(sendWhy_, sizeof(sendWhy_), "%s", why.c_str());
            if (sendDemo_ != 0)
            {
                sendEnd();
                return;
            }
            hudDraw.showMenu();
            netGame.host();
            draw();
            return;
        }
        netShown_ = 0;
        openSheet(Page::NetSend);
#endif
    }

    HL_OVL_GATED void Menu::sendEnd()
    {
        HL_MENU_FRONT();
        sendEndBody();
    }

    HL_OVL_CODE(front) void Menu::sendEndBody()
    {
#ifndef HLDS_CHILD
        const bool sent = dlsend::state() == dlsend::State::Done;
        dlsend::end();
        hudDraw.showMenu();
        if (sendDemo_ != 0 && !sent && !sendAgain_)
        {
            // (SEND DEMO, given up before anyone had the program.)
            if (isDSiMode())
                dlhost::end();
            sendDemo_ = 0;
            page_ = Page::Multiplayer;
            draw();
            if (sendWhy_[0] != 0)
                showReason(sendWhy_);
            return;
        }
        if (sendDemo_ != 0)
        {
            const int demo = sendDemo_;
            sendDemo_ = 0;
            const bool up = netGame.demoHost(demo);
            page_ = up ? Page::NetServe : Page::Multiplayer;
            servedSum_ = 0;
            draw();
            if (!up)
                showReason(uiText(host::NoWirelessAgain));
            else if (sendWhy_[0] != 0)
                showReason(sendWhy_);
            return;
        }
        if (!netGame.host())
            ui::putText(sendWhy_, sizeof(sendWhy_), host::NoWirelessAgain);
        // (Who comes next is what the host will want to see.)
        hostChapter_ = kHostPlayers;
        openSheet(Page::NetHost);
#endif
    }

    Menu::Action Menu::sheetBack()
    {
        // (STARTING: given up, everyone back to the lobby.)
        if (onPage(Page::NetStarting))
        {
            sound.ui(kUiSoundPress);
            netGame.cancelStart();
            hostChapter_ = kHostPlayers;
            openSheet(Page::NetHost);
            return Action::None;
        }
        // (SEND THE GAME: given up, and the host's game again.)
        if (onPage(Page::NetSend))
        {
            sound.ui(kUiSoundPress);
            sendEnd();
            return Action::None;
        }
        // (The host, with others in its game: they are let go too, so asked.)
        if (onPage(Page::NetHost) && playersHere() > 1 && sheetAsking_ == 0)
        {
            sound.ui(kUiSoundPress);
            sheetAsk(kAskLeave, "LEAVE THE GAME?");
            return Action::None;
        }
        return sheetLeave();
    }

    Menu::Action Menu::sheetFrame()
    {
        const SheetGeometry g = sheetGeometry();
        const std::uint32_t held = keysHeld();
        const std::uint32_t pressed = held & ~sheetHeld_;
        sheetHeld_ = held;

        // A button being asked for (BUTTONS): the next one pressed, START
        // to leave it as it was.
        if (capturing_ >= 0)
        {
            const std::uint32_t fresh = (held & 0xFFFu) & ~captureHeld_;
            captureHeld_ = held & 0xFFFu;
            if (fresh & KEY_START)
            {
                capturing_ = -1;
                drawSheetList();
                drawSheetDetail();
            }
            else if (fresh & kAssignable)
            {
                std::uint32_t button = 1;
                while (!(fresh & kAssignable & button))
                    button <<= 1;
                settings.makeCustom();
                assignKey(settings.keys, rowAction(capturing_), button, HLDS_WITH(DECAY));
                capturing_ = -1;
                sound.ui(kUiSoundTick);
                drawSheetList();
                drawSheetDetail();
            }
            sheetTouching_ = (held & KEY_TOUCH) != 0;
            return Action::None;
        }

        // The buttons: L and R another chapter (left and right too, where
        // they change nothing else); up and down the row read out; A to do
        // it; B back (or NO).
        if (sheetDrag_ == 0 && sheetSlide_ == 0 && sheetSlideTo_ == 0 && !sheetTouching_)
        {
            const bool setting = optionSheet() && sheetSelected_ >= 0;
            if (sheetAsking_ != 0)
            {
                if (pressed & KEY_A)
                    return sheetYes();
                if (pressed & KEY_B)
                {
                    sheetUnask();
                    drawSheetBar();
                }
            }
            else if (pressed & KEY_R)
                sheetTurn(1);
            else if (pressed & KEY_L)
                sheetTurn(-1);
            else if (pressed & (KEY_RIGHT | KEY_LEFT))
            {
                const int step = (pressed & KEY_RIGHT) ? 1 : -1;
                if (!(setting && sheetAdjust(sheetSelected_, step)))
                    sheetTurn(step);
            }
            else if (pressed & (KEY_UP | KEY_DOWN))
            {
                const int last = sheetCount(sheetChapter()) - 1;
                if (last >= 0)
                {
                    int row = sheetSelected_ < 0 ? 0 : sheetSelected_ + ((pressed & KEY_DOWN) ? 1 : -1);
                    row = row < 0 ? 0 : (row > last ? last : row);
                    sound.ui(kUiSoundTick);
                    sheetSelect(row);
                }
            }
            else if (pressed & KEY_A)
            {
                if (sheetSelected_ >= 0)
                    return sheetAct(sheetSelected_);
            }
            else if (pressed & KEY_B)
            {
                return sheetBack();
            }
        }

        // A slide let go of (or asked for) finishes by itself: quickly,
        // then slowing; past the edge, the next chapter is the one shown.
        if (sheetDrag_ != 2 && sheetSlide_ != sheetSlideTo_)
        {
            const int left = sheetSlideTo_ - sheetSlide_;
            int step = left / 3;
            if (step > -8 && step < 8)
                step = left > 0 ? (left < 8 ? left : 8) : (left > -8 ? left : -8);
            sheetSlide_ += step;
            if (sheetSlide_ == sheetSlideTo_ && sheetSlideTo_ != 0)
            {
                const int chapters = sheetChapters();
                int &chapter = sheetChapter();
                chapter = (chapter + (sheetSlideTo_ < 0 ? 1 : chapters - 1)) % chapters;
                sheetSlide_ = sheetSlideTo_ = 0;
                sheetScroll_ = 0;
                sheetSelected_ = -1;
                drawSheetHeader();
                drawSheetDetail();
            }
            drawSheetList();
        }

        // The stylus.
        const bool down = (held & KEY_TOUCH) != 0;
        if (down)
        {
            touchPosition touch;
            touchRead(&touch);
            sheetX_ = touch.px;
            sheetY_ = touch.py;
            Input::notePressure(touch.z1, touch.z2);
        }
        if (down && !sheetTouching_)
        {
            // (While a slide is going on, a touch only waits for it.)
            sheetPressed_ = sheetSlide_ == sheetSlideTo_ ? sheetHit(sheetX_, sheetY_) : kSheetNothing;
            sheetDownX_ = sheetX_;
            sheetDownY_ = sheetY_;
            sheetScrollAt_ = sheetScroll_;
            sheetDrag_ = 0;
            if (sheetPressed_ == kSheetLeft || sheetPressed_ == kSheetRight)
                drawSheetHeader();
            else if (sheetPressed_ <= kSheetBar || sheetPressed_ == kSheetYes || sheetPressed_ == kSheetNo)
                drawSheetBar();
            else if (sheetPressed_ >= 0)
            {
                // A slider touched on its track: it follows the stylus.
                int count = 0;
                const Row *rows = optionSheet() ? sheetRows(static_cast<int>(page_), sheetChapter(), count) : nullptr;
                if (rows != nullptr && sheetPressed_ < count && rows[sheetPressed_].kind == Kind::Slider &&
                    sheetX_ >= 2 + kSheetTrackLeft - 6)
                {
                    sheetDrag_ = 3;
                    if (sheetSelected_ != sheetPressed_)
                    {
                        sheetSelected_ = sheetPressed_;
                        drawSheetDetail();
                    }
                    // (The stylus down on it: heard at once, as a press,
                    // if it moved it. Slid from there, only where it rests:
                    // sliderSettle_.)
                    if (sheetSlider(sheetPressed_, sheetX_))
                        sound.ui(kUiSoundTick);
                    else
                        drawSheetList();
                    sliderSettle_.start(sheetSliderLevel(sheetPressed_), Global::vblanks());
                }
                else
                {
                    drawSheetList();
                }
            }
        }
        else if (down && sheetTouching_)
        {
            const int dx = sheetX_ - sheetDownX_, dy = sheetY_ - sheetDownY_;
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if (sheetDrag_ == 3)
            {
                sheetSlider(sheetPressed_, sheetX_);
                if (sliderSettle_.step(sheetSliderLevel(sheetPressed_), Global::vblanks()))
                    sound.ui(kUiSoundTick);
            }
            else
            {
                if (sheetDrag_ == 0 && (sheetPressed_ >= 0 || sheetPressed_ == kSheetList) &&
                    (ax > kSheetSlop || ay > kSheetSlop))
                {
                    // Moved: no longer a touch of a row, but the list moving
                    // (across only where there is another chapter).
                    sheetDrag_ = ax > ay && sheetChapters() > 1 ? 2 : 1;
                    drawSheetList();
                }
                if (sheetDrag_ == 1)
                {
                    const int over = sheetCount(sheetChapter()) * g.row - g.listHeight;
                    const int most = over > 0 ? over : 0;
                    int scroll = sheetScrollAt_ - dy;
                    scroll = scroll < 0 ? 0 : (scroll > most ? most : scroll);
                    if (scroll != sheetScroll_)
                    {
                        sheetScroll_ = scroll;
                        drawSheetList();
                    }
                }
                else if (sheetDrag_ == 2)
                {
                    const int slide = dx < -256 ? -256 : (dx > 256 ? 256 : dx);
                    if (slide != sheetSlide_)
                    {
                        sheetSlide_ = slide;
                        drawSheetList();
                    }
                }
            }
        }
        else if (!down && sheetTouching_)
        {
            const int was = sheetPressed_;
            const int drag = sheetDrag_;
            // (A slider let go where it had not come to rest: heard there.)
            if (drag == 3 && sliderSettle_.lift())
                sound.ui(kUiSoundTick);
            sheetPressed_ = kSheetNothing;
            sheetDrag_ = 0;
            const bool same = drag == 0 && was != kSheetNothing && was != kSheetList && sheetHit(sheetX_, sheetY_) == was;
            Action action = Action::None;
            if (drag == 2)
            {
                // Slid far enough (a fifth of the way, a flick): the rest of
                // the way; else back.
                sheetSlideTo_ = sheetSlide_ < -kSheetSwipe ? -256 : (sheetSlide_ > kSheetSwipe ? 256 : 0);
                if (sheetSlideTo_ != 0)
                    sound.ui(kUiSoundTick);
            }
            else if (drag == 3)
            {
                drawSheetList();
            }
            else if (same && was == kSheetLeft)
            {
                sheetTurn(-1);
                drawSheetHeader();
            }
            else if (same && was == kSheetRight)
            {
                sheetTurn(1);
                drawSheetHeader();
            }
            else if (same && was == kSheetYes)
            {
                sound.ui(kUiSoundPress);
                action = sheetYes();
            }
            else if (same && was == kSheetNo)
            {
                sound.ui(kUiSoundPress);
                sheetUnask();
                drawSheetBar();
            }
            else if (same && was <= kSheetBar)
            {
                sound.ui(kUiSoundPress);
                if (kSheetBar - was == sheetButtons() - 1)
                {
                    sheetTouching_ = false;
                    return sheetBack();
                }
                action = sheetBarPress(kSheetBar - was);
                drawSheetBar();
            }
            else if (same && was >= 0)
            {
                // A row: read out; touched again (a setting: at once), done.
                sound.ui(kUiSoundPress);
                const bool again = was == sheetSelected_;
                if (sheetAsking_ != 0)
                {
                    sheetUnask();
                    drawSheetBar();
                }
                if (optionSheet())
                {
                    if (!again)
                        sheetSelect(was);
                    // (A name is typed only when touched again: once, it is
                    // read out.)
                    int shown = 0;
                    const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), shown);
                    if (rows[was].id == kSeat)
                    {
                        if (again)
                            askKick(was);
                    }
                    else if (rows[was].id != kProfName)
                        sheetAdjust(was, 1);
                    else if (again)
                    {
#ifndef HLDS_CHILD
                        typeName();
#endif
                        return Action::None;
                    }
                }
                else if (again && onPage(Page::Saves))
                    action = sheetAct(was);
                else
                    sheetSelect(was);
            }
            else
            {
                // (Let go somewhere else: nothing, and nothing pressed.)
                if (was == kSheetLeft || was == kSheetRight)
                    drawSheetHeader();
                else if (was <= kSheetBar || was == kSheetYes || was == kSheetNo)
                    drawSheetBar();
                else
                    drawSheetList();
            }
            sheetTouching_ = down;
            return action;
        }
        sheetTouching_ = down;
        return Action::None;
    }

    void Menu::drawRow(int row, bool down)
    {
        Canvas &canvas = touchCanvas.canvas();
        const bool main = big();
        int count = 0;
        const Row &item = rowsOf(static_cast<int>(page_), count)[row];
        if (onPage(Page::Multiplayer))
        {
            // A tile: its picture, its word under it.
            const TileBox box = multiTile(row);
            // (The smaller letters for a word too wide for its tile.)
            const FontView &medium = touchCanvas.font(kFontMedium);
            const FontView &font = textWidth(medium, item.label.text()) <= box.w - 4 ? medium : touchCanvas.font(kFontSmall);
            const bool dead = whyDead(item.id) != nullptr;
            canvas.button(box.x, box.y, box.w, box.h, down && !dead);
            if (row < kTiles)
                drawTileIcon(canvas, box.x + (box.w - 24) / 2, box.y + 4, row, !dead);
            drawTextCentred(canvas, font, box.x + box.w / 2,
                            row < kTiles ? box.y + box.h - font.height() - 4 : box.y + (box.h - font.height()) / 2,
                            item.label.text(), inkFor(font, dead ? kUiGrey : (down ? kUiWhite : kUiOrange)));
            return;
        }
        if (onPage(Page::Hand))
        {
            const TileBox box = handTile(row);
            const FontView &font = touchCanvas.font(kFontMedium);
            canvas.button(box.x, box.y, box.w, box.h, down);
            drawTextCentred(canvas, font, box.x + box.w / 2, box.y + (box.h - font.height()) / 2, item.label.text(),
                            inkFor(font, down ? kUiWhite : kUiOrange));
            return;
        }
        if (onPage(Page::NetJoin) && item.id == kNetFound && row < foundCount)
        {
            // A room's card: the host, its match, how many, its signal.
            const NetGame::Found &found = foundList[row];
            const FontView &small = touchCanvas.font(kFontSmall);
            const int y = kOptionLayout.top + row * kOptionLayout.pitch;
            const bool dead = foundDead(row) != nullptr;
            canvas.button(kOptionLayout.x, y, kOptionLayout.width, kOptionLayout.height, down && !dead);
            char text[64];
#if HLDS_WITH(DECAY)
            const int mission = found.map != nullptr ? decay::missionOf(found.map) : -1;
            std::snprintf(text, sizeof(text), "%s  %s%s  %d/%d", found.name, found.room.door ? "in play  " : "",
                          mission >= 0 ? decay::kMissionNames[mission] : "",
#else
            std::snprintf(text, sizeof(text), "%s  %s  %s  %d/%d", found.name,
                          found.room.version == 0 ? ""
                          : found.room.door       ? "in play"
                          : found.room.mode >= kNetModeDemoBase
                              ? (found.room.mode == kNetModeDemoBase       ? "demo: Hazard Course"
                                 : found.room.mode == kNetModeDemoBase + 1 ? "demo: Uplink"
                                                                           : "demo: Boot Camp")
#if HLDS_WITH(OPFOR)
                              : found.map != nullptr && netMapCtf(found.map) ? "capture the flag"
#endif
                              : (found.room.mode == kNetModeTeamplay ? "teamplay" : "deathmatch"),
                          found.map != nullptr ? found.map
#ifndef HLDS_CHILD
                                              : (found.room.mapHash != 0 ? "(not on this card)" : ""),
#else
                                              : "",
#endif
#endif

                          found.players, found.room.version != 0 ? found.room.most : found.most);
            const int textY = y + (kOptionLayout.height - small.height()) / 2;
            drawFitted(canvas, small, kOptionLayout.x + 6, textY, text,
                       inkFor(small, dead ? kUiGrey : (down ? kUiWhite : kUiOrange)), kOptionLayout.width - 30);
            drawBars(canvas, kOptionLayout.x + kOptionLayout.width - 18, y + (kOptionLayout.height - 10) / 2, found.bars);
            return;
        }
        const Layout &at = !main ? kOptionLayout : !closeRows() ? kMainLayout : rowCount() > 9 ? kFullLayout : kPauseLayout;
        const int y = at.top + row * at.pitch;
        const FontView &font = touchCanvas.font(main ? kFontMedium : kFontSmall);
        const int textY = y + (at.height - font.height()) / 2;
        // (A DS has no DSP to switch: the row is there, and says so. A save
        // that cannot be loaded, or is not the player's to write, likewise;
        // and CONTINUE with nothing to continue.)
        const bool dead = whyDead(item.id) != nullptr;
        char text[48];
        switch (item.id)
        {
        case kNewSkill:
        {
            static const char *const kNames[] = {"easy", "medium", "difficult"};
            std::snprintf(text, sizeof(text), "%s: %s", item.label.text(), kNames[(skill_ - 1) % 3]);
            break;
        }
#ifndef HLDS_CHILD
        case kMic:
            std::snprintf(text, sizeof(text), "%s: %s", item.label.text(), voice::muted() ? "OFF" : "ON");
            break;
        case kPlayOnline:
            std::snprintf(text, sizeof(text), othersOnline > 0 ? uiText(ui::txt::menu::PlayOnlineMany) : item.label.text(),
                          othersOnline);
            break;
#endif
        default:
            std::snprintf(text, sizeof(text), "%s", item.label.text());
            break;
        }
        canvas.button(at.x, y, at.width, at.height, down && !dead);
        drawTextCentred(canvas, font, at.x + at.width / 2, textY, text,
                        inkFor(font, dead ? kUiGrey : (down ? kUiWhite : kUiOrange)));
    }

    int Menu::rowAt(int x, int y) const
    {
        if (onPage(Page::Hand))
        {
            for (int row = 0; row < 2; ++row)
            {
                const TileBox box = handTile(row);
                if (x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h)
                    return row;
            }
            return -1;
        }
        if (onPage(Page::Multiplayer))
        {
            for (int row = 0; row < rowCount(); ++row)
            {
                const TileBox box = multiTile(row);
                if (x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h)
                    return row;
            }
            return -1;
        }
        const Layout &at = !big() ? kOptionLayout : !closeRows() ? kMainLayout : rowCount() > 9 ? kFullLayout : kPauseLayout;
        if (x < at.x || x >= at.x + at.width || y < at.top)
            return -1;
        const int row = (y - at.top) / at.pitch;
        return row < rowCount() && (y - at.top) % at.pitch < at.height ? row : -1;
    }

    const char *Menu::whyDead(int id) const
    {
#ifndef HLDS_CHILD
        // (Online once, this time the game runs: the Wi-Fi is the Internet's
        // until it is started again -- NetRelay.hpp, holdsWifi.)
        // (... and with SEARCH FOR PLAYERS on, it is as soon as it starts.)
        const TextRef kLocalBlocked = settings.seekPlayers && isDSiMode() ? host::LocalSearch : host::LocalBlocked;
#endif
#ifndef HLDS_CHILD
        // (A DS that has gone online: the online library and its IP stack
        // hold the heap a campaign map needs, until the game is started
        // again -- OnlineDll.hpp, campaignBlocked.)
        if ((id == kNewGame || id == kContinue || id == kLoadGame) && online::campaignBlocked())
            return uiText(host::CampaignBlocked);
#endif
        switch (id)
        {
        case kContinue:
            return saves_ == nullptr || saveMostRecent(*saves_) < 0 ? uiText(front::NoSave) : nullptr;
        case kCommand:
            if (childConsole)
                return uiText(mtx::CommandChild);
            return title_ ? uiText(mtx::CommandTitle) : nullptr;
#if HLDS_WITH(DECAY)
        case kNewGame: // (a mission as well, of the same maps)
#endif
        case kMultiplayer:
            return netGame.maps().empty() ? uiText(
#if HLDS_WITH(DECAY)
                                                mis::NoMission
#else
                                                front::NoMpMap
#endif
                                                )
                                          : nullptr;
        case kPlayGame:
            return gameThere_[0] ? nullptr : uiText(mtx::NoGame);
        case kGameTraining:
            return gameThere_[1] ? nullptr : uiText(mtx::NoHazard);
        case kGameUplink:
            return gameThere_[2] ? nullptr : uiText(mtx::NoUplink);
        case kSendDemo:
#ifndef HLDS_CHILD
            if (netGame.localBlocked())
                return uiText(kLocalBlocked);
#endif
            return demoThere_[0] || demoThere_[1] ? nullptr : uiText(front::NoDemoMaps);
#if HLDS_WATCHES
        case kPlayAgain:
            return netGame.placeLeft() ? nullptr : "All the places to play are taken.";
#endif
#ifndef HLDS_CHILD
        case kNetOnline:
            return netGame.onlineUnavailable();
        case kWifiApDsi:
        case kWifiConsoleDsi:
            return uiText(wtx::DsiOnly);
        case kNetHost:
        case kNetJoin:
            return netGame.localBlocked() ? uiText(kLocalBlocked) : nullptr;
#endif
#ifndef HLDS_CHILD
        case kDemoSend:
            return dlsend::available() ? nullptr : uiText(host::NoGameToSend);
#endif
        case kDemoHazard:
#if HLDS_WITH(OPFOR)
            return demoThere_[0] ? nullptr : uiText(ctx::NoBootCampMaps);
#else
            return demoThere_[0] ? nullptr : uiText(front::NoHazardMaps);
#endif
        case kDemoUplink:
            return demoThere_[1] ? nullptr : uiText(front::NoUplinkMaps);
        default:
            return nullptr;
        }
    }

    HL_OVL_GATED const char *Menu::foundDead(int row) const
    {
        HL_MENU_FRONT();
        return foundDeadBody(row);
    }

    HL_OVL_CODE(front) const char *Menu::foundDeadBody(int row) const
    {
        if (row < 0 || row >= foundCount)
            return nullptr;
        const NetGame::Found &found = foundList[row];
        if (found.room.version != 0 && found.room.version != kNetVersion)
            return uiText(front::OtherVersion);
        const int most = found.room.version != 0 ? found.room.room() : found.most;
        if (found.players >= most)
            return uiText(front::Full);
#ifdef HLDS_CHILD
        if (found.room.version != 0 && found.room.mode >= kNetModeDemoBase && !global.twlChild)
            return netDemoRefusal(false);
#else
        // (The demo is for consoles with no data: this one has the game.)
        if (found.room.version != 0 && found.room.mode >= kNetModeDemoBase)
            return global.isDSi ? uiText(host::DemoHasGame) : netDemoRefusal(false);
#endif
#ifdef HLDS_CHILD
        if (found.room.version == 0 || !found.room.guests)
            return uiText(front::OnlyWithGame);
#endif
        return nullptr;
    }

    void Menu::showReason(const char *why)
    {
        Canvas &canvas = touchCanvas.canvas();
        const FontView &small = touchCanvas.font(kFontSmall);
#ifndef HLDS_CHILD
        // (HOST's, longer than a line: where its rows say what they are for.)
        if (onPage(Page::NetHost) && textWidth(small, why) > 252)
        {
            const SheetGeometry g = sheetGeometry();
            canvas.fill(3, g.detailTop + 1, 250, g.detailHeight - 2, kUiBack);
            drawWrapped(canvas, small, 7, g.detailTop + 2, g.line, 0, 3, why, inkFor(small, kUiWhite), 244);
            return;
        }
#endif
        canvas.fill(0, 168, 256, small.height() + 4, kUiBack);
        drawTextCentred(canvas, small, 128, 170, why, inkFor(small, kUiGrey));
    }

    Menu::Action Menu::fire(int row)
    {
        int count = 0;
        const Row &item = rowsOf(static_cast<int>(page_), count)[row];
        // (A row greyed out does nothing but say why.)
        if (const char *why = whyDead(item.id))
        {
            sound.ui(kUiSoundTick);
            showReason(why);
            return Action::None;
        }
        sound.ui(kUiSoundPress);
        switch (item.id)
        {
        case kResume:  return Action::Resume;
#if HLDS_WITH(NET)
#ifndef HLDS_CHILD
        case kSpray:
            // (Where the player is looking, as SPRAY on the touch screen; and
            // back to the match.)
            netGame.spray();
            return Action::Resume;
#endif
#if HLDS_WATCHES
        case kSpectate:
        case kPlayAgain:
            netGame.watch(item.id == kSpectate);
            return Action::Resume;
#endif
#ifndef HLDS_CHILD
        case kMic:
            // (The player's own microphone, on or off; the page stays.)
            voice::setMuted(!voice::muted());
            drawRow(row, false);
            return Action::None;
#endif
        case kDemoContinue: return Action::DemoContinue;
        case kDemoRestart:
        case kDemoNew:      return Action::DemoRestart;
#ifdef HLDS_CHILD
        case kDemoSlot1:
        case kDemoSlot2:
        case kDemoSlot3:
            return demoSlotFire(item.id - kDemoSlot1);
#endif
        case kHandLeft:
        case kHandRight:
            settings.leftHanded = item.id == kHandLeft;
            if (netGame.on())
                openLobby();
            else
                openJoin();
            return Action::None;
        case kEndMatch:
            asker_ = page_;
            ask(Action::EndMatch, HLDS_WITH(DECAY) ? "END THE MISSION?" : "END THE MATCH?");
            break;
#endif
        case kSave:    return Action::Save;
        case kCommand: return Action::Command;
        case kQuit:    return Action::Quit;
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
        case kOtherVersion: return Action::OtherVersion;
#endif
        case kNewGame:
            // (From the title there is nothing to lose: straight to which
            // game. No save is touched either way: a new game only begins.)
            asker_ = page_;
            if (title_)
            {
#if HLDS_WITH(DECAY)
                if (netGame.maps().empty())
                    break;
                if (previewsWanted(true))
                    return Action::TakePreviews;
                openHost(true);
                break;
#endif
                openNewGame();
                break;
            }
            ask(Action::NewGame, "NEW GAME?");
            break;
        case kPlayGame:
        case kGameTraining:
        case kGameUplink:
        {
            const int which = item.id - kPlayGame;
            if (!gameThere_[which])
            {
                drawRow(row, false);
                break;
            }
            const char *const kMaps[3] = {"", gameTrain(), gameUplink()};
            map_ = kMaps[which];
            // (The Training Room is the same at any difficulty.)
            if (item.id == kGameTraining)
                skill_ = hldata::kSkillMedium;
            return Action::NewGame;
        }
#if HLDS_WITH(HUNGER)
        case kEpisode1:
        case kEpisode2:
        case kEpisode3:
            // (Where NEW GAME starts: the episode's first map. The episodes
            // are one chain of maps, so the game goes on through those after.)
            map_ = hldata::gameEpisodes(activeGame).startMap[item.id - kEpisode1];
            return Action::NewGame;
#endif
        case kNewSkill:
            skill_ = skill_ % hldata::kSkillHard + 1;
            drawRow(row, false);
            break;
        case kContinue:
            if (saves_ != nullptr && saveMostRecent(*saves_) >= 0)
            {
                slot_ = saveMostRecent(*saves_);
                return Action::Continue;
            }
            break;
        case kSaveGame:
        case kLoadGame:
#ifdef HLDS_CHILD
            // (A demo's: the slots its host keeps.)
            openDemoSlots(item.id == kSaveGame);
            break;
#endif
            saving_ = item.id == kSaveGame;
            asker_ = page_;
            openSheet(Page::Saves);
            break;
        case kYes:
        {
            const Action action = asked_;
            asked_ = Action::None;
            // (A new game: yes, and then which.)
            if (action == Action::NewGame)
            {
                openNewGame();
                break;
            }
#ifndef HLDS_CHILD
            if (action == Action::StopDemo)
            {
                netGame.leave();
                outOfGame();
                break;
            }
            if (action == Action::LetIn)
            {
                netGame.answerKnock(admitTicket_, true);
                page_ = asker_;
                draw();
                break;
            }
            if (action == Action::SendDemo)
            {
                netGame.sayBackSoon();
                sendBegin(isDSiMode() && dlhost::on());
                break;
            }
#endif
            return action;
        }
        case kNo:
#ifndef HLDS_CHILD
            if (asked_ == Action::LetIn)
                netGame.answerKnock(admitTicket_, false);
#endif
            page_ = asker_;
            asked_ = Action::None;
            draw();
            break;
        case kOptions:
            sheetFrom_ = onPage(Page::Multiplayer) ? page_ : Page::Main;
            openSheet(Page::Settings);
            break;
        case kAchievementsOpen:
#if HLDS_WITH(ACHIEVEMENTS)
            openSheet(Page::Achievements);
#endif
            break;
        case kBack:
#ifndef HLDS_CHILD
            if (wifiPage())
            {
                wifiBack();
                break;
            }
#endif
            // (SEND DEMO's and ONLINE's: where they came from.)
            if (onPage(Page::NetDemo) || onPage(Page::NetOnline))
            {
                page_ = Page::Multiplayer;
                draw();
                break;
            }
            // Out of a lobby: out of the game, and the radio silent.
            if (onPage(Page::NetHost) || onPage(Page::NetJoin) || onPage(Page::NetLobby))
            {
                netGame.backSoonDone();
                netGame.leave();
                outOfGame();
                break;
            }
#ifdef HLDS_CHILD
            // (A demo's slots: back to where they were asked for.)
            if (onPage(Page::DemoSlots))
            {
                page_ = asker_;
                draw();
                break;
            }
#endif
            // (From which game, back to where it was asked for.)
            page_ = title_ ? Page::Title : (netGame.playing() || netGame.demo() != 0 ? Page::NetPause : Page::Main);
            draw();
            break;
#if HLDS_WITH(NET)
        case kMultiplayer:
            if (!netGame.maps().empty())
            {
                page_ = Page::Multiplayer;
                draw();
            }
            break;
#ifndef HLDS_CHILD
        case kNetHostOnline:
#endif
        case kNetHost:
        {
#ifndef HLDS_CHILD
            netGame.setOnline(item.id == kNetHostOnline);
#endif
            if (previewsWanted(false))
                return Action::TakePreviews;
            openHost();
            break;
        }
#ifndef HLDS_CHILD
        case kSendDemo:
            // (A DSi: both demos, whole, for the other consoles' SD cards.)
            if (isDSiMode() && dlsend::available())
            {
                netGame.setOnline(false);
                sendBegin(true);
                break;
            }
            page_ = Page::NetDemo;
            draw();
            break;
        case kDemoUplink:
        case kDemoHazard:
            netGame.setOnline(false);
            if (netGame.demoHost(item.id == kDemoUplink ? hldata::kDemoUplink : kTrainingDemo))
            {
                page_ = Page::NetServe;
                draw();
            }
            else
            {
                page_ = Page::Multiplayer;
                draw();
                showReason(uiText(host::NoWirelessDemo));
            }
            break;
        case kDemoSend:
            if (playersHere() <= 1)
            {
                sendBegin(isDSiMode() && dlhost::on());
                break;
            }
            asker_ = page_;
            ask(Action::SendDemo, "ALL OUT FOR A MOMENT: SEND?");
            break;
        case kStopDemo:
            asker_ = page_;
            ask(Action::StopDemo, "STOP THE DEMO?");
            break;
#endif
        case kNetJoin:
#ifndef HLDS_CHILD
        case kNetJoinOnline:
            netGame.setOnline(item.id == kNetJoinOnline);
            if (netGame.online() && !netGame.onlineReady())
            {
                openConnecting(2);
                break;
            }
#endif
            joinWhy[0] = 0;
            if (netGame.scan())
                showFound();
#ifndef HLDS_CHILD
            else if (netGame.online())
            {
                page_ = Page::NetOnline;
                draw();
                showReason(netGame.onlineWhy());
            }
#endif
            break;
#ifndef HLDS_CHILD
        case kNetOnline:
            page_ = Page::NetOnline;
            draw();
            break;
        case kNetCancelConnect:
            netGame.connectCancel();
            page_ = Page::NetOnline;
            draw();
            break;
        case kNetWifi:
        case kNetServer:
        case kWifiSearch:
        case kServerHost:
        case kServerPort:
        case kWifiSlotRow:
        case kWifiNetwork:
        case kWifiKind:
        case kWifiKey:
        case kWifiAddress:
        case kWifiMask:
        case kWifiGateway:
        case kWifiDns1:
        case kWifiCopy:
        case kWifiAp:
        case kWifiTypeName:
        case kWifiConsoleSlot:
            return wifiFire(item.id, row);
        case kPlayOnline:
            return Action::PlayOnline;
        case kChat:
            chatWanted_ = true;
            break;
#endif
        case kProfile:
#if HLDS_WITH(DECAY)
#ifndef HLDS_CHILD
            typeName();
            touching_ = (keysHeld() & KEY_TOUCH) != 0;
            draw();
#endif
#else
            sheetFrom_ = Page::Multiplayer;
            openSheet(Page::Profile);
#endif
            break;
        case kNetFound:
            if (const char *why = foundDead(row))
            {
                sound.ui(kUiSoundDeny);
                showReason(why);
                break;
            }
            if (row < foundCount && netGame.join(foundList[row].index))
                draw();
            break;
#endif
        case kLeave:
            // (Out of a game alone, to the title: asked first, as NEW GAME
            // is -- what is not saved is lost.)
            if (!netGame.playing() && !title_ && onPage(Page::Main))
            {
                asker_ = page_;
                ask(Action::Leave, "QUIT TO MENU?");
                break;
            }
            return Action::Leave;
        default:
            break;
        }
        return Action::None;
    }

    Menu::Action Menu::frame()
    {
#if HLDS_WITH(NET)
        // (Nothing has come of it: the lobby after all.)
        if (nextHeld_ && (!netGame.on() || Global::vblanks() - nextHeldAt_ > 10 * 60))
        {
            nextHeld_ = false;
            netGame.match().nextName[0] = 0;
            if (netGame.on())
                openLobby();
            return Action::None;
        }
#endif
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
        // CHAT: its keyboard, and nothing else of the menu's (asked for last
        // frame, from a page that has now done with its touch).
        if (chatWanted_)
        {
            chatWanted_ = false;
            if (netGame.on())
                openChat();
            return Action::None;
        }
        if (onPage(Page::NetChat))
            return chatFrame();
        // ONLINE SETTINGS' networks heard, as more are.
        if (onPage(Page::NetWifiScan))
            wifiFrame();
        // (Diagnostic) online: the ARM7 watched. (A DSi's: its code is in the
        // DSi's memory.)
        if (netGame.online() && isDSiMode())
            arm7Watch();
        // The room's microphones opened or closed (the host's choice): the
        // lobby's bar has MIC, or has it no longer.
        if (micShown() != micWas_)
        {
            micWas_ = micShown();
            if (onPage(Page::NetHost) || onPage(Page::NetLobby))
                drawSheetBar();
        }
        // Something said in the lobby: heard, and shown for a while.
        if (netGame.chatStamp() != chatSeenStamp_)
            chatHeard();
        // Online: one asking to come in, and the host asked whether to let
        // them -- on its lobby's page, when nothing else is being asked.
        if (onPage(Page::NetHost) && sheetAsking_ == 0 && netGame.online())
            admitFrame();
        // Back in the lobby with the next map chosen: on to it, for everyone.
        if (onPage(Page::NetHost))
        {
            std::string next;
            if (netGame.nextNone())
                showReason(uiText(host::NoNextMap));
            if (netGame.nextDue(next))
            {
                bool fits = !netGame.guestMaps();
                for (const NetMapInfo &map : netGame.mapInfo())
                {
                    if (map.name == next)
                        fits = fits || netMapOffered(map, true, netGame.guestRoom());
                }
                if (!fits)
                {
                    netGame.dropNext();
                    netGame.match().nextName[0] = 0;
                    nextHeld_ = false;
                    openLobby();
                    showReason(uiText(host::NextDoesNotFit));
                }
                else
                {
                    nextHeld_ = false;
                    untintSeats();
                    netGame.startNext(next, settings.fragLimit, settings.minuteLimit);
                    netShown_ = 0;
                    if (!netGame.solo())
                        openSheet(Page::NetStarting);
                }
            }
        }
#endif
        if (nextHeld_)
            return Action::None;
#if HLDS_WITH(NET)
        // The map's card on the top screen: HOST's map, the host's in the
        // lobby, the touched room's while looking.
        {
            const std::vector<NetMapInfo> &maps = netGame.mapInfo();
            const NetMapInfo *card = nullptr;
            const char *elsewhere = nullptr;
            if ((onPage(Page::NetHost) || onPage(Page::NetStarting)) && hostIndex() >= 0)
                card = &maps[static_cast<std::size_t>(hostIndex())];
            else if (onPage(Page::NetLobby) || onPage(Page::NetJoin))
            {
                const char *name = onPage(Page::NetLobby) ? netGame.lobbyMap()
                                   : foundCount > 0       ? (foundList[active_ >= 0 && active_ < foundCount ? active_ : 0].map
                                                                 ? foundList[active_ >= 0 && active_ < foundCount ? active_ : 0].map
                                                                 : "")
                                                          : "";
                for (const NetMapInfo &map : maps)
                {
                    if (name[0] != 0 && map.name == name)
                        card = &map;
                }
#ifndef HLDS_CHILD
                if (card == nullptr && onPage(Page::NetJoin) && foundCount > 0 && foundList[0].room.mode < kNetModeDemoBase)
                    elsewhere = "?";
#endif
                // (The host's map, not on this card -- or no card: its name,
                // and the host's picture of it, if it sent one.)
                if (card == nullptr && onPage(Page::NetLobby) && name[0] != 0)
                    elsewhere = name;
            }
            // (What fits is what fits the consoles sent the game that are
            // here, as the host has it.)
            mapCard.setRoom(onPage(Page::NetHost) || onPage(Page::NetStarting) ? netGame.guestRoom() : 0);
            // The lobbies' top screen: no moving title; the map and how the
            // match is set up on the left, the player chosen on the right.
            // (Nor while a demo is served: each of its pictures is read off
            // the card in the frame, beside the demo's pieces.)
            const bool lobby = onPage(Page::NetHost) || onPage(Page::NetLobby) || onPage(Page::NetStarting);
            hudDraw.setMenuLogo(!lobby && !onPage(Page::NetJoin) && !onPage(Page::NetServe));
            const NetRules &rules = netGame.match().rules;
            // (At the door of a match, the host has not said them yet.)
            mapCard.setRules(lobby && !netGame.atDoor(), rules.mode * 31u + rules.flags * 131u + rules.most * 7u + rules.frags * 1009u +
                                        rules.minutes * 65537u);
            // PROFILE and OPTIONS from the lobby: its card and its model are
            // kept for coming back to, not made again.
            const bool away = (onPage(Page::Profile) || onPage(Page::Settings)) && sheetFrom_ == Page::NetLobby;
            // STARTING, while the host sends the map and every console loads
            // it: the top screen is left bare of the card and the model
            // (kept, for CANCEL to show them again at once).
            const bool hostStarting = onPage(Page::NetStarting) && netGame.isHost();
            mapCard.setHidden(away || hostStarting);
            if (!away && !hostStarting)
                mapCard.show(card, elsewhere);
            int seat = netGame.match().me;
            if (lobby && (onPage(Page::NetHost) ? hostChapter_ == kHostPlayers : true) && sheetSelected_ >= 0)
            {
                int count = 0;
                const Row *rows = sheetRows(static_cast<int>(page_), sheetChapter(), count);
                if (sheetSelected_ < count && rows[sheetSelected_].id == kSeat)
                {
                    const int chosen = seatPlayer(sheetSelected_ - seatsFrom(rows));
                    seat = chosen >= 0 ? chosen : seat;
                }
            }
            if (lobby && hostStarting)
                profileView.setHidden(true);
            else if (lobby)
            {
                profileView.setHidden(false);
                const NetProfile &profile = netGame.match().profiles[seat];
                const int top = profile.known ? profile.top : settings.topColour;
                const int bottom = profile.known ? profile.bottom : settings.bottomColour;
                profileView.setPlace(42);
                int who = profile.known ? profile.model : settings.playerModel;
#ifdef HLDS_CHILD
                // (Asked for: the suit, until it comes.)
                if (who > 0 && !netGame.personHere(who))
                {
                    netGame.wantPerson(who);
                    who = 0;
                }
#endif
                // (Another: tried, even if the last could not be shown.)
                if (who != lobbyCharacter)
                {
                    if (profileView.shown())
                        profileView.close();
                    lobbyModelTried = 0;
                }
                lobbyCharacter = who;
                if (!profileView.shown())
                {
                    if (lobbyModelTried != 1 && profileView.open(top, bottom, who))
                        lobbyModelColours = top | bottom << 8;
                    lobbyModelTried = profileView.shown() ? 0 : 1;
                }
                else if ((top | bottom << 8) != lobbyModelColours)
                {
                    profileView.setColours(top, bottom);
                    lobbyModelColours = top | bottom << 8;
                }
            }
            else if (lobbyWas)
            {
                profileView.setPlace(0);
                if (onPage(Page::Settings) && away)
                    profileView.setHidden(true);
                else if (!onPage(Page::Profile))
                    profileView.close();
            }
            lobbyWas = lobby;
#ifdef HLDS_CHILD
            // PROFILE, with the host there to ask: who they choose, to see it
            // (the suit until it comes).
            if (onPage(Page::Profile) && netGame.on())
            {
                int who = settings.playerModel;
                if (who > 0 && !netGame.personHere(who))
                {
                    netGame.wantPerson(who);
                    who = 0;
                }
                // (One that could not be shown is not tried every frame.)
                if (who != lobbyCharacter || (!profileView.shown() && lobbyModelTried != 1))
                {
                    lobbyCharacter = who;
                    profileView.open(settings.topColour, settings.bottomColour, who);
                    lobbyModelTried = profileView.shown() ? 0 : 1;
                }
            }
#endif
        }
#else
        // (No lobby's top screen: the title's moving picture.)
        hudDraw.setMenuLogo(true);
#endif
#ifndef HLDS_CHILD
        // SEND THE GAME: the sending goes on, and is shown as it does; once
        // the consoles have been started, the host's game again.
        if (onPage(Page::NetSend))
        {
            dlsend::frame();
            if (isDSiMode() && dlhost::on())
                dlhost::frame();
            if (dlsend::state() == dlsend::State::Done)
            {
                sendEnd();
                return Action::None;
            }
            unsigned sum = static_cast<unsigned>(dlsend::state()) * 7919u + dlsend::consoles() * 31u;
            for (const char *c = dlsend::rate(); *c != 0; ++c)
                sum = sum * 31u + static_cast<unsigned char>(*c);
            for (int n = 1; n < 16; ++n)
            {
                if ((dlsend::consoles() >> n) & 1)
                {
                    char status[16];
                    const char *name;
                    dlsend::describe(n, status, sizeof(status), name);
                    for (const char *c = status; *c != 0; ++c)
                        sum = sum * 31u + static_cast<unsigned char>(*c);
                    sum = sum * 31u + static_cast<unsigned char>(name[0]);
                }
            }
            if (sum != netShown_ && !sheetTouching_ && sheetSlide_ == 0 && sheetDrag_ == 0)
            {
                netShown_ = sum;
                if (sheetSelected_ >= sheetCount(0))
                    sheetSelected_ = -1;
                touchCanvas.pageOff();
                drawSheetList();
                drawSheetDetail();
                drawSheetBar();
                touchCanvas.pageOn();
            }
        }
#endif
        // STARTING: who has got how far, as it goes; out of the game, back.
        if (onPage(Page::NetStarting))
        {
            if (netGame.phase() == NetGame::Phase::Off)
            {
                outOfGame();
                return Action::None;
            }
            unsigned sum = netSignature();
            char radio[64];
            netGame.radioLine(radio, sizeof(radio));
            for (const char *c = radio; *c != 0; ++c)
                sum = sum * 31u + static_cast<unsigned char>(*c);
            for (int p = 0; p < kNetPlayers; ++p)
            {
                char status[24] = "";
                netGame.startStatus(p, status, sizeof(status));
                for (const char *c = status; *c != 0; ++c)
                    sum = sum * 31u + static_cast<unsigned char>(*c);
            }
            if (sum != netShown_ && !sheetTouching_ && sheetSlide_ == 0 && sheetDrag_ == 0)
            {
                netShown_ = sum;
                if (sheetSelected_ >= sheetCount(0))
                    sheetSelected_ = -1;
                touchCanvas.pageOff();
                drawSheetList();
                drawSheetDetail();
                touchCanvas.pageOn();
            }
        }
        // HOST and the lobby change without being touched: who comes, how
        // they stand. Out of the game (the host gone, the link lost): back.
        if (onPage(Page::NetHost) || onPage(Page::NetLobby))
        {
            if (netGame.phase() == NetGame::Phase::Off)
            {
                untintSeats();
                mapCard.hide();
                outOfGame();
                return Action::None;
            }
            if (netSignature() != netShown_ && !sheetTouching_ && sheetSlide_ == 0 && sheetDrag_ == 0)
            {
                netShown_ = netSignature();
                // (A console sent the game come, gone, or said what it has
                // room for: a map it cannot hold gives way to one it can.)
                if (onPage(Page::NetHost) && netGame.guestMaps() && !hostMapFits())
                {
                    const int kept = netMapKept(netGame.mapInfo(), hostIndex(), true, netGame.guestRoom());
                    if (kept >= 0)
                    {
                        setHostMap(kept);
                        netGame.hostChanged();
                        settings.save();
                        netShown_ = netSignature();
                    }
                }
                // (Someone has come: no longer alone, nothing to ask.)
                if (sheetAsking_ == kAskAlone && netGame.linked())
                    sheetAsking_ = 0;
                // (Fewer places than before: nothing past them read out.)
                if (sheetSelected_ >= sheetCount(sheetChapter()))
                    sheetSelected_ = -1;
                touchCanvas.pageOff();
                drawSheetList();
                drawSheetDetail();
                drawSheetBar();
                touchCanvas.pageOn();
            }
        }
        if (sheet())
            return sheetFrame();
#ifndef HLDS_CHILD
        // Going online: a step a frame, and what it is doing said. (Else on
        // to the touch below: CANCEL.)
        if (onPage(Page::NetConnecting) && connectFrame())
            return Action::None;
#endif
        // A game between consoles: the lobby changes without being touched.
        if (onPage(Page::NetJoin))
        {
            // Let in: the host's lobby. Not let in, or the host gone: out.
            if (netGame.phase() == NetGame::Phase::Lobby)
            {
                openSheet(Page::NetLobby);
                return Action::None;
            }
            else if (netGame.phase() == NetGame::Phase::Off)
            {
#ifdef HLDS_CHILD
                openJoin(); // (a game that would not have it: the reason, and the list)
#else
                outOfGame();
#endif
            }
            else if (netGame.phase() == NetGame::Phase::Scanning && ++netTick_ >= 45 && active_ < 0)
            {
                netTick_ = 0;
                showFound();
                // (The host that said it would be back, come back.)
                const char *back = netGame.backSoon();
                for (int i = 0; back[0] != 0 && i < foundCount; ++i)
                {
                    if (std::strcmp(foundList[i].name, back) == 0 && foundDead(i) == nullptr)
                    {
                        netGame.backSoonDone();
                        if (netGame.join(foundList[i].index))
                            draw();
                        break;
                    }
                }
            }
        }
        else if (onPage(Page::NetPause))
        {
            if (netGame.demo() == 0 && netSignature() != netShown_ && active_ < 0)
                draw();
#ifndef HLDS_CHILD
            // One at the door of the match: let in, or not.
            char name[kNetTextBytes];
            if (netGame.demo() == 0 && active_ < 0 && netGame.isHost() && netGame.knock(admitTicket_, name))
            {
                char line[40];
                std::snprintf(line, sizeof(line), "LET %s IN?", name);
                asker_ = page_;
                ask(Action::LetIn, line);
                return Action::None;
            }
#endif
        }
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
        else if (onPage(Page::Confirm) && asked_ == Action::LetIn && active_ < 0)
        {
            // (Gone, or answered by the half minute: nothing to say to it.)
            int ticket = 0;
            char name[kNetTextBytes];
            if (!netGame.knock(ticket, name) || ticket != admitTicket_)
            {
                page_ = asker_;
                asked_ = Action::None;
                draw();
            }
        }
#endif
#ifndef HLDS_CHILD
        else if (onPage(Page::NetServe) && active_ < 0 && Global::vblanks() - servedAt_ >= 30)
        {
            servedAt_ = Global::vblanks();
            // (Everyone who came has gone, with a demo: over.)
            if (isDSiMode() && dlhost::done())
            {
                netGame.leave();
                page_ = Page::Multiplayer;
                draw();
                showReason(uiText(ui::txt::demos::Done));
                return Action::None;
            }
            // (Drawn again only when it has changed: it would blink.)
            char line[48];
            int bars = 0;
            unsigned sum = 0;
            for (int row = 0; netGame.demoRow(row, line, sizeof(line), bars); ++row)
            {
                sum = sum * 131u + static_cast<unsigned>(bars) + 1u;
                for (const char *c = line; *c != 0; ++c)
                    sum = sum * 31u + static_cast<unsigned char>(*c);
            }
            if (isDSiMode() && dlhost::on() && !dlhost::ready())
                sum = sum * 131u + static_cast<unsigned>(dlhost::percent()) + 1u;
            if (sum != servedSum_)
            {
                servedSum_ = sum;
                draw();
            }
        }
#endif
        const bool down = (keysHeld() & KEY_TOUCH) != 0;
        if (down)
        {
            touchPosition touch;
            touchRead(&touch);
            lastX_ = touch.px;
            lastY_ = touch.py;
            Input::notePressure(touch.z1, touch.z2);
        }
        Action action = Action::None;
        if (down && !touching_)
        {
            active_ = rowAt(lastX_, lastY_);
            if (active_ >= 0)
                drawRow(active_, true);
        }
        else if (!down && touching_ && active_ >= 0)
        {
            // Lifted: a button acts if it was lifted from where it was
            // pressed.
            const int row = active_;
            active_ = -1;
            if (rowAt(lastX_, lastY_) == row)
                action = fire(row);
            else
                drawRow(row, false);
        }
        touching_ = down;
        return action;
    }

    void Menu::console(ConsoleRun run)
    {
        // What the console has said, kept while the game runs (as the
        // game's own is): closed and opened again, it is all still there.
        static ConsoleLog log;
        if (log.count() == 0)
            log.print("help: the commands\n<command> help: how to use one");
        // The lines typed before, most recent last: up and down on the pad
        // bring them back.
        constexpr int kRemembered = 8;
        constexpr std::size_t kLongest = 32;
        static std::string earlier[kRemembered];
        static int earlierCount = 0;
        std::string typed;
        int recalled = earlierCount;
        auto remember = [&]()
        {
            if (typed.empty() || (earlierCount > 0 && earlier[earlierCount - 1] == typed))
                return;
            if (earlierCount == kRemembered)
            {
                for (int i = 1; i < kRemembered; ++i)
                    earlier[i - 1] = earlier[i];
                --earlierCount;
            }
            earlier[earlierCount++] = typed;
        };
        // The screen, from the top: what was said (kShown lines of the plain
        // letters), then the keyboard -- the line being typed, the keys,
        // and SPACE / ENTER / CANCEL along the bottom.
        constexpr int kShown = 7, kLineStep = 9, kLogTop = 0;
        bottomScreen.release();
        Canvas &canvas = touchCanvas.canvas();
        const FontView &plain = touchCanvas.plain();
        Keyboard keyboard(typed, kLongest);
        int scrolled = 0; // lines back from the newest
        auto said = [&]()
        {
            canvas.fill(0, kLogTop, 256, kShown * kLineStep, kUiBack);
            const int last = log.count() - scrolled;
            for (int n = 0; n < kShown; ++n)
            {
                const int at = last - kShown + n;
                if (at >= 0)
                    drawText(canvas, plain, 0, kLogTop + n * kLineStep, log.line(at), inkFor(plain, kUiGrey));
            }
            if (scrolled > 0)
                drawText(canvas, plain, 248, kLogTop, "^", inkFor(plain, kUiOrange));
        };
        canvas.clear();
        // (The pause page of a mission has the players' colours there.)
        touchCanvas.tint(1, 0, 2, 24, nullptr);
        said();
        keyboard.draw();
        // The line given: said above, run, and what it said said too.
        // Whether the console is to close now.
        auto enter = [&]() -> bool
        {
            remember();
            recalled = earlierCount;
            const std::string line = typed;
            typed.clear();
            keyboard.replaced();
            scrolled = 0;
            if (line.empty())
                return false;
            log.print(("] " + line).c_str());
            const ConsoleReply reply = run(line);
            if (!reply.text.empty())
                log.print(reply.text.c_str());
            if (reply.close)
                return true;
            // (What the line did may have had the touch screen -- a map
            // that did not load, a save: taken back, and drawn again whole.)
            bottomScreen.release();
            canvas.clear();
            said();
            keyboard.draw();
            return false;
        };

        while (true)
        {
            Global::waitVBlank();
            sound.frame();
            scanKeys();
            switch (keyboard.poll())
            {
            case Keyboard::Event::Cancel:
                return;
            case Keyboard::Event::Enter:
                if (enter())
                    return;
                break;
            case Keyboard::Event::Up:
            case Keyboard::Event::Down:
                if (earlierCount > 0)
                {
                    recalled += (keysDown() & KEY_UP) ? -1 : 1;
                    recalled = recalled < 0 ? 0 : (recalled > earlierCount ? earlierCount : recalled);
                    typed = recalled < earlierCount ? earlier[recalled] : std::string();
                    sound.ui(kUiSoundTick);
                    keyboard.replaced();
                }
                break;
            case Keyboard::Event::PageBack:
            case Keyboard::Event::PageOn:
            {
                // A page back (L) or on (R) through what was said.
                const int most = log.count() > kShown ? log.count() - kShown : 0;
                scrolled += (keysDown() & KEY_L) ? kShown - 1 : -(kShown - 1);
                scrolled = scrolled < 0 ? 0 : (scrolled > most ? most : scrolled);
                said();
                break;
            }
            default:
                break;
            }
        }
    }

    bool Menu::typeLine(std::string &text, std::size_t most, const char *heading)
    {
        bottomScreen.release();
        Canvas &canvas = touchCanvas.canvas();
        const FontView &font = touchCanvas.font(kFontMedium);
        canvas.clear();
        drawTextCentred(canvas, font, 128, 30, heading, inkFor(font, kUiOrange));
        std::string typing = text;
        Keyboard keyboard(typing, most);
        keyboard.draw();
        while (true)
        {
            Global::waitVBlank();
            sound.frame();
            // (In a lobby, the others go on hearing this console.)
            if (netGame.on())
                netGame.frame();
            scanKeys();
            switch (keyboard.poll())
            {
            case Keyboard::Event::Enter:
                text = typing;
                draw();
                return true;
            case Keyboard::Event::Cancel:
                draw();
                return false;
            default:
                break;
            }
        }
    }

#ifndef HLDS_CHILD
    // ------------------------------------------------------- ONLINE SETTINGS
// (A switch's table of where its cases are would be in the program's data,
// pointing into the overlay: tools/ovl.py's R1. Compare and branch instead.)
#define HL_WIFI_NO_TABLES __attribute__((optimize("no-jump-tables")))
    // The game's own Wi-Fi connections for online play (shared/HlWifiSlots.hpp:
    // the card's wifi.ini), tried before the console's saved ones as it goes
    // online (dll/online/). Their pages' state is on the heap while one is
    // open (WifiPages), the file written as ONLINE SETTINGS is left. The
    // networks near are heard with the radio in local play's mode, which is
    // let go again: going online is the only thing that holds the radio.

    HL_OVL_GATED Menu::Action Menu::wifiFire(int id, int row)
    {
        HL_MENU_FRONT();
        return wifiFireBody(id, row);
    }

    HL_OVL_GATED void Menu::wifiBack()
    {
        HL_MENU_FRONT();
        wifiBackBody();
    }

    HL_OVL_GATED void Menu::wifiFrame()
    {
        HL_MENU_FRONT();
        wifiFrameBody();
    }

    HL_OVL_GATED void Menu::wifiDraw()
    {
        HL_MENU_FRONT();
        wifiDrawBody();
    }

    HL_OVL_GATED const char *Menu::wifiTitle()
    {
        HL_MENU_FRONT();
        return wifiTitleBody();
    }

    // SERVER SETTINGS: the card's server.ini, its host and port, as the
    // online library reads them (dll/online/: each time it goes online);
    // written as the page is left, its other lines as they were.
    HL_OVL_SMALL(front) HL_WIFI_NO_TABLES void Menu::serverOpen()
    {
        if (wifiState == nullptr)
        {
            wifiState = new (std::nothrow) WifiPages();
            if (wifiState == nullptr)
                return;
        }
        WifiPages &w = *wifiState;
        w.host[0] = 0;
        w.port = hldata::kRelayPort;
        bool moved = false;
        if (std::FILE *file = std::fopen(global.dataPath("server.ini").c_str(), "rb"))
        {
            char text[512];
            const std::size_t size = std::fread(text, 1, sizeof(text), file);
            std::fclose(file);
            iniValue(text, size, "host", w.host, sizeof(w.host));
            // (Where the project's relay was: shown as where it is, and
            // written so as the page is left.)
            moved = std::strcmp(w.host, HL_RELAY_OLD_HOST) == 0;
            if (moved)
                std::snprintf(w.host, sizeof(w.host), "%s", HL_RELAY_HOST);
            w.port = iniNumber(text, size, "port", hldata::kRelayPort, 1, 65535);
        }
        w.serverChanged = moved;
        page_ = Page::NetServer;
        wifiRows();
        draw();
    }

    HL_OVL_CODE(front) void Menu::serverSave()
    {
        WifiPages &w = *wifiState;
        const std::string path = global.dataPath("server.ini");
        char *text = static_cast<char *>(std::malloc(2048));
        char *out = static_cast<char *>(std::malloc(2048));
        if (text != nullptr && out != nullptr)
        {
            std::size_t size = 0;
            if (std::FILE *file = std::fopen(path.c_str(), "rb"))
            {
                size = std::fread(text, 1, 1024, file);
                std::fclose(file);
            }
            char port[8];
            std::snprintf(port, sizeof(port), "%d", w.port);
            int length = iniSet(text, size, "host", w.host, out, 2048);
            if (length >= 0)
                length = iniSet(out, static_cast<std::size_t>(length), "port", port, text, 2048);
            if (length >= 0)
            {
                if (std::FILE *file = std::fopen(path.c_str(), "wb"))
                {
                    std::fwrite(text, 1, static_cast<std::size_t>(length), file);
                    std::fclose(file);
                }
            }
        }
        std::free(text);
        std::free(out);
    }

    HL_OVL_CODE(front) void Menu::wifiOpenBody()
    {
        if (wifiState == nullptr)
        {
            wifiState = new (std::nothrow) WifiPages();
            if (wifiState == nullptr)
                return;
            if (std::FILE *file = std::fopen(global.dataPath(kWifiFile).c_str(), "rb"))
            {
                if (char *text = static_cast<char *>(std::malloc(2048)))
                {
                    const std::size_t size = std::fread(text, 1, 2048, file);
                    wifiSlotsRead(text, size, wifiState->slots);
                    std::free(text);
                }
                std::fclose(file);
            }
        }
        page_ = Page::NetWifi;
        wifiRows();
        draw();
    }

    HL_OVL_CODE(front) HL_WIFI_NO_TABLES const char *Menu::wifiTitleBody()
    {
        if (onPage(Page::NetWifiSlot) && wifiState != nullptr)
        {
            std::snprintf(wifiState->title, sizeof(wifiState->title), uiText(wtx::TitleSlot), wifiState->slot + 1);
            return wifiState->title;
        }
        return uiText(onPage(Page::NetWifiScan)      ? wtx::TitleScan
                      : onPage(Page::NetWifiConsole) ? wtx::TitleConsole
                      : onPage(Page::NetServer)      ? wtx::TitleServer
                                                      : wtx::TitleSettings);
    }

    HL_OVL_CODE(front) HL_WIFI_NO_TABLES void Menu::wifiRows()
    {
        WifiPages &w = *wifiState;
        int n = 0;
        auto add = [&](Id id, const char *label) {
            if (n >= 15)
                return;
            std::snprintf(w.labels[n], sizeof(w.labels[n]), "%s", label);
            w.rows[n] = Row{Kind::Button, id, ui::Label(static_cast<const char *>(w.labels[n]))};
            ++n;
        };
        auto kind = [](WifiSecurity security) {
            return uiText(security == WifiSecurity::Wpa   ? wtx::KindWpa
                          : security == WifiSecurity::Wep ? wtx::KindWep
                                                          : wtx::KindOpen);
        };
        char line[64];
        switch (page_)
        {
        case Page::NetWifi:
            for (int s = 0; s < kWifiSlots; ++s)
            {
                if (w.slots[s].used())
                    std::snprintf(line, sizeof(line), uiText(wtx::SlotUsed), s + 1, w.slots[s].ssid);
                else
                    std::snprintf(line, sizeof(line), uiText(wtx::SlotEmpty), s + 1);
                add(kWifiSlotRow, line);
            }
            if (isDSiMode())
                add(kWifiSearch, uiText(settings.seekPlayers ? wtx::RowSearchOn : wtx::RowSearchOff));
            break;
        case Page::NetWifiSlot:
        {
            const WifiSlot &slot = w.slots[w.slot];
            std::snprintf(line, sizeof(line), "%s: %s", uiText(wtx::RowNetwork),
                          slot.used() ? slot.ssid : uiText(wtx::ValueNone));
            add(kWifiNetwork, line);
            if (!slot.used())
            {
                add(kWifiCopy, uiText(wtx::RowCopy));
                break;
            }
            std::snprintf(line, sizeof(line), "%s: %s", uiText(wtx::RowKind), kind(slot.security));
            add(kWifiKind, line);
            if (slot.security != WifiSecurity::Open)
            {
                // (Not shown: the length, in stars.)
                char stars[17] = {};
                const std::size_t length = std::strlen(slot.key);
                for (std::size_t i = 0; i < length && i < 16; ++i)
                    stars[i] = '*';
                std::snprintf(line, sizeof(line), "%s: %s", uiText(wtx::RowKey),
                              length != 0 ? stars : uiText(wtx::ValueNone));
                add(kWifiKey, line);
            }
            char ip[16];
            wifiFormatIp(slot.manualIp ? slot.ip : 0, ip);
            std::snprintf(line, sizeof(line), "%s: %s", uiText(wtx::RowAddress),
                          slot.manualIp ? ip : uiText(wtx::ValueAuto));
            add(kWifiAddress, line);
            if (slot.manualIp)
            {
                const struct
                {
                    Id id;
                    TextRef name;
                    std::uint32_t value;
                } parts[] = {{kWifiMask, wtx::RowMask, slot.mask},
                             {kWifiGateway, wtx::RowGateway, slot.gateway},
                             {kWifiDns1, wtx::RowDns1, slot.dns1}};
                for (const auto &part : parts)
                {
                    wifiFormatIp(part.value, ip);
                    std::snprintf(line, sizeof(line), "%s: %s", uiText(part.name),
                                  ip[0] != 0 ? ip : uiText(wtx::ValueNone));
                    add(part.id, line);
                }
            }
            add(kWifiCopy, uiText(wtx::RowCopy));
            break;
        }
        case Page::NetWifiScan:
            for (int i = 0; i < w.apCount; ++i)
            {
                const WifiSecurity security = w.aps[i].security == 2   ? WifiSecurity::Wpa
                                              : w.aps[i].security == 1 ? WifiSecurity::Wep
                                                                       : WifiSecurity::Open;
                std::snprintf(line, sizeof(line), "%s  %s", w.aps[i].ssid, kind(security));
                // (WPA: a DSi's alone, in its own mode -- greyed on a DS.)
                add(security == WifiSecurity::Wpa && !isDSiMode() ? kWifiApDsi : kWifiAp, line);
            }
            add(kWifiTypeName, uiText(wtx::RowTypeName));
            break;
        case Page::NetServer:
            std::snprintf(line, sizeof(line), "%s: %s", uiText(wtx::RowHost), w.host[0] != 0 ? w.host : uiText(wtx::ValueNone));
            add(kServerHost, line);
            std::snprintf(line, sizeof(line), "%s: %d", uiText(wtx::RowPort), w.port);
            add(kServerPort, line);
            break;
        case Page::NetWifiConsole:
            for (int i = 0; i < w.consoleCount; ++i)
            {
                const Wifi_WfcSlot &c = w.console[i];
                const WifiSecurity security = c.security == WFC_SECURITY_WPA   ? WifiSecurity::Wpa
                                              : c.security == WFC_SECURITY_WEP ? WifiSecurity::Wep
                                                                               : WifiSecurity::Open;
                std::snprintf(line, sizeof(line), "%d  %s  %s", c.slot, c.ssid, kind(security));
                add(security == WifiSecurity::Wpa && !isDSiMode() ? kWifiConsoleDsi : kWifiConsoleSlot, line);
            }
            break;
        default:
            break;
        }
        w.rows[n++] = Row{Kind::Button, kBack, ui::txt::front::Back};
        w.rowCount = n;
    }

    HL_OVL_SMALL(front) HL_WIFI_NO_TABLES void Menu::wifiEdit(int id)
    {
        WifiPages &w = *wifiState;
        WifiSlot &slot = w.slots[w.slot];
        std::string text;
        std::size_t most = 15;
        TextRef heading = wtx::AskAddress;
        std::uint32_t *ip = nullptr;
        switch (id)
        {
        case kWifiNetwork:
            text = slot.ssid;
            most = 32;
            heading = wtx::AskNetwork;
            break;
        case kWifiKey:
            text = slot.key;
            most = 64;
            heading = wtx::AskKey;
            break;
        case kWifiAddress: ip = &slot.ip; break;
        case kWifiMask: ip = &slot.mask; heading = wtx::AskMask; break;
        case kWifiGateway: ip = &slot.gateway; heading = wtx::AskGateway; break;
        default: ip = &slot.dns1; heading = wtx::AskDns1; break;
        }
        if (ip != nullptr)
        {
            char shown[16];
            wifiFormatIp(id == kWifiAddress && !slot.manualIp ? 0 : *ip, shown);
            text = shown;
        }
        if (!typeLine(text, most, uiText(heading)))
        {
            wifiRows();
            draw();
            return;
        }
        if (id == kWifiNetwork)
        {
            // (No name: the connection forgotten.)
            if (text.empty())
                slot = WifiSlot{};
            else
                std::snprintf(slot.ssid, sizeof(slot.ssid), "%s", text.c_str());
        }
        else if (id == kWifiKey)
            std::snprintf(slot.key, sizeof(slot.key), "%s", text.c_str());
        else
        {
            std::uint32_t value = 0;
            if (!text.empty() && !wifiParseIp(text.c_str(), value))
            {
                wifiRows();
                draw();
                showReason(uiText(wtx::NotAnAddress));
                return;
            }
            if (id == kWifiAddress)
            {
                // (None: given by the network again. One: the network's
                // common mask, until another is said.)
                slot.manualIp = value != 0;
                slot.ip = value;
                if (slot.manualIp && slot.mask == 0)
                    wifiParseIp("255.255.255.0", slot.mask);
            }
            else
                *ip = value;
        }
        w.changed = true;
        wifiRows();
        draw();
    }

    HL_OVL_CODE(front) HL_WIFI_NO_TABLES Menu::Action Menu::wifiFireBody(int id, int row)
    {
        if (id == kNetWifi)
        {
            wifiOpenBody();
            return Action::None;
        }
        if (id == kNetServer)
        {
            serverOpen();
            return Action::None;
        }
        if (wifiState == nullptr)
            return Action::None;
        WifiPages &w = *wifiState;
        WifiSlot &slot = w.slots[w.slot];
        switch (id)
        {
        case kWifiSlotRow:
            w.slot = row >= 0 && row < kWifiSlots ? row : 0;
            page_ = Page::NetWifiSlot;
            break;
        case kWifiSearch:
            settings.seekPlayers = !settings.seekPlayers;
            break;
        case kWifiNetwork:
            // The networks near, to choose from: with the radio in local
            // play's mode, let go again after. (Online already, the radio is
            // the Internet's: the name typed instead.)
            if (netrelay::holdsWifi() || !netlink::apScan())
            {
                wifiEdit(kWifiNetwork);
                if (netrelay::holdsWifi())
                    showReason(uiText(wtx::ScanOnline));
                return Action::None;
            }
            w.apCount = 0;
            w.scanAt = Global::vblanks() - 60;
            page_ = Page::NetWifiScan;
            break;
        case kWifiKind:
            slot.security = slot.security == WifiSecurity::Open  ? WifiSecurity::Wep
                            : slot.security == WifiSecurity::Wep ? WifiSecurity::Wpa
                                                                 : WifiSecurity::Open;
            w.changed = true;
            break;
        case kWifiKey:
        case kWifiAddress:
        case kWifiMask:
        case kWifiGateway:
        case kWifiDns1:
            wifiEdit(id);
            return Action::None;
        case kServerHost:
        case kServerPort:
        {
            std::string text;
            if (id == kServerHost)
                text = w.host;
            else
            {
                char number[8];
                std::snprintf(number, sizeof(number), "%d", w.port);
                text = number;
            }
            if (typeLine(text, id == kServerHost ? sizeof(w.host) - 1 : 5,
                         uiText(id == kServerHost ? wtx::AskHost : wtx::AskPort)))
            {
                if (id == kServerHost)
                {
                    std::snprintf(w.host, sizeof(w.host), "%s", text.c_str());
                    w.serverChanged = true;
                }
                else
                {
                    long port = text.empty() ? 0 : std::strtol(text.c_str(), nullptr, 10);
                    for (char c : text)
                        port = c >= '0' && c <= '9' ? port : 0;
                    if (port < 1 || port > 65535)
                    {
                        wifiRows();
                        draw();
                        showReason(uiText(wtx::NotAPort));
                        return Action::None;
                    }
                    w.port = static_cast<int>(port);
                    w.serverChanged = true;
                }
            }
            break;
        }
        case kWifiCopy:
            w.consoleCount = Wifi_ReadWfcSlots(w.console, kWifiConsoleSlots);
            if (w.consoleCount == 0)
            {
                showReason(uiText(wtx::NoConsoleSlots));
                return Action::None;
            }
            page_ = Page::NetWifiConsole;
            break;
        case kWifiAp:
            if (row >= 0 && row < w.apCount)
            {
                const netlink::AccessPoint &ap = w.aps[row];
                std::snprintf(slot.ssid, sizeof(slot.ssid), "%s", ap.ssid);
                slot.security = ap.security == 2 ? WifiSecurity::Wpa : ap.security == 1 ? WifiSecurity::Wep : WifiSecurity::Open;
                w.changed = true;
            }
            netlink::powerDown();
            page_ = Page::NetWifiSlot;
            wifiRows();
            draw();
            // (A network with a key: the key asked for at once.)
            if (slot.used() && slot.security != WifiSecurity::Open && slot.key[0] == 0)
                wifiEdit(kWifiKey);
            return Action::None;
        case kWifiTypeName:
            netlink::powerDown();
            page_ = Page::NetWifiSlot;
            wifiRows();
            draw();
            wifiEdit(kWifiNetwork);
            return Action::None;
        case kWifiConsoleSlot:
            if (row >= 0 && row < w.consoleCount)
            {
                const Wifi_WfcSlot &c = w.console[row];
                slot = WifiSlot{};
                std::snprintf(slot.ssid, sizeof(slot.ssid), "%s", c.ssid);
                slot.security = c.security == WFC_SECURITY_WPA   ? WifiSecurity::Wpa
                                : c.security == WFC_SECURITY_WEP ? WifiSecurity::Wep
                                                                 : WifiSecurity::Open;
                if (slot.security == WifiSecurity::Wep)
                {
                    // (A WEP key's bytes, as hex digits: they need not be letters.)
                    for (int i = 0; i < c.key_len && i < 32; ++i)
                        std::snprintf(slot.key + 2 * i, 3, "%02X", c.key[i]);
                }
                else if (slot.security == WifiSecurity::Wpa)
                    std::snprintf(slot.key, sizeof(slot.key), "%.*s", static_cast<int>(c.key_len),
                                  reinterpret_cast<const char *>(c.key));
                if (c.ip != 0)
                {
                    slot.manualIp = true;
                    slot.ip = c.ip;
                    slot.mask = c.subnet_mask;
                    slot.gateway = c.gateway;
                    slot.dns1 = c.dns1;
                    slot.dns2 = c.dns2;
                }
                w.changed = true;
            }
            page_ = Page::NetWifiSlot;
            break;
        default:
            break;
        }
        wifiRows();
        draw();
        return Action::None;
    }

    HL_OVL_CODE(front) HL_WIFI_NO_TABLES void Menu::wifiBackBody()
    {
        if (wifiState == nullptr)
        {
            page_ = Page::NetOnline;
            draw();
            return;
        }
        switch (page_)
        {
        case Page::NetServer:
            // SERVER SETTINGS left: what was changed written to server.ini.
            if (wifiState->serverChanged)
            {
                serverSave();
                seeker::changed();
            }
            delete wifiState;
            wifiState = nullptr;
            page_ = Page::NetOnline;
            draw();
            return;
        case Page::NetWifiScan:
            netlink::powerDown();
            page_ = Page::NetWifiSlot;
            break;
        case Page::NetWifiConsole:
            page_ = Page::NetWifiSlot;
            break;
        case Page::NetWifiSlot:
            page_ = Page::NetWifi;
            break;
        default:
            // ONLINE SETTINGS left: what was changed written to the card.
            if (wifiState->changed)
            {
                if (char *text = static_cast<char *>(std::malloc(2048)))
                {
                    const int length = wifiSlotsWrite(wifiState->slots, text, 2048);
                    if (length >= 0)
                    {
                        if (std::FILE *file = std::fopen(global.dataPath(kWifiFile).c_str(), "wb"))
                        {
                            std::fwrite(text, 1, static_cast<std::size_t>(length), file);
                            std::fclose(file);
                        }
                    }
                    std::free(text);
                }
                seeker::changed();
            }
            // (... and SEARCH FOR PLAYERS, if it was switched.)
            if (wifiState->searchWas != settings.seekPlayers)
                settings.save();
            delete wifiState;
            wifiState = nullptr;
            page_ = Page::NetOnline;
            draw();
            return;
        }
        wifiRows();
        draw();
    }

    HL_OVL_CODE(front) void Menu::wifiFrameBody()
    {
        if (wifiState == nullptr)
            return;
        WifiPages &w = *wifiState;
        // (Every three quarters of a second: what more has been heard.)
        if (Global::vblanks() - w.scanAt < 45)
            return;
        w.scanAt = Global::vblanks();
        netlink::AccessPoint heard[kWifiApsListed];
        int count = 0;
        const int all = netlink::found();
        for (int i = 0; i < all; ++i)
        {
            netlink::AccessPoint ap;
            if (!netlink::apAt(i, ap))
                continue;
            // (One network heard from more than one access point: once.)
            bool seen = false;
            for (int j = 0; j < count && !seen; ++j)
                seen = std::strcmp(heard[j].ssid, ap.ssid) == 0;
            if (!seen && count < kWifiApsListed)
                heard[count++] = ap;
        }
        bool same = count == w.apCount;
        for (int i = 0; i < count && same; ++i)
            same = std::strcmp(heard[i].ssid, w.aps[i].ssid) == 0 && heard[i].security == w.aps[i].security;
        if (same)
            return;
        for (int i = 0; i < count; ++i)
            w.aps[i] = heard[i];
        w.apCount = count;
        wifiRows();
        draw();
    }

    HL_OVL_SMALL(front) void Menu::wifiDrawBody()
    {
        Canvas &canvas = touchCanvas.canvas();
        const FontView &small = touchCanvas.font(kFontSmall);
        if (onPage(Page::NetWifi))
        {
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 8;
            drawTextCentred(canvas, small, 128, top, uiText(wtx::SettingsTried), inkFor(small, kUiGrey));
            drawTextCentred(canvas, small, 128, top + 10, uiText(wtx::SettingsPlain), inkFor(small, kUiGrey));
            if (isDSiMode())
            {
                drawTextCentred(canvas, small, 128, top + 22, uiText(wtx::SearchTells), inkFor(small, kUiGrey));
                drawTextCentred(canvas, small, 128, top + 32, uiText(wtx::SearchShown), inkFor(small, kUiGrey));
            }
        }
        else if (onPage(Page::NetServer))
        {
            const int top = kMainLayout.top + rowCount() * kMainLayout.pitch + 8;
            drawTextCentred(canvas, small, 128, top, uiText(wtx::ServerWhere), inkFor(small, kUiGrey));
            drawTextCentred(canvas, small, 128, top + 12, uiText(wtx::ServerNext), inkFor(small, kUiGrey));
        }
        else if (onPage(Page::NetWifiScan) && wifiState != nullptr && wifiState->apCount == 0)
        {
            const int top = kOptionLayout.top + rowCount() * kOptionLayout.pitch + 6;
            drawTextCentred(canvas, small, 128, top, uiText(wtx::ScanLooking), inkFor(small, kUiOrange));
        }
    }
#endif
} // namespace hlrt
