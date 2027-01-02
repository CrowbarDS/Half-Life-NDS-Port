#include <algorithm>
#include <ctime>

#include "HlFullGuest.hpp"
#include "HlManifest.hpp"
#include "net/NetGame.hpp"
#include "net/NetLink.hpp"
#include "net/NetRelay.hpp"
#include "net/Seeker.hpp"
#include "audio/Arm7Audio.hpp"
#include "audio/Voice.hpp"
#include "global_header.hpp"

#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

#include "Achievements.hpp"
#include <sys/stat.h>

#include "DebugLog.hpp"
#include "Global.hpp"
#include "Overlay.hpp"
#include "Guard.hpp"
#include "HlCommands.hpp"
#include "HlPreview.hpp"
#include "net/GuestFiles.hpp"
#include "net/GuestLoad.hpp"
#ifdef HLDS_CHILD
#include "net/AirDevice.hpp"
#endif
#include "Settings.hpp"
#include "data/CardLoader.hpp"
#include "data/KeyCache.hpp"
#include "data/LevelFile.hpp"
#include "data/ModelCache.hpp"
#include "data/RoomKeeper.hpp"
#include "data/SpriteCache.hpp"
#include "data/TextureCache.hpp"
#include "data/TextureStream.hpp"
#include "data/VramWriter.hpp"
#include "platform/HomePause.hpp"
#include "platform/NwCode.hpp"
#include "platform/NwSlots.hpp"
#include "platform/Rumble.hpp"
#include "platform/Slot2.hpp"
#include "game/Families.hpp"
#include "game/Game.hpp"
#include "game/GameApi.hpp"
#include "game/Input.hpp"
#include "game/Player.hpp"
#include "game/Think.hpp"
#include "game/SaveGame.hpp"
#include "game/Version.hpp"
#include "render/BottomScreen.hpp"
#include "render/Camera.hpp"
#include "render/ClipLog.hpp"
#include "render/LampCheck.hpp"
#include "render/DebugOverlay.hpp"
#include "render/WorldDraw.hpp"
#include "audio/DspAudio.hpp"
#include "audio/Sound.hpp"
#include "render/GpuStats.hpp"
#include "render/EffectDraw.hpp"
#include "render/MapCard.hpp"
#include "render/ProfileView.hpp"
#include "render/ModelDraw.hpp"
#include "render/HudDraw.hpp"
#include "render/FrameFreeze.hpp"
#include "render/BankD.hpp"
#include "render/ScreenFade.hpp"
#include "render/TopText.hpp"
#include "ui/Menu.hpp"
#include "ui/UiText.hpp"
#include "ui/TouchCanvas.hpp"

namespace hlrt
{
    int hwMathCheck(int count); // HwMathCheck.cpp
}

namespace
{
    /// Show why the game cannot start, and stop. Everything past this point
    /// reads data that is not there, so this is a dead end on purpose.
#ifdef HLDS_HEAP_TRACE
    /// The heap trace (Guard.hpp), to data/heaptrace.txt.
    template <class Write> void traceWrite(Write write)
    {
        if (std::FILE *out = std::fopen(global.dataPath("heaptrace.txt").c_str(), "a"))
        {
            write(out);
            std::fclose(out);
        }
    }
#else
    template <class Write> void traceWrite(Write) {}
#endif

    char loadingMap[32] = {};

    [[noreturn]] void haltWith(const char *l1, const char *l2, const char *l3)
    {
        // (A trace build: what was held when it stopped, and the load's peak.)
        traceWrite([&](std::FILE *out) {
            std::fprintf(out, "trace: HALTED: %s %s %s\n", l1, l2, l3);
            hlrt::guard::traceLoadEnd(out, loadingMap, "(halted)");
            hlrt::guard::traceDump(out, "as it halted", loadingMap);
        });
        // (The touch screen may not have been set up yet: this does it.)
        hlrt::bottomScreen.showFatal(l1, l2, l3);
        while (true)
            Global::waitVBlank();
    }

    std::string currentMap;
    // (loadingMap, above: the map being loaded, while it is -- for the screen
    // that says it did not fit: currentMap is still the one left.)
    /// A map loaded only to be photographed (takeAllPreviews): nothing of it
    /// is shown -- the curtain stays down, the touch screen says what is
    /// being done.
    bool quietLoad = false;
    /// A match's map: loaded as any, but not shown once it is -- the curtain
    /// stays down until every console has it (waitForGo).
    bool holdLoad = false;

#ifdef HLDS_CHILD
    /// Sent the game: what is said while there is nothing else to show.
    void guestSay(const char *l1, const char *l2)
    {
        // (Which it is running as: all that can be seen of it from here.)
        hlrt::bottomScreen.showProgress(global.twlChild ? "DSi mode, 16 MB" : "DS mode", l1, l2, 0, 0, false);
    }
    /// What is being taken from the host, how big and how fast, how far.
    void guestPage(const char *title, const char *step, int percent)
    {
        char note[64];
        const std::uint32_t length = hlrt::guest::airLength();
        const int rate = hlrt::guest::airRate();
        // (A stream that has stopped: where, for a photograph of the page.)
        if (hlrt::guest::airStalled(note, sizeof(note)))
            ;
        else if (length == 0)
            std::snprintf(note, sizeof(note), "From the host");
        else if (rate == 0)
            std::snprintf(note, sizeof(note), "%lu KB from the host", static_cast<unsigned long>(length / 1024));
        else
            std::snprintf(note, sizeof(note), "%lu KB from the host, %d KB a second",
                          static_cast<unsigned long>(length / 1024), rate);
        hlrt::bottomScreen.showProgress(title, step, note, percent, 100, false, true);
    }
#if HLDS_WITH(OPFOR)
    void guestProgress(int percent) { guestPage("HALF-LIFE: OPPOSING FORCE", "Receiving the game", percent); }
#elif HLDS_WITH(DECAY)
    void guestProgress(int percent) { guestPage("HALF-LIFE: DECAY", "Receiving the game", percent); }
#else
    void guestProgress(int percent) { guestPage("HALF-LIFE DS", "Receiving the game", percent); }
#endif
    constexpr const char *kJoining = HLDS_WITH(DECAY) ? "JOINING THE MISSION" : "JOINING THE MATCH";
    void guestBaseProgress(int percent) { guestPage(kJoining, "Receiving the map's models and sounds", percent); }
    std::string guestMapName;
    /// A demo's save loaded: the map that comes is the save's, said as it
    /// comes. (DSi code: a DS plays no demo.)
    HL_FULL_CODE void guestMapIs(const char *map)
    {
        if (hlrt::netGame.demo() != 0)
            guestMapName = map;
    }
    /// What the host is told of this console's memory (KB): how far up it
    /// the heap reaches -- what the converter's guestPeak is measured
    /// against, which a DS's 4 MB and a DSi's 8 or 16 differ in -- and what
    /// of it is free now, in the lobby (said on the host's PLAYERS page).
    void guestSayRoom()
    {
        const struct mallinfo info = mallinfo();
        const std::uint32_t top = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(getHeapLimit()) - 0x02000000u);
        const std::size_t free = global.heapHeadroom() + info.fordblks;
        hlrt::netGame.sayRoom(top / 1024, static_cast<std::uint32_t>(free / 1024));
    }
    /// (From this console's own SD card, no host there.)
    HL_FULL_CODE void aloneMapProgress(int percent)
    {
        hlrt::bottomScreen.showProgress(hldata::netDemoTitle(hlrt::netGame.demo()), "Loading the map", "From the SD card", percent, 100,
                                        false, true);
    }
    void guestMapProgress(int percent)
    {
        if (hlrt::netGame.alone())
            return aloneMapProgress(percent);
        const char *besides = hlrt::guest::demoStep();
        const std::string step = besides != nullptr ? std::string(besides) : "Receiving " + guestMapName;
        const int demo = hlrt::netGame.demo();
        guestPage(demo != 0 ? hldata::netDemoTitle(demo) : kJoining, step.c_str(), percent);
    }
    /// Waited for, a frame at a time with the radio heard, until the match
    /// says this console is in the host's lobby (or `frames` pass).
    bool guestJoined(int frames)
    {
        for (int n = 0; n < frames; ++n)
        {
            Global::waitVBlank();
            hlrt::netGame.frame();
            if (hlrt::netGame.phase() == hlrt::NetGame::Phase::Lobby)
                return true;
            if (!hlrt::netGame.on())
                return false;
        }
        return false;
    }

    /// Sent the game: the host found -- the console that sent it, as the
    /// program's parameter says (HlNetAir.hpp); else, started some other
    /// way (an emulator's), any game near that lets consoles without the
    /// game in -- and, the first time, the game itself taken from it: its
    /// letters and pictures. Until then there is nothing else to do.
    void guestArrive(bool withGame)
    {
        hldata::NetDlParam param;
        bool sent = hlrt::guest::bootParam(param);
        // (The one that sent it, for a while: gone, whoever else is near.)
        for (int rounds = 0;; ++rounds)
        {
            sent = sent && rounds < 4;
            guestSay("Waiting for the host...", sent ? "Joining the console that sent the game."
                                                     : "Looking for a game to join.");
            bool in = false;
            if (sent)
            {
                // (Asked again every two seconds, for a while: the host
                // opens its game a moment after it has sent this one.)
                for (int tries = 0; tries < 8 && !in; ++tries)
                    in = hlrt::netGame.joinStarter() && guestJoined(120);
            }
            else if (hlrt::netGame.scan())
            {
                for (int n = 0; n < 120; ++n)
                    Global::waitVBlank();
                hlrt::NetGame::Found rooms[8];
                const int count = hlrt::netGame.found(rooms, 8);
                int best = -1;
                bool demoOnly = false;
                for (int i = 0; i < count; ++i)
                {
                    const hlrt::NetGame::Found &room = rooms[i];
                    // (A demo: for a console in DSi mode alone.)
                    if (room.room.version == hldata::kNetVersion && room.room.mode >= hldata::kNetModeDemoBase && !global.twlChild)
                    {
                        demoOnly = true;
                        continue;
                    }
                    if (room.room.version == hldata::kNetVersion && room.room.guests && room.players < room.most &&
                        (best < 0 || room.bars > rooms[best].bars))
                        best = i;
                }
                if (best < 0 && demoOnly)
                {
                    guestSay(hldata::netDemoRefusal(false), "The game near is a demo.");
                    for (int n = 0; n < 180; ++n)
                        Global::waitVBlank();
                }
                in = best >= 0 && hlrt::netGame.join(rooms[best].index) && guestJoined(600);
            }
            if (in && !withGame)
                return;
            if (in)
            {
                hlrt::guest::airWant(hldata::AirStream::Common);
                guestProgress(0);
                if (hlrt::guest::receiveAir(guestProgress))
                {
                    // (The letters at once, while they are there: the common
                    // stream's files go once the rest has read them.)
                    global.hasData = true;
                    hlrt::touchCanvas.loadFonts();
                    return;
                }
            }
            hlrt::netGame.leave();
            const char *why = hlrt::netGame.ended();
            guestSay(in ? "The host has gone quiet." : "No host found.", why[0] != 0 ? why : "Trying again...");
            for (int n = 0; n < 120; ++n)
                Global::waitVBlank();
        }
    }
#endif

    /// How many frames are handed to the hardware before the curtain goes
    /// up on a map: the first has then been on the screen for one, and the
    /// map has had a few frames to put itself in order. (Seen: the first
    /// map's first frames with a pale band across their top, which a
    /// curtain of two frames let through.)
    constexpr int curtainFrames()
    {
        return 12;
    }

    /// The picture of a multiplayer map for its card (HlPreview.hpp), the
    /// first time this console hosts a match on it: the map from where the
    /// game shows it between matches (its info_intermission; else where a
    /// player first comes in), the 3D alone -- no display, nothing in hand --
    /// drawn for a few frames behind the curtain, so that what is in view
    /// has its textures, then captured, shrunk, and kept in saves/previews/.
    void drawPreviewScene()
    {
        hlrt::worldDraw.applyFog();
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), hlrt::WorldDraw::kCull,
                       hlrt::worldDraw.polygonMode());
        hlrt::camera.apply();
        hlrt::worldDraw.draw();
    }
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
    /// takePreview's picture, as read off the screen: in the match overlay
    /// (build.py's OVERLAYS), the region's for as long as it is taken.
    alignas(4) std::uint16_t previewPixels[hldata::kPreviewWidth * hldata::kPreviewHeight] HL_OVL_BSS(match);
#endif

    HL_OVL_GATED void takePreview(const std::string &map)
    {
        // (The host's lobby's map cards: none in a program with no matches.)
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
        if (!global.hasFat)
            return;
        const std::string folder = global.savesDir() + hldata::kPreviewFolder;
        const std::string path = folder + map + ".hpv";
        // (Taken already, of this map as it is now: nothing to do.)
        if (hlrt::mapPictureCurrent(map, hlrt::level.view.header->crc32))
            return;
        const hldata::LevelView &view = hlrt::level.view;
        bool spawn = false;
        const hldata::EntityRecord *from = hldata::netIntermissionPoint(view, 0, spawn);
        if (from == nullptr)
            return;
        hlrt::Camera &camera = hlrt::camera;
        const hldata::fx pos[3] = {camera.pos[0], camera.pos[1], camera.pos[2]};
        const std::uint16_t yaw = camera.yaw;
        const std::int16_t pitch = camera.pitch;
        const bool held = hlrt::game.held.active;
        for (int i = 0; i < 3; ++i)
            camera.pos[i] = from->origin[i];
        if (spawn)
            camera.pos[2] += hldata::fxFromInt(28); // (the eye, over the middle)
        camera.yaw = from->angles[1];
        camera.pitch = static_cast<std::int16_t>(-static_cast<std::int16_t>(from->angles[0])); // (an entity's down is the view's up)
        camera.update();
        hlrt::game.held.active = false;
        hlrt::screenFade.curtainDown();
        for (int n = 0; n < 30; ++n)
        {
            NEA_WaitForVBL(NEA_UPDATE_TASKS);
            hlrt::textureStream.upload();
            hlrt::modelCache.apply();
            NEA_Process(drawPreviewScene);
            hlrt::textureStream.update(isDSiMode() ? 8192 : 4096);
        }
        NEA_Process(drawPreviewScene);
#if HL_OVL_COUNT > 0
        hlrt::ovl::load(hlrt::ovl::Id::Match);
#endif
        HL_OVL_GATE(Match);
        auto &pixels = previewPixels;
        if (hlrt::frameFreeze.capturePreview(pixels))
        {
            mkdir(global.savesDir().c_str(), 0777);
            mkdir(folder.c_str(), 0777);
            hldata::PreviewHeader header;
            hldata::previewHeader(header);
            header.mapVersion = hldata::previewMapVersion(hlrt::level.view.header->crc32);
            if (std::FILE *file = std::fopen(path.c_str(), "wb"))
            {
                const bool ok = std::fwrite(&header, sizeof(header), 1, file) == 1 &&
                                std::fwrite(pixels, sizeof(pixels), 1, file) == 1;
                if (std::fclose(file) != 0 || !ok)
                    std::remove(path.c_str());
            }
        }
        for (int i = 0; i < 3; ++i)
            camera.pos[i] = pos[i];
        camera.yaw = yaw;
        camera.pitch = pitch;
        camera.update();
        hlrt::game.held.active = held;
        if (!quietLoad && !holdLoad)
            hlrt::screenFade.curtainUp(curtainFrames());
#else
        (void)map;
#endif
    }

    /// A line in perf.txt about the map being played: what the hardware made
    /// of it (GpuStats).
    void logPerformance()
    {
        if (!perfLogging())
            return;
        hlrt::gpuStats.writeLog(currentMap.c_str(), "1P");
#ifdef HLDS_PROFILE
        // The ARM7's sound, still going: its blocks so far (2 ms each),
        // what it last said it was doing, and its blocks late.
        if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
        {
            std::fprintf(log, "arm7: sound blocks %lu, where %lu, late %lu, stack %lu, irq stack %lu, wifi stack %lu\n",
                         static_cast<unsigned long>(hlrt::arm7Audio.blocksDone()),
                         static_cast<unsigned long>(hlrt::arm7Audio.where()),
                         static_cast<unsigned long>(hlrt::arm7Audio.late()),
                         static_cast<unsigned long>(hlrt::arm7Audio.stackUsed()),
                         static_cast<unsigned long>(hlrt::arm7Audio.irqStackUsed()),
                         static_cast<unsigned long>(hlrt::arm7Audio.wifiStackUsed()));
            std::fclose(log);
        }
#endif
#ifndef HLDS_CHILD
        // On a DSi, the hot code in NWRAM, or why not.
        if (isDSiMode())
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                if (hlrt::nwcode::functions() != 0)
                    std::fprintf(log, "nwcode: %d functions, %lu bytes in NWRAM\n", hlrt::nwcode::functions(),
                                 static_cast<unsigned long>(hlrt::nwcode::bytes()));
                else
                    std::fprintf(log, "nwcode: none (%s)\n",
                                 hlrt::nwcode::notWhy() != nullptr ? hlrt::nwcode::notWhy() : "not tried");
                std::fclose(log);
            }
        }
        // On a DSi, the world's display list over that map: where it was,
        // its size a pass (words, mean and most), the passes that filled it,
        // and the time spent putting it together and handing it over.
        const hlrt::WorldDraw::ListStats &list = hlrt::worldDraw.listStats();
        if (list.on && list.passes != 0)
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                std::fprintf(log, "world list: %s, passes %lu, words mean %lu most %lu, wraps %lu, us a pass %lu\n",
                             list.inNwram ? "nwram" : "main", static_cast<unsigned long>(list.passes),
                             static_cast<unsigned long>(list.words / list.passes),
                             static_cast<unsigned long>(list.most), static_cast<unsigned long>(list.wraps),
                             static_cast<unsigned long>(
                                 systemCounterTicksToUsec(static_cast<std::uint32_t>(list.ticks / list.passes))));
                std::fclose(log);
            }
        }
#endif
        // With the DSi's DSP in use, how it got on over that map.
        if (hlrt::sound.extended())
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                // (Ran short: the speakers' port; at the limit: what the room
                // added was too loud for its quarter of the speakers; lag put
                // right: the send found empty, or read too near or far
                // behind -- a few at the start.)
                std::fprintf(log, "dsp: ran short %lu, at the limit %lu, lag put right %lu\n",
                             static_cast<unsigned long>(hlrt::dspAudio.dry()),
                             static_cast<unsigned long>(hlrt::dspAudio.clipped()),
                             static_cast<unsigned long>(hlrt::dspAudio.slips()));
                // (The ARM9's side: at 4 ms, 250 calls and 11901 words a
                // second; "made" is what the ARM7 sent, the same unless its
                // mix was held.)
                const hlrt::DspFeedCounts feed = hlrt::dspAudio.feedCounts();
                std::fprintf(log,
                             "dsp feed: %lu ms, calls %lu (fallen behind %lu), words %lu, made %lu; "
                             "the DSP's loudest heard %d, its pairs a second %lu\n",
                             static_cast<unsigned long>(feed.ms), static_cast<unsigned long>(feed.calls),
                             static_cast<unsigned long>(feed.caught),
                             static_cast<unsigned long>(feed.words), static_cast<unsigned long>(feed.made),
                             hlrt::dspAudio.heardMost(), static_cast<unsigned long>(hlrt::dspAudio.tickRate()));
                std::fprintf(log, "dsp send: written to %u, the DSP has %u, read to %u, most behind %u\n", feed.ours,
                             feed.theirs, feed.read, feed.most);
                std::fclose(log);
            }
        }
    }

    /// What play takes of the heap past what a map's load left, at most, on
    /// the maps that take the most (weapons' skins, the people and monsters
    /// loaded when first met, sounds read when first played), and a margin:
    /// kept back from the streamer's copies (TextureStream::makeCopies).
    /// (Measured on a DS, 2026-11-06, walking among the people and taking up
    /// every weapon: 121 KB at most, on maps with room for their sounds,
    /// which are read when first played; 5 KB where there was not.)
    constexpr std::size_t kPlayReserve = 160 * 1024;

    /// The heap as the last map was let go, before this one was read
    /// (perf.txt's room line): what a map has to fit in.
    struct BeforeMap
    {
        std::uint32_t live = 0;
        std::uint32_t free = 0;
    };
    BeforeMap beforeMap;
    /// The heap held after each part of the load (perf.txt's room line):
    /// the level, the textures, the models, the game, with what the map
    /// took judged part by part.
    struct LoadLive
    {
        std::uint32_t families = 0, level = 0, textures = 0, models = 0, game = 0;
    };
    LoadLive loadLive;

    /// At the end of a map's load (perf.txt): how much room the heap has
    /// left, and what of the map's sounds could be had.
    void writeLoadRoom(const char *map)
    {
        const hlrt::guard::HeapRoom room = hlrt::guard::heapRoom();
        const hlrt::StreamStats st = hlrt::textureStream.stats();
        const hlrt::Sound::LoadStats &snd = hlrt::sound.loadStats();
        // (Before the file is opened: opening it may itself take the room.)
        const hlrt::guard::ReserveState reserve = hlrt::guard::reserveState();
        std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a");
        if (log == nullptr)
            return;
        // (How the map's archive seeks: in many pieces on the card, slowly.)
        char seek[40] = "";
#ifndef HLDS_CHILD
        NEA_NpacSeek info{};
        if (NEA_NpacSeekInfo("map", &info) == 0)
            std::snprintf(seek, sizeof(seek), "; seek %s, %ld piece(s)", info.fast ? "fast" : "SLOW",
                          static_cast<long>(info.fragments));
#endif
        std::fprintf(log, "room: %s top %lu, largest hole %lu, %lu in holes; copies %d (%d KB); sounds %s%d of %d, "
                          "%d not tried for room, %d failed, %d in the Pak (%d better, %lu KB of it used, level %lu KB, %lu KB kept)%s; reserve %s; "
                          "before the map live %lu, free %lu, now live %lu; families %s%s%s (live after %lu); "
                          "live after level %lu, textures %lu, models %lu (files %lu, skins %lu, keys kept %lu, "
                          "MISSING %d), game %lu%s\n",
                     map, static_cast<unsigned long>(room.top), static_cast<unsigned long>(room.largestHole),
                     static_cast<unsigned long>(room.inHoles), st.copies, st.copiesKb,
                     snd.tableFailed ? "NONE (no room for their list), " : "", snd.loaded, snd.kept,
                     snd.skippedRoom, snd.failed, snd.inPak, snd.twinsInPak,
                     static_cast<unsigned long>(hlrt::slot2::used() / 1024),
                     static_cast<unsigned long>(hlrt::level.pakBytes() / 1024),
                     static_cast<unsigned long>(hlrt::slot2::kept() / 1024), seek,
                     reserve.letGoLoad > 0 ? "LET GO in the load" : (reserve.held ? "held" : "none"),
                     static_cast<unsigned long>(beforeMap.live), static_cast<unsigned long>(beforeMap.free),
                     static_cast<unsigned long>(hlrt::guard::liveBytes()),
                     (hlrt::families::loaded() & hldata::familyBit(hldata::kFamilyBoss)) ? "boss " : "",
                     (hlrt::families::loaded() & hldata::familyBit(hldata::kFamilyMilitary)) ? "military " : "",
                     (hlrt::families::loaded() & hldata::familyBit(hldata::kFamilyNet)) ? "net" : "",
                     static_cast<unsigned long>(loadLive.families), static_cast<unsigned long>(loadLive.level),
                     static_cast<unsigned long>(loadLive.textures), static_cast<unsigned long>(loadLive.models),
                     static_cast<unsigned long>(hlrt::modelCache.fileBytes()),
                     static_cast<unsigned long>(hlrt::modelCache.skinBytes()),
                     static_cast<unsigned long>(hlrt::keyCache.bytes()), hlrt::modelCache.missing(),
                     static_cast<unsigned long>(loadLive.game), hlrt::room::lean() ? "; LEAN (second try)" : "");
        std::fclose(log);
    }

