#include "game/GameLayout.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem.h>
#include <malloc.h>
#include <nds.h>

#include <NEAMain.h>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "Guard.hpp"
#include "Overlay.hpp"
#include "Settings.hpp"
#include "audio/Sound.hpp"
#include "data/LevelFile.hpp"
#include "data/ModelCache.hpp"
#include "data/TextureStream.hpp"
#include "game/Input.hpp"
#include "game/Player.hpp"
#include "game/SaveGame.hpp"
#include "game/Think.hpp"
#include "net/NetGame.hpp"
#include "render/BottomScreen.hpp"
#include "render/Camera.hpp"
#include "render/HudDraw.hpp"
#include "net/DlSend.hpp"
#include "net/NetLink.hpp"
#include "render/ProfileView.hpp"
#include "render/ScreenFade.hpp"
#include "render/TopText.hpp"
#include "platform/Rumble.hpp"

// Loading the game library, and the engine's table for it (GameApi.hpp).
// (ARM, the file name says: GCC cannot take the address of the hot code,
// which is ARM, in a Thumb file's constant -- it stops, confused.)

extern "C" const hlrt::EngineFuncs hlEngine = {
    .version = hlrt::kGameApiVersion,

    .game = &hlrt::game,
    .bottomScreen = &hlrt::bottomScreen,
    .camera = &hlrt::camera,
    .hudDraw = &hlrt::hudDraw,
    .input = &hlrt::input,
    .level = &hlrt::level,
    .modelCache = &hlrt::modelCache,
    .netGame = &hlrt::netGame,
    .player = &hlrt::player,
    .screenFade = &hlrt::screenFade,
    .sound = &hlrt::sound,
    .textureStream = &hlrt::textureStream,
    .think = &hlrt::think,
    .topText = &hlrt::topText,

    .bottomSetStatus = [](hlrt::BottomScreen &b, int weapon, int clip, int spare, unsigned have, unsigned empty,
                          bool canReload) { b.setStatus(weapon, clip, spare, have, empty, canReload); },
    .bottomSetLamp = [](hlrt::BottomScreen &b, bool suit, bool on, int percent) { b.setLamp(suit, on, percent); },
    .cameraRefreshProjection = [](hlrt::Camera &c) { c.refreshProjection(); },
    .cameraUpdate = [](hlrt::Camera &c) { c.update(); },
    .cameraClampPitch = [](hlrt::Camera &c) { c.clampPitch(); },
    .hudSetStatus = [](hlrt::HudDraw &h, bool suit, int health, int armor, int weapon, int clip, int spare,
                       int extra) { h.setStatus(suit, health, armor, weapon, clip, spare, extra); },
    .netTick = [](hlrt::NetGame &n, std::uint16_t yaw, std::int32_t pitch, std::uint32_t did, bool lamp, int ms) {
        n.tick(yaw, pitch, did, lamp, ms);
    },
    .netUsed = [](hlrt::NetGame &n, int index) { n.used(index); },
    .netSpray = [](hlrt::NetGame &n) { return n.spray(); },
    .playerFrame = [](hlrt::Player &p, int vblanks) { p.frame(vblanks); },
    .playerTurn = [](hlrt::Player &p) { p.turn(); },
    .fadeSetDim = [](hlrt::ScreenFade &f, bool under) { f.setDim(under); },
    .modelWield = [](hlrt::ModelCache &m, int index) { m.wield(index); },
    .soundUi = [](hlrt::Sound &s, int which, int volume) { s.ui(which, volume); },
    .soundMusicTrack = [](const hlrt::Sound &s) { return s.musicTrack(); },
    .soundMusicMs = [](const hlrt::Sound &s) { return s.musicMs(); },
    .soundSetMusic = [](hlrt::Sound &s, int track, std::uint32_t ms) { s.setMusic(track, ms); },
    .streamReport = [](hlrt::TextureStream &t, const char *why) { t.report(why); },
    .thinkAttach = [](hlrt::Think &t, hldata::LogicWorld &w) { t.attach(w); },
    .thinkDetach = [](hlrt::Think &t) { t.detach(); },
    .topShow = [](hlrt::TopText &t, const hldata::MessageRecord &message, const char *text) { t.show(message, text); },
    .topTick = [](hlrt::TopText &t, int ms) { t.tick(ms); },
    .topClear = [](hlrt::TopText &t) { t.clear(); },
    .rumbleKick = [](int strength, int blanks) { hlrt::rumble::kick(strength, blanks); },
    .vblanks = &Global::vblanks,
    .hasRoom = &Global::hasRoom,
#ifdef HLDS_PROFILE
    .perfNow = &hlrt::DebugLog::Perf::now,
    .perfAdd = [](int section, std::uint32_t ticks) {
        hlrt::DebugLog::Perf::add(static_cast<hlrt::DebugLog::Section>(section), ticks);
    },
#else
    .perfNow = nullptr,
    .perfAdd = nullptr,
#endif

    .traceHull = &hldata::traceHull,
    .traceAll = &hldata::traceAll,
    .poseModel = &hldata::poseModel,
    .actorAdvance = &hldata::actorAdvance,
    .walkTick = &hldata::walkTick,
};