#ifndef HLDS_CHILD
    /// A try at a map's load that ran short of memory (perf.txt), `at` the
    /// step: the heap then, and what was held after each part before it
    /// (0: not reached) -- where a DS's map stops, as a player can send it.
    void writeNoRoom(const char *map, const char *at)
    {
        const hlrt::guard::HeapRoom room = hlrt::guard::heapRoom();
        std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a");
        if (log == nullptr)
            return;
        std::fprintf(log, "noroom: %s at %s%s; top %lu, largest hole %lu, %lu in holes; before the map live %lu, "
                          "free %lu, now live %lu; live after families %lu, level %lu, textures %lu, models %lu "
                          "(MISSING %d); level block %lu, ds cut %u\n",
                     map, at, hlrt::room::lean() ? " (lean)" : "", static_cast<unsigned long>(room.top),
                     static_cast<unsigned long>(room.largestHole), static_cast<unsigned long>(room.inHoles),
                     static_cast<unsigned long>(beforeMap.live), static_cast<unsigned long>(beforeMap.free),
                     static_cast<unsigned long>(hlrt::guard::liveBytes()),
                     static_cast<unsigned long>(loadLive.families), static_cast<unsigned long>(loadLive.level),
                     static_cast<unsigned long>(loadLive.textures), static_cast<unsigned long>(loadLive.models),
                     hlrt::modelCache.missing(), static_cast<unsigned long>(hlrt::level.sizeBytes()),
                     static_cast<unsigned>(hlrt::level.dsCut()));
        std::fclose(log);
    }
#endif

#if defined(HLDS_DEBUG_BUILD) && !defined(HLDS_CHILD)
    /// A debug build: an archive that seeks the slow way (in more pieces on
    /// the card than its fast-seek table may hold) is said on the screen.
    void warnSlowSeek()
    {
        static char text[96];
        for (const NEA_NpacSeek *seek : {&global.mapSeek, &global.commonSeek})
        {
            if (seek->fast || seek->state == NEA_NPAC_SEEK_NOT_FAT)
                continue;
            std::snprintf(text, sizeof(text), "SLOW CARD READS: %s in %ld pieces\ncopy maps/ to a fresh card",
                          seek == &global.mapSeek ? "map" : "common", static_cast<long>(seek->fragments));
            hlrt::topText.announce(text, 10000);
            return;
        }
    }

    /// A development build (HLDS_DEV), with debug_reopen.txt on the card: a read of the map's
    /// archive is made to fail once at the end of the load, so that NEA
    /// opens it again as it does after a card's failed read in play; what
    /// that took of the heap, at most and after, goes to perf.txt. (Then
    /// play's own measure starts again.)
    void measureReopen(const char *map)
    {
#ifndef HLDS_DEV
        (void)map;
        return;
#endif
        std::FILE *flag = std::fopen(global.dataPath("debug_reopen.txt").c_str(), "r");
        if (flag == nullptr)
            return;
        std::fclose(flag);
        NEA_NpacMember member;
        if (NEA_NpacMemberFind(global.mapPath("level.0").c_str(), &member) != 0)
            return;
        alignas(4) static std::uint8_t probe[64];
        const std::uint32_t before = hlrt::guard::liveBytes();
        hlrt::guard::markPlay();
        NEA_NpacFailReads(1);
        const bool read = NEA_NpacMemberRead(&member, 0, probe, sizeof(probe)) == 0;
        const std::uint32_t rise = hlrt::guard::playRise();
        const std::uint32_t after = hlrt::guard::liveBytes();
        hlrt::guard::markPlay();
        NEA_NpacSeek seek{};
        NEA_NpacSeekInfo("map", &seek);
        if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
        {
            std::fprintf(log, "reopen: %s read %s; live %lu before, %lu after, at most %lu more; fast seek %s, "
                              "opened again %lu time(s)\n",
                         map, read ? "right" : "FAILED", static_cast<unsigned long>(before),
                         static_cast<unsigned long>(after), static_cast<unsigned long>(rise), seek.fast ? "on" : "off",
                         static_cast<unsigned long>(seek.plain_reopens));
            std::fclose(log);
        }
    }
#endif

    /// As a map is left (perf.txt): how far play took the heap past what
    /// its load left (guard::playRise), what is held now and what room is
    /// left, and whether the release reserve had to be let go in play.
    /// (Not in the Download Play child: it has no room, and no card.)
    void writePlayRoom(const char *map)
    {
#ifdef HLDS_CHILD
        (void)map;
#else
        const hlrt::guard::HeapRoom room = hlrt::guard::heapRoom();
        const hlrt::guard::ReserveState reserve = hlrt::guard::reserveState();
        const std::uint32_t rise = hlrt::guard::playRise();
        const std::uint32_t live = hlrt::guard::liveBytes();
        std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a");
        if (log == nullptr)
            return;
        const hlrt::room::Counts given = hlrt::room::counts();
        std::fprintf(log, "play: %s rise %lu, live %lu, top %lu, largest hole %lu; reserve %s (%lu, last %lu bytes); "
                          "ds cut %u, geometry pages read %lu; keys apart %d models, clips read %lu (%lu KB), %lu failed; "
                          "keys in the Pak %lu KB; given up: %s, sounds let go %u, reserve taken back %u\n",
                     map, static_cast<unsigned long>(rise), static_cast<unsigned long>(live),
                     static_cast<unsigned long>(room.top), static_cast<unsigned long>(room.largestHole),
                     reserve.letGoPlay > 0 ? "LET GO in play" : (reserve.held ? "held" : "none"),
                     static_cast<unsigned long>(reserve.letGoPlay), static_cast<unsigned long>(reserve.lastAsked),
                     static_cast<unsigned>(hlrt::level.dsCut()), static_cast<unsigned long>(hlrt::level.gxPagesRead()),
                     hlrt::keyCache.models(), static_cast<unsigned long>(hlrt::keyCache.reads()),
                     static_cast<unsigned long>(hlrt::keyCache.readBytes() / 1024),
                     static_cast<unsigned long>(hlrt::keyCache.failed()),
                     static_cast<unsigned long>(hlrt::keyCache.pakBytes() / 1024), given.lean ? "LEAN" : "full",
                     static_cast<unsigned>(given.soundsLetGo), static_cast<unsigned>(given.reserveTaken));
        std::fclose(log);
#endif
    }

#ifdef HLDS_PROFILE
    /// Where a load went: a line in perf.txt, a stage at a time, in
    /// milliseconds. (The card's share of each can only be judged on a card.)
    struct LoadClock
    {
        static constexpr int kStages = 12;
        const char *names[kStages] = {};
        std::uint32_t ms[kStages] = {};
        int count = 0;
        std::uint32_t last = hlrt::DebugLog::Perf::now();

        void mark(const char *name)
        {
            const std::uint32_t now = hlrt::DebugLog::Perf::now();
            if (count < kStages)
            {
                names[count] = name;
                // (The timer counts the 33.5 MHz bus clock.)
                ms[count++] = static_cast<std::uint32_t>((std::uint64_t(now - last) * 2u) / 67000u);
            }
            last = hlrt::DebugLog::Perf::now();
        }
        void write(const char *map)
        {
            std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a");
            if (log == nullptr)
                return;
            std::uint32_t total = 0;
            std::fprintf(log, "load: %s", map);
            for (int i = 0; i < count; ++i)
            {
                std::fprintf(log, " %s %lu", names[i], static_cast<unsigned long>(ms[i]));
                total += ms[i];
            }
            std::fprintf(log, " = %lu ms (check %lu), heap %lu\n", static_cast<unsigned long>(total),
                         static_cast<unsigned long>(hlrt::level.checkMs),
                         static_cast<unsigned long>(global.heapHeadroom()));
            std::fclose(log);
        }
    };
#else
    struct LoadClock
    {
        void mark(const char *) {}
        void write(const char *) {}
    };
#endif

    /// The match over: the view is where the map is shown from, whatever the
    /// player was doing. Before the frame is drawn.
    void holdIntermissionView()
    {
        if (!hlrt::netGame.playing() || !hlrt::netGame.match().over)
            return;
        bool spawn = false;
        const hldata::EntityRecord *from =
            hldata::netIntermissionPoint(hlrt::level.view, hlrt::netGame.match().endDraw, spawn);
        if (from == nullptr)
            return;
        hlrt::Camera &camera = hlrt::camera;
        for (int i = 0; i < 3; ++i)
            camera.pos[i] = from->origin[i];
        if (spawn)
            camera.pos[2] += hldata::fxFromInt(28);
        camera.yaw = from->angles[1];
        camera.pitch = static_cast<std::int16_t>(-static_cast<std::int16_t>(from->angles[0]));
        camera.update();
    }

    // What is on the touch screen when a match is over, and for a vote before
    // the first: the scores, the vote, and what is touched of them.
    int scoresShown = -1, voteShown = -1;
    bool touchWas = false, voteWaitShown = false, voteResultShown = false;
    void endScreensReset()
    {
        scoresShown = voteShown = -1;
        voteWaitShown = false;
        hlrt::netGame.setVoteShown(false);
    }
    /// (The gate of the match overlay's screens: BottomScreen.cpp.)
    HL_OVL_GATED void endScreens()
    {
#if HLDS_WITH(NET)
#if HL_OVL_COUNT > 0
        hlrt::ovl::load(hlrt::ovl::Id::Match);
#endif
        HL_OVL_GATE(Match);
        const hldata::NetMatch &match = hlrt::netGame.match();
        // The stylus: the host's LOBBY, or what is on the vote's pages.
        const bool touch = (keysHeld() & KEY_TOUCH) != 0;
        touchPosition at{};
        if (touch)
            touchRead(&at);
#ifndef HLDS_CHILD
        if (touch && !touchWas && hlrt::netGame.isHost() && hlrt::bottomScreen.lobbyButtonAt(at.px, at.py))
            hlrt::netGame.sendAllToLobby();
#endif
        touchWas = touch;
        if (hlrt::netGame.votePage())
        {
            if (voteShown == -1)
            {
                hlrt::bottomScreen.showVote();
                voteResultShown = false;
                voteShown = match.vote.stamp;
            }
            else if (match.vote.decided >= 0)
            {
                if (!voteResultShown)
                    hlrt::bottomScreen.showVoteResult();
                voteResultShown = true;
            }
            else
            {
                hlrt::bottomScreen.voteTouch(touch, at.px, at.py);
                if (voteShown != match.vote.stamp)
                {
                    hlrt::bottomScreen.voteUpdate();
                    voteShown = match.vote.stamp;
                }
                hlrt::bottomScreen.voteClock(hlrt::netGame.voteSecondsLeft());
            }
        }
        else if (match.over)
        {
            if (scoresShown != match.final.stamp)
            {
                scoresShown = match.final.stamp;
                hlrt::bottomScreen.showScores();
            }
        }
        else if (!voteWaitShown)
        {
            voteWaitShown = true;
            hlrt::bottomScreen.showMessage("NEXT MAP", "The vote is about to open");
        }
#endif
    }

    void drawScene()
    {
        // NEA leaves all four lights on and the modelview at identity. The
        // world is lit by its vertex colours: no lights.
        hlrt::worldDraw.applyFog();
        NEA_PolyFormat(31, 0, static_cast<NEA_LightEnum>(0), hlrt::WorldDraw::kCull,
                       hlrt::worldDraw.polygonMode());
        hlrt::camera.apply();
        // (The match over: nothing in hand. It is back with the next map.)
        const bool held = hlrt::game.held.active;
        if (hlrt::netGame.playing() && hlrt::netGame.match().over)
            hlrt::game.held.active = false;
        hlrt::worldDraw.draw();
        hlrt::game.held.active = held;
#if HLDS_WITH(OPFOR) || HLDS_WITH(HUNGER)
        // The sniper rifle's sight, up: over all that, in place of the
        // crosshair.
        hlrt::hudDraw.drawScope();
#endif
#if HLDS_WITH(DECAY)
        // An alien slave's display.
        hlrt::hudDraw.drawSlave();
#endif
#if HLDS_WITH(OPFOR)
        // A map's own pictures on the screen (op4cp_park's points).
        hlrt::hudDraw.drawIcons();
#endif
        // A fade's colour, over all of it.
        hlrt::screenFade.drawQuad();
        // (Nor the display: the map, and the scores below it.)
        if (hlrt::netGame.playing() && hlrt::netGame.match().over)
            hlrt::hudDraw.clear();
        else
            hlrt::hudDraw.draw();
    }

    enum class LoadResult
    {
        Ok,
        NotOnCard, ///< nothing was touched: the game goes on where it is
        Failed,    ///< the old map is gone and the new one is not there
        /// ... for want of memory (loadTry only: loadLevel tries again, or
        /// says Failed)
        NoRoom,
    };

    /// Until what was last said on the touch screen gives way to the pad
    /// again (a blank count; 0: nothing is waiting to).
    std::uint32_t saidUntil = 0;
    void say(const char *line, const char *under = "")
    {
        hlrt::bottomScreen.showMessage(line, under);
        saidUntil = Global::vblanks() + 90;
    }

    /// A save the card would not take: said, with why (where the write
    /// stopped, and what the card said), and a line in perf.txt -- what a
    /// player can report.
    char notSaved[48] = "the card would not take it";
    void sayNotSaved(int slot)
    {
        const char *why = hlrt::SaveGame::whyFailed();
        std::snprintf(notSaved, sizeof(notSaved), "card refused: %s", why);
        say("COULD NOT SAVE", notSaved);
        if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
        {
            const struct mallinfo info = mallinfo();
            std::fprintf(log, "save failed: %s slot %d, %s, heap %lu\n", currentMap.c_str(), slot, why,
                         static_cast<unsigned long>(global.heapHeadroom() + info.fordblks));
            std::fclose(log);
        }
    }

    /// Load `name`, in place of whatever is loaded. With an `arrival` the
    /// player is put where it says; without, at the map's own start.
    ///
    /// The old map is let go BEFORE the new one is read: a DS has 4 MB and a
    /// map is a quarter of that, so two do not fit. That is why the one thing
    /// that can be checked first -- that the file is there and is a level of
    /// this version -- is.
    /// The game the map being left belongs to is over (a new game, a save
    /// loaded, the map begun again): the next loadLevel does not remember
    /// that map in the game's progress -- which is by then another game's.
    bool leavingAbandoned = false;
    /// The next loadLevel is the console's changelevel: what the player
    /// carries comes along (its Arrival), but it is no way out of the map --
    /// no achievement's journey, nothing stored to come back to, no save.
    bool consoleJump = false;

#ifdef HLDS_DEV
    /// (HLDS_DEV) Blocks held to make the heap smaller.
    struct DevHold
    {
        void *held[64];
        int count = 0;
    };
    /// `kb` of the heap held in `h`, in pieces of `piece` bytes (0: let go).
    void devHold(DevHold &h, int kb, std::uint32_t piece)
    {
        while (h.count > 0)
            std::free(h.held[--h.count]);
        if (kb <= 0)
            return;
        // (Not past what is free, which would take the last room the Guard
        // keeps.)
        const hlrt::guard::HeapRoom room = hlrt::guard::heapRoom();
        const std::uint32_t spare = room.top + room.inHoles;
        std::uint32_t want = static_cast<std::uint32_t>(kb) * 1024u;
        if (want + 16u * 1024u > spare)
            want = spare > 16u * 1024u ? spare - 16u * 1024u : 0;
        for (; want >= 1024 && h.count < 64; want = want > piece ? want - piece : 0)
        {
            void *block = std::malloc(want > piece ? piece : want);
            if (block == nullptr)
                break;
            h.held[h.count++] = block;
        }
    }
    /// (HLDS_DEV) debug_start.txt's twelfth number: so many KB of the heap
    /// held from the end of a map's load, as play takes them (lazy models,
    /// late sounds, speech), and let go with the map. A death tried on a
    /// heap as full as play leaves it, without playing. 0: let go.
    void devSqueeze(int kb)
    {
        // (In 8 KB pieces, as play's are.)
        static DevHold held;
        devHold(held, kb, 8192);
    }
    /// (HLDS_DEV) debug_start.txt's thirteenth number: so many KB of the heap
    /// held from just before each map's load, the old map gone, until the
    /// next -- a DS with that much less, to try what it gives up for room
    /// (RoomKeeper.hpp). 0: none.
    int devLoadSqueezeKb = 0;
    void devLoadSqueeze()
    {
        // (In 32 KB pieces, low on the heap: up to 2 MB.)
        static DevHold held;
        devHold(held, 0, 0);
        devHold(held, devLoadSqueezeKb, 32 * 1024);
    }
#endif

    /// Everything of the map being played let go: its sounds, its game, and
    /// what it has in video memory.
    void dropMap()
    {
        // Silence first: the sounds are the map's, and are played out of its
        // memory. (And the motor still.)
        hlrt::rumble::stop();
        hlrt::sound.unload();
        hlrt::sound.dropMatchWarning();
        hlrt::netGame.mapGone();
        hlrt::game.destroy();
        hlrt::worldDraw.destroy();
        hlrt::textureStream.end();
        hlrt::textureCache.destroy();
        hlrt::spriteCache.destroy();
        hlrt::modelCache.destroy();
        hlrt::effectDraw.dropSprays();
        hlrt::effectDraw.forgetMarks();
#ifndef HLDS_CHILD
        // (Its marks' sheet: left to the next map's load, it sat mid-heap
        // through the level change, parting the room its level needs.)
        hlrt::hudDraw.dropDecals();
#endif
        // (What the map kept in the Expansion Pak: its textures, its sounds.)
        hlrt::slot2::reset();
#ifdef HLDS_DEV
        devSqueeze(0);
#endif
        // (All of the map gone: anything that wrote where it should not
        // while it was played is found now, by its block.)
        hlrt::guard::check("map left");
    }

    /// (Sent the game: the map's stream heard and answered between the
    /// load's long steps.)
    /// Between the stages of a load: what goes on meanwhile kept going -- a
    /// console sent the game, its stream; one online, the relay (or each
    /// takes the other for gone while a map loads).
    void hearStream()
    {
#ifdef HLDS_CHILD
        hlrt::guest::hear();
#else
        hlrt::netrelay::keepAlive();
#endif
    }

#ifndef HLDS_CHILD
    bool saveOnArrival();
#endif

    /// When the map in play was up (Global::vblanks).
    std::uint32_t mapBeganAt = 0;
#if !defined(HLDS_CHILD) && defined(HLDS_DEV)
    /// (HLDS_DEV) debug_start.txt's "go" lines walk the maps: only their own ways out
    /// are taken, not one the player arrives standing in (where the go put
    /// them in the map left, the way back often is). `debugGoWay`: the way
    /// the go took in this map, -1 before it does.
    bool debugWalking = false;
    int debugGoWay = -1;
    /// ... and when the walk came into this map, and how many loads of it
    /// in a row: a map the game itself starts again and again (a
    /// player_loadsaved under where the walk put the player: c4a1a's
    /// deathfall) is one the walk leaves at its third load, saying LOOP.
    std::uint32_t debugGoArrivedAt = 0;
    char debugGoLastMap[32] = {};
    int debugGoLoads = 0;
    bool debugGoNow = false; ///< (the walk's next way, at once: a LOOP)