// The game's core is linked into the program (HL_STATIC_GAME): its table is
// asked for straight. (Its families are libraries of their own.)
extern "C" bool GetGameAPI(std::uint32_t version, const hlrt::GameLayout &layout, const hlrt::EngineFuncs *engine,
                           hlrt::GameFuncs *game);

namespace hlrt
{
    GameFuncs gameApi;

#ifndef HLDS_CHILD
    namespace
    {
        /// The ROM's file on a card (a flashcart's, the DSi's SD) given a
        /// table of where its pieces are, as NEA gives each archive
        /// (NEANPAC.c): without one, every seek far into it -- an overlay, a
        /// family -- walks the card's FAT down the file's chain. A table for
        /// one piece first; for a file in more, the file opened again clean
        /// (a table too small for it is left half made on it, and a seek past
        /// it would go astray) and given one its size, up to kNitroTableMost.
        /// (A ROM read by the card's own commands has no file: none wanted.)
        /// False if NitroFS could not be had again.
        constexpr std::uint32_t kNitroTableMost = 8 * 1024;
        bool nitroSeekTable()
        {
            const std::size_t before = mallinfo().uordblks;
            const int need = nitroFSInitLookupCache(16);
            const char *how = need == 0 ? "fast seek" : "NO fast seek (no memory, or not on a FAT card)";
            if (need > 0)
            {
                nitroFSExit();
                if (!nitroFSInit(nullptr))
                    return false;
                how = "NO fast seek (too many pieces for the table)";
                if (static_cast<std::uint32_t>(need) * 4u <= kNitroTableMost)
                {
                    if (nitroFSInitLookupCache(static_cast<std::uint32_t>(need) * 4u) == 0)
                        how = "fast seek";
                    else
                    {
                        // (Changed under it, or no memory: never kept half made.)
                        nitroFSExit();
                        if (!nitroFSInit(nullptr))
                            return false;
                        how = "NO fast seek (the second table failed)";
                    }
                }
            }
            // (perf.txt: what it takes of the heap, and in how many pieces the
            // file is -- 1, or as FatFs's answer says: two words a piece and
            // two more.)
            const std::size_t bytes = mallinfo().uordblks - before;
            if (need == 0 && bytes == 0)
                how = "read by the card's own commands (no table needed)";
            if (perfLogging())
            {
                if (std::FILE *out = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
                {
                    std::fprintf(out, "mount: nitro the ROM %s, %d piece(s), table %lu bytes of heap\n", how,
                                 need > 0 ? (need - 2) / 2 : 1,
                                 static_cast<unsigned long>(bytes));
#ifdef HLDS_PROFILE
                    // (Which CPU the card's driver runs on: on the ARM9, the
                    // autosave's last writes wait for a quiet moment.)
                    std::fprintf(out, "mount: card %s, %s\n", global.fatDevice != nullptr ? global.fatDevice : "none",
                                 global.cardOnArm9() ? "driver on the ARM9" : "driver not on the ARM9");
#endif
                    std::fclose(out);
                }
            }
            return true;
        }
    } // namespace
#endif

    bool loadGame(const char **why)
    {
#ifndef HLDS_CHILD
        // The ROM's own file system (its families, and the child's to send:
        // Families.cpp), read through the card's FAT, which Global::Init has
        // brought up. At start, as the whole game's library once was, so
        // that nothing is read with one working folder and then another.
        if (!nitroFSInit(nullptr) || !nitroSeekTable())
        {
            *why = "The ROM's files cannot be read.";
            return false;
        }
        // Its overlays (source/Overlay.hpp): the pack, checked against this
        // program; and what each lets go of before another takes its
        // region -- the profile's picture, opened by the front end; a map's
        // archive, whose index the map's overlay is.
        if (!ovl::init(nullptr, why))
            return false;
#if HL_OVL_COUNT > 0
        ovl::setLeaveCheck(ovl::Id::Front, []() {
            profileView.close();
#ifndef HLDS_CHILD
            // (SEND THE GAME's work is there too: a sending still going on
            // stops, its memory let go -- the radio is the map's to open.)
            if (dlsend::state() != dlsend::State::Off && dlsend::state() != dlsend::State::Done)
                dlsend::end();
#endif
            return true;
        });
        ovl::setLeaveCheck(ovl::Id::Map, []() {
            if (NEA_NpacIsMounted("map"))
                return false;
            // (The display's pictures go with it: read again with a map.)
            hudDraw.forgetPictures();
            return true;
        });
        // (A save written a step at a time is the saves' work's to finish.)
        ovl::setLeaveCheck(ovl::Id::Save, []() { return !SaveGame::busy(); });
#if HLDS_WITH(NET)
        // (Download Play's: an offer still going on ends -- the library's
        // handler of its guests' packets taken out with it.)
        ovl::setLeaveCheck(ovl::Id::Dlplay, []() {
            if (netlink::dlActive())
                dlsend::end();
            return true;
        });
#endif
#endif
#endif
        if (!GetGameAPI(kGameApiVersion, gameLayout(), &hlEngine, &gameApi))
        {
            *why = "The game linked in is not of this build.";
            return false;
        }
        return true;
    }
} // namespace hlrt