#endif

    /// The name of the map coming, on the bottom screen as it loads.
    void sayLoading(const char *name)
    {
#ifdef HLDS_CHILD
        // (Sent the game: the map comes as it is read -- how far, as it does.)
        (void)name;
        guestMapProgress(0);
#else
        // (The map's name, unless the player would rather not know it: a
        // match's always, everyone has to know where they are.)
        if (!quietLoad)
            hlrt::bottomScreen.showMessage("LOADING", settings.hideMapName && !hlrt::netGame.on() ? "" : name);
#endif
    }

    /// leaveLevel has let the map go and no map has been loaded since; and
    /// whether the last picture of it was kept on the screen.
    bool mapLeft = false;
    bool leftKept = false;

    /// The map in play let go, all of it, and the heap made ready for
    /// `name`, the map coming: the first half of loadLevel's work, done by
    /// itself where something must be read with the old map gone first --
    /// a save, on a death (loadSave). `changing`: left by a way out (kept,
    /// to come back to). True if the map left was so kept.
    bool leaveLevel(const char *name, bool changing)
    {
        std::snprintf(loadingMap, sizeof(loadingMap), "%s", name);
        // (A save still being written is of the map being left: finished
        // first, at once.)
        hlrt::SaveGame::finish();
        const bool wasLoaded = hlrt::level.loaded();
        // The last picture of the map being left stays on the screen while
        // this one loads, if there is one (FrameFreeze). Otherwise nothing of
        // the old picture is seen from here on: the hardware would go on
        // drawing it out of video memory, which is about to be written over.
        leftKept = wasLoaded && !hlrt::screenFade.curtained() && hlrt::frameFreeze.freeze();
        if (!leftKept)
            hlrt::screenFade.curtainDown();

        // What is broken in the map being left is noted first: it is still
        // broken if the player comes back. (Not a map of a game given up.)
        // And by a way out of it, all of it is kept, as it is, to come back
        // to (HlMapStore.hpp) -- not in a game between consoles, whose maps
        // begin afresh.
        bool stored = false;
        if (wasLoaded)
        {
            if (!leavingAbandoned)
                hlrt::game.rememberMap(hldata::nameHash(currentMap.c_str()));
            if (changing)
                achievements.leaving();
            if (changing && !hlrt::netGame.playing())
                stored = hlrt::SaveGame::leaveMap(currentMap, hlrt::level.view.header->crc32);
            if (perfLogging())
                writePlayRoom(currentMap.c_str());
            logPerformance();
        }
        leavingAbandoned = false;
        hlrt::gpuStats.beginMap();
        dropMap();
        // ... and its level, now: nothing reads it after this. (Let go only
        // as the next one was read, it held its block -- 357 KB, c1a3b's --
        // under all that came before that: the families, the archive. On a
        // DS it then left a hole the next level did not fit, and a level
        // change ran short where a fresh start did not: 2026-11-16, the heap
        // trace.)
        hlrt::level.unload();
        hlrt::game.settleVisited();
        hlrt::guard::renewReserve();
        // (A trace build: what is still held now that the old map is gone.)
        traceWrite([&](std::FILE *out) {
            hlrt::guard::traceDump(out,
                                   changing ? "level change, the old map gone"
                                   : wasLoaded ? "a map begun again, the old one gone"
                                               : "the first map since the title",
                                   name);
        });
        if (perfLogging())
        {
            const hlrt::guard::HeapRoom room = hlrt::guard::heapRoom();
            beforeMap = {hlrt::guard::liveBytes(), room.top + room.inHoles};
        }
        mapLeft = true;
        return stored;
    }

    /// Run by loadLevel with the game made and the player in it, before the
    /// sounds and the texture copies take what is left: a save's state laid
    /// over the map (loadSave). Null: none.
    using LayStep = void (*)();
    /// One try at a map's load (loadTry), and what the first found out for
    /// the second -- the old map let go by the first.
    struct LoadTry
    {
#ifndef HLDS_CHILD
        bool again = false; ///< the second: the old map already left
        bool lean = false;  ///< without what a DS short of room gives up (RoomKeeper.hpp)
#else
        static constexpr bool again = false, lean = false; // (one try only)
#endif
        bool changing = false;
        bool stored = false;
        bool kept = false;
        std::string left;
    };
#ifdef HLDS_CHILD
    // (One try only, in the child: loadLevel is this, as it was before.)
    [[gnu::always_inline]] inline
#endif
    LoadResult loadTry(const std::string &name, const hldata::Arrival *arrival, std::string &error, LayStep lay,
                       LoadTry &t)
    {
        hldata::LevelHeader header{};
        LoadClock clock;
        std::snprintf(loadingMap, sizeof(loadingMap), "%s", name.c_str());
        // (A save still being written is of the map being left: finished
        // first, at once.)
        hlrt::SaveGame::finish();
        // (A trace build: what this load takes is a generation of its own.)
        hlrt::guard::traceGeneration();
        hlrt::guard::traceLoadBegin();
#ifndef HLDS_CHILD
        hlrt::room::beginLoad(t.lean);
        loadLive = LoadLive();
#endif
        // (Short of memory: said in perf.txt, where.)
        auto noRoom = [&](const char *at)
        {
#ifndef HLDS_CHILD
            if (perfLogging())
                writeNoRoom(name.c_str(), at);
            // (A trace build: who holds the heap then.)
            traceWrite([&](std::FILE *out) { hlrt::guard::traceDump(out, "short of memory", name.c_str()); });
#else
            (void)at;
#endif
            return LoadResult::NoRoom;
        };
        if (!hlrt::Level::peekHeader(name, header))
        {
            leavingAbandoned = false;
            error = "Map not on the card:";
            return LoadResult::NotOnCard;
        }
        clock.mark("peek");
        if (!t.again)
        {
            sayLoading(name.c_str());
            t.changing = hlrt::level.loaded() && !leavingAbandoned && arrival != nullptr && !consoleJump;
            consoleJump = false;
            t.left = currentMap;
            // (Let go already if a save was read first: loadSave.)
            t.stored = !mapLeft && leaveLevel(name.c_str(), t.changing);
            mapLeft = false;
            t.kept = leftKept;
            leavingAbandoned = false;
#ifdef HLDS_DEV
            devLoadSqueeze();
#endif
        }
        const bool changing = t.changing;
        const std::string &left = t.left;
        const bool stored = t.stored;
        const bool kept = t.kept;
        // With no picture kept: the game's loading picture, on the screen
        // and left there while the map is read (video memory is empty just
        // now: there is room). That is the first load, and little else.
        if (!t.again && !kept && !quietLoad && hlrt::hudDraw.showLoading())
            hlrt::screenFade.curtainUp();

        // The game's families this map needs (Families.hpp): those of its
        // actors, of whoever came along, and the match's rules in a match;
        // those it needs not let go.
        auto takeFamilies = [&](const hldata::LevelHeader &of)
        {
            std::uint8_t families = hlrt::families::ofHeader(of);
            // (A DS: those of the map's own. A monster from next door whose
            // model it loads has its family there; one whose model it does
            // not stays behind, and its code would only take the heap.)
            for (int v = 0; arrival != nullptr && Global::hasRoom() && v < hldata::kMaxVisitors; ++v)
            {
                const hldata::GameFamily f =
                    hldata::familyOfKind(arrival->visitors[v].kind & hldata::kVisitorKind);
                if (arrival->visitors[v].model != 0 && f != hldata::kFamilyCore)
                    families |= hldata::familyBit(f);
            }
            // ... and, coming back to a map kept, of those who came into it
            // so before and are there still.
#ifndef HLDS_CHILD
            if (changing && Global::hasRoom() && !hlrt::netGame.playing())
            {
                const hldata::RunIndex &run = hlrt::SaveGame::runIndex();
                const int k = hldata::runFind(run, name.c_str());
                if (k >= 0)
                    families |= run.entries[k].families;
            }
#endif
            if (hlrt::netGame.on())
                families |= hldata::familyBit(hldata::kFamilyNet);
            // (One this game's program has not: the map is another game's,
            // whose people and rules are not in this program at all.)
            if ((families & ~hldata::kGameFamilies[hldata::activeGame]) != 0)
            {
                error = "Map made for another game.";
                return false;
            }
            const char *why = nullptr;
            const bool had = hlrt::families::want(families, &why);
            if (!had)
                error = why;
            loadLive.families = hlrt::guard::liveBytes();
            return had;
        };
#ifndef HLDS_CHILD
        // Loaded now, the old map gone and before anything of the new one, so
        // they sit low on the heap. (The lean try: after its level, whose
        // block comes first, before any hole the old map left.)
        if (t.lean)
        {
            const char *why = nullptr;
            hlrt::families::want(0, &why);
        }
        else if (!takeFamilies(header))
            return LoadResult::Failed;
#endif
        clock.mark("down");
#ifndef HLDS_CHILD
        hlrt::netrelay::keepAlive();
#endif
        // The map's archive in the place of the last one's: everything
        // from here to the end of the load is read out of it.
        if (!global.mountMap(name))
        {
            error = "Map not found on the card.";
#ifdef HLDS_CHILD
            // (A copy the card has spoilt: said, and copied again.)
            if (const char *why = global.guestCard ? hlrt::files::mapWhyNot() : nullptr)
                error = why;
#endif
            return LoadResult::Failed;
        }
#ifndef HLDS_CHILD
        // The display's pictures, in the map's overlay with its archive's
        // index (HudDraw.arm.cpp): first, while nothing of the map is on the
        // heap to be parted by the block they are read through. (The lean
        // try: after the level's block.)
        if (!t.lean)
            hlrt::hudDraw.loadPictures();
#endif
        if (!hlrt::level.load(error))
#ifndef HLDS_CHILD
            return hlrt::level.shortOfRoom() ? noRoom("level") : LoadResult::Failed;
#else
            return LoadResult::Failed;
#endif
#ifdef HLDS_CHILD
        // (Sent the game, the map's header is not known before the map is
        // read: its families after it, from the host -- the bosses and the
        // soldiers, to a demo's console; the match's rules are linked in.)
        if (!takeFamilies(*hlrt::level.view.header))
            return LoadResult::Failed;
#else
        if (t.lean)
        {
            hlrt::hudDraw.loadPictures();
            if (!takeFamilies(*hlrt::level.view.header))
                return LoadResult::Failed;
        }
#endif
        // The game's arrays for this level next, in one block, while the
        // heap is still in one piece: the rest of the load breaks it up.
        // (If there is no room even now, create says so below.)
        hlrt::game.reserve();
        // ... and the list of the map's sounds (with none, the map has no
        // sound at all: c1a3 on a DS, when it came last).
        hlrt::sound.prepare();
        clock.mark("level");
        loadLive.level = hlrt::guard::liveBytes();
#ifndef HLDS_CHILD
        hlrt::netrelay::keepAlive();
#endif
        // Textures before models: if video memory runs short it is a model
        // that goes without its skin, not a wall. Models before the game:
        // actors are set up from their models.
        // (Those that are not 4x4 in Bank D, from here on: BankD. The marks'
        // sheet there with them, the first time.)
        hlrt::bankD.enterPlay();
        hlrt::hudDraw.loadDecals();
        hlrt::modelDraw.forgetPoses();
#ifdef HLDS_CHILD
        // (A DSi sent the game: the water's runs, if it ripples. They come
        // after the marks' sheet in the stream, before the textures.)
        if (hldata::fullGuest())
            hlrt::level.setWater(settings.waterRipples());
        // (Sent the game, every texture is in video memory at once: the
        // weapon in hand has its slots first, or it is the one left bare.
        // A guest's weapons' skins are all of one size.)
        // (Not a map at full quality, which streams its textures as a card's
        // does -- from memory here -- and has its slots among them.)
        {
            bool streams = false;
            for (std::uint32_t t = 0; t < hlrt::level.view.textureCount; ++t)
                streams = streams || (hlrt::level.view.textures[t].flags & hldata::kTextureStreamed) != 0;
            if (!streams)
                hlrt::textureStream.reserveSkinSlots(hldata::kLazySkinTexels / 4);
        }
#endif
        bool made = hlrt::worldDraw.create() && hlrt::textureCache.create();
        clock.mark("tex");
        loadLive.textures = hlrt::guard::liveBytes();
        hearStream();
        made = made && hlrt::spriteCache.create();
        clock.mark("spr");
        made = made && hlrt::modelCache.create();
#ifndef HLDS_CHILD
        // (A DS: a model of the map's left out for want of room is someone
        // missing from it. Tried again lean, first: RoomKeeper.hpp.)
        if (made && !t.lean && hlrt::room::on() && hlrt::modelCache.shortOfRoom())
        {
            error = "Not enough memory for this map.";
            return noRoom("models");
        }
#endif
        if (made)
            hlrt::modelCache.loadCharacters();
        clock.mark("mdl");
        loadLive.models = hlrt::guard::liveBytes();
        hearStream();
        // What video memory has left is for the textures that stream.
        hlrt::textureStream.begin(kPlayReserve);
        clock.mark("stream");
        hearStream();
        hlrt::game.mapHash = hldata::nameHash(name.c_str());
        made = made && hlrt::game.create();
        hearStream();
        if (!made)
        {
            error = "Not enough memory for this map.";
            return noRoom(loadLive.textures == 0 ? "world or textures" : loadLive.models == 0 ? "sprites or models" : "game");
        }
        hlrt::worldDraw.setBrushStates(hlrt::game.brushStates());
        // Come back to by a way in: as it was left, if it was kept; else as
        // it begins, with what was broken in it broken. (Spoilt half-way by
        // the card: begun again.)
        const int laid = changing && !hlrt::netGame.playing()
                             ? hlrt::SaveGame::arriveMap(name, hlrt::level.view.header->crc32)
                             : 0;
        if (laid < 0)
        {
            hlrt::game.destroy();
            if (!hlrt::game.create())
            {
                error = "Not enough memory for this map.";
                return noRoom("game again");
            }
            hlrt::worldDraw.setBrushStates(hlrt::game.brushStates());
        }
        if (laid <= 0)
            hlrt::game.restoreMap(hldata::nameHash(name.c_str()));
#ifdef HLDS_PROFILE
        // (How the maps left are kept: stored as left, laid as come back to.)
        if (changing)
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                std::fprintf(log, "kept: %s %s; %s %s (%d kept)\n", left.c_str(), stored ? "stored" : "not stored",
                             name.c_str(),
                             laid > 0 ? (hlrt::game.storedMinds ? "laid back" : "laid back, minds afresh")
                                      : (laid < 0 ? "spoilt" : "fresh"),
                             static_cast<int>(hlrt::SaveGame::runIndex().count));
                std::fclose(log);
            }
        }
#endif
        (void)stored;
        currentMap = name;
        hlrt::debugOverlay.setMapName(currentMap.c_str());
        hlrt::input.dropWeaponList();
        // (The way out first: the chapter it ends is judged by the map left.)
        if (changing)
            achievements.travelled(left, name);
        achievements.attach(name, changing);
        if (changing)
            achievements.flush();

        // (What they carry of the later weapons comes along as the rest does:
        // it is not in the Arrival, which is as it always was.)
        const hldata::Arsenal carried = hlrt::player.arsenal;
        hlrt::player.spawn();
        if (arrival != nullptr)
        {
            // (Even with no landmark to put them by: what they carry is theirs.)
            hlrt::game.applyArrival(*arrival);
            hlrt::player.arsenal = carried;
            // Those who came along are not in the map they left, if it is
            // come back to.
            if (changing && !hlrt::netGame.playing())
                hlrt::SaveGame::landed(left, hlrt::game.placed());
        }
        clock.mark("game");
        loadLive.game = hlrt::guard::liveBytes();
        hearStream();
#ifndef HLDS_CHILD
        // Every new map is somewhere to come back to. Written here, with the
        // picture still and no sound yet: play and the music begin once the
        // card has done.
        const bool arrivalSaved = !changing || hlrt::netGame.playing() || saveOnArrival();
#ifdef HLDS_DEV
        // (HLDS_DEV) A death tried again and again (debug_start.txt) goes
        // back to a save, as in a game: the map begun first has one.
        if (!changing && hlrt::player.debugDieMs > 0 && !hlrt::netGame.playing())
        {
            static bool devSaved = false;
            if (!devSaved)
                devSaved = saveOnArrival();
        }
#endif
        clock.mark("save");
#endif
        // Only a way out takes the music along. (A save puts back its own,
        // next.)
        if (!changing)
            hlrt::sound.setMusic(-1, 0);
        // A save's state, while what play is kept for is free: the save is
        // read whole to be laid, and for a moment held twice. (Its music
        // held until the load is done, not begun under its card reads.)
        if (lay != nullptr)
        {
            hlrt::sound.holdMusic(true);
            lay();
            clock.mark("laid");
        }
        // (The lean try's too: play lets them go as it needs the room --
        // RoomKeeper.hpp.)
        hlrt::sound.load(kPlayReserve);
        clock.mark("snd");
#ifndef HLDS_CHILD
        hlrt::netrelay::keepAlive();
#endif
        // Last, from what is left past what play takes: the streamer's copies
        // of the pictures that change often. Then what play takes from here
        // is measured.
        hlrt::textureStream.makeCopies(kPlayReserve);
        clock.mark("copies");
        hlrt::sound.holdMusic(false);
        hlrt::guard::markPlay();
#ifdef HLDS_DEV
        devSqueeze(hlrt::player.debugSqueezeKb);
#endif
#ifndef HLDS_CHILD
        hlrt::room::beginPlay();
#endif
        clock.write(name.c_str());
        if (perfLogging())
            writeLoadRoom(name.c_str());
#if defined(HLDS_DEBUG_BUILD) && !defined(HLDS_CHILD)
        warnSlowSeek();
        measureReopen(name.c_str());
#endif
        if (hlrt::player.debugTrack >= 0)
        {
            hlrt::game.logic.musicRequest = hlrt::player.debugTrack;
            hlrt::player.debugTrack = -1;
        }
        if (!quietLoad && !holdLoad)
            hlrt::bottomScreen.showPad();
#ifndef HLDS_CHILD
        // (Said again: what was said while it was written has just gone.)
        if (!arrivalSaved)
            say("COULD NOT SAVE", notSaved);
#endif
        // Maps converted by an older converter still load, but without what
        // was fixed since in how a map is converted: said, once.
        static bool toldOld = false;
        if (header.version < hldata::kLevelVersion && !toldOld)
        {
            toldOld = true;
            say("OLD MAP DATA", "convert the game again for the latest fixes");
            saidUntil = Global::vblanks() + 300;
        }
        // Down again while the picture gives way to the map's first.
        hlrt::screenFade.curtainDown();
        hlrt::hudDraw.hideLoading();
        hlrt::frameFreeze.thaw();
        if (!quietLoad && !holdLoad)
            hlrt::screenFade.curtainUp(curtainFrames());
#ifdef HLDS_CHILD
        // (Sent the game: the map's stream has given its loaders all it had.
        // Nothing of it is read during play -- the weapons it kept, now
        // there, aside: the one in hand, if it could not be read before.)
        global.unmountMap();
        hlrt::modelCache.rewield();
        if (hlrt::netGame.demo() != 0)
            hlrt::guest::demoLoaded(hlrt::level.view);
#endif
        hlrt::guard::check("map loaded");
        traceWrite([&](std::FILE *out) { hlrt::guard::traceLoadEnd(out, name.c_str(), "loaded"); });
        mapBeganAt = Global::vblanks();
#if !defined(HLDS_CHILD) && defined(HLDS_DEV)
        debugGoWay = -1;
        if (std::strcmp(debugGoLastMap, name.c_str()) == 0)
            ++debugGoLoads;
        else
        {
            std::snprintf(debugGoLastMap, sizeof(debugGoLastMap), "%s", name.c_str());
            debugGoLoads = 1;
            debugGoArrivedAt = mapBeganAt;
        }
        if (debugWalking && debugGoLoads == 3)
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                std::fprintf(log, "go: LOOP in %s, %d loads\n", name.c_str(), debugGoLoads);
                std::fclose(log);
            }
            debugGoNow = true;
        }
#endif
        return LoadResult::Ok;
    }

    /// A map loaded (loadTry). A DS that has not the room for it lets go of
    /// what the first try made, and loads it once more, lean: without its
    /// lights that change and the debris of what breaks, its level's block
    /// taken first (RoomKeeper.hpp). Not in a match.
    LoadResult loadLevel(const std::string &name, const hldata::Arrival *arrival, std::string &error,
                         LayStep lay = nullptr)
    {
        LoadTry first;
        LoadResult result = loadTry(name, arrival, error, lay, first);
#ifndef HLDS_CHILD
        if (result == LoadResult::NoRoom && hlrt::room::on() && !hlrt::netGame.on())
        {
            dropMap();
            hlrt::level.unload();
            hlrt::guard::renewReserve();
            LoadTry lean = first;
            lean.again = true;
            lean.lean = true;
            result = loadTry(name, arrival, error, lay, lean);
            if (result == LoadResult::NoRoom)
                error = "Not enough memory for this map, even without its lights.";
        }
#endif
        return result == LoadResult::NoRoom ? LoadResult::Failed : result;
    }

#ifndef HLDS_CHILD
    /// A match begun, and this card without the host's map as the host has
    /// it: it is sent first, and shown as a console sent the game is shown
    /// its map. False if nothing is being sent.
    HL_TWL_CODE bool receiveHostMapTwl()
    {
#if HLDS_WITH(DECAY)
        static TWL_DATA const char kTitle[] = "JOINING THE MISSION";
#else
        static TWL_DATA const char kTitle[] = "JOINING THE MATCH";
#endif
        int percent = 0;
        char step[64], note[64];
        if (!hlrt::netGame.mapReceiving(percent, step, note))
            return false;
        int shown = -1;
        char shownStep[64] = "", shownNote[64] = "";
        do
        {
            if (percent != shown || std::strcmp(step, shownStep) != 0 || std::strcmp(note, shownNote) != 0)
            {
                shown = percent;
                std::memcpy(shownStep, step, sizeof(shownStep));
                std::memcpy(shownNote, note, sizeof(shownNote));
                hlrt::bottomScreen.showProgress(kTitle, step, note, percent, 100, false, true);
            }
            Global::waitVBlank();
            hlrt::sound.frame();
            hlrt::netGame.frame();
        } while (hlrt::netGame.mapReceiving(percent, step, note));
        return true;
    }
    bool receiveHostMap() { return isDSiMode() && receiveHostMapTwl(); }

    /// What is said (CHAT) in a match: the last two things, a line each, low
    /// on the picture, for five seconds after the last. `seen`: what was
    /// shown, as NetGame::chatStamp counts.
    HL_TWL_CODE void showChat(std::uint32_t &seen)
    {
        char lines[2 * 80];
        hlrt::netGame.chatLines(lines, static_cast<int>(sizeof(lines)), 2, seen);
        hldata::MessageRecord said{};
        said.x = -1;
        said.y = 200;
        said.effect = hldata::kMessageFade;
        said.colour = 31 | 31 << 5 | 31 << 10;
        said.fadeInMs = 100;
        said.holdMs = 5000;
        said.fadeOutMs = 600;
        hlrt::topText.show(said, lines);
    }

    /// Who is heard speaking (voice), faint in the top left corner while
    /// they speak. `shown`: who was shown (-1 nobody).
    HL_TWL_CODE void showSpeaking(int &shown)
    {
        const int who = hlrt::voice::speaking();
        if (who == shown)
            return;
        shown = who;
        static TWL_BSS char line[hldata::kNetTextBytes + 12];
        if (who < 0)
        {
            hlrt::topText.endNotice(300);
            return;
        }
        static TWL_DATA const char kSpeaking[] = "%s speaking";
        std::snprintf(line, sizeof(line), kSpeaking, hlrt::netGame.match().names[who]);
        hlrt::topText.notice(line);
    }

    /// The player's microphone muted, or live again (the room's
    /// microphones open), and said so at the top.
    HL_TWL_CODE void toggleMic()
    {
        hlrt::voice::setMuted(!hlrt::voice::muted());
        static TWL_DATA const char kOn[] = "Microphone on", kOff[] = "Microphone off";
        hlrt::topText.notice(hlrt::voice::muted() ? kOff : kOn);
        hlrt::topText.endNotice(1000);
    }
#endif

#if HLDS_WITH(NET)
    /// Who the crosshair is on, in a match, under it, as the game's status
    /// line says: in a match of teams a friend, with their health, or an
    /// enemy. Looked for every fourth frame; gone half a second after the
    /// crosshair leaves them.
    __attribute__((noinline, optimize("Os"))) void showAimed(bool inMatch)
    {
        static char line[hldata::kNetTextBytes + 24];
        static int shown = -1, health = -1, away = 0, frames = 0;
        if (!inMatch)
        {
            shown = -1;
            return;
        }
        if ((++frames & 3) != 0)
            return;
        const hldata::NetMatch &match = hlrt::netGame.match();
        int who = -1;
        // (From the eye, along the view: the camera's, as this frame drew.)
#if HLDS_WATCHES
        // (Watching: whoever is looked at.)
        if (hlrt::netGame.steppedOut())
            who = match.watched;
        else
#endif
        if (hlrt::player.state.health > 0)
            who = hldata::netAimedPlayer(hlrt::game.logic, match, hlrt::camera.pos, hlrt::camera.forward);
        if (who < 0)
        {
            // (Watching, and now flying: nobody is followed, at once.)
            if (shown >= 0 && (++away >= 8 || hlrt::netGame.steppedOut()))
            {
                hlrt::topText.endStatus(300);
                shown = -1;
            }
            return;
        }
        away = 0;
        const int team = match.profiles[match.me].team;
        const bool teams = match.rules.teams() && team != 0;
        const bool friendly = teams && match.profiles[who].team == team;
#if HLDS_WATCHES
        // (Watching: whoever is followed, with their health, on no side.)
        if (hlrt::netGame.steppedOut())
        {
            const int health100 = (hldata::netPlayer(match, who).flags & hldata::kNetAlive) != 0
                                      ? hldata::netPlayer(match, who).health
                                      : 0;
            // (The same line as last said, of the same player.)
            if (who == shown && health100 == health)
                return;
            shown = who;
            health = health100;
            std::snprintf(line, sizeof(line), "%s  Health: %d%%", match.names[who], health);
            hlrt::topText.status(line, static_cast<std::uint16_t>(31 | 20 << 5 | 4 << 10));
            return;
        }
#endif
        const int now = friendly ? hldata::netPlayer(match, who).health : -1;
        if (who == shown && now == health)
            return;
        shown = who;
        health = now;
        std::snprintf(line, sizeof(line), friendly ? "Friend: %s  Health: %d%%" : teams ? "Enemy: %s" : "%s",
                      match.names[who], now);
        // (A friend in green, an enemy in red; anyone, in a match without
        // teams, in the suit's amber.)
        hlrt::topText.status(line, static_cast<std::uint16_t>(friendly ? 10 | 31 << 5 | 10 << 10
                                                              : teams  ? 31 | 7 << 5 | 5 << 10
                                                                       : 31 | 20 << 5 | 4 << 10));
    }
#endif

#if HLDS_WITH(DECAY)
    /// A mission standing still (`held`): the sound stops with it, and whose
    /// console is not heard is said where the controls are -- unless the
    /// menu is there (`paused`), and again once it has been left.
    __attribute__((noinline, optimize("Os"))) void sayHeld(bool held, bool paused)
    {
        static bool was = false, said = false;
        if (held != was)
        {
            was = held;
            hlrt::sound.setPaused(held); // (the menu, left meanwhile, keeps to it)
            hlrt::input.dropWeaponList();
        }
        const bool say = held && !paused && hlrt::netGame.missionResult() == nullptr;
        if (say && !said)
        {
            char line[48];
            std::snprintf(line, sizeof(line), "WAITING FOR %s", hlrt::netGame.partnerName());
            hlrt::bottomScreen.showMessage(line, "The mission stands still until then");
        }
        else if (said && !held && !paused && !hlrt::netGame.match().over && hlrt::netGame.missionResult() == nullptr)
        {
            hlrt::bottomScreen.showPad();
        }
        said = say;
    }
#endif

    /// A match's map loaded, on any console: the others told (a client says
    /// it is ready), and the word to begin waited for, behind the curtain,
    /// the radio heard all the while -- then the match begins on all of
    /// them at once. False if it is not to (the host gave it up, or is gone,
    /// or nothing has come for three minutes): the map is to be let go.
    /// How long a client waits for the host to say go, once its map is loaded.
    constexpr int kGoWaitFrames = 75 * 60;

    bool waitForGo(const std::string &map)
    {
        // (Played by one: nobody to wait for.)
        const bool solo = hlrt::netGame.solo();
        // (The host: the map's picture, the first time, while the others
        // are still on their way.)
        if (hlrt::netGame.isHost())
            takePreview(map);
        hlrt::screenFade.curtainDown();
#ifdef HLDS_CHILD
        hlrt::bottomScreen.showProgress(kJoining, "Ready", "Waiting for the host to begin", 100, 100, false,
                                        true);
#else
        if (!solo)
            hlrt::bottomScreen.showMessage("WAITING", "for the others to load the map");
#endif
        hlrt::netGame.loadedMap();
        for (int n = 0; n < 3 * 60 * 60; ++n)
        {
            Global::waitVBlank();
            hlrt::sound.frame();
            hlrt::netGame.frame();
            if (!hlrt::netGame.on() || hlrt::netGame.cancelled())
                return false;
#ifdef HLDS_CHILD
            // Who another chose to be, on its way: taken, read, let go of.
            {
                hldata::AirHead air;
                if (hlrt::netGame.airAsked(air) && air.stream == hldata::AirStream::Character)
                {
                    hlrt::bottomScreen.showProgress(kJoining, "Ready", "Hearing who the others are", 100, 100, false, true);
                    if (hlrt::guest::receiveAir(nullptr))
                        hlrt::modelCache.loadCharacters();
                    hlrt::air::dropCharacters();
                    hlrt::bottomScreen.showProgress(kJoining, "Ready", "Waiting for the host to begin", 100, 100, false, true);
                }
            }
#endif
            // (The host may give it up from here too: B.)
            scanKeys();
            if (hlrt::netGame.isHost() && (keysDown() & KEY_B))
            {
                hlrt::netGame.abortMatch();
                hlrt::netGame.toLobbyFromLoad();
                return false;
            }
            if (hlrt::netGame.goAsked())
            {
                hlrt::netGame.mapLoaded();
                hlrt::bottomScreen.showPad();
                hlrt::screenFade.curtainUp(curtainFrames());
                return true;
            }
            // (A client: the host says go at most 30 s after its own map is
            // loaded. Much longer, it is not coming -- said so, rather than
            // left on this screen.)
            if (!hlrt::netGame.isHost() && n >= kGoWaitFrames)
            {
                hlrt::netGame.giveUp("The host did not start the match.");
                return false;
            }
        }
        hlrt::netGame.leave();
        return false;
    }
#ifdef HLDS_CHILD
    /// A demo's map loaded, all of it (it was sent with its bank).
    void demoReady()
    {
        hlrt::bottomScreen.showPad();
        hlrt::screenFade.curtainUp(curtainFrames());
    }
#endif

    /// HOST, on a card with multiplayer maps never photographed: each loaded
    /// in turn, behind the curtain, for its picture (takePreview), and let
    /// go -- what the lobby's map card shows, here and to the others. STOP
    /// on the touch screen (or B) ends it after the map being taken.
    void takeAllPreviews(const std::vector<std::string> &maps)
    {
        std::vector<std::string> todo;
        for (const std::string &map : maps)
        {
            if (!hlrt::mapPictureCurrent(map))
                todo.push_back(map);
        }
        std::string error;
        quietLoad = true;
        hlrt::screenFade.curtainDown();
        const int total = static_cast<int>(todo.size());
        for (int n = 0; n < total; ++n)
        {
            char step[64];
            std::snprintf(step, sizeof(step), "Taking %s", todo[n].c_str());
            hlrt::bottomScreen.showProgress("MAP PICTURES", step,
                                            HLDS_WITH(DECAY) ? "Taken once, for the missions' cards"
                                                             : "Taken once, for the lobby's map cards",
                                            n, total);
            hlrt::game.resetProgress();
            leavingAbandoned = true;
            if (loadLevel(todo[n], nullptr, error) == LoadResult::Ok)
                takePreview(todo[n]);
            else
            {
                // (Said, for a moment: a map this console cannot hold has no
                // picture -- it is asked again the next time. The card failing
                // to read: said for longer, and no more maps tried -- each
                // failed the same way after it, and the first one's words,
                // which piece and why, are the ones that tell what is wrong.)
                const bool card = error.find("could not be read from the card") != std::string::npos;
                hlrt::bottomScreen.showProgress("MAP PICTURES", todo[n].c_str(), error.c_str(), n + 1, total);
                for (int wait = 0; wait < (card ? 5 * 60 : 60) && !hlrt::BottomScreen::stopTouched(); ++wait)
                    Global::waitVBlank();
                if (card)
                {
                    if (hlrt::level.loaded())
                    {
                        dropMap();
                        hlrt::level.unload();
                    }
                    break;
                }
            }
            if (hlrt::level.loaded())
            {
                dropMap();
                hlrt::level.unload();
            }
            // (STOP, or B: those taken are kept, the rest are for next time.)
            scanKeys();
            if (hlrt::BottomScreen::stopTouched() || (keysHeld() & KEY_B))
                break;
        }
        hlrt::BottomScreen::stopDone();
        quietLoad = false;
        leavingAbandoned = false;
        hlrt::game.resetProgress();
    }

    /// The game as it is, into `slot` (a kSlot*). Said on the screen either
    /// way: that it was saved, or that the card would not take it. The
    /// game's own save (not `quiet`) is only begun here, and goes to the card
    /// a little every frame (stepSave) with a small sign in the corner of the
    /// top screen: the game goes on meanwhile. It is never said in the middle
    /// of the screen, even when it has to be written at once.
    bool saveNow(int slot, bool quiet = false);
#ifdef HLDS_CHILD
    /// All that is to be kept of a demo on its way: said while it goes.
    HL_FULL_CODE void demoSavingSaid()
    {
        hlrt::bottomScreen.showMessage("SAVING", hlrt::netGame.alone() ? "on the SD card" : "with the host");
        hlrt::guest::demoSent();
    }
    /// A demo's slot saved: with the host before play goes on, so that the
    /// slots are shown as they now are. (DSi code: a DS plays no demo.)
    HL_FULL_CODE void demoSlotSaved()
    {
        demoSavingSaid();
        hlrt::bottomScreen.showPad();
    }
#endif
    bool saveNow(int slot, bool quiet)
    {
#ifdef HLDS_CHILD
        if (hlrt::netGame.demo() == 0)
            return false; // (nowhere to keep it)
#endif
        if (!hlrt::level.loaded() || hlrt::player.noclip || hlrt::player.state.health <= 0)
            return false;
        hldata::SaveHeading heading = hlrt::game.heading(currentMap);
        // (When, by the console's clock, if it has the time.)
        const std::time_t now = std::time(nullptr);
        const std::tm *when = std::localtime(&now);
        if (when != nullptr && when->tm_year + 1900 >= 2005)
        {
            heading.year = static_cast<std::uint16_t>(when->tm_year + 1900);
            heading.month = static_cast<std::uint8_t>(when->tm_mon + 1);
            heading.day = static_cast<std::uint8_t>(when->tm_mday);
            heading.hour = static_cast<std::uint8_t>(when->tm_hour);
            heading.minute = static_cast<std::uint8_t>(when->tm_min);
        }
        // The game's own save, made in play, is written a step at a time --
        // but that holds the whole save in memory twice over while it is
        // (its state, then the file made of it). A DS, whose heap a map
        // fills, writes it at once instead, its state streamed to the card
        // as an arrival save is, unless the heap's top has three times the
        // map's state to spare. (A failed allocation there would halt.)
        bool stepwise = slot == hldata::kSlotAuto && !quiet;
#ifndef HLDS_CHILD
        if (stepwise && !global.isDSi)
        {
            constexpr std::uint32_t kSaveBesides = 16 * 1024; // the rest of a save: progress, the player
            const std::uint32_t state = hlrt::game.storedBytes() + kSaveBesides;
            stepwise = hlrt::guard::heapRoom().top >= 3u * state + 32u * 1024u;
        }
#endif
        if (stepwise)
        {
            if (hlrt::SaveGame::begin(hlrt::game.snapshot(currentMap), slot, heading))
            {
                hlrt::topText.notice("saving...");
                return true;
            }
            // (One is being written still: this one waits for nothing, it is
            // written at once.)
        }
        const bool saved = hlrt::SaveGame::writeGame(currentMap, slot, heading);
#ifdef HLDS_CHILD
        // (The host may be out of reach: nothing the player can do about it.)
        if (!saved)
            return false;
#endif
        if (!saved)
        {
            sayNotSaved(slot);
        }
        else if (slot == hldata::kSlotAuto)
        {
            // The game's own save is never said aloud: only ever the small
            // sign in the corner, however it was written.
            if (!quiet)
            {
                hlrt::topText.notice("saved");
                hlrt::topText.endNotice(1000);
            }
        }
        else if (!quiet)
        {
            say("SAVED");
        }
        return saved;
    }
    /// The game's own save, unless the player has turned it off. (Not for a
    /// demo a console was sent: its host keeps it, and it is how it goes on.)
    bool autosaving()
    {
        return settings.autosave || hlrt::netGame.demo() != 0;
    }
#ifndef HLDS_CHILD
    /// The maps left have changed (a way out, a new game, a load), and the
    /// game's own save only names them: made again, or, turned off, let go
    /// of, rather than listed with the maps gone from it.
    bool autosaveAgain()
    {
        if (autosaving())
            return saveNow(hldata::kSlotAuto, true);
        hlrt::SaveGame::dropNamedAuto();
        return true;
    }
    /// The saves of a map just come into, at once.
    bool saveOnArrival()
    {
        // (What saveNow would not save, for reasons of its own, is no failure.)
        if (hlrt::player.noclip || hlrt::player.state.health <= 0)
            return true;
        const bool arrival = saveNow(hldata::kSlotArrival, true);
        return autosaveAgain() && arrival;
    }
#endif
    /// When the player last fought (fired, or was hurt), and when the save
    /// being written began (Global::vblanks()).
    std::uint32_t lastFight = 0, saveBegan = 0;
    int lastHealth = 0;
    bool wasSaving = false;
#ifdef HLDS_PROFILE
    /// (Profiling: how the game went on while a save was written -- the
    /// passes it took, the longest gap between two, how many took 4 blanks
    /// or more -- said in perf.txt when it is done.)
    std::uint32_t saveLastPass = 0, saveLongest = 0, savePasses = 0, saveSlowPasses = 0;
    char saveWorst[96] = "";
    void noteSaveEnd(const char *how)
    {
        if (!perfLogging())
            return;
        if (std::FILE *out = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
        {
            std::fprintf(out,
                         "save: %s %s, %lu passes over %lu blanks, longest %lu blanks (%s), %lu of 4 or more, %s\n",
                         currentMap.c_str(), how, static_cast<unsigned long>(savePasses),
                         static_cast<unsigned long>(Global::vblanks() - saveBegan),
                         static_cast<unsigned long>(saveLongest), saveWorst, static_cast<unsigned long>(saveSlowPasses),
                         global.isDSi && !global.cardOnArm9() ? "on its thread" : "in the frame");
            std::fclose(out);
        }
    }
#endif

    /// Once a frame: a step of the save being written, if one is. Where the
    /// card's writes stop the game, its last part waits for a quiet moment:
    /// the game paused, or three seconds without a fight -- ten at most.
    void stepSave(bool paused)
    {
        const std::uint32_t now = Global::vblanks();
        if (hlrt::input.attack || hlrt::input.second || hlrt::player.state.health < lastHealth)
            lastFight = now;
        lastHealth = hlrt::player.state.health;
        if (!hlrt::SaveGame::busy())
        {
            wasSaving = false;
            return;
        }
        if (!wasSaving)
        {
            saveBegan = now;
#ifdef HLDS_PROFILE
            saveLastPass = now;
            saveLongest = savePasses = saveSlowPasses = 0;
            saveWorst[0] = 0;
#endif
        }
        wasSaving = true;
#ifdef HLDS_PROFILE
        {
            const std::uint32_t gap = now - saveLastPass;
            if (gap > saveLongest)
            {
                saveLongest = gap;
                hlrt::DebugLog::Perf::worstSections(saveWorst, sizeof(saveWorst));
            }
            saveSlowPasses += gap >= 4 ? 1 : 0;
            ++savePasses;
            saveLastPass = now;
        }
#endif
        constexpr std::uint32_t kCalm = 3 * 60, kLongest = 10 * 60;
        const bool quiet = paused || now - lastFight >= kCalm || now - saveBegan >= kLongest;
        switch (hlrt::SaveGame::step(quiet))
        {
        case hldata::SaveWriter::Result::Busy:
            break;
        case hldata::SaveWriter::Result::Done:
            hlrt::topText.notice("saved");
            hlrt::topText.endNotice(1000);
#ifdef HLDS_PROFILE
            noteSaveEnd("done");
#endif
            break;
        case hldata::SaveWriter::Result::Failed:
            hlrt::topText.endNotice(0);
            sayNotSaved(hldata::kSlotAuto);
#ifdef HLDS_PROFILE
            noteSaveEnd("failed");
#endif
            break;
        }
    }

    /// What a death goes back to, and when the game last went back.
    hldata::DeathLoop deathLoop;
    std::uint32_t wentBack = 0;

    /// A game begun afresh (NEW GAME, a match, a demo): nothing of the last
    /// one's session comes along -- the COMMAND line's cheats and flight,
    /// the deaths counted, what the screens last said was held.
    void freshSession()
    {
        hlrt::game.cheats = hldata::Cheats();
        hlrt::game.crosshair = true;
        hlrt::player.noclip = false;
        deathLoop = hldata::DeathLoop();
        wentBack = 0;
        hlrt::hudDraw.forgetStatus();
        hlrt::bottomScreen.forgetStatus();
    }

    /// How loadSave went.
    enum class SaveLoad
    {
        Loaded,
        NotThere,   ///< no such save, or its map is not on the card: nothing touched
        Unreadable, ///< the map in play was let go (mapLeft), but the save would not read
    };

    /// (loadSave's: the save read again to be laid, in loadLevel.)
    hldata::SaveData saveBeingLaid; // not on the stack: it holds vectors of vectors
    /// (Its tens of kilobytes let go. Once, not at each place: a DS guest's
    /// program has not the room for the copies.)
    [[gnu::noinline]] void dropSaveBeingLaid() { saveBeingLaid = hldata::SaveData(); }
    int slotBeingLaid = -1;
    char mapBeingLaid[32] = {};

    /// Every door, trigger and actor as it was -- or, from a save that has
    /// not that (or not for this map as it is cooked now), the map as it
    /// begins with the player put back.
    void layBeingLaid()
    {
        hldata::SaveData &save = saveBeingLaid; // (empty: loadSave let it go)
        const bool again = hlrt::SaveGame::read(save, slotBeingLaid) && save.map == mapBeingLaid;
        if (again)
            hlrt::game.placeFromSave(save);
        if (!again || !hlrt::game.layState(save))
            say("LOADED", "the map from its beginning");
        dropSaveBeingLaid(); // (tens of kilobytes: not kept)
    }

#if HLDS_WITH(DECAY)
    /// A frame of a mission between two consoles: whether it is over, and
    /// what then. The host takes both on; the partner waits for it. Won, what
    /// each did is shown until the host goes on. True: this frame of the game
    /// ends here.
    __attribute__((noinline, optimize("Os"))) bool missionEnded(bool paused)
    {
        static bool shown = false, touchWas = false, asked = false;
        [[maybe_unused]] hldata::LogicWorld &w = hlrt::game.logic;
        const hldata::CoopResult *result = hlrt::netGame.missionResult();
        if (result == nullptr)
        {
            shown = asked = false;
#ifndef HLDS_CHILD // (a console sent the game is the partner)
            if (!hlrt::netGame.isHost())
                return false;
            const bool over = w.missionEndMs == 0;
            if (over && !w.missionWon)
            {
                hlrt::netGame.missionLost(currentMap.c_str());
                return true;
            }
            if (over || w.pendingChange >= 0 || w.endSection)
                hlrt::netGame.missionWon();
#endif
            return false;
        }
        if (paused)
        {
            shown = false; // (the menu has the touch screen)
            return false;
        }
        if (result->graded && !shown)
        {
            shown = true;
            hlrt::bottomScreen.showMission();
        }
        // Gone on with: CONTINUE, or A; at once, if there is nothing to see.
        touchPosition at{};
        const bool touch = (keysHeld() & KEY_TOUCH) != 0;
        if (touch)
            touchRead(&at);
        // (Pressed before the partner has it too: as soon as they do.)
        asked = asked || (keysDown() & KEY_A) != 0 || (touch && !touchWas && hlrt::BottomScreen::continueAt(at.px, at.py));
        touchWas = touch;
#ifndef HLDS_CHILD
        if (!hlrt::netGame.isHost() || !hlrt::netGame.missionMayGoOn() || (result->graded && !asked))
            return false;
        hlrt::sound.ui(hldata::kUiSoundPress, 127);
        hlrt::netGame.missionOver(hldata::decay::missionAfter(currentMap.c_str()));
        return true;
#else
        return false;
#endif
    }

    /// (The same, of a mission sent to this console as the host has it.)
    void layMission()
    {
        hldata::SaveData &save = saveBeingLaid;
        if (hlrt::netGame.missionSave(save))
        {
            hlrt::game.placeFromSave(save);
            if (hlrt::game.layState(save))
                hlrt::netGame.missionLaid();
        }
        dropSaveBeingLaid();
    }
#endif

    /// Go to where the save in `slot` says: its map begun, and the whole of
    /// its state laid over it. NotThere -- with nothing changed -- if there
    /// is none, or its map is not on the card.
    ///
    /// The map in play is let go before the save is read: read beside it
    /// (twice its size for a moment, the file and what is made of it), it
    /// took the last of a DS's heap, which play had filled -- a death there
    /// ended in "Not enough memory for this map" (2026-12-05).
    SaveLoad loadSave(std::string &error, int slot)
    {
        hldata::SaveData &save = saveBeingLaid;
        hldata::LevelHeader header{};
        // Known to be there, and its map, from the list of saves (in memory)
        // before anything is touched. (A console sent the game has no list:
        // its saves are the host's, fetched whole.)
#ifndef HLDS_CHILD
        if (slot < 0 || slot >= hldata::kSlotCount)
            return SaveLoad::NotThere;
        const hldata::SaveSlot &listed = hlrt::SaveGame::index().slots[slot];
        char named[sizeof(listed.heading.map) + 1] = {};
        std::memcpy(named, listed.heading.map, sizeof(listed.heading.map));
        if (listed.status != hldata::kSaveGood || !hlrt::Level::peekHeader(named, header))
            return SaveLoad::NotThere;
#else
        if (slot < 0)
            return SaveLoad::NotThere;
        const char *named = "";
#endif
        // (A trace build: what is held as a save is begun -- from the title,
        // or in play.)
        traceWrite([&](std::FILE *out) {
            hlrt::guard::traceDump(out, hlrt::level.loaded() ? "a save, in play, before it is read"
                                                             : "a save from the title, before it is read",
                                   "-");
        });
        // The map in play let go, all of it: not a way out, nothing of it
        // kept. (Let go already by a save before this one that would not
        // read. From the title there is none, and loadLevel does it all.)
        if (!mapLeft && hlrt::level.loaded())
        {
            sayLoading(named);
            leavingAbandoned = true;
            leaveLevel(named, false);
        }
        dropSaveBeingLaid();
        if (!hlrt::SaveGame::read(save, slot) || !hlrt::Level::peekHeader(save.map, header))
        {
            dropSaveBeingLaid();
            return SaveLoad::Unreadable;
        }
        hlrt::game.adoptProgress(save);
        // (The maps left on the way, as the save had them.)
        const bool folderChanged = hlrt::SaveGame::fromSave(slot, save, Global::vblanks() * 2654435761u + 1u);
        leavingAbandoned = true;
        const std::string map = save.map; // loadLevel changes currentMap, which this may be
#ifdef HLDS_CHILD
        if (hldata::fullGuest())
            guestMapIs(map.c_str());
#endif
        // (Whoever came into that map with the player comes into it again.)
        static hldata::Arrival came;
        const bool arrived = hlrt::Game::arrivalOf(save, came);
        // (Not held while the map loads -- tens of kilobytes of a DS's heap,
        // which the map is counted on having -- but read again once the game
        // is made, before play's room is taken: the load writes no save, so
        // the slot is as it was.)
        dropSaveBeingLaid();
        // (The maps' table, made where the save was read: settled low again.)
        hlrt::game.settleVisited();
        slotBeingLaid = slot;
        std::snprintf(mapBeingLaid, sizeof(mapBeingLaid), "%s", map.c_str());
        if (loadLevel(map, arrived ? &came : nullptr, error, layBeingLaid) != LoadResult::Ok)
            haltWith("Cannot go on:", error.c_str(), map.c_str());
#ifndef HLDS_CHILD
        // (The saves that only name the folder named the one that was there.)
        if (folderChanged && !hlrt::netGame.playing())
            saveOnArrival();
#else
        (void)folderChanged;
#endif
        return SaveLoad::Loaded;
    }

    /// A save loaded in play by the player's asking (the pause menu, the
    /// console): false if there is none, the game going on as it was; a
    /// save that would not read once the map was let go begins the map again.
    bool loadSaveAsked(std::string &error, int slot)
    {
        const SaveLoad how = loadSave(error, slot);
        if (how == SaveLoad::Unreadable)
        {
            const std::string again = currentMap;
            if (loadLevel(again, nullptr, error) != LoadResult::Ok)
                haltWith("Cannot go on:", error.c_str(), again.c_str());
        }
        return how == SaveLoad::Loaded;
    }

    /// The most recent save of those the player is shown; -1: none.
    int latestSave()
    {
#ifdef HLDS_CHILD
        return hlrt::netGame.demo() != 0 ? hldata::kSlotAuto : -1;
#else
        return hldata::saveMostRecent(hlrt::SaveGame::index());
#endif
    }

#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
    /// What goes somewhere else, of a mission played by one: it is begun as
    /// a match is, and keeps its own checkpoints. False: any other command,
    /// which does what it does in a campaign.
    bool missionCommand(const hldata::CommandLine &line, std::string &said)
    {
        using hldata::Command;
        switch (line.command)
        {
        case Command::Map:
        case Command::ChangeLevel:
        {
            const std::vector<std::string> &maps = hlrt::netGame.maps();
            if (std::find(maps.begin(), maps.end(), line.args[0]) != maps.end())
                hlrt::netGame.missionOver(line.args[0]);
            else
                said = line.args[0][0] == '\0' ? "map <mission>: dy_accident1..." : "no such mission on the card";
            return true;
        }
        case Command::Restart: hlrt::netGame.missionOver(currentMap.c_str()); return true;
        case Command::Load:    hlrt::netGame.missionLost(currentMap.c_str()); return true;
        case Command::Save:    said = "a mission saves by itself"; return true;
        default:               return false;
        }
    }
#endif

    /// The COMMAND line: a line typed on the pause menu's keyboard, read as
    /// the game's own console reads it (shared/HlCommands.hpp), and done.
    /// Returns what there is to say about it (shown where the pad is, until
    /// the next touch), or an empty string.
    std::string runCommand(const std::string &typed)
    {
        using hldata::Command;
        const hldata::CommandLine line = hldata::parseCommand(typed.c_str());
        hldata::Cheats &cheats = hlrt::game.cheats;
        hldata::PlayerState &state = hlrt::player.state;
        char said[64];
        auto number = [&](int arg, int &out) { return line.argc > arg && hldata::parseNumber(line.args[arg], out); };
        auto onOff = [](bool on, const char *what)
        {
            static char text[48];
            std::snprintf(text, sizeof(text), "%s %s", what, on ? "on" : "off");
            return std::string(text);
        };
        // (Not in a game between consoles: nobody there may cheat.)
        if (hlrt::netGame.playing() && !hlrt::netGame.solo())
            return "not in a game between consoles";
#if HLDS_WITH(DECAY) && !defined(HLDS_CHILD)
        if (std::string mission; hlrt::netGame.solo() && missionCommand(line, mission))
            return mission;
#endif
        // What the game would only let through with sv_cheats on: here, with
        // the Cheats setting (Cheater was earned as it was turned on).
        if (hldata::commandIsCheat(line.command) && !settings.cheats)
            return "cheats are off: Options > Other > Cheats";
        switch (line.command)
        {
        case Command::Help:
        {
            // Every name, the console wraps them.
            std::string text = "commands (<command> help: how):\n";
            for (int i = 0; i < hldata::kCommandNames; ++i)
                text += std::string(i > 0 ? " " : "") + hldata::kCommands[i].name;
            return text;
        }
        case Command::Usage:
        {
            const hldata::CommandInfo *info = hldata::commandInfo(line.args[0]);
            if (info == nullptr)
                return std::string("unknown: ") + line.args[0] + " (try help)";
            return std::string("usage: ") + info->usage + "\n  " + info->about;
        }
        case Command::Map:
        case Command::ChangeLevel:
        {
            const bool keep = line.command == Command::ChangeLevel;
            const std::string name = line.args[0];
            if (name.empty())
                return keep ? "changelevel <name>" : "map <name>";
            // A map's name becomes a file's: letters, digits and underscores.
            for (const char ch : name)
            {
                if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_'))
                    return "not a map's name";
            }
            std::string error;
            // changelevel: what the player carries, to the map's own start.
            // (map: the map anew, as it has always been here.)
            const hldata::Arrival carried = hldata::consoleArrival(hlrt::player.state);
            hldata::LevelHeader header{};
            if (!hlrt::Level::peekHeader(name, header))
                return "no such map on the card";
            // (Whoever is held where they stand -- a scene, a camera -- is
            // let go: what would do so is in the maps skipped.)
            hldata::logicSetFrozen(hlrt::game.logic, false);
            consoleJump = keep;
            const LoadResult result = loadLevel(name, keep ? &carried : nullptr, error);
            consoleJump = false;
            switch (result)
            {
            case LoadResult::Ok:
                return "";
            case LoadResult::NotOnCard:
                return "no such map on the card";
            case LoadResult::Failed:
            case LoadResult::NoRoom: // (loadTry's only: never from loadLevel)
                haltWith("Cannot go on:", error.c_str(), name.c_str());
            }
            return "";
        }
        case Command::Restart:
        {
            const std::string again = currentMap;
            std::string error;
            // (From its start: not as it is now, nor the player held.)
            leavingAbandoned = true;
            hldata::logicSetFrozen(hlrt::game.logic, false);
            if (loadLevel(again, nullptr, error) == LoadResult::Failed)
                haltWith("Cannot go on:", error.c_str(), again.c_str());
            return "";
        }
        case Command::GiveAll:
        {
            hldata::Inventory &inv = state.inv;
#if HLDS_WITH(HUNGER)
            // (They Hunger's suit given by name has no HEV in it: nor armour.)
            if (!(inv.have & hldata::kHaveSuit))
                hldata::suitTaken(state, true);
#endif
            inv.have = static_cast<std::uint8_t>((1u << hldata::kWeaponFirstMore) - 1u);
            if (inv.current == hldata::kWeaponNone)
                inv.current = hldata::kWeaponCrowbar;
            inv.clipGlock = 17;
            inv.clipShotgun = 8;
            inv.ammo9mm = 250;
            inv.ammoBuck = 125;
            inv.grenades = 10;
            inv.clipMp5 = 50;
            inv.clipPython = 6;
            inv.ammo357 = 36;
            inv.ammoAr = 10;
            if (!hldata::suitNoHev(state))
                inv.armor = 100;
            // ... and the later weapons, with all they hold (Opposing
            // Force's in its game only).
            const int last = hldata::activeGame == hldata::kGameOpFor ? hldata::kWeaponCount : hldata::kWeaponFirstOpFor;
            for (int w = hldata::kWeaponFirstMore; w < last; ++w)
                hldata::giveWeapon(state, w);
            hldata::Arsenal &more = hlrt::player.arsenal;
            more.boltsClip = 5;
            more.bolts = 50;
            more.satchels = 5;
            more.tripmines = 5;
            more.snarks = 15;
            more.have = static_cast<std::uint16_t>(more.have | hldata::kArsenalRpgLoaded);
            more.rockets = 5;
            more.uranium = 100;
            more.hornets = 8;
            if (last == hldata::kWeaponCount)
            {
                for (int i = 0; i < hldata::kOfAmmoCount; ++i)
                    more.of[i] = hldata::kArsenalOfMost[i];
            }
#if HLDS_WITH(HUNGER)
            // (They Hunger's: its own, and none of Half-Life's it has not.)
            for (int w = hldata::kWeaponFirstMore; w < hldata::kWeaponFirstOpFor; ++w)
            {
                if (w != hldata::kWeaponEgon && w != hldata::kWeaponHornetgun)
                    hldata::takeWeapon(state, w);
            }
            for (int w = hldata::kWeaponFirstHunger; w < hldata::kWeaponCount; ++w)
                hldata::giveWeapon(state, w);
            for (int i = 0; i < hldata::kThAmmoCount; ++i)
                more.of[i] = hldata::kArsenalThMost[i];
#endif
            return "given";
        }
        case Command::Give:
        {
            // One thing, as picking it up would give it.
            const hldata::ItemKind item = hldata::itemOfName(line.args[0]);
            if (item == hldata::ItemKind::None)
                return "no such thing to give";
            std::uint32_t got = 0;
            if (!hldata::detail::itemTake(state, static_cast<std::uint8_t>(item), got,
                                          hldata::skillData(hlrt::game.globals.get(hldata::kGlobalSkill))))
                return "no use to you now";
            hlrt::game.actors.got |= hldata::gotPicture(static_cast<std::uint8_t>(item));
#if HLDS_WITH(HUNGER)
            // (They Hunger's suit given by name has no HEV in it.)
            if (item == hldata::ItemKind::Suit)
                hldata::suitTaken(state, true);
#endif
            return std::string("given ") + line.args[0];
        }
        case Command::Heal:
            state.health = 100;
            return "healed";
        case Command::Health:
        {
            int value = 0;
            if (!number(0, value) || (value >> 8) < 1)
                return "health <1..999>";
            state.health = (value >> 8) > 999 ? 999 : (value >> 8);
            std::snprintf(said, sizeof(said), "health %d", static_cast<int>(state.health));
            return said;
        }
        case Command::Kill:
            // (Whatever god says.)
            state.health = 0;
            return "";
        case Command::God:
            cheats.god = !cheats.god;
            return onOff(cheats.god, "god mode");
        case Command::Notarget:
            cheats.notarget = !cheats.notarget;
            return onOff(cheats.notarget, "notarget");
        case Command::Noclip:
            hlrt::player.noclip = !hlrt::player.noclip;
            return hlrt::player.noclip ? "noclip on: flying" : "noclip off: walking";
        case Command::BarnacleKill:
            cheats.barnacleKill = !cheats.barnacleKill;
            return onOff(cheats.barnacleKill, "barnacles die when they grab");
        case Command::KillAll:
        {
            // A kind of monster; or "monsters", every one that fights.
            int killed = 0;
            if (std::strcmp(line.args[0], "monsters") == 0 || std::strcmp(line.args[0], "all") == 0)
            {
                for (int kind = 0; kind < static_cast<int>(hldata::ActorKind::Count); ++kind)
                {
                    if (hldata::fights(static_cast<std::uint8_t>(kind)) &&
                        kind != static_cast<int>(hldata::ActorKind::Player))
                        killed += hlrt::gameApi.killAllOfKind(hlrt::game.logic, static_cast<hldata::ActorKind>(kind));
                }
            }
            else
            {
                const hldata::ActorKind kind = hldata::kindOfName(line.args[0]);
                if (kind == hldata::ActorKind::Count)
                    return "killall <monster> (or monsters)";
                killed = hlrt::gameApi.killAllOfKind(hlrt::game.logic, kind);
            }
            std::snprintf(said, sizeof(said), "%d killed", killed);
            return said;
        }
        case Command::Save:
            return saveNow(hldata::kSlotQuick) ? "saved" : "cannot save now";
        case Command::Load:
        {
            std::string error;
            return loadSaveAsked(error, hldata::kSlotQuick) ? "" : "no quick save";
        }
        case Command::Spray:
            if (HLDS_WITH(DECAY))
                return "no spray in a mission";
            if (!hlrt::netGame.playing())
                return "spraying is for a match";
            return hlrt::netGame.spray() ? "" : "no wall near, or too soon";
        case Command::Flashlight:
            if ((state.inv.have & hldata::kHaveSuit) == 0)
                return "no suit, no flashlight";
            if (hlrt::game.logic.lampBanned.value)
                return "no flashlight in this match";
            hlrt::game.lamp.on = !hlrt::game.lamp.on;
            return onOff(hlrt::game.lamp.on, "flashlight");
        case Command::Fov:
        {
            int value = 0;
            if (!number(0, value))
            {
                std::snprintf(said, sizeof(said), "fov is %d (60..110)", hlrt::camera.fovAcross);
                return said;
            }
            hlrt::camera.setFov(value >> 8);
            std::snprintf(said, sizeof(said), "fov %d", hlrt::camera.fovAcross);
            return said;
        }
        case Command::Crosshair:
        {
            int value = 0;
            hlrt::game.crosshair = number(0, value) ? value != 0 : !hlrt::game.crosshair;
            return onOff(hlrt::game.crosshair, "crosshair");
        }
        case Command::Gravity:
        {
            int value = 0;
            if (!number(0, value))
            {
                std::snprintf(said, sizeof(said), "sv_gravity is %d", hldata::fxToInt(cheats.gravity));
                return said;
            }
            value >>= 8;
            value = value < 0 ? 0 : (value > 2000 ? 2000 : value);
            cheats.gravity = hldata::fxFromInt(value);
            std::snprintf(said, sizeof(said), "sv_gravity %d", value);
            return said;
        }
        case Command::Timescale:
        {
            int value = 0;
            if (!number(0, value))
                return "host_timescale <0.25..2>";
            cheats.timescale = value < 64 ? 64 : (value > 512 ? 512 : value);
            std::snprintf(said, sizeof(said), "host_timescale %d.%02d", cheats.timescale >> 8,
                          ((cheats.timescale & 255) * 100 + 128) >> 8);
            return said;
        }
        default:
            break;
        }
        return line.verb[0] == '\0' ? std::string() : std::string("unknown: ") + line.verb + " (try help)";
    }

    /// A line typed at the console: run, and what it said. What takes the
    /// player somewhere else (another map, a save, the start again, death)
    /// closes the console once done.
    hlrt::Menu::ConsoleReply consoleLine(const std::string &typed)
    {
        using hldata::Command;
        hlrt::Menu::ConsoleReply reply;
        reply.text = runCommand(typed);
        const Command command = hldata::parseCommand(typed.c_str()).command;
        reply.close = reply.text.empty() && (command == Command::Map || command == Command::ChangeLevel ||
                                             command == Command::Restart ||
                                             command == Command::Load || command == Command::Kill);
        return reply;
    }

    /// How hard a game begun from debug_start.txt is: its tenth number (1
    /// easy, 2 medium, 3 hard), MEDIUM if it has none.
    int debugSkill = hldata::kSkillMedium;

    /// A fade to look at (tools/emu's EMU_FADE: a line "fade r g b amount
    /// duration-ms hold-ms from after-ms" in debug_start.txt), put on the
    /// screen as an env_fade would be, `afterMs` into the game. -1: none.
    struct DebugFade
    {
        int afterMs = -1;
        int colour = 0, amount = 255, durationMs = 1000, holdMs = 0, from = 1;
    } debugFade;

#if !defined(HLDS_CHILD) && defined(HLDS_DEV)
    /// A development aid (tools/emu/room.sh's chain and pairs; HLDS_DEV): lines
    /// "go <map> <seconds>" in debug_start.txt, after the rest, taken in
    /// order, a map at a time. Once the map in play has been up that many
    /// seconds, the player is put in its way out into <map> (that
    /// trigger_changelevel's volume), and it is taken as if walked into:
    /// the map left kept, the arrival, its saves, perf.txt's lines, as in
    /// play. A map with no way there ends the list, and says so in
    /// perf.txt. Only the one to come is held: the next line is read from
    /// the card when it is taken (nothing of the heap kept for it).
    char debugGoMap[32] = {};
    int debugGoSeconds = -1; ///< -1: none to come
    long debugGoNext = -1;   ///< where in debug_start.txt the line after it begins

    void debugGoRead()
    {
        debugGoSeconds = -1;
        if (debugGoNext < 0)
            return;
        std::FILE *file = std::fopen(global.dataPath("debug_start.txt").c_str(), "r");
        if (file == nullptr)
            return;
        if (std::fseek(file, debugGoNext, SEEK_SET) != 0 ||
            std::fscanf(file, " go %31s %d", debugGoMap, &debugGoSeconds) != 2 || debugGoSeconds < 0)
            debugGoSeconds = -1;
        debugWalking = debugWalking || debugGoSeconds >= 0;
        debugGoNext = std::ftell(file);
        std::fclose(file);
    }

    void debugGoTake()
    {
        const hldata::LevelView &view = hlrt::level.view;
        int way = -1;
        for (std::uint32_t i = 0; i < view.logicCount && way < 0; ++i)
        {
            const hldata::LogicRecord &record = view.logic[i];
            if (record.kind == static_cast<std::uint8_t>(hldata::LogicKind::ChangeLevel) &&
                std::strcmp(view.strings + record.extra[0], debugGoMap) == 0)
                way = static_cast<int>(i);
        }
        if (way < 0)
        {
            if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
            {
                std::fprintf(log, "go: %s has no way to %s\n", currentMap.c_str(), debugGoMap);
                std::fclose(log);
            }
            debugGoSeconds = -1;
            return;
        }
        // (In the middle of its volume, standing on its floor, if it has one:
        // where the player would be, walking in.)
        const hldata::LogicRecord &record = view.logic[way];
        if (record.maxs[0] > record.mins[0] && record.maxs[1] > record.mins[1] && record.maxs[2] > record.mins[2])
        {
            hldata::PlayerState &state = hlrt::player.state;
            state.origin[0] = hldata::fxFromInt((record.mins[0] + record.maxs[0]) >> 1);
            state.origin[1] = hldata::fxFromInt((record.mins[1] + record.maxs[1]) >> 1);
            const int up = record.mins[2] + 37;
            state.origin[2] = hldata::fxFromInt(up < record.maxs[2] ? up : (record.mins[2] + record.maxs[2]) >> 1);
            for (hldata::fx &v : state.velocity)
                v = 0;
        }
        hlrt::game.logic.pendingChange = way;
        debugGoWay = way;
        debugGoRead();
    }
#endif
    std::uint32_t debugFadeStart = 0;
    void debugFadeTick()
    {
#ifndef HLDS_DEV
        return;
#endif
        if (debugFade.afterMs < 0)
            return;
        if (debugFadeStart == 0)
            debugFadeStart = Global::vblanks();
        if (static_cast<int>(Global::vblanks() - debugFadeStart) * 1000 / 60 < debugFade.afterMs)
            return;
        // (The fields the env_fade sets: shared/HlEffects.hpp.)
        hldata::LogicWorld &w = hlrt::game.logic;
        w.fadeFrom = debugFade.from != 0;
        w.fadeMs = 0;
        w.fadeWholeMs = debugFade.durationMs;
        w.fadeHoldMs = debugFade.holdMs;
        w.fadeDark = static_cast<std::uint8_t>(debugFade.amount);
        w.fadeColour = static_cast<std::uint16_t>(debugFade.colour);
        w.fadeLevel = w.fadeFrom ? w.fadeDark : 0;
        w.fading = true;
        debugFade.afterMs = -1;
    }

#ifdef HLDS_DEV
    char debugMap[32] = {}; ///< debug_start.txt's "map" line
#endif

    /// A development aid (tools/emu): a card with debug_start.txt on it starts
    /// where that says, save or no save. Only in a development build
    /// (HLDS_DEV=1 ./make.sh): a release has none of it.
    bool debugStart()
    {
#ifndef HLDS_DEV
        return false;
#else
        std::FILE *file = std::fopen(global.dataPath("debug_start.txt").c_str(), "r");
        if (file == nullptr)
            return false;
        // (The readout is on: whoever starts this way wants to see it. Not
        // in a profiling build, nor one that measures the instruction cache,
        // which measure the game as it is played: the readout's drawing and
        // its CPU meter's line count are not the game's -- DebugOverlay.)
#if !defined(HLDS_PROFILE) && !defined(HLDS_ITCM_OFF)
        settings.debugReadout = true;
#endif
        // (The sixth number, the seconds until the player dies, is read by
        // Player. The seventh is how many models may be drawn at once.)
        // (The eighth and ninth, a weapon and god mode, are Player's too.
        // The tenth is how hard the game is.)
        // (The eleventh and twelfth are Player's; the thirteenth, the KB held
        // before each map's load, devLoadSqueeze's.)
        int n[13] = {0, 0, 0, 0, -1, 0, 0, 0, 0, hldata::kSkillMedium, 0, 0, 0};
        const int given = std::fscanf(file, "%d %d %d %d %d %d %d %d %d %d %d %d %d", &n[0], &n[1], &n[2], &n[3], &n[4],
                                      &n[5], &n[6], &n[7], &n[8], &n[9], &n[10], &n[11], &n[12]);
        devLoadSqueezeKb = given >= 13 && n[12] > 0 ? n[12] : 0;
        if (given >= 7 && n[6] > 0)
            hlrt::modelDraw.setLimit(n[6]);
        if (given >= 10 && n[9] >= hldata::kSkillEasy && n[9] <= hldata::kSkillHard)
            debugSkill = n[9];
        int f[8];
        if (std::fscanf(file, " fade %d %d %d %d %d %d %d %d", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6],
                        &f[7]) == 8)
        {
            debugFade.colour = (f[0] >> 3) | (f[1] >> 3) << 5 | (f[2] >> 3) << 10;
            debugFade.amount = f[3] < 0 ? 0 : (f[3] > 255 ? 255 : f[3]);
            debugFade.durationMs = f[4];
            debugFade.holdMs = f[5];
            debugFade.from = f[6];
            debugFade.afterMs = f[7];
        }
        // ("map <name>": started there, not in the card's first map.)
        std::fscanf(file, " map %31s", debugMap);
        // (HLDS_CLIPLOG: "look <passes> <yaw> <pitch>" lines, the view
        // turned by script -- render/ClipLog.hpp.)
        int look[3];
        while (std::fscanf(file, " look %d %d %d", &look[0], &look[1], &look[2]) == 3)
            hlrt::cliplog::addLook(look[0], look[1], look[2]);
        // ("stand <passes> <x> <y> <z> <yaw> <pitch>": the eye put there.)
        int stand[6];
        while (std::fscanf(file, " stand %d %d %d %d %d %d", &stand[0], &stand[1], &stand[2], &stand[3], &stand[4],
                           &stand[5]) == 6)
            hlrt::cliplog::addStand(stand[0], stand + 1, stand[4], stand[5]);
        // (HLDS_LAMPCHECK: "pull <percent>" and "check <x> <y> <z> <yaw>
        // <pitch>" lines, after those and before any "go" --
        // render/LampCheck.hpp. Each begins with a letter no other line's
        // does: a scan that fails has taken the letters it matched.)
        for (;;)
        {
            int c[5];
            if (std::fscanf(file, " pull %d", &c[0]) == 1)
                hlrt::lampcheck::setPull(c[0]);
            else if (std::fscanf(file, " check %d %d %d %d %d", &c[0], &c[1], &c[2], &c[3], &c[4]) == 5)
                hlrt::lampcheck::addView(c[0], c[1], c[2], c[3], c[4]);
            else
                break;
        }
#ifndef HLDS_CHILD
        debugGoNext = std::ftell(file);
#endif
        std::fclose(file);
#ifndef HLDS_CHILD
        debugGoRead();
#endif
        return true;
#endif
    }
}

namespace
{
#ifndef HLDS_CHILD
    /// The way back mended: some TWiLight Menu++ of 2026 leave one that
    /// copies its loader into video memory bank C, then starts the ARM7 at
    /// bank D's address, where the loader is not: the console froze on QUIT.
    /// The loader put there as well. (Nothing to a way back that is right:
    /// it has its loader where it wants it, or writes over this one.)
    void mendWayBack()
    {
        const auto *stub = reinterpret_cast<const std::uint32_t *>(__system_bootstub);
        if (__system_bootstub->bootsig != BOOTSIG)
            return;
        // (After the two ways in, the loader's address, in whichever mirror
        // of the end of memory, and its length: other menus' have no address
        // there.)
        const std::uint32_t from = (stub[4] & 0xFFFF) - 0x4000, bytes = stub[5];
        if (stub[4] >> 24 != 2 || from >= 0x400 || bytes > 0x8000)
            return;
        vramSetBankD(VRAM_D_LCD);
        swiCopy(stub + from / 4, reinterpret_cast<void *>(0x06868000), COPY_MODE_COPY | COPY_MODE_WORD | static_cast<int>(bytes / 4));
        vramSetBankD(VRAM_D_ARM7_0x06020000);
    }
#endif

    /// Back to whatever started the game (TWiLight Menu++, the console's own
    /// menu), the settings and the achievements kept: QUIT, and the player
    /// asking the ARM7 to leave. (Nothing left running for what is started
    /// next: the sound's channels and timers, and a DSi's DSP, go on by
    /// themselves otherwise -- sound.quit stops them, the ARM7 told last.)
    [[noreturn]] void leaveGame()
    {
        settings.save();
        achievements.flush();
        hlrt::screenFade.curtainDown();
        hlrt::netGame.leave();
        hlrt::sound.quit();
#ifndef HLDS_CHILD
        mendWayBack();
#endif
        std::exit(0);
    }

    /// The player has asked to leave by the DSi's power button or
    /// SELECT+START+L+R (arm7/source/main.cpp): from here, between passes,
    /// where nothing is half done.
    void leaveIfAsked()
    {
        if (hlrt::arm7Audio.leaveAsked())
            leaveGame();
    }

    /// How many passes in a row the lid has been seen shut.
    int lidShutPasses = 0;

    /// The lid shut long enough to mean it (a knock on the hinge is not),
    /// and nothing that would be lost by sleeping: no game between consoles,
    /// no radio. (Read from the keys the last pass took.)
    bool lidWantsSleep()
    {
        if ((keysHeld() & KEY_LID) == 0)
        {
            lidShutPasses = 0;
            return false;
        }
        if (++lidShutPasses < 10)
            return false;
        return (!hlrt::netGame.on() || hlrt::netGame.solo()) && !hlrt::netlink::radioOn();
    }

#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
    /// The lid shut on a player who plays alone, with the Wi-Fi started (the
    /// search for players, or online play before): the console cannot sleep
    /// with it, so its screens are put out and nothing goes on until the lid
    /// opens -- the relay not talked to either, which takes the player for
    /// gone, as they are. (After lidWantsSleep, which counts the passes. Not
    /// while the game is sent to others: that is the local wireless's.)
    bool lidWantsDark()
    {
        return lidShutPasses >= 10 && !hlrt::netGame.on() && hlrt::netrelay::holdsWifi();
    }
    HL_TWL_CODE void darkUntilLidOpens()
    {
        hlrt::sound.holdPipeline(true);
        powerOff(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
        do
        {
            Global::waitVBlank();
            scanKeys();
        } while ((keysHeld() & KEY_LID) != 0);
        powerOn(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
        hlrt::sound.holdPipeline(false);
        lidShutPasses = 0;
    }
#endif

    /// The console asleep until the lid opens, put to sleep from here --
    /// between passes, where nothing is half done -- and not by libnds
    /// whenever its message comes (main() turns that off): a card read, a
    /// write to video memory or the sound's mix cut off by the sleep could
    /// leave the game broken when it wakes (issue 12). The sound is held
    /// and the DSP stopped first, and started again after.
    void sleepUntilLidOpens()
    {
        hlrt::sound.holdPipeline(true);
        const bool dsp = hlrt::sound.extended();
        hlrt::sound.setDsp(false);
        for (int n = 0; n < 8 && !hlrt::vramWriter.idle(); ++n)
            Global::waitVBlank();
#ifndef HLDS_CHILD
        hlrt::cardLoader.settle(); // (no read cut off either)
#endif

        // (libnds's: the ARM7 told, which sleeps until the lid opens; this
        // waits a little for it, and goes on when it wakes.)
        systemSleep();
        // (Woken -- or, where nothing sleeps, as long as it stays shut.)
        do
        {
            Global::waitVBlank();
            scanKeys();
        } while ((keysHeld() & KEY_LID) != 0);

        if (dsp)
            hlrt::sound.setDsp(true);
        hlrt::sound.holdPipeline(false);
        lidShutPasses = 0;
    }
#ifdef HLDS_CHILD
    /// A console in DSi mode sent a demo, in its lobby: who it is told to
    /// the host, then how it begins (from the start, where it was left, or a
    /// slot), and its first map loaded. 1: in play; -1: it could not be,
    /// and the game is left; 0: not yet. (DSi code: a DS plays no demo.)
    HL_FULL_CODE int demoLobby(std::string &error)
    {
        // (A console with an SD card: the host's files are for it to keep, if
        // its player will have them -- then played with no host.)
        if (global.guestCard && !hlrt::netGame.alone() && !hlrt::files::setAnswered())
        {
            const int went = hlrt::files::demoSet();
            if (went > 0)
                hlrt::netGame.playAlone(went);
            else if (went < 0 || !hlrt::netGame.on())
            {
                hlrt::netGame.leave();
                hlrt::menu.openJoin();
                return -1;
            }
            else
                hlrt::menu.openLobby();
        }
        const int demo = hlrt::netGame.demo();
        // (Who it is told to the host; back from where it was left, or
        // from the start, if the host holds its progress.)
        static std::uint32_t saidAt = 0;
        if (hlrt::netGame.demoKnown() < 0)
        {
            if (Global::vblanks() - saidAt >= 120)
            {
                saidAt = Global::vblanks();
                hlrt::netGame.demoHello(0);
            }
        }
        else if (hlrt::netGame.demoChoice() == 0)
        {
            // (Uplink asks how hard first, even with nothing held; any demo
            // asks with a slot to load.)
            if (hlrt::netGame.demoKnown() == 0 && demo != hldata::kDemoUplink && !hlrt::netGame.demoSlotsHeld())
                hlrt::netGame.setDemoChoice(1);
            // (Its LOAD GAME's slots are its own page: left up.)
            else if (!hlrt::menu.onDemoChoice() && !hlrt::menu.onDemoSlots())
                hlrt::menu.openDemoChoice();
        }
        if (hlrt::netGame.demoChoice() == 0)
            return 0;
        // (Where it was left, or a slot: demoChoice 3 + n.)
        const int choice = hlrt::netGame.demoChoice();
        const int from = choice == 2 ? hldata::kSlotAuto : choice >= 3 ? hldata::kSlotManual + choice - 3 : -1;
        const char *first = hldata::netDemoMaps(demo)[0];
        hlrt::hudDraw.hideMenu();
        hlrt::guard::traceGeneration(); // (a trace build: the title's is a generation of its own)
        hlrt::netGame.forMapLoad();
        bool started = hlrt::guest::demoBegin(hlrt::netGame.demoLongest(), first);
        if (started)
        {
            hlrt::game.resetProgress();
            hlrt::game.globals.set(hldata::kGlobalSkill, demo == hldata::kDemoUplink ? hlrt::menu.skill() : hldata::kSkillMedium);
            hlrt::SaveGame::newRun(Global::vblanks() * 2654435761u + 1u);
            leavingAbandoned = true;
            freshSession();
            guestMapName = first;
            hlrt::guest::onMapProgress(guestMapProgress);
            holdLoad = true;
            started = from >= 0 && loadSave(error, from) == SaveLoad::Loaded;
            if (!started)
                started = loadLevel(first, nullptr, error) == LoadResult::Ok;
            holdLoad = false;
            // (A stream cut short loads as far as it goes.)
            if (started && !hlrt::guest::demoMapHere())
            {
                started = false;
                error = "The host has gone quiet";
            }
        }
        else
        {
            std::uint32_t need = 0, had = 0;
            hlrt::guest::demoRoomSaid(need, had);
            char line[64];
            std::snprintf(line, sizeof(line), "Not enough memory: needs %lu KB, has %lu KB",
                          static_cast<unsigned long>(need), static_cast<unsigned long>(had));
            error = line;
        }
        if (started)
        {
            demoReady();
            saveNow(hldata::kSlotArrival, true);
            saveNow(hldata::kSlotAuto, true);
            return 1;
        }
        hlrt::bottomScreen.showMessage("CANNOT LOAD", error.c_str());
        for (int n = 0; n < 180; ++n)
            Global::waitVBlank();
        if (hlrt::level.loaded())
        {
            dropMap();
            hlrt::level.unload();
        }
        hlrt::netGame.leave();
        hlrt::menu.openJoin();
        return -1;
    }
#endif
} // namespace

// The overlay loader's halt (source/Overlay.hpp): the game's own.
extern "C" [[noreturn]] void hlOvlHalt(const char *what, const char *detail)
{
    haltWith("Cannot go on:", what, detail);
}

int main(int argc, char *argv[])
{

    // A crash says where: the build, the address, the registers, the code
    // on the stack, and whether the heap, the library and the stack are
    // whole (Guard.hpp). A photograph of it, and build/elf/<build>/, say
    // which line.
    hlrt::guard::install();
    // (The DSi's NWRAM, set out once for the whole session: NwSlots.hpp.)
    if (isDSiMode())
        hlrt::nw::setUp();
    // (UiText.hpp: the thread its text may be asked for from.)
    hlrt::ui::textInit();
    // Out of memory where nothing could say so (a string, a list: what the
    // program builds with new): said on the touch screen, as a map that
    // does not fit is, rather than the console switching itself off -- what
    // an exception nobody catches does.
    std::set_new_handler([] { haltWith("Cannot go on:", "Not enough memory for this map.", loadingMap); });
    global.Init(argc > 0 ? argv[0] : nullptr);
#ifndef HLDS_CHILD
    // (A DS without an Expansion Pak, now that it is known: what it gives up
    // rather than stop for want of memory -- RoomKeeper.hpp.)
    hlrt::room::setUp();
#endif
#if HLDS_WITH(OPFOR) || HLDS_WITH(DECAY)
    // (Opposing Force and Decay are a DSi's: their maps, their people and
    // their weapons do not fit a DS's memory. Sent by Download Play, in DSi
    // mode with its 16 MB: tools/dlp_twl_child.py's start.)
#ifdef HLDS_CHILD
    if (!global.twlChild)
#else
    if (!isDSiMode())
#endif
        haltWith("Cannot start:", HLDS_WITH(DECAY) ? "Decay needs a DSi or a 3DS." : "Opposing Force needs a DSi or a 3DS.",
                 "");
#if defined(HLDS_CHILD) && HLDS_WITH(DECAY)
    // (Its missions are copied, not sent as they are played.)
    if (!global.guestCard)
        haltWith("Cannot start:", "Decay is copied to an SD card,", "and this console has none.");
#endif
#endif
    // The lid: the game puts the console to sleep itself, when nothing is
    // half done (sleepUntilLidOpens), not libnds whenever it is shut.
    disableSleep();
    // The game library, first: before anything else takes the heap, so that
    // it sits next to the program (GameDll.arm.cpp).
    const char *gameWhy = nullptr;
    const bool gameOk = hlrt::loadGame(&gameWhy);
    // The DSi's hot code into NWRAM (NwCode.hpp), with the ROM's files to
    // hand and nothing yet running but this.
    if (gameOk && isDSiMode())
        hlrt::nwcode::start(nullptr);
    // (Before the first load, which is timed too.)
    hlrt::DebugLog::Perf::begin();
    hlrt::DebugLog::Perf::markStack();
    hlrt::screenFade.curtainDown();
    // How many models at once: what there is time for. Measured: with five
    // soldiers in sight a DS's frame is already 15 ms of its 16.7, each
    // model costing it about a millisecond; a DSi's is 10. In the game's
    // maps more than eight are almost never in sight together anyway.
    hlrt::modelDraw.setLimit(isDSiMode() ? 12 : 8);

    // (The console's own, whichever game: first.)
    settings.load();
#ifndef HLDS_CHILD
    hlrt::level.setWater(settings.waterRipples());
#endif
    // The manifest says what the converter put on the card and which map to start in.
    std::string startMap;
    std::vector<hldata::NetMapInfo> multiplayerMaps;
    std::string dataWhy;
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
    hlrt::version::pickStart();
    Global::DataStatus status = global.ReadManifest(startMap, &multiplayerMaps, &dataWhy, &global.dataVersion);
    // (That one not readable is no reason not to play the other.)
    if (status != Global::DataStatus::Ok && hlrt::version::both())
    {
        std::string ignored;
        hlrt::version::other();
        const Global::DataStatus second = global.ReadManifest(startMap, &multiplayerMaps, &ignored, &global.dataVersion);
        if (second == Global::DataStatus::Ok)
            status = second;
        else
            hlrt::version::other();
    }
#else
    const Global::DataStatus status = global.ReadManifest(startMap, &multiplayerMaps, &dataWhy, &global.dataVersion);
#endif
    hlrt::netGame.setMaps(multiplayerMaps);

    achievements.load();
    achievements.started();
    const bool debugging = debugStart();

    global.InitVideo();
    hlrt::camera.applyScreenShape();
#ifdef HLDS_CHILD
    // Sent the game: nothing of it but the program, until its host is found
    // and has sent the rest. (A test's, given its map and a start -- a
    // development build's HLDS_CHILD_FROMCARD or _TESTPACK -- goes straight
    // in.)
#ifdef HLDS_DEV
    if (!debugging)
#endif
        guestArrive(true);
#endif

    if (status != Global::DataStatus::Ok)
    {
        // (What did not match, if it is known, before what to do about it.)
        // (Without a card, what the console was like: which way it was
        // started is what tells a loader that leaves the card out.)
        if (status == Global::DataStatus::NoCard)
            dataWhy = global.cardWhy;
        const std::string advice = (dataWhy.empty() ? std::string() : dataWhy + " ") + Global::DataStatusHint(status);
        haltWith("Cannot start:", Global::DataStatusTitle(status), advice.c_str());
    }
    if (!gameOk)
        haltWith("Cannot start:", "The game (dsl/hl.dsl) cannot be loaded.", gameWhy);

    hlrt::bottomScreen.create();
    hlrt::hudDraw.load();
#ifndef HLDS_CHILD
    // (The weapons' pictures now, not at the first slot drawn in a map: a
    // game with more of them than the screen's own room takes theirs from
    // the heap.)
    hlrt::bottomScreen.loadIcons();
#endif
    // (Before any map: a map's sounds are handed to it as they are read.)
    hlrt::sound.init();
#ifdef HLDS_CHILD
    // Sent the game, what the common stream brought is read now, by all that
    // reads it, and let go: none of it stays beside the map.
    hlrt::bottomScreen.loadIcons();
    hlrt::topText.loadTitle();
    hlrt::guest::dropCommon();
#endif
#ifdef HLDS_CHILD_VRAMSOUND
    // (A test of video memory given to the ARM7 holding a sound: Sound.hpp.)
    hlrt::sound.vramTest(10);
#endif
    std::string error;
#ifndef HLDS_CHILD
    hlrt::menu.setSaves(&hlrt::SaveGame::index());
#endif
    // (QUIT only where there is somewhere to go back to: the loader said
    // where the game was started from.)
    hlrt::menu.setQuittable(argc > 0 && argv[0] != nullptr && argv[0][0] != '\0');
    // The title: go on with the last save, load another, begin -- or a game
    // between consoles, which begins when its host says on which map. True
    // if it loaded something; false for a new game.
    // (PLAY ONLINE, from the pause page: the title opens on ONLINE.)
    [[maybe_unused]] bool toOnline = false;
    auto titleScreen = [&]() -> bool
    {
        hlrt::seeker::prepare();
        // The menus have no map: its archive goes (once nothing of the map
        // is loaded), and with it the map's overlay -- the memory the front
        // end's code is read into (ProfileView.cpp).
        const auto showMenu = [&]()
        {
#ifndef HLDS_CHILD
            if (!hlrt::level.loaded())
                global.unmountMap();
#endif
            return hlrt::hudDraw.showMenu();
        };
        // The game's menu background with its animated title (or, on a card
        // without them, the loading picture, still).
        bool moving = showMenu();
        if (moving)
        {
            Global::waitVBlank();
            hlrt::hudDraw.menuFrame();
            hlrt::screenFade.curtainUp();
        }
        else if (hlrt::hudDraw.showLoading())
        {
            hlrt::screenFade.curtainUp();
        }
#ifndef HLDS_CHILD
        // The title's music (the game's start-up music), round and round
        // while the title is up, and in a DSi's lobby of a game between
        // consoles; none on a card that has not got it (asked for once), nor
        // for the PC's Half-Life.
        bool titleMusic = true;
        const auto titleMusicTick = [&]()
        {
            const bool playing = hlrt::sound.musicTrack() == hldata::kTitleTrack;
            // (Not where the players talk: a microphone hears it. Nor on a DS,
            // which has too little of it in hand while files are sent.)
            if (!titleMusic || !hldata::titleHasMusic() || (hlrt::netGame.on() && (hlrt::netGame.voiceAllowed() || !hlrt::sound.musicOverFiles())))
            {
                if (playing)
                    hlrt::sound.setMusic(-1, 0);
                return;
            }
            if (playing)
                return;
            hlrt::sound.setMusic(hldata::kTitleTrack, 0);
            titleMusic = hlrt::sound.musicTrack() == hldata::kTitleTrack;
        };
#endif
        // (Before anything is loaded, the picture is kept and its textures go.)
        auto leaving = [&]() {
#ifndef HLDS_CHILD
            if (hlrt::sound.musicTrack() == hldata::kTitleTrack)
                hlrt::sound.setMusic(-1, 0);
#endif
            hlrt::hudDraw.hideMenu();
            hlrt::guard::traceGeneration(); // (a trace build: the title's is a generation of its own)
        };
        auto back = [&]() { moving = showMenu(); };
#ifdef HLDS_CHILD
        // (Out of a demo played from the SD card: which next.)
        if (global.guestCard && !hlrt::netGame.on())
        {
            if (const int demo = hlrt::files::demoAgain())
                hlrt::netGame.playAlone(demo);
        }
#endif
        // (A match over: its lobby, not the title.)
        if (hlrt::netGame.on())
            hlrt::menu.openLobby();
        else
#ifdef HLDS_CHILD
            hlrt::menu.openJoin(); // (out of the game: there is no title here)
#else
        // (The link to the host lost in a match: it is looked for, and joined.)
        if (hlrt::netGame.backSoon()[0] != 0)
            hlrt::menu.openJoin();
        else
        {
            hlrt::menu.openTitle();
            if (toOnline)
                hlrt::menu.openOnline();
        }
        toOnline = false;
#endif
#ifdef HLDS_CHILD
        // (Sent the game, it has no card to keep this on: asked as it comes.)
        {
            static bool handAsked = false;
            if (!handAsked)
                hlrt::menu.openHand();
            handAsked = true;
        }
        // (Sent the game: the host told what a map may take of it, for the
        // maps it offers -- a DSi's room is not a DS's.)
        guestSayRoom();
        bool saidRoom = true;
#endif
        while (true)
        {
            // (The wait yields to the other threads -- the wireless's -- until
            // a blank of its own, as the game's does.)
            Global::waitVBlank();
            if (moving)
                hlrt::hudDraw.menuFrame();
            hlrt::input.poll(false);
            leaveIfAsked();
#ifndef HLDS_CHILD
            hlrt::homepause::frame();
#endif
            if (lidWantsSleep())
                sleepUntilLidOpens();
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
            else if (isDSiMode() && lidWantsDark())
                darkUntilLidOpens();
#endif
            hlrt::sound.frame();
#ifndef HLDS_CHILD
            titleMusicTick();
            hlrt::seeker::frame(true, hlrt::menu.onlinePages());
#endif
            hlrt::netGame.frame();
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
            // Voice in the lobby and its votes too, online in a room whose
            // host lets them talk: what the others say heard, and with the
            // microphone open, what this one says sent (TALK is a match's
            // alone). Out of the room, all of it off once; out of any game,
            // the player's mute taken off -- the next game begins live.
            if (isDSiMode())
            {
                static bool voiceWas = false;
                static int lobbySpeaking = -1;
                const bool voiceNow = hlrt::netGame.voiceAllowed();
                if (voiceNow)
                    hlrt::voice::frame(false, hlrt::netGame.openMic(), true, hlrt::netGame.match().me);
                else if (voiceWas)
                    hlrt::voice::stop(); // (the microphone off, the others silenced, nothing left to send)
                if (voiceNow || voiceWas)
                    showSpeaking(lobbySpeaking);
                voiceWas = voiceNow;
                if (!hlrt::netGame.on())
                    hlrt::voice::reset();
            }
#endif
#ifdef HLDS_CHILD
            // Sent the game: out of the host's game (left, or the host
            // gone), a host again -- there is nothing else here.
            if (!hlrt::netGame.on() || hlrt::menu.onJoin())
            {
                saidRoom = false;
                // (Which hand is answered first: it then goes there itself.)
                if (!hlrt::netGame.on() && !hlrt::menu.onJoin() && !hlrt::menu.onHand())
                    hlrt::menu.openJoin();
            }
            else if (!saidRoom && hlrt::netGame.phase() == hlrt::NetGame::Phase::Lobby)
            {
                saidRoom = true;
                guestSayRoom();
            }
            // Which hand answered, whether the SD card may be used: asked
            // once, of a console with a card whose host has files for it.
            if (global.guestCard && !hlrt::menu.onHand() && hlrt::netGame.on() && !hlrt::netGame.alone() &&
                hlrt::netGame.phase() == hlrt::NetGame::Phase::Lobby && !hlrt::netGame.starting() &&
                (hlrt::netGame.match().rules.flags & hldata::kRuleCopies) != 0 && !hlrt::files::cardAnswered())
            {
                hlrt::files::cardAsk();
                if (hlrt::netGame.on())
                {
                    guestSayRoom(); // (which says it is answered)
                    hlrt::menu.openLobby();
                }
                else
                    hlrt::menu.openJoin();
                continue;
            }
            // A demo: once which hand is answered, its base, then its first
            // map, as it comes -- no waiting for anyone to start it.
            if (hlrt::netGame.demo() != 0 && global.twlChild && hldata::fullGuest() && !hlrt::menu.onHand() &&
                hlrt::netGame.on() && hlrt::netGame.phase() == hlrt::NetGame::Phase::Lobby)
            {
                const int went = demoLobby(error);
                if (went > 0)
                    break;
                if (went < 0)
                {
                    back();
                    continue;
                }
            }
            // A match about to begin: its group's base, and its map as it
            // comes -- then held, under the curtain, until the host starts it.
            hldata::AirHead air;
            if (hlrt::netGame.airAsked(air))
            {
                leaving();
                hlrt::netGame.forMapLoad();
                if (air.stream == hldata::AirStream::Base)
                {
                    guestBaseProgress(0);
                    if (!hlrt::guest::receiveAir(guestBaseProgress))
                    {
                        char why[48];
                        hlrt::guest::airStatus(why, sizeof(why));
                        hlrt::bottomScreen.showMessage("NOT RECEIVED", why);
                        for (int n = 0; n < 180; ++n)
                            Global::waitVBlank();
                    }
                }
                else if (air.stream == hldata::AirStream::Map)
                {
                    hlrt::game.resetProgress();
                    hlrt::game.globals.set(hldata::kGlobalSkill, air.skill);
                    hlrt::SaveGame::newRun(Global::vblanks() * 2654435761u + 1u);
                    leavingAbandoned = true;
                    freshSession();
                    hlrt::guest::offerAir(air.name);
                    guestMapName = air.name;
                    hlrt::guest::onMapProgress(guestMapProgress);
                    holdLoad = true;
                    const LoadResult loaded = loadLevel(air.name, nullptr, error);
                    holdLoad = false;
                    if (loaded == LoadResult::Ok)
                    {
                        if (waitForGo(air.name))
                            break;
                    }
                    else
                    {
                        // (Said, for a while: then the lobby, for the next.)
                        if (hlrt::guest::airStopped())
                            hlrt::bottomScreen.showMessage("NOT RECEIVED", "The host stopped sending the map.");
                        else
                            hlrt::bottomScreen.showMessage("CANNOT LOAD", error.c_str());
                        for (int n = 0; n < 180; ++n)
                            Global::waitVBlank();
                    }
                    // (Not loaded, or the host gone meanwhile.)
                    if (hlrt::level.loaded())
                    {
                        dropMap();
                        hlrt::level.unload();
                    }
                }
                back();
                hlrt::menu.openLobby();
                continue;
            }
#endif
            // A vote before the first match has the touch screen; the lobby
            // again when it is over.
            {
                static bool voteWas = false;
                if (hlrt::netGame.voteOn())
                {
                    voteWas = true;
                    hlrt::mapCard.setHidden(true);
                    hlrt::profileView.setHidden(true);
                    endScreens();
#ifndef HLDS_CHILD
                    // (The touch screen the vote's: START, or TALK's button,
                    // mutes the microphone, the room's open.)
                    if (isDSiMode() && hlrt::netGame.openMic() &&
                        (hlrt::input.startPressed || hlrt::input.micToggle))
                        toggleMic();
#endif
                    continue;
                }
                if (voteWas)
                {
                    voteWas = false;
                    hlrt::netGame.voteLetGo();
                    endScreensReset();
                    if (hlrt::netGame.on())
                        hlrt::menu.openLobby();
                }
            }
            using hlrt::Menu;
            const Menu::Action item = hlrt::menu.frame();
#ifdef HLDS_CHILD
            if (item == Menu::Action::DemoContinue)
                hlrt::netGame.setDemoChoice(2);
            else if (item == Menu::Action::DemoRestart)
            {
                hlrt::netGame.demoHello(1);
                hlrt::netGame.setDemoChoice(1);
            }
            else if (item == Menu::Action::DemoLoad)
                hlrt::netGame.setDemoChoice(3 + hlrt::menu.slot() - hldata::kSlotManual);
#endif
            if (item == Menu::Action::Continue || item == Menu::Action::Load)
            {
                leaving();
                if (loadSave(error, hlrt::menu.slot()) == SaveLoad::Loaded)
                    break;
                back();
                hlrt::menu.openTitle(); // (it could not be: the title again)
            }
            else if (item == Menu::Action::TakePreviews)
            {
                // (Before the host's game is opened: nobody waits on it.)
                leaving();
                takeAllPreviews(hlrt::netGame.maps());
                back();
                hlrt::mapCard.hide();
                hlrt::menu.openHost(hlrt::menu.previewsSolo());
                hlrt::screenFade.curtainUp();
            }
            else if (item == Menu::Action::NewGame)
            {
                leaving();
                settings.save();
                return false;
            }
#if HLDS_WITH(HALFLIFE) && !defined(HLDS_CHILD)
            else if (item == Menu::Action::OtherVersion)
            {
                // (The title's pictures let go of first: the other's in
                // their place.)
                leaving();
                const char *why = "";
                if (!hlrt::version::change(startMap, multiplayerMaps, why))
                {
                    hlrt::bottomScreen.showMessage("CANNOT CHANGE", why);
                    for (int n = 0; n < 180; ++n)
                        Global::waitVBlank();
                }
                titleMusic = true;
                back();
                hlrt::menu.openTitle();
            }
#endif
            else if (item == Menu::Action::Quit)
                leaveGame();
#ifndef HLDS_CHILD
            // A match begun before this card had the host's map: it first.
            // (Then loaded below -- or, given up, the lobby again; out of the
            // game, the menu says why.)
            if (receiveHostMap() && hlrt::netGame.on() && !hlrt::netGame.startDue())
                hlrt::menu.openLobby();
#endif
            // A match: its host has said which map (on the host's own
            // console as on the others).
            std::string map;
            int skill = hldata::kSkillMedium;
            if (hlrt::netGame.startAsked(map, skill))
            {
                leaving();
                hlrt::game.resetProgress();
                hlrt::game.globals.set(hldata::kGlobalSkill, static_cast<std::uint8_t>(skill));
                hlrt::SaveGame::newRun(Global::vblanks() * 2654435761u + 1u);
                leavingAbandoned = true;
                // (A match is played straight too: nothing of the COMMAND
                // line's comes into it.)
                // (A mission played by one is the player's own, as a campaign
                // is: gone back to or on from, their cheats stay as they were.)
                [[maybe_unused]] const hldata::Cheats cheats = hlrt::game.cheats;
                freshSession();
                if (hlrt::netGame.solo())
                    hlrt::game.cheats = cheats;
                holdLoad = true;
#if HLDS_WITH(DECAY)
                // (A mission come back to: what it had come to, before its
                // map reads the switches; and all of it, laid once that is up.)
                const bool resumes = hlrt::netGame.missionResumes();
                if (resumes && hlrt::netGame.missionSave(saveBeingLaid))
                    hlrt::game.adoptProgress(saveBeingLaid);
                dropSaveBeingLaid();
                const LoadResult loaded = loadLevel(map, nullptr, error, resumes ? layMission : nullptr);
#else
                const LoadResult loaded = loadLevel(map, nullptr, error);
#endif
                holdLoad = false;
                if (loaded == LoadResult::Ok && waitForGo(map))
                    break;
                // (Not loaded: said, for a while.)
                if (loaded != LoadResult::Ok)
                {
                    hlrt::bottomScreen.showMessage("CANNOT LOAD", error.c_str());
                    for (int n = 0; n < 180; ++n)
                        Global::waitVBlank();
                }
                // (Given up: the map goes, and the lobby again -- or, out of
                // the game, the title.)
                if (hlrt::level.loaded())
                {
                    dropMap();
                    hlrt::level.unload();
                }
                back();
                if (loaded != LoadResult::Ok)
                    hlrt::netGame.leave();
                if (hlrt::netGame.on())
                    hlrt::menu.openLobby();
                else
                    hlrt::menu.openTitle();
            }
        }
        settings.save();
        return true;
    };
    // A new game: `chosen` on NEW GAME (its map and how hard, the menu's);
    // else the one the console starts with (the card's test start, if it
    // has one).
    auto newGame = [&](bool chosen)
    {
        const bool test = debugging && !chosen;
        hlrt::game.resetProgress();
        // How hard it is: the first thing the new game knows, before its
        // first map's monsters are made.
        hlrt::game.globals.set(hldata::kGlobalSkill, static_cast<std::uint8_t>(test ? debugSkill : hlrt::menu.skill()));
        hlrt::SaveGame::newRun(Global::vblanks() * 2654435761u + 1u);
        leavingAbandoned = true;
        // (A new game is played straight: the COMMAND line's cheats are off.)
        freshSession();
        achievements.newGame();
        // Where: the game's own start, or the Hazard Course's, or Uplink's
        // (NEW GAME's choice).
        std::string first = chosen && !hlrt::menu.map().empty() ? hlrt::menu.map() : startMap;
#ifdef HLDS_DEV
        if (test && debugMap[0] != 0)
            first = debugMap;
#endif
        if (loadLevel(first, nullptr, error) != LoadResult::Ok)
            haltWith("Cannot start:", error.c_str(), first.c_str());
        // (Somewhere to come back to from the first: the game's own save,
        // not one of the player's.)
        if (!test)
        {
#ifdef HLDS_CHILD
            saveNow(hldata::kSlotAuto, true);
            saveNow(hldata::kSlotArrival, true);
#else
            saveOnArrival();
#endif
        }
    };
    // At every start, as the game has it: the Valve intro (a button or the
    // stylus skips it). Not for a card set up to start somewhere for a test,
    // which goes straight there, nor for a game that has none (They Hunger:
    // a card cooked before it knew still holds Half-Life's).
    if (!debugging && hldata::gameInfo(hldata::activeGame).valveIntro)
        hlrt::hudDraw.playIntro();
    if (debugging)
        newGame(false);
    else if (!titleScreen())
        newGame(true);

#ifdef HLDS_PROFILE
    // (A build that measures also checks the hardware's arithmetic.)
    // (... and says how long the console took to get to the first map.)
    if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
    {
        std::fprintf(log, "boot: the first map was up %lu blanks after the start\n",
                     static_cast<unsigned long>(Global::vblanks()));
        std::fclose(log);
    }
    if (hlrt::hwMathCheck(4096) != 0)
        hlrt::bottomScreen.showMessage("HARDWARE MATHS", "does not agree: see perf.txt");
#endif
    std::uint32_t lastVblank = Global::vblanks();
    std::uint32_t lastPass = lastVblank;
    // (The blanks the pass was given to simulate, and whether it missed
    // the game's pace itself: the profiler sums its sections by the two,
    // DebugLog::Perf::notePace.)
    int passIncoming = 0;
    bool passSlow = false;
    bool paused = false;
#ifndef HLDS_CHILD
    // (CHAT: what was said before this map is not said again on it.)
    std::uint32_t chatSeen = hlrt::netGame.chatStamp();
    int speakingShown = -1;
#endif
    // Out of a game between consoles, or QUIT TO MAIN MENU: the title again,
    // and whatever is chosen there.
    // The end of a demo, said (anywhere else, nothing).
    const auto demoClosing = []()
    {
#ifdef HLDS_CHILD
        if (hlrt::netGame.demo() == 0)
            return;
        hlrt::bottomScreen.showMessage("END OF THE DEMO", hldata::netDemoTitle(hlrt::netGame.demo()));
        hlrt::netGame.demoHello(1);
        for (int n = 0; n < 300; ++n)
        {
            Global::waitVBlank();
            hlrt::netGame.frame();
        }
#endif
    };
    auto backToTitle = [&]()
    {
        hlrt::netGame.leave();
        paused = false;
        hlrt::sound.setPaused(false);
        hlrt::screenFade.curtainDown();
        // The map given up goes, all of it, before the title: its textures
        // fill video memory, and the title's animated logo would have no
        // room beside them (and came back still). Nothing of that game is
        // remembered: it is over.
        if (hlrt::level.loaded())
        {
            if (perfLogging())
                writePlayRoom(currentMap.c_str());
            logPerformance();
            dropMap();
            hlrt::level.unload();
        }
        hlrt::hudDraw.clear();
        leavingAbandoned = false;
        if (!titleScreen())
            newGame(true);
        lastVblank = lastPass = Global::vblanks();
    };

    // ... or a match over: the map goes as it does for the title, the link
    // stays, and the lobby is where the title would be.
    auto backToLobby = [&]()
    {
        paused = false;
        hlrt::sound.setPaused(false);
        hlrt::screenFade.curtainDown();
        if (hlrt::level.loaded())
        {
            if (perfLogging())
                writePlayRoom(currentMap.c_str());
            logPerformance();
            dropMap();
            hlrt::level.unload();
        }
        hlrt::netGame.toLobby();
        hlrt::hudDraw.clear();
        leavingAbandoned = false;
        if (!titleScreen())
            newGame(true);
        lastVblank = lastPass = Global::vblanks();
    };

    // (The lid shut in play: paused, as START pauses it.)
    const auto pauseForLid = [&]()
    {
        if (paused)
            return;
        paused = true;
        hlrt::sound.setPaused(true);
        hlrt::input.dropWeaponList();
        hlrt::menu.open();
    };

    while (true)
    {
        // (The wait is when the actors' thinking is done, the world let go
        // to the worker for it: game/Think.cpp.)
        // (For the next VBlank, as ever: Global.cpp's VBlank waiter.)
        hlrt::think.waitForScreen([] { NEA_WaitForVBL(NEA_UPDATE_TASKS); });
        // What was drawn off the screen last frame, put on it while it is
        // not being shown: the display's numbers, the sliding weapon list.
        hlrt::hudDraw.present();
        hlrt::bottomScreen.present();
        hlrt::guard::frame();
#ifndef HLDS_CHILD
        hlrt::room::frameTick();
#endif
        leaveIfAsked();
#ifndef HLDS_CHILD
        hlrt::homepause::frame();
#endif
        // The lid shut: on its own, the game paused as START pauses it, and
        // the console asleep until it opens.
        if (lidWantsSleep())
        {
            pauseForLid();
            sleepUntilLidOpens();
            lastVblank = lastPass = Global::vblanks();
        }
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
        else if (isDSiMode() && lidWantsDark())
        {
            pauseForLid();
            darkUntilLidOpens();
            lastVblank = lastPass = Global::vblanks();
        }
#endif
        Global::latchDrawClock();
        // What is to be written to video memory is queued (VramWriter writes
        // it in the vertical blanks), and what is written is drawn.
        hlrt::textureStream.upload();
        hlrt::modelCache.apply();
        stepSave(paused);
        {
            const hlrt::DebugLog::Perf::Scope frame(hlrt::DebugLog::Section::Frame);
#if defined(HLDS_ITCM_OFF) && !defined(HLDS_ICACHE_PHASES)
            // (A build that measures the instruction cache without the
            // profiler -- tools/icache/scenes.sh's clean profiles -- marks
            // each frame for the profiling melonDS's count, and nothing else:
            // the frame's phase, then none. On a console the register is not
            // there: tools/icache/melonds-icache.patch.)
            *reinterpret_cast<volatile std::uint32_t *>(0x04FFFA2C) =
                static_cast<std::uint32_t>(hlrt::DebugLog::Section::Frame) + 1;
            *reinterpret_cast<volatile std::uint32_t *>(0x04FFFA2C) = 0;
#endif

            // One step of the game: input, the world, the menu, and whatever
            // changes the map.
            const auto step = [&]()
            {
                {
                    const hlrt::DebugLog::Perf::Scope scope(hlrt::DebugLog::Section::Input);
                    // (The match over: the touch screen is the scores' and the
                    // vote's, and no weapon slot is touched or heard.)
                    bool played = !paused && !(hlrt::netGame.playing() && hlrt::netGame.match().over);
#if HLDS_WITH(DECAY)
                    played = played && !hlrt::netGame.held();
#endif
                    hlrt::input.poll(played);
                }
                const std::uint32_t now = Global::vblanks();
                const int elapsed = static_cast<int>(now - lastVblank);
                passIncoming = elapsed;
                lastVblank = now;

                // A game between consoles: what has come over the air; and
                // if this console is out of it without having asked to be
                // (the host left, the link went), the title.
                const bool inMatch = hlrt::netGame.playing();
                const bool goesOn = inMatch && !hlrt::netGame.solo(); // (whatever this console's menu)
                const bool inGame = inMatch || hlrt::netGame.demo() != 0;
                hlrt::netGame.frame();
                if (inGame && !hlrt::netGame.on())
                {
                    hlrt::bottomScreen.showMessage("OUT OF THE GAME", hlrt::netGame.ended());
                    for (int n = 0; n < 150; ++n)
                        Global::waitVBlank();
                    backToTitle();
                    return;
                }
                // The match over and its scores shown: the host's lobby, for
                // the next.
                if (inMatch && hlrt::netGame.lobbyAsked())
                {
                    backToLobby();
                    return;
                }
                // The match over: the table, on the touch screen, as it
                // stands, until the lobby.
                {
                    if (paused || !inMatch || !hlrt::netGame.match().over)
                        endScreensReset();
                    else
                        endScreens();
                }
                // Who killed whom, who came and went: a line at the top of
                // the picture for a few seconds (the touch screen is the
                // player's controls, and stays so). And, online, the relay
                // session being taken up again (the network dropped a moment):
                // said every few seconds while it is.
                {
                    char line[40];
                    static std::uint32_t reconnectSaid = 0;
                    bool have = hlrt::netGame.notice(line, sizeof(line)) && line[0] != 0;
#ifndef HLDS_CHILD
                    // (Playing alone: who has come online -- when there is
                    // nothing else to see or hear: no scripted scene, nobody
                    // talking, nothing written there.)
                    if (!inGame && !paused && hlrt::player.state.health > 0 && !hlrt::topText.writing() &&
                        !hlrt::sound.anyoneSpeaking() && hlrt::game.logic.camera < 0 &&
                        !hldata::logicFrozen(hlrt::game.logic))
                        have = hlrt::seeker::news(line, sizeof(line));
#endif
                    if (!have && inMatch && hlrt::netlink::reconnecting() &&
                        Global::vblanks() - reconnectSaid >= 3 * 60)
                    {
                        reconnectSaid = Global::vblanks();
                        std::snprintf(line, sizeof(line), "Reconnecting to the relay...");
                        have = true;
                    }
                    if (have)
                    {
                        hldata::MessageRecord said{};
                        said.x = -1;
                        said.y = 20;
                        said.effect = hldata::kMessageFade;
                        said.colour = 31 | 20 << 5 | 4 << 10; // (the suit's orange)
                        said.fadeInMs = 100;
                        said.holdMs = 2500;
                        said.fadeOutMs = 600;
                        hlrt::topText.show(said, line);
                    }
                }
#ifndef HLDS_CHILD
                hlrt::seeker::frame(false, hlrt::seeker::Held::No);
#endif
#if HLDS_WITH(NET)
                showAimed(inMatch);
#endif
#if !defined(HLDS_CHILD) && HLDS_WITH(NET)
                // What is said (CHAT): low on the picture, apart from who
                // killed whom (a DSi's).
                if (inMatch && hlrt::netGame.chatStamp() != chatSeen)
                    showChat(chatSeen);
                // Voice (online, the host letting it): what the others say,
                // heard; TALK held, what the microphone hears sent. (A
                // DSi's: its code is in the DSi's memory.)
                if (isDSiMode())
                {
                    // (The microphones open: TALK's button mutes, or not;
                    // paused, the menu's MIC row does.)
                    if (!paused && hlrt::input.micToggle && hlrt::netGame.openMic())
                        toggleMic();
                    hlrt::voice::frame(hlrt::input.talkHeld, hlrt::netGame.openMic(),
                                       inMatch && hlrt::netGame.voiceAllowed(), hlrt::netGame.match().me);
                    showSpeaking(speakingShown);
                }
#endif

#if HLDS_WITH(DECAY)
                // A mission whose two are out of touch: it stands still, on
                // both consoles, with nothing heard and that said.
                const bool held = inMatch && hlrt::netGame.held();
                sayHeld(held, paused);
#else
                constexpr bool held = false;
#endif
                // One step of the game (`elapsed` vblanks of it), or none.
                const auto run = [&]()
                {
#if HLDS_WITH(DECAY)
                    if (held)
                    {
                        hlrt::netGame.heldTick(elapsed * 1000 / 60);
                        return false;
                    }
#ifndef HLDS_CHILD
                    // (Played by one, SELECT or the touch screen's SWITCH: the
                    // player is the other of the two from this step on.)
                    if (hlrt::input.sprayPressed && hlrt::netGame.solo())
                        hlrt::sound.ui(hlrt::netGame.soloSwitch() ? hldata::kUiSoundTick : hldata::kUiSoundDeny);
#endif
#endif
                    hlrt::game.autoaim = settings.autoaim;
                    hlrt::game.useMarks = hlrt::Input::marksUse();
#ifndef HLDS_CHILD
                    hlrt::game.lockOn = hlrt::Input::lockable();
#endif
                    hlrt::game.frame(elapsed);
                    achievements.frame();
                    return true;
                };

                if (!paused)
                {
                    if (hlrt::input.startPressed || hlrt::input.menuPressed)
                    {
                        paused = true;
                        // (A game between consoles goes on, and is heard.)
                        if (!goesOn)
                            hlrt::sound.setPaused(true);
                        hlrt::input.dropWeaponList(); // (not to be drawn again stale after it)
                        hlrt::menu.open();
                    }
                    else
                    {
                        hlrt::bottomScreen.setPressed(hlrt::input.touchOn);
                        hlrt::bottomScreen.setWalking(hlrt::input.walk);
                        hlrt::bottomScreen.setLongJump((hlrt::player.arsenal.have & hldata::kArsenalLongJump) != 0);
                        hlrt::bottomScreen.setWeaponList(hlrt::input.weaponList());
#if HLDS_WATCHES
                        // (Watching the match: PLAY, on the touch screen.)
                        if (hlrt::input.watchPlay && hlrt::netGame.steppedOut() && !hlrt::netGame.match().over)
                        {
                            const bool place = hlrt::netGame.placeLeft();
                            hlrt::sound.ui(place ? hldata::kUiSoundPress : hldata::kUiSoundHudOff, 127);
                            if (place)
                            {
                                hlrt::netGame.watch(false);
                            }
                            else
                            {
                                hlrt::topText.notice("All the places are taken");
                                hlrt::topText.endNotice(1500);
                            }
                        }
                        hlrt::bottomScreen.watchFrame();
#endif
                        // (The match over: nobody does anything more.)
                        if (inMatch && hlrt::netGame.match().over)
                            hlrt::input.quiet();
                        if (run())
                        {
                            debugFadeTick();
                            // (A Rumble Pak: what the step was felt as.)
                            hlrt::rumble::frame(elapsed);
                        }
                        else
                        {
                            hlrt::rumble::stop();
                        }
                    }
                }
                else
                {
                    // (A game between consoles does not stand still for
                    // one console's menu: it goes on, with nothing held --
                    // and nothing felt.)
                    hlrt::rumble::stop();
                    const bool startPressed = hlrt::input.startPressed;
                    if (goesOn)
                    {
                        hlrt::input.quiet();
                        run();
                        hlrt::input.startPressed = startPressed;
                    }
                    using hlrt::Menu;
                    const Menu::Action item = hlrt::menu.frame();
                    if (item == Menu::Action::Leave)
                    {
#ifdef HLDS_CHILD
                        // (A demo: where it was left, for when it is come back to.)
                        if (hlrt::netGame.demo() != 0 && saveNow(hldata::kSlotAuto, true))
                            demoSavingSaid();
#endif
                        backToTitle();
                        return;
                    }
#ifndef HLDS_CHILD
                    if (item == Menu::Action::PlayOnline)
                    {
                        // (The game kept first, at once: CONTINUE comes back
                        // to it. Not kept, it is not left, and why is said.)
                        hlrt::bottomScreen.showPad();
                        if (saveNow(hldata::kSlotAuto, true))
                        {
                            toOnline = true;
                            backToTitle();
                            return;
                        }
                        paused = false;
                        hlrt::sound.setPaused(false);
                    }
#endif
                    if (item == Menu::Action::EndMatch)
                        hlrt::netGame.endMatch();
                    if (item == Menu::Action::Save || item == Menu::Action::SaveTo)
                    {
                        // The quick one, or the player's own that was
                        // picked (a new one, or one put in another's place).
                        hlrt::bottomScreen.showPad();
                        saveNow(item == Menu::Action::Save ? hldata::kSlotQuick : hlrt::menu.slot());
#ifdef HLDS_CHILD
                        if (hlrt::netGame.demo() != 0)
                            demoSlotSaved();
#endif
                        logPerformance();
                        hlrt::gpuStats.beginMap();
                        paused = false;
                        // (After the card has been written to: the sound
                        // goes on once nothing stands in its way.)
                        hlrt::sound.setPaused(false);
                    }
                    else if (item == Menu::Action::Load)
                    {
                        // (The sound stands still until it is done: what was
                        // playing is not heard again on the way.)
                        paused = false;
                        if (!loadSaveAsked(error, hlrt::menu.slot()))
                        {
                            hlrt::bottomScreen.showPad();
                            say("COULD NOT LOAD", "that save cannot be read");
                        }
                        hlrt::sound.setPaused(false);
                        deathLoop = hldata::DeathLoop();
                        lastVblank = Global::vblanks();
                    }
                    else if (item == Menu::Action::NewGame)
                    {
                        // (No save of the player's is touched: only the
                        // game's own, which are this game's from here.)
                        paused = false;
                        newGame(true);
                        hlrt::sound.setPaused(false);
                        deathLoop = hldata::DeathLoop();
                        lastVblank = Global::vblanks();
                    }
#ifndef HLDS_CHILD
                    // (Not on a console sent the game: no room for it there.)
                    else if (item == Menu::Action::Command)
                    {
                        // The console: lines typed and run, and what they
                        // said, until it is closed -- then straight back to
                        // the game. (The sound stands still with the game
                        // for as long as it is up, as on the menu's other
                        // pages; a map a line asks for is loaded with it
                        // still, and heard once the console is closed.)
                        hlrt::menu.console(consoleLine);
                        paused = false;
                        hlrt::sound.setPaused(false);
                        hlrt::bottomScreen.showPad();
                        lastVblank = Global::vblanks();
                    }
#endif
                    // (START on CHAT's keyboard is its own: it closes the keyboard.)
                    else if (item == Menu::Action::Resume || item == Menu::Action::EndMatch ||
                             (hlrt::input.startPressed && !hlrt::menu.typing()))
                    {
                        paused = false;
                        settings.save();
                        achievements.flush();
                        // (Once the card has been written to and the
                        // pictures are back: nothing then stands in the
                        // sound's way -- but a mission's wait.)
                        hlrt::sound.setPaused(held);
                        hlrt::bottomScreen.showPad();
                    }
                    // However the menu was left for the game: the tap
                    // that left it picks no weapon.
                    if (!paused)
                        hlrt::input.holdTouch();
                }

                // Dead: back to the last save, or to the start of the map if
                // there is none.
                if (!paused && !hlrt::netGame.playing() && hlrt::player.state.health <= 0 &&
                    (hlrt::player.noclip || hlrt::player.view.deadMs >= hldata::kDeathWaitMs))
                {
#ifdef HLDS_PROFILE
                    if (std::FILE *log = std::fopen(global.dataPath("perf.txt").c_str(), "a"))
                    {
                        std::fprintf(log, "died: health %d at %d %d %d, %lu blanks in\n",
                                     static_cast<int>(hlrt::player.state.health),
                                     static_cast<int>(hldata::fxToInt(hlrt::player.state.origin[0])),
                                     static_cast<int>(hldata::fxToInt(hlrt::player.state.origin[1])),
                                     static_cast<int>(hldata::fxToInt(hlrt::player.state.origin[2])),
                                     static_cast<unsigned long>(Global::vblanks()));
                        std::fclose(log);
                    }
#endif
                    // (Not to a save that is itself the trouble: HlSave.hpp.)
                    const int back = hldata::deathChoice(
                        deathLoop, static_cast<int>((Global::vblanks() - wentBack) * 1000 / 60));
                    const bool went =
                        back == hldata::kBackStart
                            ? false
                            : (back == hldata::kBackArrival &&
                                 loadSave(error, hldata::kSlotArrival) == SaveLoad::Loaded) ||
                                  loadSave(error, latestSave()) == SaveLoad::Loaded ||
                                  loadSave(error, hldata::kSlotArrival) == SaveLoad::Loaded;
                    if (!went)
                    {
                        const std::string again = currentMap;
                        if (loadLevel(again, nullptr, error) != LoadResult::Ok)
                            haltWith("Cannot go on:", error.c_str(), again.c_str());
                    }
                    lastVblank = wentBack = Global::vblanks();
                }
                // The game is lost (a player_loadsaved): its fade and words
                // have had their time, and back to the last save it goes --
                // or the start of the map, with none.
                if (hlrt::game.logic.reloadMs == 0)
                {
                    hlrt::game.logic.reloadMs = -1;
                    if (!hlrt::netGame.playing() && loadSave(error, latestSave()) != SaveLoad::Loaded &&
                        loadSave(error, hldata::kSlotArrival) != SaveLoad::Loaded)
                    {
                        const std::string again = currentMap;
                        if (loadLevel(again, nullptr, error) != LoadResult::Ok)
                            haltWith("Cannot go on:", error.c_str(), again.c_str());
                    }
                    lastVblank = wentBack = Global::vblanks();
                }
#if HLDS_WITH(DECAY)
                // The mission is over (a trigger_enddecay): the next one, or
                // this one again. Or it is, as some are, where the map leads
                // on to the next, or the story ends.
                if (hlrt::netGame.playing())
                {
                    if (missionEnded(paused))
                        return;
                }
                else if (hlrt::game.logic.missionEndMs == 0)
                {
                    hldata::LogicWorld &w = hlrt::game.logic;
                    w.missionEndMs = -1;
                    hldata::logicSetFrozen(w, false);
                    const char *after = w.missionWon && !w.missionStays
                                            ? hldata::decay::missionAfter(currentMap.c_str())
                                            : nullptr;
                    if (w.missionWon && after == nullptr)
                    {
                        // (The last of them, or the bonus.)
                        backToTitle();
                        return;
                    }
                    const std::string next = after != nullptr ? after : currentMap;
                    if (loadLevel(next, nullptr, error) != LoadResult::Ok)
                        haltWith("Cannot go on:", error.c_str(), next.c_str());
                    lastVblank = wentBack = Global::vblanks();
                }
#endif
                // The end of a part of the game (a trigger_endsection): the
                // title.
                if (hlrt::game.logic.endSection)
                {
                    hlrt::game.logic.endSection = false;
                    if (!hlrt::netGame.playing())
                    {
                        demoClosing();
                        backToTitle();
                        return;
                    }
                }
                // The map asked for a save (a trigger_autosave).
                if (hlrt::game.logic.saveRequested)
                {
                    hlrt::game.logic.saveRequested = false;
                    if (!hlrt::netGame.playing() && autosaving())
                        saveNow(hldata::kSlotAuto);
                }
                // (No way out of a map in a game between consoles.)
                if (hlrt::netGame.playing())
                    hlrt::game.logic.pendingChange = -1;
                // What was said on the touch screen has been read.
                if (saidUntil != 0 && !paused && Global::vblanks() > saidUntil)
                {
                    saidUntil = 0;
                    hlrt::bottomScreen.showPad();
                }
#ifndef HLDS_CHILD
                // A DS that gave something up for room says so, once a map.
                else if (const char *given = saidUntil == 0 && !paused ? hlrt::room::sayOnce() : nullptr)
                {
                    say("LOW MEMORY", given);
                    saidUntil = Global::vblanks() + 240;
                }
#endif

#if !defined(HLDS_CHILD) && defined(HLDS_DEV)
                // (A walk's: no way out but the go's -- cleared first, or a
                // way the player arrived standing in, asked for again every
                // frame, would keep the go below from ever being taken.)
                if (debugWalking && hlrt::game.pendingChange() >= 0 && hlrt::game.pendingChange() != debugGoWay)
                    hlrt::game.logic.pendingChange = -1;
                // (debug_start.txt's next "go", its time come.)
                // (Timed from the walk's arrival in the map, not from each
                // time the game starts it again.)
                if (debugGoSeconds >= 0 && hlrt::game.pendingChange() < 0 && !paused &&
                    (debugGoNow ||
                     Global::vblanks() - debugGoArrivedAt >= static_cast<std::uint32_t>(debugGoSeconds) * 60u))
                {
                    debugGoNow = false;
                    debugGoTake();
                }
#endif
                // The way into the next map was taken this frame. What
                // crosses is packed first, while the old map can still say
                // where its landmark is.
                if (hlrt::game.pendingChange() >= 0)
                {
                    const int record = hlrt::game.pendingChange();
                    const hldata::Arrival arrival = hlrt::game.makeArrival();
                    const std::string next =
                        hlrt::level.view.strings + hlrt::level.view.logic[record].extra[0];
#ifdef HLDS_CHILD
                    // A demo's own way to go on: the textures, as at its start.
                    // Out of its maps: the end of it.
                    const bool inDemo = hlrt::netGame.demo() != 0;
                    if (inDemo && !hlrt::guest::offered(next))
                    {
                        hlrt::game.logic.pendingChange = -1;
                        demoClosing();
                        backToTitle();
                        return;
                    }
                    holdLoad = inDemo;
                    if (inDemo)
                        guestMapName = next;
#endif
                    const LoadResult changed = loadLevel(next, &arrival, error);
#ifdef HLDS_CHILD
                    holdLoad = false;
                    if (inDemo && changed == LoadResult::Ok)
                        demoReady();
#endif
                    switch (changed)
                    {
                    case LoadResult::Ok:
#ifdef HLDS_CHILD
                        // Every new map is somewhere to come back to, for a
                        // demo: with its host. (On a card: loadLevel, as the
                        // map comes up.)
                        saveNow(hldata::kSlotArrival, true);
                        saveNow(hldata::kSlotAuto);
#endif
                        break;
                    case LoadResult::NotOnCard:
                        // Not converted: say so, and do not ask again every
                        // frame the player stands in the doorway.
                        hlrt::game.logic.pendingChange = -1;
                        hlrt::game.logic.states[record].dead = true;
                        hlrt::bottomScreen.showMessage(error.c_str(), next.c_str());
                        break;
                    case LoadResult::Failed:
                    case LoadResult::NoRoom: // (loadTry's only: never from loadLevel)
                        haltWith("Cannot go on:", error.c_str(), next.c_str());
                    }
                    lastVblank = Global::vblanks();
                }
            };

            // (HLDS_CLIPLOG: the view turned by debug_start.txt's script.)
            hlrt::cliplog::beginPass();
            step();
            holdIntermissionView();
            NEA_Process(drawScene);
            hlrt::screenFade.frameDrawn();
            // (HLDS_LAMPCHECK: the pass drawn again and captured, when the
            // buttons or the script say so -- render/LampCheck.hpp.)
            hlrt::lampcheck::afterPass(currentMap.c_str());
            {
                const hlrt::DebugLog::Perf::Timed timed(hlrt::DebugLog::Section::Sound);
                hlrt::sound.frame();
            }
            // What is in view now says what to read for the next frames;
            // a few kilobytes a frame, more where the card is quicker.
            {
                const hlrt::DebugLog::Perf::Timed timed(hlrt::DebugLog::Section::Stream);
                hlrt::textureStream.update(isDSiMode() ? 8192 : 4096);
            }
            // What the hardware made of the pass before this one, and the
            // budget corrected by it.
            {
                const std::uint32_t now = Global::vblanks();
                const hlrt::WorldStats &stats = hlrt::worldDraw.stats();
                const int took = static_cast<int>(now - lastPass);
                passSlow = took > hlrt::GpuStats::kTargetBlanks && took < 60;
                hlrt::gpuStats.frame(stats.hwPolygons, stats.hwVertices, took);
                hlrt::gpuStats.view(stats.budgetHit, stats.brushCut, hlrt::worldDraw.pressure() != 0);
                hlrt::gpuStats.losses(hlrt::modelDraw.cutOf(0), hlrt::effectDraw.refused(), hlrt::modelDraw.seenEnemiesCut(),
                                      hlrt::modelDraw.hidden());
                hlrt::gpuStats.clipping(stats.polygons, stats.vertices, stats.hwPolygons, stats.hwVertices,
                                        stats.budgetHit, stats.farPolygons, stats.cutPolygons, stats.worldPolygons,
                                        stats.hwWorldPolygons);
                hlrt::gpuStats.culls(stats.sphereOut, stats.boxOut, stats.boxOutPolygons, stats.boxSkipped);
#ifndef HLDS_CHILD
                hlrt::gpuStats.yield(stats.yieldLevel, stats.budgetHit || stats.brushCut, hlrt::worldDraw.yieldLeft(),
                                     hlrt::worldDraw.takeYieldRise(), stats.overlaySkipped, stats.yieldFreed,
                                     hlrt::effectDraw.marksCut());
#endif
                hlrt::gpuStats.held(stats.heldCounted, stats.hwHeldPolygons);
                hlrt::gpuStats.parts(stats.modelsCounted, stats.hwModelsPolygons, stats.restCounted, stats.hwRestPolygons);
#ifdef HLDS_CLIPLOG_ON
                {
                    const hlrt::GpuStats::Frame &said = hlrt::gpuStats.last();
                    const int figures[hlrt::cliplog::kFigures] = {
                        hlrt::worldDraw.polygonBudget(), stats.polygons,           hlrt::worldDraw.nearNeed(),
                        hlrt::worldDraw.modelShare(),    hlrt::worldDraw.brushShare(), hlrt::worldDraw.lampShare(),
                        stats.cutPolygons,               stats.cutDistance,        stats.yieldLevel,
                        stats.farPolygons,               took,                     said.overflow,
                        said.underflow,                  said.lines,               stats.hwPolygons,
                        -hlrt::worldDraw.heldBack(),     hlrt::worldDraw.spareQuarters(),
                        hlrt::worldDraw.autoDistance()};
                    hlrt::cliplog::endPass(hlrt::worldDraw.chosenBits(), hlrt::worldDraw.chosenWordCount(),
                                           stats.budgetHit, stats.brushCut, hlrt::worldDraw.pressure(), figures);
                }
#endif
#ifndef HLDS_CHILD
                {
                    hlrt::GpuStats::OverflowPass pass;
                    pass.hwPolygons = stats.hwPolygons;
                    pass.hwVertices = stats.hwVertices;
                    pass.polygons = stats.polygons;
                    pass.vertices = stats.vertices;
                    pass.world = stats.worldPolygons;
                    pass.models = stats.modelsCounted;
                    pass.rest = stats.restCounted;
                    pass.held = stats.heldCounted;
                    pass.hwWorld = stats.hwWorldPolygons;
                    pass.hwModels = stats.hwModelsPolygons;
                    pass.hwRest = stats.hwRestPolygons;
                    pass.hwHeld = stats.hwHeldPolygons;
                    pass.items = hlrt::effectDraw.items();
                    pass.lateGlows = hlrt::effectDraw.lateGlows();
                    pass.nearPieces = hlrt::effectDraw.nearPieces();
                    pass.spare = -hlrt::worldDraw.heldBack();
                    hlrt::gpuStats.overflowPass(pass);
                }
#endif
                hlrt::gpuStats.world(stats.polygons, stats.surfacesCut, stats.dropped, stats.brushesDropped, stats.brushesOverflow,
                                     static_cast<std::uint32_t>(global.heapHeadroom()));
                lastPass = now;
                // A fade the map has asked for: over the top screen, in its
                // colour.
#if HLDS_WITH(HUNGER)
                // (They Hunger's rifles, the sight up: green over it, 70 of
                // 255 -- unless the map's own fade is darker.)
                const int held = hlrt::player.state.inv.current;
                const bool green = hlrt::camera.zoomed && (held == hldata::kWeaponHkg36 || held == hldata::kWeaponEinar1) &&
                                   hlrt::game.logic.fadeLevel < 70;
                hlrt::screenFade.setFade(green ? 70 : hlrt::game.logic.fadeLevel,
                                         green ? 0x03E0 : hlrt::game.logic.fadeColour);
#else
                hlrt::screenFade.setFade(hlrt::game.logic.fadeLevel, hlrt::game.logic.fadeColour);
#endif
                hlrt::screenFade.tick();
                const hlrt::GpuStats::Frame &seen = hlrt::gpuStats.last();
                // (Slow: past the game's pace, two blanks a pass -- 30 a
                // second -- not past one: on a DSi in Blue Shift nearly
                // every pass takes two, and the spare was never added.
                // More than a second is a load, not a slow pass.)
                hlrt::worldDraw.govern(seen.overflow, seen.underflow, seen.lines,
                                       took > hlrt::GpuStats::kTargetBlanks && took < 60);
                hlrt::gpuStats.spare(-hlrt::worldDraw.heldBack());
            }
        }
        hlrt::DebugLog::Perf::notePace(passIncoming, passSlow);
        passSlow = false;
        passIncoming = 0;
        hlrt::DebugLog::Perf::endFrame();
        // (A debug build spoils the frame's UI text: none is kept past it.)
        hlrt::ui::textFrameEnd();
        hlrt::DebugLog::Perf::logEvery(currentMap.c_str(), 512);
#ifdef HLDS_PROFILE
        // (... and what the passes had room for, as often: a run that never
        // leaves its map is measured too.)
        static int passesLogged = 0;
        if (++passesLogged >= 512)
        {
            passesLogged = 0;
            logPerformance();
            hlrt::gpuStats.beginMap();
        }
#endif
        hlrt::debugOverlay.frame();
    }
}
